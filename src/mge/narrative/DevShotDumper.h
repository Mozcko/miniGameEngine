#pragma once

#include <mge/core/FlyController.h>
#include <mge/core/ecs/Transform.h>

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace mge {
    class Registry;
    class CollisionWorld;
} // namespace mge

namespace mge::narrative {

    struct HotspotQuery;

    // A coloured line for a debug overlay (feed them to mge::DebugDraw::line in dev builds)
    struct DebugSegment {
        glm::vec3 a{0.0f};
        glm::vec3 b{0.0f};
        glm::vec4 color{1.0f};
    };

    // Dev-build helper for blocking out rooms without typing coordinates (#416), headless:
    //  - a free camera (core FlyController) entered from the current shot,
    //  - overlays: camera zone boxes, each zone's camera frustum, hotspot line-of-sight rays (green = would
    //  prompt,
    //    red = occluded from the framed camera, grey = too far / outside the facing cone / disabled),
    //  - a dump key: logs a copyable shots-manifest entry and the matching glTF node name for the free camera
    //    (`"hall": {"position": […], "target": […], "fov": 40}` and `CAM_hall__fov40`), and sub-hotspot
    //    snippets.
    //
    //     if (platform->wasActionPressed("dev_freecam")) dumper.toggle(cameraTransform);
    //     if (dumper.enabled()) { dumper.freecam().update(dt, input);
    //     dumper.freecam().apply(cameraTransform); } if (platform->wasActionPressed("dev_dump"))
    //     dumper.dumpShot("shot_" + std::to_string(n++), cameraTransform, fov); for (const DebugSegment& s :
    //     dumper.overlay(registry, &collision, &query)) debug.line(s.a, s.b, s.color);
    class DevShotDumper {
    public:
        bool enabled() const { return m_enabled; }
        // Enter (starting from `from`, usually the framed camera) or leave the free camera
        void toggle(const Transform& from);
        void setEnabled(bool enabled, const Transform& from);
        FlyController& freecam() { return m_freecam; }
        const FlyController& freecam() const { return m_freecam; }

        // Logs (category "Narrative") and records a shot; returns the snippet: `"name": {…}`
        std::string dumpShot(const std::string& name, const Transform& camera, float fovY);
        // Sub-hotspot of an inspected prop around a local point (PropInspect hit): `{"id": …, "min": […],
        // "max": […]}`
        std::string dumpSubHotspot(const std::string& id, const glm::vec3& localPoint, float halfSize = 0.03f,
                                   int page = -1);

        // Every shot dumped so far as a complete `mge-shots` manifest
        std::string manifestJson() const;
        const std::vector<std::string>& dumped() const { return m_snippets; }

        static std::string shotSnippet(const std::string& name, const glm::vec3& position,
                                       const glm::quat& rotation, float fovY);
        static std::string nodeName(const std::string& name, float fovY); // CAM_<name>__fov<degrees>

        struct OverlaySettings {
            float frustumDepth = 0.6f;
            float aspect = 16.0f / 9.0f;
            glm::vec4 zoneColor{0.2f, 0.7f, 1.0f, 1.0f};
            glm::vec4 activeColor{1.0f, 0.85f, 0.2f, 1.0f};
            glm::vec4 visibleColor{0.2f, 1.0f, 0.3f, 1.0f};
            glm::vec4 occludedColor{1.0f, 0.2f, 0.2f, 1.0f};
            glm::vec4 rejectedColor{0.5f, 0.5f, 0.5f, 1.0f};
        };
        // Zone boxes (CameraZone + Collider box) with their camera frusta; hotspot rays when `collision` and
        // `query` are given. `activeZone` is drawn in the active colour.
        std::vector<DebugSegment> overlay(Registry& registry, const CollisionWorld* collision = nullptr,
                                          const HotspotQuery* query = nullptr,
                                          Entity activeZone = kNullEntity) const;
        OverlaySettings overlaySettings;

    private:
        bool m_enabled = false;
        FlyController m_freecam;
        std::vector<std::string> m_snippets; // Shots only
    };

} // namespace mge::narrative
