// glTF node conventions (#416): a room exported with CAM_/ZONE_CAM_/HS_ nodes becomes playable camera zones
// and hotspots with no hand-typed transform JSON; the dev dumper writes copyable snippets
#include <doctest/doctest.h>

#include <mge/core/LocalLights.h>
#include <mge/core/Json.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/gltf/GltfModel.h>
#include <mge/narrative/CameraZone.h>
#include <mge/narrative/DevShotDumper.h>
#include <mge/narrative/Hotspot.h>
#include <mge/narrative/SceneConvention.h>
#include <mge/narrative/ShotDirector.h>
#include <mge/physics/CollisionWorld.h>

#include <glm/gtc/quaternion.hpp>

using namespace mge;
using namespace mge::narrative;

namespace {
    int addNode(GltfModel& model, const std::string& name, const glm::vec3& position,
                const glm::quat& rotation = glm::quat(1, 0, 0, 0), const glm::vec3& scale = glm::vec3(1.0f),
                int parent = -1) {
        GltfNode node;
        node.name = name;
        node.transform.position = position;
        node.transform.rotation = rotation;
        node.transform.scale = scale;
        model.nodes.push_back(node);
        const int index = int(model.nodes.size()) - 1;
        if (parent >= 0) model.nodes[std::size_t(parent)].children.push_back(index);
        return index;
    }

    // A two-shot room as Blender exports it: everything under a "Room" empty moved 10 m along +X
    GltfModel noirRoom() {
        GltfModel model;
        const int room = addNode(model, "Room", {10, 0, 0});
        const glm::quat lookBack = glm::angleAxis(glm::radians(180.0f), glm::vec3(0, 1, 0)); // Looks down +Z
        addNode(model, "CAM_door__fov35", {0, 2, -4}, lookBack, glm::vec3(1), room);
        addNode(model, "CAM_desk", {3, 2.5f, 3}, glm::quat(1, 0, 0, 0), glm::vec3(1), room);
        addNode(model, "ZONE_CAM_door__p1", {0, 1, -2}, glm::quat(1, 0, 0, 0), {2, 1, 2}, room);
        addNode(model, "ZONE_CAM_desk__blend0.5__track", {0, 1, 2}, glm::quat(1, 0, 0, 0), {2, 1, 2}, room);
        addNode(model, "ZONE_CAM_attic", {0, 5, 0}, glm::quat(1, 0, 0, 0), glm::vec3(1),
                room); // No CAM_attic
        addNode(model, "ZONE_REVERB_office__fade1.5", {0, 1.5f, 0}, glm::quat(1, 0, 0, 0), {4, 1.5f, 4},
                room);
        addNode(model, "HS_letter__r1.2__cone60__p2", {0.5f, 1, 2.5f}, glm::quat(1, 0, 0, 0), glm::vec3(1),
                room);
        addNode(model, "HS_safe.001", {-1.5f, 1, -3}, glm::quat(1, 0, 0, 0), glm::vec3(1), room);
        addNode(model, "LIGHT_lamp__spot__range8__i3__cffd8a0__in15__out30", {0, 2.8f, 2},
                glm::angleAxis(glm::radians(-90.0f), glm::vec3(1, 0, 0)), glm::vec3(1), room);
        addNode(model, "LIGHT_bulb__wat5", {0, 2.8f, -2}, glm::quat(1, 0, 0, 0), glm::vec3(1), room);
        addNode(model, "SPAWN_player", {0, 0, -3}, lookBack, glm::vec3(1), room);
        addNode(model, "Desk_mesh", {0, 0, 2}, glm::quat(1, 0, 0, 0), glm::vec3(1), room); // Not a convention
        return model;
    }
} // namespace

