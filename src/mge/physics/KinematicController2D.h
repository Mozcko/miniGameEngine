#pragma once

#include <mge/physics/Collision2D.h>

#include <glm/glm.hpp>

// Kinematic platformer controller (#217), headless and deterministic: call step() from onFixedUpdate.
// World units with y down; defaults are in tiles (tile size 1) and per second.
namespace mge {

    struct KinematicSettings2D {
        glm::vec2 size{0.75f, 0.9f};
        float runSpeed = 7.0f;
        float groundAcceleration = 0.0f; // Units/s²; 0 = reach the target speed at once
        float airAcceleration = 0.0f;    // Units/s²; 0 = full air control
        float gravity = 35.0f;
        float maxFallSpeed = 20.0f;
        float jumpSpeed = 13.0f;
        float jumpCutMultiplier = 0.5f; // Upward speed kept when jump is released early (1 = fixed height)
        float coyoteTime = 0.1f;        // Jump this long after walking off a ledge
        float jumpBufferTime = 0.1f;    // A jump pressed this long before landing still happens
        bool wallSlide = false;
        float wallSlideSpeed = 3.0f; // Max fall speed while pushing into a wall
        bool wallJump = false;
        glm::vec2 wallJumpVelocity{8.0f, 12.0f}; // Away from the wall, up
        float wallJumpControlLock = 0.15f;       // Seconds without horizontal control after a wall jump
        int airDashes = 0;                       // Dashes before landing again (0 = no dash)
        float dashSpeed = 20.0f;
        float dashTime = 0.15f;
        float climbSpeed = 4.0f;    // Ladders
        float stepHeight = -1.0f;   // Ledges climbed while walking; < 0 = half the width (45° slopes)
        float snapDistance = -1.0f; // Ground kept while walking down; < 0 = what 45° slopes need
    };

    struct KinematicInput2D {
        float move = 0.0f;             // -1 left .. 1 right
        float climb = 0.0f;            // -1 up .. 1 down (ladders; y down)
        bool jump = false;             // Held: pressing starts a jump, releasing early cuts it
        bool dash = false;             // Held: pressing starts a dash
        glm::vec2 dashDirection{0.0f}; // Zero = facing direction
        bool dropDown = false;         // Fall through one-way platforms and ladder tops
    };

    enum class KinematicState2D {
        Grounded,
        Airborne,
        WallSliding,
        Dashing,
        Climbing
    };

    struct KinematicEvents2D {
        bool jumped = false;
        bool wallJumped = false;
        bool dashed = false;
        bool landed = false;
        bool hitCeiling = false;
    };

    class KinematicController2D {
    public:
        KinematicSettings2D settings;

        explicit KinematicController2D(const KinematicSettings2D& settings = {},
                                       const glm::vec2& position = {});

        KinematicEvents2D step(const KinematicInput2D& input, const TileCollisionMap& map, float dt);
        // Against tiles and solid box colliders. Standing on a collider carries the body by its
        // displacement() (move platforms, then step the controller).
        KinematicEvents2D step(const KinematicInput2D& input, const Collision2DScene& scene, float dt);

        // Top-left corner of the box
        glm::vec2 position() const { return m_position; }
        Rect2 box() const { return {m_position, m_position + settings.size}; }
        glm::vec2 velocity() const { return m_velocity; }
        KinematicState2D state() const { return m_state; }
        bool grounded() const { return m_grounded; }
        bool onSlope() const { return m_onSlope; }
        int facing() const { return m_facing; }     // -1 / 1
        int wallSide() const { return m_wallSide; } // -1 left, 1 right, 0 none (airborne only)
        int dashesLeft() const { return m_dashesLeft; }
        Entity groundEntity() const { return m_groundEntity; } // Collider stood on (null on tiles / airborne)

        // Moves without collision and clears all motion state (respawns, level transitions)
        void teleport(const glm::vec2& position);
        void setVelocity(const glm::vec2& velocity) { m_velocity = velocity; }

        bool operator==(const KinematicController2D& o) const;

    private:
        float stepHeight() const;

        glm::vec2 m_position{0.0f};
        glm::vec2 m_velocity{0.0f};
        KinematicState2D m_state = KinematicState2D::Airborne;
        bool m_grounded = false;
        bool m_onSlope = false;
        int m_facing = 1;
        int m_wallSide = 0;
        int m_dashesLeft = 0;
        float m_coyote = 0.0f;
        float m_jumpBuffer = 0.0f;
        float m_controlLock = 0.0f;
        float m_dashTimer = 0.0f;
        glm::vec2 m_dashDirection{1.0f, 0.0f};
        bool m_jumpHeld = false;
        bool m_dashHeld = false;
        bool m_jumpRising = false; // Rising from a jump: releasing jump cuts the speed once
        Entity m_groundEntity = kNullEntity;
    };

} // namespace mge
