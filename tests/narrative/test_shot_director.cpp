// Data-driven shot director (#413): JSON shots, grades and timelines, Yarn command bridge and live reload,
// stepped with a ManualClock
#include <doctest/doctest.h>

#include <mge/core/AssetManager.h>
#include <mge/core/Clock.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/narrative/ShotDirector.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>

using namespace mge;
using namespace mge::narrative;

namespace {
    const char* kManifest = R"({
        "format": "mge-shots", "version": 1,
        "grades": {
            "noir": {"contrast": 1.4, "saturation": 0.0, "temperature": -0.2},
            "warm": {"saturation": 1.2, "temperature": 0.5, "gain": [1.1, 1.0, 0.9]}
        },
        "shots": {
            "desk":   {"position": [0, 1.6, 3], "target": [0, 1, 0], "fov": 40, "grade": "noir"},
            "window": {"position": [4, 2, 0], "target": [8, 2, 0], "fov": 60, "duration": 1.0, "ease": "linear",
                       "letterbox": 2.39, "grade": "warm",
                       "lights": [{"name": "lamp", "color": [1, 0.8, 0.6], "intensity": 2}]}
        },
        "timelines": {
            "intro": [["cut", "desk"], ["sfx", "rain"], ["wait", 0.5], ["shot", "window"], ["wait", 1],
                      ["voice", "line:intro_01"], ["door_slam"]]
        }
    })";

    ShotManifest manifest(const char* text = kManifest) {
        const json::ParseResult parsed = json::parse(text);
        REQUIRE(parsed);
        std::vector<std::string> errors;
        std::optional<ShotManifest> m = parseShotManifest(*parsed.value, &errors);
        for (const std::string& e : errors) MESSAGE(e);
        REQUIRE(m);
        return *m;
    }

    struct Stepper {
        ManualClock clock{1.0 / 60.0};
        double last = clock.now();
        float step() {
            const double now = clock.now();
            const float dt = float(now - last);
            last = now;
            return dt;
        }
    };

    bool near(const glm::vec3& a, const glm::vec3& b, float eps = 1e-3f) {
        return glm::length(a - b) < eps;
    }
} // namespace

TEST_CASE("ShotDirector: manifests parse, and bad references are reported with paths (#413)") {
    const ShotManifest m = manifest();
    CHECK(m.shots.size() == 2);
    CHECK(m.shots.at("desk").fovY == doctest::Approx(glm::radians(40.0f)));
    CHECK(m.shots.at("window").ease == ease::Ease::Linear);
    CHECK(m.shots.at("window").lights.at(0).intensity == 2.0f);
    CHECK(m.timelines.at("intro").size() == 7);
    CHECK(m.timelines.at("intro")[2].args.at(0) == "0.5");

    const json::ParseResult bad = json::parse(R"({"format": "mge-shots",
        "shots": {"a": {"grade": "missing", "ease": "wobbly", "position": [1, 2]}},
        "timelines": {"t": [["cut", "nope"], 3]}})");
    REQUIRE(bad);
    std::vector<std::string> errors;
    CHECK_FALSE(parseShotManifest(*bad.value, &errors));
    CHECK(errors.size() == 5);
    CHECK(std::find(errors.begin(), errors.end(), "/shots/a/grade: unknown grade \"missing\"") !=
          errors.end());
    CHECK_FALSE(parseShotManifest(json::Value("x")));
    CHECK(isDirectorVerb("shot"));
    CHECK_FALSE(isDirectorVerb("door_slam"));
}