TEST_CASE("SceneConvention: node names split into prefix, name and options (#416)") {
    ConventionName n = parseConventionName("LIGHT_lamp__spot__range8__i3__cffd8a0__in15__out30.004");
    CHECK(n.prefix == "LIGHT_");
    CHECK(n.name == "lamp");
    CHECK(n.options.count("spot") == 1);
    CHECK(n.options.at("range") == "8");
    CHECK(n.options.at("i") == "3");
    CHECK(n.options.at("c") == "ffd8a0");
    CHECK(n.options.at("in") == "15");
    CHECK(n.options.at("out") == "30");
    n = parseConventionName("ZONE_CAM_hall_2__p3");
    CHECK(n.prefix == "ZONE_CAM_");
    CHECK(n.name == "hall_2");
    CHECK(n.options.at("p") == "3");
    CHECK(parseConventionName("Camera.001").prefix.empty());
    CHECK(parseConventionName("HS_safe.001").name == "safe");
}

TEST_CASE("SceneConvention: a room .glb's nodes become cameras, zones, hotspots, lights and spawns (#416)") {
    const SceneConvention c = parseSceneConvention(noirRoom());
    REQUIRE(c.cameras.size() == 2);
    const ConventionCamera* door = c.camera("door");
    REQUIRE(door);
    CHECK(door->position.x == doctest::Approx(10.0f)); // Parent offset applied
    CHECK(door->fovY == doctest::Approx(glm::radians(35.0f)));
    CHECK(door->forward().z == doctest::Approx(1.0f));
    REQUIRE(c.cameraZones.size() == 3);
    CHECK(c.cameraZones[0].halfExtents.x == doctest::Approx(2.0f)); // Unit cube × scale
    CHECK(c.cameraZones[0].priority == 1);
    CHECK(c.cameraZones[1].blendSeconds == doctest::Approx(0.5f));
    CHECK(c.cameraZones[1].trackSubject);
    REQUIRE(c.reverbZones.size() == 1);
    CHECK(c.reverbZones[0].name == "office");
    CHECK(c.reverbZones[0].fade == doctest::Approx(1.5f));
    REQUIRE(c.hotspots.size() == 2);
    CHECK(c.hotspots[0].id == "letter");
    CHECK(c.hotspots[0].radius == doctest::Approx(1.2f));
    CHECK(c.hotspots[0].facingDegrees == doctest::Approx(60.0f));
    CHECK(c.hotspots[1].id == "safe");
    REQUIRE(c.lights.size() == 2);
    CHECK(c.lights[0].spot);
    CHECK(c.lights[0].color.r == doctest::Approx(1.0f));
    CHECK(c.lights[0].color.g == doctest::Approx(0xd8 / 255.0f));
    CHECK(c.lights[0].range == doctest::Approx(8.0f));
    REQUIRE(c.spawn("player"));
    CHECK(c.spawn("player")->position.z == doctest::Approx(-3.0f));
    // Warnings: the unknown option and the zone without a camera
    REQUIRE(c.warnings.size() == 2);
    CHECK(c.warnings[0].find("unknown option 'wat5'") != std::string::npos);
    CHECK(c.warnings[1].find("no CAM_attic") != std::string::npos);

    ShotManifest manifest;
    addConventionShots(c, manifest);
    REQUIRE(manifest.shots.count("door") == 1);
    CHECK(manifest.shots["door"].target.z == doctest::Approx(6.0f));
}

TEST_CASE("SceneConvention: instantiated zones frame their CAM_ mount and hotspots prompt (#416)") {
    const SceneConvention c = parseSceneConvention(noirRoom());
    Registry registry;
    const ConventionEntities entities = instantiateSceneConvention(registry, c);
    CHECK(entities.cameraZones.size() == 2); // attic skipped
    CHECK(entities.lights.size() == 2);
    CHECK(registry.has<SpotLight>(entities.lights[0]));
    CHECK(registry.has<PointLight>(entities.lights[1]));
    REQUIRE(entities.hotspotById.count("letter") == 1);

    CollisionWorld collision;
    collision.syncFromRegistry(registry);
    const Entity camera = registry.create();
    registry.add<Transform>(camera, Transform{});
    registry.add<Camera>(camera, Camera{});
    CameraZoneDirector director;
    // Player walks in by the door: the door camera (looking back into the room)
    director.update(registry, collision, {10.0f, 1.0f, -2.5f}, camera, 1.0f / 60.0f);
    CHECK(director.activeZone() == entities.cameraZones[0]);
    CHECK(registry.get<Transform>(camera).position.z == doctest::Approx(-4.0f));
    CHECK(registry.get<Camera>(camera).fovY == doctest::Approx(glm::radians(35.0f)));

    // At the desk, facing +Z: the letter prompts (from the desk camera)
    HotspotQuery query;
    query.playerPosition = {10.0f, 1.0f, 1.8f};
    query.playerForward = {0, 0, 1};
    query.cameraPosition = {13.0f, 2.5f, 3.0f};
    query.visibilityMask = ~(1u << 30); // Zone triggers don't block the view
    const HotspotSelection s = selectHotspot(registry, collision, query);
    CHECK(s.entity == entities.hotspotById.at("letter"));

    // The room placed elsewhere (root transform): everything moves with it
    Registry placed;
    ConventionInstantiateOptions options;
    options.root = glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 100));
    const ConventionEntities moved = instantiateSceneConvention(placed, c, options);
    CHECK(placed.get<CameraZone>(moved.cameraZones[0]).position.z == doctest::Approx(96.0f));
    CHECK(placed.get<Transform>(moved.hotspots[0]).position.z == doctest::Approx(102.5f));
}

