#pragma once

#include <mge/physics/Collision2D.h>

#include <glm/glm.hpp>

// Simple 2D rigid bodies (#217), headless and deterministic: boxes, circles and capsules without rotation
// (crates, debris, balls). Bodies need Transform + Collider2D + RigidBody2D; tiles and the other colliders
// block.
namespace mge {

    class Registry;

    struct RigidBody2D {
        glm::vec2 velocity{0.0f};
        float mass = 1.0f;        // 0 = immovable (pushes others, never moves)
        float restitution = 0.0f; // Bounciness, 0..1
        float friction = 0.5f;    // Fraction of gravity that brakes sliding on the ground
        float gravityScale = 1.0f;
        bool grounded = false; // Output: resting on something after the last step
    };

    struct Physics2DSettings {
        glm::vec2 gravity{0.0f, 35.0f}; // y down
        float maxSpeed = 60.0f;
        int contactIterations = 4; // Body/body separation passes per step
        float restingSpeed = 0.5f; // Bounces slower than this stop
    };

    class PhysicsWorld2D {
    public:
        Physics2DSettings settings;

        // One fixed step: integrate and move each body (sorted by entity) against tiles and solid boxes, then
        // separate overlapping bodies (and bodies from static round colliders) with impulses. Colliders of
        // moved bodies are updated in `colliders` as they move; call colliders.syncFromRegistry first.
        void step(Registry& registry, CollisionWorld2D& colliders, const TileCollisionMap* tiles,
                  float dt) const;
    };

} // namespace mge
