#pragma once

#include <mge/core/ecs/Entity.h>
#include <mge/narrative/CameraZone.h>
#include <mge/narrative/Hotspot.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <map>
#include <string>
#include <vector>

namespace mge {
    class Registry;
    struct GltfModel;
    struct StageSet;
} // namespace mge

namespace mge::narrative {

    struct ShotManifest;

    // Room layouts authored in Blender (or generated) as named glTF nodes (#416), so no transform is typed by
    // hand.
    //
    //   CAM_<shot>: camera mount, position and rotation (looks down the node's −Z, like a glTF camera)
    //   ZONE_CAM_<shot>: trigger volume that frames CAM_<shot>; a unit cube (±1) scaled by the node, or the
    //     node's mesh bounds. World-axis aligned (rotated nodes use their enclosing box)
    //   ZONE_REVERB_<preset>: reverb volume (same shape rules); the game maps the preset to ReverbSettings
    //   HS_<id>: hotspot anchor
    //   LIGHT_<name>: point light (spot with the `spot` option; shines down the node's −Z)
    //   SPAWN_<name>: spawn point / marker (position + rotation)
    //   MARK_<name>: where an actor goes, and to where it looks from there: the node's +Z (#546)
    //
    // Options follow the name after double underscores, a key directly followed by its value:
    //   CAM_hall__fov35, ZONE_CAM_hall__p2__blend0.5, ZONE_CAM_desk__track, HS_safe__r1.2__cone60__p1,
    //   LIGHT_lamp__spot__range8__i3__cffd8a0__in15__out30, ZONE_REVERB_hall__fade1.5, MARK_bench__posesit
    // Blender's duplicate suffix (".001") is ignored, so don't end a name with a value of exactly three
    // decimals. Unknown prefixes are not conventions; unknown options warn.

    struct ConventionCamera {
        std::string shot;
        int node = -1;
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        float fovY = 0.7853982f; // Radians (option fov<degrees>, default 45)
        glm::vec3 forward() const { return rotation * glm::vec3(0.0f, 0.0f, -1.0f); }
    };

    struct ConventionVolume {
        std::string name; // Shot (camera zones) or preset (reverb zones)
        int node = -1;
        glm::vec3 center{0.0f};
        glm::vec3 halfExtents{1.0f};
        int priority = 0;          // p<int>
        float blendSeconds = 0.0f; // blend<seconds>: > 0 = Blend transition instead of a cut
        bool trackSubject = false; // track
        float fade = 2.0f;         // fade<metres> (reverb blend distance)
    };

    struct ConventionHotspot {
        std::string id;
        int node = -1;
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        float radius = 1.5f;         // r<metres>
        float facingDegrees = 70.0f; // cone<degrees>
        int priority = 0;            // p<int>
    };

    struct ConventionLight {
        std::string name;
        int node = -1;
        bool spot = false;
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 color{1.0f, 0.85f, 0.65f}; // c<rrggbb>
        float intensity = 1.0f;              // i<value>
        float range = 6.0f;                  // range<metres>
        float innerDegrees = 20.0f;          // in<degrees>
        float outerDegrees = 30.0f;          // out<degrees>
    };

    struct ConventionMarker {
        std::string name;
        int node = -1;
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    };

    struct ConventionMark {
        std::string name;
        int node = -1;
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        std::string pose; // pose<name>: what one does there, such as "sit"
    };

    struct SceneConvention {
        std::vector<ConventionCamera> cameras;
        std::vector<ConventionVolume> cameraZones;
        std::vector<ConventionVolume> reverbZones;
        std::vector<ConventionHotspot> hotspots;
        std::vector<ConventionLight> lights;
        std::vector<ConventionMarker> spawns;
        std::vector<ConventionMark> marks;
        std::vector<std::string> warnings; // Unknown options, zones without a camera, duplicate names…

        const ConventionCamera* camera(std::string_view shot) const;
        const ConventionMarker* spawn(std::string_view name) const;
    };

    // Reads the conventions from the model's nodes (world transforms of the default scene). Headless.
    SceneConvention parseSceneConvention(const GltfModel& model);

    // Adds every CAM_ mount to a shot manifest (position, a target 10 m down −Z, fov) so <<shot NAME>> works
    // too. Existing shots of the same name are replaced.
    void addConventionShots(const SceneConvention& convention, ShotManifest& manifest);

    // Adds every MARK_ to a stage; the ones of the same name are replaced. `root`: where the room is placed
    void addConventionMarks(const SceneConvention& convention, StageSet& stage,
                            const glm::mat4& root = glm::mat4(1.0f));

    struct ConventionEntities {
        std::vector<Entity> cameraZones; // Transform + trigger Collider box + CameraZone
        std::vector<Entity> hotspots;    // Transform + Hotspot
        std::vector<Entity> lights;      // Transform + PointLight / SpotLight
        std::map<std::string, Entity, std::less<>> hotspotById;
    };
    struct ConventionInstantiateOptions {
        std::uint32_t zoneLayer =
            1u << 30;         // Collider layer of camera zone triggers (keep them out of gameplay)
        glm::mat4 root{1.0f}; // Where the room is placed
    };
    // Creates the playable entities: camera zones framing their CAM_ mount, hotspots and lights. Reverb zones
    // and spawns stay descriptors (the game owns audio and its player).
    ConventionEntities instantiateSceneConvention(Registry& registry, const SceneConvention& convention,
                                                  const ConventionInstantiateOptions& options = {});

    // Splits a node name into convention prefix kind, name and options (exposed for tools and tests)
    struct ConventionName {
        std::string prefix; // "CAM_", "ZONE_CAM_", … or empty when the node is not a convention
        std::string name;
        std::map<std::string, std::string, std::less<>> options; // key → value text ("" for flags)
    };
    ConventionName parseConventionName(std::string_view nodeName);

} // namespace mge::narrative
