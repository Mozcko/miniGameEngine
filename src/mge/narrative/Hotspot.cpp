#include <mge/narrative/Hotspot.h>

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/math/Geometry.h>
#include <mge/physics/CollisionWorld.h>

#include <algorithm>
#include <cmath>

namespace mge::narrative {

    const char* rejectionName(HotspotRejection rejection) {
        switch (rejection) {
        case HotspotRejection::None: return "none";
        case HotspotRejection::Disabled: return "disabled";
        case HotspotRejection::TooFar: return "too far";
        case HotspotRejection::OutsideFacingCone: return "outside facing cone";
        case HotspotRejection::Occluded: return "occluded";
        }
        return "";
    }

    HotspotSelection selectHotspot(Registry& registry, const CollisionWorld& collision,
                                   const HotspotQuery& query) {
        HotspotSelection selection;
        glm::vec3 forward(query.playerForward.x, 0.0f, query.playerForward.z);
        const bool hasForward = glm::dot(forward, forward) > 1e-8f;
        if (hasForward) forward = glm::normalize(forward);

        const Hotspot* best = nullptr;
        float bestDistance = 0.0f;
        registry.each<Hotspot, Transform>([&](Entity e, Hotspot& hotspot, Transform& transform) {
            HotspotCandidate c;
            c.entity = e;
            if (const WorldTransform* world = registry.tryGet<WorldTransform>(e))
                c.anchor = glm::vec3(world->matrix * glm::vec4(hotspot.anchorOffset, 1.0f));
            else
                c.anchor = transform.position + transform.rotation * hotspot.anchorOffset;
            c.distance = glm::length(c.anchor - query.playerPosition);

            if (!hotspot.enabled) {
                c.rejection = HotspotRejection::Disabled;
            } else if (c.distance > hotspot.interactRadius) {
                c.rejection = HotspotRejection::TooFar;
            } else if (hotspot.facingDegrees < 180.0f && hasForward) {
                glm::vec3 to(c.anchor.x - query.playerPosition.x, 0.0f, c.anchor.z - query.playerPosition.z);
                if (glm::dot(to, to) > 1e-8f &&
                    glm::dot(glm::normalize(to), forward) < std::cos(glm::radians(hotspot.facingDegrees)))
                    c.rejection = HotspotRejection::OutsideFacingCone;
            }
            if (c.rejection == HotspotRejection::None && hotspot.requireVisible) {
                const glm::vec3 toAnchor = c.anchor - query.cameraPosition;
                const float length = glm::length(toAnchor);
                if (length > 1e-4f) {
                    const Ray ray(query.cameraPosition, toAnchor / length);
                    // Stop just short of the anchor: a wall the anchor sits on must not count
                    if (auto hit = collision.raycast(ray, std::max(length - 0.02f, 0.0f),
                                                     query.visibilityMask, false);
                        hit && (hit->hitVoxel || hit->entity != e)) {
                        c.rejection = HotspotRejection::Occluded;
                        c.occluder = hit->hitVoxel ? kNullEntity : hit->entity;
                    }
                }
            }
            if (c.rejection == HotspotRejection::None &&
                (!best || hotspot.priority > best->priority ||
                 (hotspot.priority == best->priority && c.distance < bestDistance))) {
                best = &hotspot;
                bestDistance = c.distance;
                selection.entity = e;
                selection.anchor = c.anchor;
            }
            selection.candidates.push_back(c);
        });
        return selection;
    }

    std::optional<glm::vec2> projectToScreen(const glm::vec3& world, const glm::mat4& viewProjection,
                                             const glm::vec2& screenSize, float margin) {
        const glm::vec4 clip = viewProjection * glm::vec4(world, 1.0f);
        if (clip.w <= 1e-6f) return std::nullopt;
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        const glm::vec2 screen((ndc.x * 0.5f + 0.5f) * screenSize.x, (0.5f - ndc.y * 0.5f) * screenSize.y);
        if (screen.x < -margin || screen.y < -margin || screen.x > screenSize.x + margin ||
            screen.y > screenSize.y + margin)
            return std::nullopt;
        return screen;
    }

} // namespace mge::narrative
