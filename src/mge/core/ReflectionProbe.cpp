#include <mge/core/ReflectionProbe.h>

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace mge {

    void gatherReflectionProbes(Registry& registry, std::vector<PlacedReflectionProbe>& out) {
        out.clear();
        registry.each<Transform, ReflectionProbe>([&](Entity e, Transform& t, ReflectionProbe& probe) {
            if (!probe.enabled) return;
            const WorldTransform* world = registry.tryGet<WorldTransform>(e);
            const glm::mat4 place = world ? world->matrix : t.localMatrix();
            const glm::mat4 box = glm::scale(place, probe.size * 0.5f);
            const float volume = std::abs(glm::determinant(glm::mat3(box)));
            if (!(volume > 1e-9f && volume < 1e30f)) return; // Flat, or not a number
            PlacedReflectionProbe placed;
            placed.entity = e;
            placed.toBox = glm::inverse(box);
            placed.halfSize = {glm::length(glm::vec3(box[0])), glm::length(glm::vec3(box[1])),
                               glm::length(glm::vec3(box[2]))};
            placed.center = glm::vec3(box[3]);
            placed.position = glm::vec3(place * glm::vec4(probe.offset, 1.0f));
            placed.probe = probe;
            out.push_back(placed);
        });
        const auto volume = [](const PlacedReflectionProbe& p) {
            return p.halfSize.x * p.halfSize.y * p.halfSize.z;
        };
        std::sort(out.begin(), out.end(),
                  [&](const PlacedReflectionProbe& a, const PlacedReflectionProbe& b) {
                      const float va = volume(a), vb = volume(b);
                      return va != vb ? va < vb : a.entity.index < b.entity.index;
                  });
    }

    // The same as in shaders/include/mge/reflections.glsl
    float reflectionProbeWeight(const PlacedReflectionProbe& probe, const glm::vec3& point) {
        const glm::vec3 local = glm::abs(glm::vec3(probe.toBox * glm::vec4(point, 1.0f)));
        const glm::vec3 outside = glm::max(local - 1.0f, glm::vec3(0.0f)) * probe.halfSize;
        const float distance = std::max({outside.x, outside.y, outside.z});
        return std::clamp(1.0f - distance / std::max(probe.probe.blend, 1e-3f), 0.0f, 1.0f);
    }

    glm::vec3 reflectionProbeLookup(const PlacedReflectionProbe& probe, const glm::vec3& point,
                                    const glm::vec3& direction) {
        if (!probe.probe.boxProjection) return direction;
        const glm::vec3 from(probe.toBox * glm::vec4(point, 1.0f));
        const glm::vec3 along(probe.toBox * glm::vec4(direction, 0.0f));
        float distance = 1e9f; // To the side of the box that the ray leaves it through
        for (int i = 0; i < 3; i++) {
            if (std::abs(along[i]) > 1e-6f)
                distance = std::min(distance, ((along[i] > 0.0f ? 1.0f : -1.0f) - from[i]) / along[i]);
        }
        return point + direction * std::max(distance, 0.0f) - probe.position;
    }

} // namespace mge
