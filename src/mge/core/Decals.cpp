#include <mge/core/Decals.h>

#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace mge {

    void gatherDecals(Registry& registry, std::vector<PlacedDecal>& out) {
        out.clear();
        struct Keyed {
            Entity entity;
            PlacedDecal decal;
        };
        ScratchVector<Keyed> found;
        registry.each<Transform, Decal>([&](Entity e, Transform& t, Decal& d) {
            if (!d.enabled) return;
            PlacedDecal placed;
            placed.color = d.color;
            if (d.lifetime > 0.0f && d.fade > 0.0f)
                placed.color.a *= std::clamp((d.lifetime - d.age) / d.fade, 0.0f, 1.0f);
            if (!(placed.color.a > 0.0f)) return;
            const WorldTransform* world = registry.tryGet<WorldTransform>(e);
            const glm::mat4 box = glm::scale(world ? world->matrix : t.localMatrix(), d.size);
            const float volume = std::abs(glm::determinant(glm::mat3(box)));
            if (!(volume > 1e-12f && volume < 1e30f)) return; // Flat, or not a number
            placed.toBox = glm::inverse(box);
            placed.center = glm::vec3(box[3]);
            const glm::vec3 x(box[0]), y(box[1]), z(box[2]);
            placed.radius = 0.5f * std::max({glm::length(x + y + z), glm::length(x + y - z),
                                             glm::length(x - y + z), glm::length(y + z - x)});
            placed.maxAngle = d.maxAngle;
            placed.order = d.order;
            placed.age = d.age;
            placed.material = d.material;
            found->push_back({e, placed});
        });
        std::sort(found->begin(), found->end(), [](const Keyed& a, const Keyed& b) {
            if (a.decal.order != b.decal.order) return a.decal.order < b.decal.order;
            if (a.decal.age != b.decal.age) return a.decal.age > b.decal.age;
            return std::tie(a.entity.index, a.entity.generation) <
                   std::tie(b.entity.index, b.entity.generation);
        });
        out.reserve(found->size());
        for (const Keyed& k : *found) out.push_back(k.decal);
    }

    Transform decalTransform(const glm::vec3& point, const glm::vec3& normal, float angle) {
        Transform t;
        t.position = point;
        const float length = glm::length(normal);
        const glm::vec3 out = length > 1e-6f ? normal / length : glm::vec3(0.0f, 0.0f, 1.0f);
        const glm::vec3 upward =
            std::abs(out.y) > 0.999f ? glm::vec3(0.0f, 0.0f, -1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::vec3 right = glm::normalize(glm::cross(upward, out));
        const glm::quat upright = glm::quat_cast(glm::mat3(right, glm::cross(out, right), out));
        t.rotation =
            glm::normalize(upright * glm::angleAxis(glm::radians(angle), glm::vec3(0.0f, 0.0f, 1.0f)));
        return t;
    }

    Entity placeDecal(Registry& registry, const Decal& decal, const glm::vec3& point, const glm::vec3& normal,
                      float angle) {
        const Entity e = registry.create();
        registry.add<Transform>(e, decalTransform(point, normal, angle));
        registry.add<Decal>(e, decal);
        return e;
    }

    void stepDecals(Registry& registry, float dt) {
        ScratchVector<Entity> ended;
        registry.each<Decal>([&](Entity e, Decal& d) {
            d.age += dt;
            if (d.lifetime > 0.0f && d.age >= d.lifetime) ended->push_back(e);
        });
        for (const Entity e : *ended) registry.destroy(e);
    }

    void addDecalSystem(World& world) {
        world.addSystem(SystemPhase::Update, "decals",
                        [](World& w, float dt) { stepDecals(w.registry(), dt); });
    }

} // namespace mge
