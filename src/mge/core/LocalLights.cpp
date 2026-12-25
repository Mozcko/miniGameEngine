#include <mge/core/LocalLights.h>

#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace mge {

    namespace {
        std::uint64_t key(Entity e) {
            return (std::uint64_t(e.index) << 32) | e.generation;
        }

        glm::vec3 worldPosition(Registry& registry, Entity e, const Transform& t) {
            if (const WorldTransform* w = registry.tryGet<WorldTransform>(e)) return glm::vec3(w->matrix[3]);
            return t.position;
        }

        glm::vec3 worldForward(Registry& registry, Entity e, const Transform& t) {
            glm::vec3 f = t.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
            if (const WorldTransform* w = registry.tryGet<WorldTransform>(e)) f = -glm::vec3(w->matrix[2]);
            const float len = glm::length(f);
            return len > 1e-6f ? f / len : glm::vec3(0.0f, 0.0f, -1.0f);
        }
    } // namespace

    LocalLight LocalLight::point(const glm::vec3& position, const glm::vec3& color, float intensity,
                                 float range) {
        LocalLight l;
        l.position = position;
        l.color = color * std::max(intensity, 0.0f);
        l.range = std::max(range, 1e-3f);
        return l;
    }

    LocalLight LocalLight::spot(const glm::vec3& position, const glm::vec3& direction, const glm::vec3& color,
                                float intensity, float range, float innerDegrees, float outerDegrees) {
        LocalLight l = point(position, color, intensity, range);
        const float len = glm::length(direction);
        l.direction = len > 1e-6f ? direction / len : glm::vec3(0.0f, 0.0f, -1.0f);
        const float outer = std::clamp(outerDegrees, 0.1f, 179.0f);
        const float inner = std::clamp(innerDegrees, 0.0f, outer);
        l.cosOuter = std::cos(glm::radians(outer));
        l.cosInner = std::max(std::cos(glm::radians(inner)), l.cosOuter + 1e-4f);
        return l;
    }

    float localLightAttenuation(float distance, float range) {
        if (range <= 0.0f) return 0.0f;
        const float x = std::clamp(1.0f - (distance * distance) / (range * range), 0.0f, 1.0f);
        return x * x;
    }

    void gatherLocalLights(Registry& registry, std::vector<LocalLight>& out) {
        out.clear();
        struct Keyed {
            std::uint64_t key;
            LocalLight light;
        };
        ScratchVector<Keyed> keyed;
        registry.each<Transform, PointLight>([&](Entity e, Transform& t, PointLight& p) {
            if (p.enabled && p.intensity > 0.0f) {
                LocalLight light =
                    LocalLight::point(worldPosition(registry, e, t), p.color, p.intensity, p.range);
                light.castsShadow = p.castsShadow;
                light.id = (e.index + 1u) * 2u;
                keyed->push_back({key(e), light});
            }
        });
        registry.each<Transform, SpotLight>([&](Entity e, Transform& t, SpotLight& s) {
            if (s.enabled && s.intensity > 0.0f) {
                LocalLight light =
                    LocalLight::spot(worldPosition(registry, e, t), worldForward(registry, e, t), s.color,
                                     s.intensity, s.range, s.innerAngle, s.outerAngle);
                light.castsShadow = s.castsShadow;
                light.id = (e.index + 1u) * 2u + 1u;
                keyed->push_back({key(e) | (1ull << 63), light}); // Spots after points of the same entity
            }
        });
        std::sort(keyed->begin(), keyed->end(), [](const Keyed& a, const Keyed& b) { return a.key < b.key; });
        out.reserve(keyed->size());
        for (const Keyed& k : *keyed) out.push_back(k.light);
    }

    std::size_t selectLocalLights(const std::vector<LocalLight>& lights, const glm::vec3& center,
                                  float radius, std::uint32_t* out, std::size_t maxLights) {
        maxLights = std::min(maxLights, kMaxLightsPerDraw);
        std::array<std::pair<float, std::uint32_t>, kMaxLightsPerDraw> best{};
        std::size_t count = 0;
        for (std::size_t i = 0; i < lights.size(); ++i) {
            const LocalLight& l = lights[i];
            const glm::vec3 offset = center - l.position;
            const float distance = glm::length(offset);
            const float nearest = std::max(distance - radius, 0.0f);
            if (nearest >= l.range) continue;
            if (l.isSpot() && distance > radius) {
                // Outside the cone (widened by the sphere's angular size)?
                const float cosAngle = glm::dot(offset / distance, l.direction);
                const float spread = std::asin(std::min(radius / distance, 1.0f));
                if (std::acos(std::clamp(cosAngle, -1.0f, 1.0f)) - spread > std::acos(l.cosOuter)) continue;
            }
            const float brightness =
                localLightAttenuation(nearest, l.range) * std::max({l.color.r, l.color.g, l.color.b});
            if (brightness <= 0.0f) continue;
            // Insert into the sorted top list (strongest first; earlier lights win ties)
            std::size_t pos = count;
            while (pos > 0 && best[pos - 1].first < brightness) --pos;
            if (pos >= maxLights) continue;
            const std::size_t last = std::min(count, maxLights - 1);
            for (std::size_t j = last; j > pos; --j) best[j] = best[j - 1];
            best[pos] = {brightness, std::uint32_t(i)};
            count = std::min(count + 1, maxLights);
        }
        for (std::size_t i = 0; i < count; ++i) out[i] = best[i].second;
        return count;
    }

} // namespace mge
