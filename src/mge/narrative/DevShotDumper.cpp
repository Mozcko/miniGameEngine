#include <mge/narrative/DevShotDumper.h>

#include <mge/core/Log.h>
#include <mge/core/ecs/Registry.h>
#include <mge/narrative/CameraZone.h>
#include <mge/narrative/Hotspot.h>
#include <mge/physics/CollisionWorld.h>

#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <cstdio>

namespace mge::narrative {

    namespace {
        std::string num(float v) {
            char buffer[32];
            std::snprintf(buffer, sizeof buffer, "%.3f", double(v));
            std::string s(buffer);
            while (!s.empty() && s.back() == '0') s.pop_back();
            if (!s.empty() && s.back() == '.') s.pop_back();
            return s == "-0" ? "0" : s;
        }
        std::string vec(const glm::vec3& v) {
            return "[" + num(v.x) + ", " + num(v.y) + ", " + num(v.z) + "]";
        }

        void box(std::vector<DebugSegment>& out, const glm::vec3& mn, const glm::vec3& mx,
                 const glm::vec4& color) {
            auto corner = [&](int i) {
                return glm::vec3((i & 1) ? mx.x : mn.x, (i & 2) ? mx.y : mn.y, (i & 4) ? mx.z : mn.z);
            };
            for (int i = 0; i < 8; ++i)
                for (int bit = 1; bit < 8; bit <<= 1)
                    if (!(i & bit)) out.push_back({corner(i), corner(i | bit), color});
        }
    } // namespace

    void DevShotDumper::setEnabled(bool enabled, const Transform& from) {
        if (enabled && !m_enabled) {
            const glm::vec3 f = from.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
            const float yaw = glm::degrees(std::atan2(f.z, f.x));
            const float pitch = glm::degrees(std::asin(glm::clamp(f.y, -1.0f, 1.0f)));
            FlyController next(from.position, yaw, pitch);
            next.speed = m_freecam.speed;
            next.sprintMultiplier = m_freecam.sprintMultiplier;
            next.sensitivity = m_freecam.sensitivity;
            m_freecam = next;
        }
        m_enabled = enabled;
    }

    void DevShotDumper::toggle(const Transform& from) {
        setEnabled(!m_enabled, from);
    }

    std::string DevShotDumper::shotSnippet(const std::string& name, const glm::vec3& position,
                                           const glm::quat& rotation, float fovY) {
        const glm::vec3 target = position + rotation * glm::vec3(0.0f, 0.0f, -10.0f);
        return "\"" + name + "\": {\"position\": " + vec(position) + ", \"target\": " + vec(target) +
               ", \"fov\": " + num(glm::degrees(fovY)) + "}";
    }

    std::string DevShotDumper::nodeName(const std::string& name, float fovY) {
        return "CAM_" + name + "__fov" + num(std::round(glm::degrees(fovY) * 10.0f) / 10.0f);
    }

    std::string DevShotDumper::dumpShot(const std::string& name, const Transform& camera, float fovY) {
        std::string snippet = shotSnippet(name, camera.position, camera.rotation, fovY);
        MGE_LOG_INFO("Narrative", "Shot ", snippet, "  (glTF node: ", nodeName(name, fovY), ")");
        m_snippets.push_back(snippet);
        return snippet;
    }

    std::string DevShotDumper::dumpSubHotspot(const std::string& id, const glm::vec3& localPoint,
                                              float halfSize, int page) {
        std::string snippet = "{\"id\": \"" + id + "\", \"min\": " + vec(localPoint - glm::vec3(halfSize)) +
                              ", \"max\": " + vec(localPoint + glm::vec3(halfSize)) +
                              (page >= 0 ? ", \"page\": " + std::to_string(page) : std::string()) + "}";
        MGE_LOG_INFO("Narrative", "Sub-hotspot ", snippet);
        return snippet;
    }

    std::string DevShotDumper::manifestJson() const {
        std::string out = "{\n  \"format\": \"mge-shots\",\n  \"shots\": {";
        for (std::size_t i = 0; i < m_snippets.size(); ++i) out += (i ? ",\n    " : "\n    ") + m_snippets[i];
        out += m_snippets.empty() ? "}\n}\n" : "\n  }\n}\n";
        return out;
    }

    std::vector<DebugSegment> DevShotDumper::overlay(Registry& registry, const CollisionWorld* collision,
                                                     const HotspotQuery* query, Entity activeZone) const {
        std::vector<DebugSegment> out;
        const OverlaySettings& s = overlaySettings;
        registry.each<CameraZone, Transform>([&](Entity e, CameraZone& zone, Transform& transform) {
            const glm::vec4 color = e == activeZone ? s.activeColor : s.zoneColor;
            if (const Collider* c = registry.tryGet<Collider>(e); c && c->shape == ColliderShapeType::Box) {
                const glm::vec3 centre = transform.position + c->offset;
                box(out, centre - c->halfExtents, centre + c->halfExtents, color);
            }
            // Frustum of the zone's camera (fixed target; tracking zones aim at the zone centre)
            const glm::vec3 aim = zone.trackSubject ? transform.position : zone.target;
            glm::vec3 forward = aim - zone.position;
            if (glm::dot(forward, forward) < 1e-8f) forward = glm::vec3(0.0f, 0.0f, -1.0f);
            forward = glm::normalize(forward);
            glm::vec3 right = glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f));
            right = glm::dot(right, right) < 1e-8f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::normalize(right);
            const glm::vec3 up = glm::cross(right, forward);
            const float h = std::tan(zone.fovY * 0.5f) * s.frustumDepth;
            const float w = h * s.aspect;
            const glm::vec3 centre = zone.position + forward * s.frustumDepth;
            const glm::vec3 corners[4] = {centre + right * w + up * h, centre - right * w + up * h,
                                          centre - right * w - up * h, centre + right * w - up * h};
            for (int i = 0; i < 4; ++i) {
                out.push_back({zone.position, corners[i], color});
                out.push_back({corners[i], corners[(i + 1) % 4], color});
            }
            out.push_back({centre + up * h, centre + up * h * 1.4f, color}); // "Up" tick
        });
        if (collision && query) {
            const HotspotSelection selection = selectHotspot(registry, *collision, *query);
            for (const HotspotCandidate& c : selection.candidates) {
                const glm::vec4 color = c.rejection == HotspotRejection::None       ? s.visibleColor
                                        : c.rejection == HotspotRejection::Occluded ? s.occludedColor
                                                                                    : s.rejectedColor;
                out.push_back({query->cameraPosition, c.anchor, color});
                constexpr float kCross = 0.08f;
                out.push_back(
                    {c.anchor - glm::vec3(kCross, 0, 0), c.anchor + glm::vec3(kCross, 0, 0), color});
                out.push_back(
                    {c.anchor - glm::vec3(0, kCross, 0), c.anchor + glm::vec3(0, kCross, 0), color});
                out.push_back(
                    {c.anchor - glm::vec3(0, 0, kCross), c.anchor + glm::vec3(0, 0, kCross), color});
            }
        }
        return out;
    }

} // namespace mge::narrative
