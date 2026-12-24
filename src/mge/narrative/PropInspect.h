#pragma once

#include <mge/core/math/Geometry.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <optional>
#include <string>
#include <vector>

namespace mge {
    class MeshCollider;
}

namespace mge::narrative {

    // A region of an inspected prop's surface (a stamp, a scribble, a hidden latch), in the prop's local
    // space
    struct InspectSubHotspot {
        std::string id;
        Aabb localBounds;
        int page = -1; // Only on this page / state (-1 = all)
    };

    struct PropInspectSettings {
        float degreesPerPixel = 0.3f;
        float minPitchDegrees = -80.0f;
        float maxPitchDegrees = 80.0f;
        float minDistance = 0.35f;
        float maxDistance = 2.0f;
        float zoomStep = 0.1f; // Distance per zoom unit (wheel notch)
    };

    struct InspectHit {
        std::string id; // Sub-hotspot id (empty: the prop was hit but no sub-hotspot)
        glm::vec3 localPoint{0.0f};
        glm::vec3 localNormal{0.0f, 1.0f, 0.0f};
        float distance = 0.0f; // Along the view ray
    };

    // Close-up inspection of a prop (#414), headless. The prop sits in an "inspect view": camera at the
    // origin looking down −Z, prop `distance()` in front, turned by yaw/pitch around its pivot. Picking
    // transforms the view ray into the prop's local space and casts it against the prop's own MeshCollider,
    // so rotated props hit their exact surface (CollisionWorld's mesh colliders ignore rotation).
    class PropInspect {
    public:
        explicit PropInspect(PropInspectSettings settings = {}) : m_settings(settings) {}

        // mesh: the prop's collider in its local space (not owned; must outlive the inspection)
        void begin(const MeshCollider* mesh, const glm::vec3& pivot, int pageCount = 1,
                   float distance = 1.0f);
        void end() { m_mesh = nullptr; }
        bool active() const { return m_mesh != nullptr; }

        void addSubHotspot(InspectSubHotspot hotspot) { m_hotspots.push_back(std::move(hotspot)); }
        void clearSubHotspots() { m_hotspots.clear(); }

        // Drag in pixels: x turns around the vertical axis, y tilts (clamped)
        void rotate(float dxPixels, float dyPixels);
        void setAngles(float yawDegrees, float pitchDegrees);
        void zoom(float units); // + = closer
        void setPage(int page);
        void nextPage() { setPage(m_page + 1 < m_pageCount ? m_page + 1 : 0); }
        void previousPage() { setPage(m_page > 0 ? m_page - 1 : m_pageCount - 1); }

        float yawDegrees() const { return m_yaw; }
        float pitchDegrees() const { return m_pitch; }
        float distance() const { return m_distance; }
        int page() const { return m_page; }
        int pageCount() const { return m_pageCount; }
        glm::quat rotation() const;
        // Prop local → inspect view space
        glm::mat4 modelMatrix() const;

        // View ray through a point of the screen (ndc in [−1, 1], y up) for a perspective of fovY / aspect
        static Ray viewRay(const glm::vec2& ndc, float fovY, float aspect);
        // What the view ray hits on the prop (sub-hotspot of the current page), or nothing
        std::optional<InspectHit> pick(const Ray& viewRay, float maxDistance = 100.0f) const;

    private:
        PropInspectSettings m_settings;
        const MeshCollider* m_mesh = nullptr;
        glm::vec3 m_pivot{0.0f};
        std::vector<InspectSubHotspot> m_hotspots;
        float m_yaw = 0.0f;
        float m_pitch = 0.0f;
        float m_distance = 1.0f;
        int m_page = 0;
        int m_pageCount = 1;
    };

} // namespace mge::narrative
