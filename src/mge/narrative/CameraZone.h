#pragma once

#include <mge/core/ecs/Camera.h>
#include <cstdint>
#include <mge/core/ecs/Entity.h>
#include <mge/core/ecs/Transform.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace mge {
    class Registry;
    class CollisionWorld;
} // namespace mge

namespace mge::narrative {

    // How the camera reaches a zone's shot
    enum class ShotTransition : std::uint8_t {
        Cut,  // Instant (classic fixed-camera rooms)
        Blend // Smoothstep over CameraZone::blendSeconds
    };

    // A framed camera shot used while the subject stands in this entity's volume (#411). The volume is the
    // entity's Collider (a trigger box or sphere) in the CollisionWorld the director queries.
    struct CameraZone {
        int priority = 0;                    // Higher wins where zones overlap
        glm::vec3 position{0.0f};            // Camera position (world)
        glm::vec3 target{0.0f, 0.0f, -1.0f}; // Point the camera looks at (ignored when trackSubject)
        bool trackSubject = false;           // Look at the subject (semi-fixed camera) instead of `target`
        glm::vec3 trackOffset{0.0f, 1.2f, 0.0f}; // Added to the subject position when tracking
        float fovY = 0.7853982f;                 // Radians
        ShotTransition transition = ShotTransition::Cut;
        float blendSeconds = 0.6f;
        float exitMargin = 0.35f; // Hysteresis: stays active until the subject is this far outside
        bool enabled = true;
    };

    struct CameraZoneSettings {
        float minHoldSeconds = 0.25f; // A new active zone is kept at least this long (unless it is left)
        std::uint32_t queryMask = 0xFFFFFFFFu;
    };

    // Resolves the active CameraZone for a subject and drives a camera entity's Transform + Camera (#411).
    // Entry needs the subject inside a zone; leaving needs it exitMargin outside, so walking along a border
    // does not flicker. Overlaps pick the highest priority (ties keep the current zone, then the lower entity
    // index). Outside every zone the last shot stays.
    class CameraZoneDirector {
    public:
        explicit CameraZoneDirector(CameraZoneSettings settings = {}) : m_settings(settings) {}

        // Call once per frame after CollisionWorld::syncFromRegistry. Writes the camera's Transform
        // (position, rotation) and Camera::fovY when the camera has them. Returns true when the shot changed
        // this call.
        bool update(Registry& registry, const CollisionWorld& collision, const glm::vec3& subjectPosition,
                    Entity camera, float dt);

        Entity activeZone() const { return m_active; }
        bool cutThisFrame() const { return m_cut; }         // A Cut transition happened in the last update
        bool changedThisFrame() const { return m_changed; } // Any zone change in the last update
        float blendProgress() const { return m_blendT; }    // 1 when settled
        void reset();

        const CameraZoneSettings& settings() const { return m_settings; }
        void setSettings(const CameraZoneSettings& settings) { m_settings = settings; }

    private:
        struct Shot {
            glm::vec3 position{0.0f};
            glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
            float fovY = 0.7853982f;
        };
        static Shot shotOf(const CameraZone& zone, const glm::vec3& subject);

        CameraZoneSettings m_settings;
        Entity m_active = kNullEntity;
        float m_held = 0.0f;
        bool m_cut = false;
        bool m_changed = false;
        Shot m_from;
        Shot m_current;
        float m_blendT = 1.0f;
        float m_blendSeconds = 0.0f;
        bool m_hasShot = false;
    };

    // Camera rotation that looks from `eye` at `target` (−Z forward, +Y up)
    glm::quat lookRotation(const glm::vec3& eye, const glm::vec3& target);

} // namespace mge::narrative