TEST_CASE("ShotDirector: cuts, eased blends, grades and letterbox (#413)") {
    ShotDirector director;
    director.setManifest(manifest());
    Registry registry;
    const Entity camera = registry.create();
    registry.add<Transform>(camera);
    registry.add<Camera>(camera);

    CHECK(director.handleCommand({"cut", {"desk"}}));
    director.apply(registry, camera);
    CHECK(near(registry.get<Transform>(camera).position, {0, 1.6f, 3}));
    CHECK(registry.get<Camera>(camera).fovY == doctest::Approx(glm::radians(40.0f)));
    CHECK(director.state().grade.saturation == 0.0f); // Cut: the grade snaps too
    CHECK(director.state().letterbox == 0.0f);

    CHECK(director.handleCommand({"shot", {"window"}}));
    CHECK(director.transitioning());
    std::vector<DirectorEvent> events = director.takeEvents();
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == DirectorEvent::Type::Light);
    CHECK(events[0].light.intensity == 2.0f);

    Stepper time;
    for (int i = 0; i < 30; ++i) director.update(time.step());
    // Linear ease, half way: half way along the path and between the two grades
    CHECK(near(director.state().position, glm::mix(glm::vec3(0, 1.6f, 3), glm::vec3(4, 2, 0), 0.5f), 0.02f));
    CHECK(director.state().fovY == doctest::Approx(glm::radians(50.0f)).epsilon(0.02));
    CHECK(director.state().grade.saturation > 0.2f);
    CHECK(director.state().grade.saturation < 1.0f);
    CHECK(letterboxBars(director.state().letterbox, 16.0f / 9.0f) > 0.0f);
    for (int i = 0; i < 40; ++i) director.update(time.step());
    CHECK_FALSE(director.transitioning());
    CHECK(near(director.state().position, {4, 2, 0}));
    CHECK(director.state().grade == manifest().grades.at("warm"));
    CHECK(director.state().letterbox == doctest::Approx(2.39f));
    CHECK(letterboxBars(2.39f, 16.0f / 9.0f) == doctest::Approx(0.5f * (1.0f - (16.0f / 9.0f) / 2.39f)));
    // The camera looks at the target
    const glm::vec3 forward = director.state().rotation * glm::vec3(0, 0, -1);
    CHECK(near(forward, {1, 0, 0}));

    // <<grade noir 2>> eases over two seconds; unknown names change nothing
    CHECK(director.handleCommand({"grade", {"noir", "2"}}));
    director.update(1.0f);
    CHECK(director.state().grade.contrast > 1.0f);
    CHECK(director.state().grade.contrast < 1.4f);
    CHECK(director.handleCommand({"shot", {"unknown"}})); // Handled (logged), camera unchanged
    CHECK(near(director.state().position, {4, 2, 0}));
    CHECK_FALSE(director.handleCommand({"door_slam", {}}));
}

TEST_CASE("ShotDirector: <<wait>> and timelines block the dialogue without stopping frames (#413)") {
    ShotDirector director;
    director.setManifest(manifest());
    Stepper time;

    CHECK(director.handleCommand({"wait", {"0.25"}}));
    CHECK(director.blocking());
    int frames = 0;
    while (director.blocking() && frames < 100) {
        director.update(time.step());
        ++frames;
    }
    CHECK(frames >= 15); // 0.25 s at 60 Hz (float rounding may add one frame)
    CHECK(frames <= 16);

    // A dialogue line can start a timeline; its events come out in order, at their times
    CHECK(director.handleCommand({"timeline", {"intro"}}));
    std::vector<DirectorEvent> events = director.takeEvents();
    REQUIRE(events.size() == 1); // cut + sfx happen at once
    CHECK(events[0].type == DirectorEvent::Type::Sfx);
    CHECK(events[0].id == "rain");
    CHECK(director.state().shot == "desk");
    CHECK(director.blocking());

    std::vector<DirectorEvent> later;
    float elapsed = 0.0f;
    while (director.timelinePlaying() && elapsed < 5.0f) {
        const float dt = time.step();
        director.update(dt);
        elapsed += dt;
        for (DirectorEvent& e : director.takeEvents()) later.push_back(std::move(e));
    }
    CHECK(elapsed == doctest::Approx(1.5f).epsilon(0.02));
    REQUIRE(later.size() == 3); // window's light cue, the voice line, the game's own verb
    CHECK(later[0].type == DirectorEvent::Type::Light);
    CHECK(later[1].type == DirectorEvent::Type::Voice);
    CHECK(later[1].id == "line:intro_01");
    CHECK(later[2].type == DirectorEvent::Type::Command);
    CHECK(later[2].command.name == "door_slam");
    CHECK_FALSE(director.blocking());
    CHECK(director.state().shot == "window");
}

TEST_CASE("ShotDirector: editing the shot file re-frames the camera live (#413)") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "mge_shot_director_reload";
    fs::create_directories(dir);
    const fs::path file = dir / "office.shots.json";
    auto writeFile = [&](const std::string& text) {
        std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
    };
    writeFile(kManifest);

    AssetManager assets;
    registerShotManifestLoader(assets);
    assets.setHotReload(true);
    ShotDirector director(assets.loadNow<ShotManifestAsset>(file.string()));
    director.update(0.0f);
    REQUIRE(director.manifestVersion() == 1);
    director.cut("desk");
    CHECK(near(director.state().position, {0, 1.6f, 3}));

    // Move the desk camera in the file: the director eases to the new framing (≤ 0.25 s) without a restart
    std::string edited = kManifest;
    edited.replace(edited.find("[0, 1.6, 3]"), 11, "[1, 1.7, 2]");
    writeFile(edited);
    fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(2));
    assets.reloadChanged();
    assets.finishAll();
    for (int i = 0; i < 30; ++i) director.update(1.0f / 60.0f);
    CHECK(director.manifestVersion() == 2);
    CHECK(near(director.state().position, {1, 1.7f, 2}));

    // A broken edit keeps the last good manifest
    writeFile("{ \"format\": \"mge-shots\", \"shots\": {\"desk\": {\"grade\": \"none\"}} }");
    fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(4));
    assets.reloadChanged();
    assets.finishAll();
    director.update(0.1f);
    CHECK(director.manifest().shots.count("window") == 1);
    fs::remove_all(dir);
}
