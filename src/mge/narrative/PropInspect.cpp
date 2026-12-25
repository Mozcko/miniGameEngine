#include <mge/narrative/PropInspect.h>

#include <mge/physics/MeshCollider.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace mge::narrative {

    void PropInspect::begin(const MeshCollider* mesh, const glm::vec3& pivot, int pageCount, float distance) {
        m_mesh = mesh;
        m_pivot = pivot;
        m_pageCount = std::max(pageCount, 1);
        m_page = 0;
        m_yaw = m_pitch = 0.0f;
        m_distance = std::clamp(distance, m_settings.minDistance, m_settings.maxDistance);
    }

    void PropInspect::rotate(float dxPixels, float dyPixels) {
        setAngles(m_yaw + dxPixels * m_settings.degreesPerPixel,
                  m_pitch + dyPixels * m_settings.degreesPerPixel);
    }

    void PropInspect::setAngles(float yawDegrees, float pitchDegrees) {
        m_yaw = std::fmod(yawDegrees, 360.0f);
        m_pitch = std::clamp(pitchDegrees, m_settings.minPitchDegrees, m_settings.maxPitchDegrees);
    }

    void PropInspect::zoom(float units) {
        m_distance = std::clamp(m_distance - units * m_settings.zoomStep, m_settings.minDistance,
                                m_settings.maxDistance);
    }

    void PropInspect::setPage(int page) {
        m_page = std::clamp(page, 0, m_pageCount - 1);
    }

    glm::quat PropInspect::rotation() const {
        // Pitch about the view's X axis after yaw about Y: dragging up always tilts the top away
        return glm::angleAxis(glm::radians(m_pitch), glm::vec3(1, 0, 0)) *
               glm::angleAxis(glm::radians(m_yaw), glm::vec3(0, 1, 0));
    }

    glm::mat4 PropInspect::modelMatrix() const {
        return glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -m_distance)) *
               glm::mat4_cast(rotation()) * glm::translate(glm::mat4(1.0f), -m_pivot);
    }

    Ray PropInspect::viewRay(const glm::vec2& ndc, float fovY, float aspect) {
        const float t = std::tan(fovY * 0.5f);
        return Ray(glm::vec3(0.0f), glm::normalize(glm::vec3(ndc.x * t * aspect, ndc.y * t, -1.0f)));
    }

    std::optional<InspectHit> PropInspect::pick(const Ray& viewRay, float maxDistance) const {
        if (!m_mesh) return std::nullopt;
        const glm::mat4 toLocal = glm::inverse(modelMatrix());
        const glm::vec3 origin = glm::vec3(toLocal * glm::vec4(viewRay.origin, 1.0f));
        const glm::vec3 direction = glm::normalize(glm::vec3(toLocal * glm::vec4(viewRay.direction, 0.0f)));
        // Rigid transform: distances are the same in both spaces
        const std::optional<MeshRaycastHit> hit = m_mesh->raycast(Ray(origin, direction), maxDistance);
        if (!hit) return std::nullopt;
        InspectHit result;
        result.localPoint = hit->point;
        result.localNormal = hit->normal;
        result.distance = hit->distance;
        constexpr float kEpsilon = 1e-3f;
        for (const InspectSubHotspot& h : m_hotspots) {
            if (h.page >= 0 && h.page != m_page) continue;
            const glm::vec3 p = hit->point;
            if (glm::all(glm::greaterThanEqual(p, h.localBounds.min - kEpsilon)) &&
                glm::all(glm::lessThanEqual(p, h.localBounds.max + kEpsilon))) {
                result.id = h.id;
                break;
            }
        }
        return result;
    }

} // namespace mge::narrative
