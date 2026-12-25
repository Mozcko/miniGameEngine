#pragma once

#include <mge/core/physics/JointDesc.h>
#include <mge/physics/Collision2D.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <memory>
#include <vector>

// 2D rigid bodies (#217, #510), headless and deterministic. Bodies need Transform + Collider2D + RigidBody2D;
// tiles and the other colliders block them. Those whose collider rotates (Collider2D::box(…).rotating())
// roll, topple and make stacks. The rest stay straight (crates, debris).
namespace mge {

    class Registry;
    struct Transform;

    struct RigidBody2D {
        glm::vec2 velocity{0.0f}; // Of the center of mass
        float mass = 1.0f;        // 0 = immovable (pushes others, never moves)
        float restitution = 0.0f; // Bounciness, 0..1
        float friction = 0.5f;    // Fraction of the weight that brakes sliding
        float gravityScale = 1.0f;
        bool grounded = false; // Output: resting on something after the last step

        float angularVelocity = 0.0f; // rad/s, clockwise on screen. Only if its collider rotates.
        float linearDamping = 0.0f;   // 1/s
        float angularDamping = 0.0f;
        // Bodies at rest sleep, and then cost almost nothing, until something disturbs them
        bool canSleep = true;
        bool sleeping = false; // Only read. wake() ends it.
        // Where it was before the last step, to draw it in between
        glm::vec2 previousPosition{0.0f};
        float previousAngle = 0.0f; // Only if its collider rotates
        float restTime = 0.0f;      // Seconds without leaving the place below, for the solver
        glm::vec2 restPosition{0.0f};
        float restAngle = 0.0f;

        // Needed only after a change that isn't of the velocity or the Transform, such as gravityScale
        void wake() {
            sleeping = false;
            restTime = 0.0f;
        }
        // A hit through the center of mass...
        void applyImpulse(const glm::vec2& impulse);
        // ...or at a point of the world, which makes it turn if its collider rotates
        void applyImpulse(const glm::vec2& impulse, const glm::vec2& point, const Collider2D& collider,
                          const Transform& transform);
    };

    struct Physics2DSettings {
        glm::vec2 gravity{0.0f, 35.0f}; // y down
        float maxSpeed = 60.0f;
        int contactIterations = 4; // Body/body separation passes per step, if nothing rotates
        float restingSpeed = 0.5f; // Bounces slower than this stop

        // The rest is for worlds in which something rotates
        int substeps = 4; // More for tall stacks and heavy loads on chains
        // Size of a common body, in world units: 32 or so if they are pixels. How much shapes may overlap and
        // how slow is still depend on it.
        float unit = 1.0f;
        // Bodies that for sleepDelay (s) don't go anywhere faster than sleepVelocity (`unit`s per second)
        // fall asleep. 0 = never.
        float sleepVelocity = 0.05f;
        float sleepDelay = 0.5f;
    };

    // Anchors are in world space, where the bodies are when the joint is made. Angles, distances and motors
    // say how `a` moves as seen from `b`.
    struct RevoluteJoint2DDesc : JointCommon { // Wheels, doors, pendulums, the links of a chain
        glm::vec2 anchor{0.0f};
        float minAngle = -3.14159265f, maxAngle = 3.14159265f; // Radians; the full range = no limits
        bool motor = false;
        float motorSpeed = 0.0f;     // rad/s, clockwise on screen
        float maxMotorTorque = 1e6f; // Mass × unit² / s²
    };
    struct DistanceJoint2DDesc : JointCommon { // A rod, a rope (minDistance = 0) or a spring (frequency > 0)
        glm::vec2 anchorA{0.0f}, anchorB{0.0f};
        float minDistance = -1.0f, maxDistance = -1.0f; // < 0: the distance at creation
        float frequency = 0.0f;                         // Hz; > 0 makes the limits a spring
        float damping = 0.0f;                           // 0..1
    };
    struct WeldJoint2DDesc : JointCommon {};

    class Joints2D;
    class RotatingBodies2D;

    class PhysicsWorld2D {
    public:
        Physics2DSettings settings;

        PhysicsWorld2D();
        ~PhysicsWorld2D();
        PhysicsWorld2D(const PhysicsWorld2D& other);
        PhysicsWorld2D& operator=(const PhysicsWorld2D& other);
        PhysicsWorld2D(PhysicsWorld2D&& other) noexcept;
        PhysicsWorld2D& operator=(PhysicsWorld2D&& other) noexcept;

        // One fixed step. Colliders of moved bodies are updated in `colliders` as they move; call
        // colliders.syncFromRegistry first.
        //
        // If no solid collider rotates or is a polygon, and there are no joints: integrate and move each body
        // (sorted by entity) against tiles and solid boxes, then separate overlapping bodies (and bodies from
        // static round colliders) with impulses. Otherwise all the bodies go through a solver with contacts,
        // friction and joints, also those that don't rotate.
        void step(Registry& registry, CollisionWorld2D& colliders, const TileCollisionMap* tiles, float dt);

        // Bodies at rest, after the last step
        std::size_t sleepingCount() const;

        // They hold two bodies (or colliders) together where they are now, or one to the world if `b` is
        // kNullEntity. Invalid if one has no Transform or solid Collider2D. A joint goes away with its
        // bodies, or when their colliders are disabled or made triggers.
        JointId addRevoluteJoint(Registry& registry, Entity a, Entity b, const RevoluteJoint2DDesc& desc);
        JointId addDistanceJoint(Registry& registry, Entity a, Entity b, const DistanceJoint2DDesc& desc);
        JointId addWeldJoint(Registry& registry, Entity a, Entity b, const WeldJoint2DDesc& desc = {});
        void removeJoint(JointId joint);
        bool contains(JointId joint) const;
        std::size_t jointCount() const;
        void setMotor(JointId joint, bool enabled, float speed); // Of a revolute joint
        float jointAngle(JointId joint) const; // Radians, 0 at creation, after the last step
        // Joints that broke during the last step (already removed)
        const std::vector<JointId>& brokenJoints() const;

    private:
        void stepStraight(Registry& registry, CollisionWorld2D& colliders, const TileCollisionMap* tiles,
                          float dt) const;
        Joints2D& joints();

        std::unique_ptr<RotatingBodies2D> m_rotating; // Made when they are needed
        std::unique_ptr<Joints2D> m_joints;
    };

} // namespace mge
