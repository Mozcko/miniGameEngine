#pragma once

#include <mge/core/math/Geometry.h>
#include <mge/physics/MeshCollider.h>
#include <mge/physics/RigidBody.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <optional>

namespace mge {

    // Internal: rays against single shapes, for CollisionWorld and PhysicsWorld.

    struct ShapeHit {
        float distance = 0.0f; // 0 if the ray starts inside
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
    };

    std::optional<ShapeHit> raycastObb(const Ray& ray, const glm::vec3& center, const glm::quat& rot,
                                       const glm::vec3& halfExtents, float maxDistance);
    // Upright
    std::optional<ShapeHit> raycastCapsule(const Ray& ray, const Capsule& cap, float maxDistance);
    // Any shape of a rigid body, turned if it is one that turns
    std::optional<ShapeHit> raycastBody(const Ray& ray, const RigidBody& body, const glm::vec3& position,
                                        const glm::quat& rotation, float maxDistance);

} // namespace mge
