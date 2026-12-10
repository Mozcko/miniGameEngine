#include <mge/jolt/JoltBody.h>

#include <mge/core/ecs/Transform.h>

#include <map>

namespace mge {

    namespace {
        std::uint64_t key(Entity e) {
            return (std::uint64_t(e.index) << 32) | e.generation;
        }
        Entity entityOf(std::uint64_t k) {
            return Entity{std::uint32_t(k >> 32), std::uint32_t(k & 0xffffffffu)};
        }
    } // namespace

    void syncJoltBodies(Registry& registry, JoltWorld& physics) {
        std::map<std::uint64_t, BodyId>& owned = physics.entityBodies();
        // Remove bodies whose entity is gone or lost its component
        for (auto it = owned.begin(); it != owned.end();) {
            const Entity e = entityOf(it->first);
            const JoltBody* body = registry.valid(e) ? registry.tryGet<JoltBody>(e) : nullptr;
            if (!body || body->body != it->second) {
                physics.removeBody(it->second);
                it = owned.erase(it);
            } else {
                ++it;
            }
        }
        registry.each<JoltBody, Transform>([&](Entity e, JoltBody& body, Transform& t) {
            if (body.body.valid() && physics.contains(body.body)) return;
            BodyDesc desc = body.desc;
            desc.userData = e.index;
            body.body = physics.addBody(desc, t.position, t.rotation);
            body.previousPosition = t.position;
            body.previousRotation = t.rotation;
            if (body.body.valid()) owned[key(e)] = body.body;
        });
    }

    void stepJolt(Registry& registry, JoltWorld& physics, float dt) {
        syncJoltBodies(registry, physics);
        registry.each<JoltBody, Transform>([&](Entity, JoltBody& body, Transform& t) {
            body.previousPosition = t.position;
            body.previousRotation = t.rotation;
            if (body.desc.motion == MotionType::Kinematic)
                physics.moveKinematic(body.body, t.position, t.rotation, dt);
        });
        physics.step(dt);
        registry.each<JoltBody, Transform>([&](Entity, JoltBody& body, Transform& t) {
            if (body.desc.motion != MotionType::Dynamic || !body.body.valid()) return;
            t.position = physics.position(body.body);
            t.rotation = physics.rotation(body.body);
        });
    }

    void addJoltSystem(World& world, JoltWorld& physics) {
        world.addSystem(SystemPhase::Fixed, "JoltSystem",
                        [&physics](World& w, float dt) { stepJolt(w.registry(), physics, dt); });
    }

    glm::vec3 interpolatedPosition(const JoltBody& body, const glm::vec3& current, float alpha) {
        return glm::mix(body.previousPosition, current, alpha);
    }

    glm::quat interpolatedRotation(const JoltBody& body, const glm::quat& current, float alpha) {
        return glm::slerp(body.previousRotation, current, alpha);
    }

} // namespace mge
