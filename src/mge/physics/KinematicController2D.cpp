#include <mge/physics/KinematicController2D.h>

#include <mge/core/ScratchVector.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        float approach(float value, float target, float maxDelta) {
            if (value < target) return std::min(value + maxDelta, target);
            return std::max(value - maxDelta, target);
        }

        Rect2 translated(Rect2 b, const glm::vec2& d) {
            b.min += d;
            b.max += d;
            return b;
        }

        // Thin vertical strip through the box centre, optionally extended below the feet
        Rect2 centreStrip(const Rect2& b, float below) {
            const float cx = (b.min.x + b.max.x) * 0.5f;
            const float half = (b.max.x - b.min.x) * 0.1f;
            return {{cx - half, b.min.y}, {cx + half, b.max.y + below}};
        }

        Rect2 feetStrip(const Rect2& b, float below) {
            Rect2 s = centreStrip(b, below);
            s.min.y = b.max.y;
            return s;
        }

        bool solidAt(const Collision2DScene& scene, const Rect2& b) {
            if (scene.tiles && overlapsSolidTiles(b, *scene.tiles)) return true;
            if (!scene.colliders) return false;
            ScratchVector<CollisionWorld2D::SolidBox> solids;
            scene.colliders->solidBoxes(b, scene.mask, scene.ignore, *solids);
            for (const auto& s : *solids)
                if (!s.oneWay && b.min.x < s.box.max.x && s.box.min.x < b.max.x && b.min.y < s.box.max.y &&
                    s.box.min.y < b.max.y)
                    return true;
            return false;
        }

        bool ladderAt(const Collision2DScene& scene, const Rect2& b) {
            return scene.tiles && overlapsTileKind(b, *scene.tiles, TileCollision::Ladder);
        }
    } // namespace

    KinematicController2D::KinematicController2D(const KinematicSettings2D& s, const glm::vec2& position)
        : settings(s), m_position(position), m_dashesLeft(s.airDashes) {}

    float KinematicController2D::stepHeight() const {
        return settings.stepHeight >= 0.0f ? settings.stepHeight : settings.size.x * 0.52f;
    }

    void KinematicController2D::teleport(const glm::vec2& position) {
        const KinematicSettings2D s = settings;
        *this = KinematicController2D(s, position);
    }

    KinematicEvents2D KinematicController2D::step(const KinematicInput2D& input, const TileCollisionMap& map,
                                                  float dt) {
        Collision2DScene scene;
        scene.tiles = &map;
        return step(input, scene, dt);
    }

    KinematicEvents2D KinematicController2D::step(const KinematicInput2D& input,
                                                  const Collision2DScene& scene, float dt) {
        const KinematicSettings2D& s = settings;
        const glm::vec2 tileSize =
            scene.tiles ? glm::max(scene.tiles->tileSize, glm::vec2(1e-6f)) : glm::vec2(1.0f);

        // Carried by the platform stood on
        if (!m_groundEntity.isNull() && scene.colliders) {
            const glm::vec2 carry = scene.colliders->displacement(m_groundEntity);
            if (carry != glm::vec2(0.0f)) m_position = moveBox2D(box(), carry, scene).box.min;
        }
        KinematicEvents2D events;
        dt = std::max(dt, 0.0f);
        const bool jumpPressed = input.jump && !m_jumpHeld;
        const bool dashPressed = input.dash && !m_dashHeld;
        m_jumpHeld = input.jump;
        m_dashHeld = input.dash;
        const float move = std::clamp(input.move, -1.0f, 1.0f);
        if (move > 0.01f)
            m_facing = 1;
        else if (move < -0.01f)
            m_facing = -1;
        m_controlLock = std::max(m_controlLock - dt, 0.0f);
        const bool wantJump = jumpPressed || m_jumpBuffer > 0.0f;
        bool jumpConsumed = false;
        const float tileY = tileSize.y;

        // --- Ladders ---
        const Rect2 current = box();
        const bool ladderInBox = ladderAt(scene, centreStrip(current, 0.0f));
        const bool ladderBelow = ladderAt(scene, feetStrip(current, 0.05f * tileY));
        if (m_state == KinematicState2D::Climbing) {
            if (!(ladderInBox || ladderBelow) || jumpPressed ||
                (m_grounded && input.climb > 0.0f && !ladderBelow))
                m_state = m_grounded ? KinematicState2D::Grounded : KinematicState2D::Airborne;
            if (jumpPressed) {
                m_velocity.y = -s.jumpSpeed;
                m_jumpRising = true;
                jumpConsumed = true;
                events.jumped = true;
            }
        } else if (m_state != KinematicState2D::Dashing &&
                   ((input.climb < 0.0f && ladderInBox) || (input.climb > 0.0f && ladderBelow))) {
            m_state = KinematicState2D::Climbing;
            m_velocity = glm::vec2(0.0f);
            m_jumpRising = false;
            // Centre on the ladder column
            const float tileX = tileSize.x;
            const float column = std::floor((current.min.x + current.max.x) * 0.5f / tileX);
            const glm::vec2 centred((column + 0.5f) * tileX - s.size.x * 0.5f, m_position.y);
            if (!solidAt(scene, Rect2{centred, centred + s.size})) m_position = centred;
        }

        // --- Dash ---
        if (dashPressed && m_dashesLeft > 0 && m_state != KinematicState2D::Climbing) {
            glm::vec2 dir = input.dashDirection;
            dir = glm::length(dir) > 1e-4f ? glm::normalize(dir) : glm::vec2(float(m_facing), 0.0f);
            m_dashDirection = dir;
            m_dashTimer = s.dashTime;
            m_dashesLeft--;
            m_state = KinematicState2D::Dashing;
            m_jumpRising = false;
            events.dashed = true;
        }

        bool sliding = false;
        if (m_state == KinematicState2D::Dashing) {
            m_velocity = m_dashDirection * s.dashSpeed;
            m_dashTimer -= dt;
            if (m_dashTimer <= 0.0f) {
                m_state = KinematicState2D::Airborne;
                m_velocity = m_dashDirection * std::min(s.dashSpeed, s.runSpeed);
            }
        } else if (m_state == KinematicState2D::Climbing) {
            m_velocity = glm::vec2(move, std::clamp(input.climb, -1.0f, 1.0f)) * s.climbSpeed;
        } else {
            const float target = move * s.runSpeed;
            const float accel = m_grounded ? s.groundAcceleration : s.airAcceleration;
            if (m_controlLock <= 0.0f)
                m_velocity.x = accel <= 0.0f ? target : approach(m_velocity.x, target, accel * dt);
            if (!jumpConsumed && wantJump && (m_grounded || m_coyote > 0.0f)) {
                m_velocity.y = -s.jumpSpeed;
                m_grounded = false;
                m_coyote = 0.0f;
                m_jumpRising = true;
                jumpConsumed = true;
                events.jumped = true;
            } else if (!jumpConsumed && wantJump && s.wallJump && m_wallSide != 0 && !m_grounded) {
                m_velocity = {-float(m_wallSide) * s.wallJumpVelocity.x, -s.wallJumpVelocity.y};
                m_facing = -m_wallSide;
                m_controlLock = s.wallJumpControlLock;
                m_jumpRising = true;
                jumpConsumed = true;
                events.wallJumped = true;
            }
            m_velocity.y = std::min(m_velocity.y + s.gravity * dt, s.maxFallSpeed);
            if (m_jumpRising && !input.jump && m_velocity.y < 0.0f) {
                m_velocity.y *= s.jumpCutMultiplier;
                m_jumpRising = false;
            }
            if (m_velocity.y >= 0.0f) m_jumpRising = false;
            if (s.wallSlide && !m_grounded && m_wallSide != 0 && move * float(m_wallSide) > 0.0f &&
                m_velocity.y > 0.0f) {
                m_velocity.y = std::min(m_velocity.y, s.wallSlideSpeed);
                sliding = true;
            }
        }
        m_jumpBuffer =
            jumpConsumed ? 0.0f : (jumpPressed ? s.jumpBufferTime : std::max(m_jumpBuffer - dt, 0.0f));

        // --- Move ---
        const glm::vec2 delta = m_velocity * dt;
        MoveOptions2D options;
        options.grounded = m_grounded && m_velocity.y >= 0.0f && m_state != KinematicState2D::Climbing;
        options.stepHeight = stepHeight();
        options.snapDistance = s.snapDistance >= 0.0f ? s.snapDistance : std::abs(delta.x) + 0.05f * s.size.y;
        options.dropThrough =
            input.dropDown || (m_state == KinematicState2D::Climbing && m_velocity.y > 0.0f);
        const MoveResult2D res = moveBox2D(box(), delta, scene, options);
        m_position = res.box.min;

        if ((res.hitLeft && m_velocity.x < 0.0f) || (res.hitRight && m_velocity.x > 0.0f))
            m_velocity.x = 0.0f;
        if (res.hitCeiling && m_velocity.y < 0.0f) {
            m_velocity.y = 0.0f;
            m_jumpRising = false;
            events.hitCeiling = true;
        }
        const bool wasGrounded = m_grounded;
        m_grounded = res.grounded;
        m_onSlope = m_grounded && res.onSlope;
        m_groundEntity = m_grounded ? res.groundEntity : kNullEntity;
        if (m_grounded) {
            if (m_velocity.y > 0.0f) m_velocity.y = 0.0f;
            m_dashesLeft = s.airDashes;
            events.landed = !wasGrounded;
        }

        // Walls touched while airborne (for slides and wall jumps)
        m_wallSide = 0;
        if (!m_grounded && m_state != KinematicState2D::Climbing) {
            const float probe = 0.02f * tileSize.x;
            if (solidAt(scene, translated(box(), {probe, 0.0f})))
                m_wallSide = 1;
            else if (solidAt(scene, translated(box(), {-probe, 0.0f})))
                m_wallSide = -1;
        }
        m_coyote = m_grounded ? s.coyoteTime : std::max(m_coyote - dt, 0.0f);

        if (m_state != KinematicState2D::Dashing && m_state != KinematicState2D::Climbing) {
            if (m_grounded)
                m_state = KinematicState2D::Grounded;
            else if (sliding)
                m_state = KinematicState2D::WallSliding;
            else
                m_state = KinematicState2D::Airborne;
        }
        return events;
    }

    bool KinematicController2D::operator==(const KinematicController2D& o) const {
        return m_position == o.m_position && m_velocity == o.m_velocity && m_state == o.m_state &&
               m_grounded == o.m_grounded && m_onSlope == o.m_onSlope && m_facing == o.m_facing &&
               m_wallSide == o.m_wallSide && m_dashesLeft == o.m_dashesLeft && m_coyote == o.m_coyote &&
               m_jumpBuffer == o.m_jumpBuffer && m_controlLock == o.m_controlLock &&
               m_dashTimer == o.m_dashTimer && m_dashDirection == o.m_dashDirection &&
               m_jumpHeld == o.m_jumpHeld && m_dashHeld == o.m_dashHeld && m_jumpRising == o.m_jumpRising;
    }

} // namespace mge
