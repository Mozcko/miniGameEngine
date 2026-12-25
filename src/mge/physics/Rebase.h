#pragma once

#include <mge/core/ecs/Registry.h>

#include <glm/glm.hpp>

namespace mge {

    // Floating origin (#224): moves the physics state that FloatingOrigin's rebaseTransforms doesn't know
    // about – the interpolation start of CharacterController, CapsuleCharacterController and RigidBody – by
    // −shift. Register it once: origin.addListener([&](const glm::vec3& s) { rebasePhysics(registry, s); });
    // (Transforms are moved by FloatingOrigin::update(registry, focus).) Static colliders built in local
    // coordinates (MeshCollider, VoxelWorld queries) must be offset by the game, e.g. by keeping them in
    // cell-relative space. Joints held to the world: PhysicsWorld::shiftOrigin(s), in the same listener.
    void rebasePhysics(Registry& registry, const glm::vec3& shift);

} // namespace mge