TEST_CASE("DevShotDumper: freecam from the shot, copyable snippets and overlays (#416)") {
    DevShotDumper dumper;
    Transform shot;
    shot.position = {1, 2, 3};
    shot.rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0)); // Looks down −X
    dumper.toggle(shot);
    REQUIRE(dumper.enabled());
    CHECK(dumper.freecam().forward().x == doctest::Approx(-1.0f).epsilon(1e-4));
    Transform free;
    dumper.freecam().apply(free);
    CHECK(glm::length(free.position - shot.position) < 1e-5f);

    const std::string snippet = dumper.dumpShot("hall", shot, glm::radians(40.0f));
    CHECK(snippet == "\"hall\": {\"position\": [1, 2, 3], \"target\": [-9, 2, 3], \"fov\": 40}");
    CHECK(DevShotDumper::nodeName("hall", glm::radians(40.0f)) == "CAM_hall__fov40");
    CHECK(dumper.dumpSubHotspot("stamp", {0.15f, 0.25f, 0.025f}, 0.05f, 1) ==
          "{\"id\": \"stamp\", \"min\": [0.1, 0.2, -0.025], \"max\": [0.2, 0.3, 0.075], \"page\": 1}");
    // The manifest round-trips through the shot parser
    const json::ParseResult doc = json::parse(dumper.manifestJson());
    REQUIRE(doc);
    const std::optional<ShotManifest> manifest = parseShotManifest(*doc.value);
    REQUIRE(manifest);
    CHECK(manifest->shots.at("hall").fovY == doctest::Approx(glm::radians(40.0f)));
    // The dumped node name reads back as the same camera
    GltfModel model;
    addNode(model, DevShotDumper::nodeName("hall", glm::radians(40.0f)), shot.position, shot.rotation);
    const SceneConvention back = parseSceneConvention(model);
    REQUIRE(back.camera("hall"));
    CHECK(back.camera("hall")->forward().x == doctest::Approx(-1.0f).epsilon(1e-4));
    dumper.toggle(shot);
    CHECK_FALSE(dumper.enabled());

    // Overlays: 12 box edges + 9 frustum lines per zone; 4 segments per hotspot (ray + cross)
    Registry registry;
    const ConventionEntities e = instantiateSceneConvention(registry, parseSceneConvention(noirRoom()));
    CollisionWorld collision;
    collision.syncFromRegistry(registry);
    HotspotQuery query;
    query.playerPosition = {10.0f, 1.0f, 1.8f};
    query.playerForward = {0, 0, 1};
    query.cameraPosition = {13.0f, 2.5f, 3.0f};
    query.visibilityMask = ~(1u << 30);
    const std::vector<DebugSegment> lines = dumper.overlay(registry, &collision, &query, e.cameraZones[0]);
    CHECK(lines.size() == 2 * 21 + 2 * 4);
    CHECK(lines[0].color == dumper.overlaySettings.activeColor);
    CHECK(lines[2 * 21].color == dumper.overlaySettings.visibleColor); // The letter would prompt
}
