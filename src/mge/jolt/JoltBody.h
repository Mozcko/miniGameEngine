#pragma once

#include <mge/core/ecs/World.h>
#include <mge/jolt/JoltWorld.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

// ECS integration of JoltWorld (#222). An entity with Transform + JoltBody gets a body on the next fixed step
// (at its Transform); afterwards the system writes dynamic bodies back to the Transform (position + rotation)
// and drives kinematic bodies from it. Destroying the entity (or removing the component) removes the body
// and its joints. Joints between entities use JoltBody::body once it is valid (after the first step, or call
// syncJoltBodies right after creating the entities).
//
//     mge::JoltWorld physics;
//     mge::addJoltSystem(world(), physics);                        // Fixed phase
//     auto crate = registry.create();
//     registry.add<Transform>(crate).position = {0, 5, 0};
//     registry.add<JoltBody>(crate).desc = mge::BodyDesc::box({1, 1, 1});
namespace mge {

    struct JoltBody {
        BodyDesc desc;
        BodyId body; // Set by the system
        // Render interpolation (the state at the start of the last step): mix with time().alpha()
        glm::vec3 previousPosition{0.0f};
        glm::quat previousRotation{1.0f, 0.0f, 0.0f, 0.0f};
    };

    // Creates missing bodies and removes bodies of destroyed entities / removed components (no stepping)
    void syncJoltBodies(Registry& registry, JoltWorld& physics);
    // One fixed step: sync, drive kinematic bodies from their Transform, step, write dynamic bodies back
    void stepJolt(Registry& registry, JoltWorld& physics, float dt);
    // Registers stepJolt in the Fixed phase. `physics` must outlive the world's systems
    void addJoltSystem(World& world, JoltWorld& physics);

    // Interpolated pose for rendering
    glm::vec3 interpolatedPosition(const JoltBody& body, const glm::vec3& current, float alpha);
    glm::quat interpolatedRotation(const JoltBody& body, const glm::quat& current, float alpha);

} // namespace mge
