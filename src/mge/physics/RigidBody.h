#pragma once

#include <mge/core/math/Geometry.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <memory>

namespace mge {

    class MeshCollider;

    enum class ShapeType {
        Box,
        Sphere,
        Capsule, // Along the body's Y axis: radius + total height
        Mesh     // Static triangles (MeshCollider), whatever the mass
    };

    // ECS component. Transform::position = body center.
    //
    // Bodies come in two kinds that share a world and collide with each other:
    //  - rotates = false (default): an axis-aligned box or a sphere that only moves. Cheap, and its boxes
    //    sweep through voxels.
    //  - rotates = true: Transform::rotation counts, and contacts and friction turn the body (#507, ADR
    //  0015).
    // The factories (box, sphere, capsule, mesh) make rotating bodies. Capsules and meshes use Transform::
    // rotation in any case; with rotates = false a capsule keeps the one it has, like a character.
    struct RigidBody {
        ShapeType shape = ShapeType::Box;
        glm::vec3 halfExtents{0.5f}; // Box
        float radius = 0.5f;         // Sphere, Capsule
        float mass = 1.0f;           // 0 = static (immovable, infinite mass)
        float restitution = 0.2f;    // 0..1 bounce
        float friction = 0.5f;       // Coulomb friction (0..1, simplified, when the body doesn't rotate)
        float gravityScale = 1.0f;
        float linearDamping = 0.01f;
        glm::vec3 velocity{0.0f};
        glm::vec3 previousPosition{0.0f}; // For render interpolation using alpha
        bool grounded = false;

        bool rotates = false;
        float height = 1.8f;                      // Capsule: total height, with both caps
        std::shared_ptr<const MeshCollider> mesh; // Mesh
        float angularDamping = 0.05f;
        glm::vec3 angularVelocity{0.0f};                    // rad/s around the world's axes
        glm::quat previousRotation{1.0f, 0.0f, 0.0f, 0.0f}; // For render interpolation, like previousPosition

        // Rotating bodies at rest fall asleep, together with those they touch, and cost almost nothing until
        // something disturbs them: a push, a contact, a new position, or what they rest on going away.
        bool canSleep = true;
        bool sleeping = false; // Only read. wake() ends it.
        float restTime = 0.0f; // Seconds without leaving the place below, for the solver
        glm::vec3 restPosition{0.0f};
        glm::quat restRotation{1.0f, 0.0f, 0.0f, 0.0f};

        // What pushes the body during the whole next step, in N and N·m. The step leaves them at 0. addForce
        // adds to them.
        glm::vec3 force{0.0f};
        glm::vec3 torque{0.0f};

        // Needed only after a change that isn't of the velocity or the Transform, such as gravityScale or a
        // smaller shape
        void wake() {
            sleeping = false;
            restTime = 0.0f;
        }

        // Rotating bodies. bodyMass 0 = static: a ramp, a wall, or, with a velocity, a moving platform that
        // nothing stops.
        static RigidBody box(const glm::vec3& halfExtents, float bodyMass = 1.0f);
        static RigidBody sphere(float radius, float bodyMass = 1.0f);
        static RigidBody capsule(float radius, float height, float bodyMass = 1.0f);
        static RigidBody staticMesh(std::shared_ptr<const MeshCollider> mesh);

        // AABB enclosing the shape around its center position, without rotation
        Aabb bounds(const glm::vec3& center) const {
            if (shape == ShapeType::Box) {
                return Aabb(center - halfExtents, center + halfExtents);
            }
            if (shape == ShapeType::Sphere) {
                return Aabb(center - glm::vec3(radius), center + glm::vec3(radius));
            }
            return otherBounds(center);
        }
        // AABB enclosing the rotated shape
        Aabb bounds(const glm::vec3& center, const glm::quat& rotation) const;

        // Whether Transform::rotation counts for this body's collisions
        bool oriented() const { return rotates || shape == ShapeType::Capsule || shape == ShapeType::Mesh; }

        // Inverse mass (0 if mass <= 0, representing a static/infinite-mass body)
        float inverseMass() const { return mass <= 0.0f || shape == ShapeType::Mesh ? 0.0f : (1.0f / mass); }
        // Moment of inertia around the body's own axes, for a solid of even density. 0 if it doesn't rotate.
        glm::vec3 inertia() const;
        // Inverse of the inertia tensor in world space. 0 if it doesn't rotate.
        glm::mat3 inverseInertia(const glm::quat& rotation) const;

        // Sudden change of velocity, in kg·m/s. `offset` goes from the body's center to where it is hit, in
        // world space. Nothing happens to static bodies.
        void applyImpulse(const glm::vec3& impulse);
        void applyImpulse(const glm::vec3& impulse, const glm::vec3& offset, const glm::quat& rotation);

        // A steady push during the next step, in N: a thruster, wind, a magnet. Call it in every fixed step
        // while it lasts. `offset` as in applyImpulse.
        void addForce(const glm::vec3& push) { force += push; }
        void addForce(const glm::vec3& push, const glm::vec3& offset) {
            force += push;
            torque += glm::cross(offset, push);
        }

        // Velocity of the point of the body at `offset` from its center
        glm::vec3 velocityAt(const glm::vec3& offset) const {
            return velocity + glm::cross(angularVelocity, offset);
        }

    private:
        Aabb otherBounds(const glm::vec3& center) const; // Capsule and mesh
    };

} // namespace mge
