#pragma once

#include <mge/core/ecs/Entity.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mge {
    class Registry;
    class CollisionWorld;
} // namespace mge

namespace mge::narrative {

    // Something the player can interact with in a room (#414). Put it on an entity with a Transform; the
    // prompt anchor is the entity position + anchorOffset (rotated with the entity).
    struct Hotspot {
        std::string id;
        std::string prompt;          // "Examine", "Open"… (the game localizes it)
        float interactRadius = 1.5f; // From the player
        float facingDegrees = 70.0f; // Half angle of the player's facing cone (XZ); ≥ 180 = any direction
        glm::vec3 anchorOffset{0.0f};
        int priority = 0;           // Higher wins among valid hotspots, then the closest
        bool requireVisible = true; // Gate 2: unobstructed line from the active camera to the anchor
        bool enabled = true;
    };

    struct HotspotQuery {
        glm::vec3 playerPosition{0.0f};
        glm::vec3 playerForward{0.0f, 0.0f, -1.0f};
        glm::vec3 cameraPosition{0.0f};             // The active (framed) camera
        std::uint32_t visibilityMask = 0xFFFFFFFFu; // Collider layers that block the camera's view
    };

    enum class HotspotRejection : std::uint8_t {
        None,
        Disabled,
        TooFar,
        OutsideFacingCone,
        Occluded // Something else is between the camera and the anchor
    };
    const char* rejectionName(HotspotRejection rejection);

    struct HotspotCandidate {
        Entity entity = kNullEntity;
        glm::vec3 anchor{0.0f};
        float distance = 0.0f; // Player → anchor
        HotspotRejection rejection = HotspotRejection::None;
        Entity occluder = kNullEntity; // Occluded: what blocked the view (kNullEntity = voxel terrain)
    };

    struct HotspotSelection {
        Entity entity = kNullEntity; // The hotspot to prompt, or kNullEntity
        glm::vec3 anchor{0.0f};
        std::vector<HotspotCandidate>
            candidates; // Every enabled hotspot considered, with why it was rejected
    };

    // Dual-gate selection (#414): gate 1 = player proximity + facing cone, gate 2 = camera line of sight to
    // the anchor (CollisionWorld::raycast against visibilityMask, triggers ignored; the hotspot's own
    // collider doesn't block it). Call after CollisionWorld::syncFromRegistry.
    HotspotSelection selectHotspot(Registry& registry, const CollisionWorld& collision,
                                   const HotspotQuery& query);

    // Screen position (pixels, origin top-left, y down) of a world point, as ui::worldToScreen computes it;
    // nothing when it is behind the camera or outside the screen by more than `margin` pixels.
    std::optional<glm::vec2> projectToScreen(const glm::vec3& world, const glm::mat4& viewProjection,
                                             const glm::vec2& screenSize, float margin = 0.0f);

} // namespace mge::narrative
