#pragma once

#include <mge/core/ecs/Transform.h>

#include <functional>
#include <optional>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace mge {

    // Configuration for ChaseCamera. Smoothing rates are exponential decay rates (1/s), as in
    // ThirdPersonCameraConfig: larger values converge faster; values <= 0 snap immediately.
    struct ChaseCameraConfig {
        float distance = 6.0f;   // Behind the target
        float height = 2.2f;     // Over it
        float lookHeight = 0.8f; // Of the point it looks at, over the target
        float lookAhead = 2.0f;  // And how far in front of it

        float turnSmoothing = 5.0f;   // How fast it gets behind the target when it turns
        float heightSmoothing = 9.0f; // How fast it follows it up and down: less = bumps are seen less
        // Which way it follows: 0 = where the target points, 1 = where it goes, which in a slide isn't the
        // same
        float followVelocity = 0.4f;
        float slope = 0.6f; // How much it goes along with hills, 0..1

        // At `fastSpeed` it is `fastDistance` farther, with `fastFov`
        float fov = 60.0f; // Degrees, vertical
        float fastFov = 72.0f;
        float fastDistance = 1.0f;
        float fastSpeed = 40.0f;
        float speedSmoothing = 3.0f;

        float collisionRadius = 0.3f; // Kept from what the probe finds
        float minDistance = 1.0f;
    };

    // Camera that follows a vehicle from behind: it turns after it with some delay, sees farther the faster
    // it goes, and comes nearer if there's a wall between them. Writes a Transform for the Camera component;
    // its fovY is glm::radians(fov()).
    class ChaseCamera {
    public:
        // As in ThirdPersonCamera: distance to what blocks the segment, or std::nullopt
        using CollisionProbe = std::function<std::optional<float>(
            const glm::vec3& origin, const glm::vec3& direction, float maxDistance)>;

        explicit ChaseCamera(const ChaseCameraConfig& initialConfig = {});

        // `rotation` of the target: it points to its local -z. Interpolate the three as you do to draw it.
        // dt <= 0 (paused) doesn't move it. The first call snaps.
        void update(float dt, const glm::vec3& position, const glm::quat& rotation,
                    const glm::vec3& velocity);
        // Behind the target at once (start, teleport)
        void snap(const glm::vec3& position, const glm::quat& rotation);

        void apply(Transform& transform) const;

        // Look at the target from the front, to see what comes behind
        void setLookBack(bool lookBack) { m_lookBack = lookBack; }
        bool lookBack() const { return m_lookBack; }
        void setCollisionProbe(CollisionProbe probe) { m_collisionProbe = std::move(probe); }

        ChaseCameraConfig& config() { return m_config; }
        const ChaseCameraConfig& config() const { return m_config; }

        const glm::vec3& position() const { return m_position; }
        const glm::vec3& lookDirection() const { return m_lookDirection; } // Unit
        float fov() const { return m_fov; }                                // Degrees

    private:
        void place(const glm::vec3& position);

        ChaseCameraConfig m_config;
        CollisionProbe m_collisionProbe;
        glm::vec3 m_heading{0.0f, 0.0f, -1.0f}; // Horizontal, unit
        float m_climb = 0.0f;                   // Vertical part of the target's direction
        float m_level = 0.0f;                   // Smoothed height of the target
        float m_haste = 0.0f;                   // 0..1
        float m_fov = 60.0f;
        glm::vec3 m_position{0.0f};
        glm::vec3 m_lookDirection{0.0f, 0.0f, -1.0f};
        bool m_lookBack = false;
        bool m_initialized = false;
    };

} // namespace mge
