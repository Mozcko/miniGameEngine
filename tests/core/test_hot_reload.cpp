#include <doctest/doctest.h>

#include <mge/core/AssetManager.h>
#include <mge/core/dialogue/DialogueAsset.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/serial/Reflection.h>
#include <mge/core/serial/SceneInstance.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

using namespace mge;

namespace {
    namespace fs = std::filesystem;

    struct Health {
        int current = 10;
        Entity target = kNullEntity;
    };

    struct TempDir {
        fs::path path;
        TempDir() {
            path =
                fs::temp_directory_path() /
                ("mge_reload_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
            fs::create_directories(path);
        }
        ~TempDir() {
            std::error_code error;
            fs::remove_all(path, error);
        }
        fs::path write(const std::string& name, const std::string& text, int laterSeconds = 0) const {
            const fs::path file = path / name;
            std::ofstream(file, std::ios::binary) << text;
            if (laterSeconds)
                fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(laterSeconds));
            return file;
        }
    };

    json::Value parseJson(const char* text) {
        json::ParseResult parsed = json::parse(text);
        REQUIRE(parsed);
        return std::move(*parsed.value);
    }

    Reflection makeReflection() {
        Reflection reflection;
        registerCoreComponents(reflection);
        MGE_REFLECT(reflection, Health, current, target);
        return reflection;
    }
} // namespace

TEST_CASE("SceneInstance: reload updates, adds and removes by file id, leaves game entities alone (#362)") {
    Registry registry;
    const Reflection reflection = makeReflection();
    SceneInstance scene;
    SceneLoadResult first = scene.load(registry, reflection, parseJson(R"({"format":"mge-scene","entities":[
        {"id": 1, "components": {"Transform": {"position": [1, 2, 3]}, "Health": {"current": 5, "target": 2}}},
        {"id": 2, "components": {"Health": {"current": 7}}},
        {"id": 3, "components": {"Health": {"current": 9}}}]})"));
    REQUIRE(first);
    REQUIRE(first.entities.size() == 3);
    const Entity one = scene.entity(1), two = scene.entity(2), three = scene.entity(3);
    CHECK(registry.get<Health>(one).target == two);
    const Entity player = registry.create(); // Created by the game at run time
    registry.add<Health>(player).current = 100;
    registry.get<Health>(two).current = 3; // Changed by the game (overwritten only if the file sets it)

    // Edited: 1 changes, 2 keeps its fields, 3 is gone, 4 is new and points at 1
    SceneLoadResult second = scene.load(registry, reflection, parseJson(R"({"format":"mge-scene","entities":[
        {"id": 1, "components": {"Transform": {"position": [4, 5, 6]}, "Health": {"current": 6, "target": 4}}},
        {"id": 2, "components": {}},
        {"id": 4, "components": {"Health": {"current": 1, "target": 1}}}]})"));
    REQUIRE(second);
    CHECK(scene.entity(1) == one); // Same entities: references from game code stay valid
    CHECK(scene.entity(2) == two);
    CHECK(registry.get<Transform>(one).position == glm::vec3(4, 5, 6));
    CHECK(registry.get<Health>(one).current == 6);
    CHECK(registry.get<Health>(two).current == 3);
    CHECK_FALSE(registry.valid(three));
    CHECK(scene.entity(3) == kNullEntity);
    const Entity four = scene.entity(4);
    REQUIRE(registry.valid(four));
    CHECK(registry.get<Health>(one).target == four);
    CHECK(registry.get<Health>(four).target == one);
    CHECK(registry.valid(player));
    CHECK(registry.get<Health>(player).current == 100);
    CHECK(scene.entities().size() == 3);

    // An entity of the scene destroyed by the game comes back on the next load
    registry.destroy(two);
    SceneLoadResult third = scene.load(registry, reflection, parseJson(R"({"entities":[{"id": 2}]})"));
    REQUIRE(third);
    CHECK(registry.valid(scene.entity(2)));
    CHECK_FALSE(registry.valid(one));

    // Not a scene: nothing changes
    CHECK_FALSE(scene.load(registry, reflection, parseJson("[1, 2]")));
    CHECK(registry.valid(scene.entity(2)));
    scene.clear(registry);
    CHECK(scene.entities().empty());
    CHECK(registry.valid(player));
}

TEST_CASE("LiveScene: the asset manager's hot reload re-applies an edited scene file (#362)") {
    TempDir dir;
    const fs::path file = dir.write("level.scene.json",
                                    R"({"entities":[{"id": 1, "components": {"Health": {"current": 1}}}]})");
    AssetManager assets;
    registerSceneAssetLoader(assets);
    Registry registry;
    const Reflection reflection = makeReflection();
    LiveScene level(assets.loadNow<SceneAsset>(file));
    REQUIRE(level.update(registry, reflection));
    CHECK_FALSE(level.update(registry, reflection)); // Unchanged
    const Entity e = level.instance().entity(1);
    CHECK(registry.get<Health>(e).current == 1);

    dir.write("level.scene.json",
              R"({"entities":[{"id": 1, "components": {"Health": {"current": 2}}}, {"id": 2}]})", 2);
    CHECK(assets.reloadChanged() == 1);
    assets.finishAll();
    REQUIRE(level.update(registry, reflection));
    CHECK(level.instance().entity(1) == e);
    CHECK(registry.get<Health>(e).current == 2);
    CHECK(level.instance().entities().size() == 2);

    // Broken JSON: the reload fails and the scene stays as it was
    dir.write("level.scene.json", R"({"entities":[ oops)", 4);
    CHECK(assets.reloadChanged() == 1);
    assets.finishAll();
    CHECK_FALSE(level.update(registry, reflection));
    CHECK(registry.get<Health>(e).current == 2);
}

namespace {
    const char* kScriptV1 = R"(title: Start
---
<<declare $gold = 5>>
Guard: Halt!
Guard: Who goes there?
-> A friend
    <<set $gold to $gold + 1>>
    <<jump Gate>>
===
title: Gate
---
Guard: Pass.
===
)";
    const char* kScriptV2 = R"(title: Start
---
<<declare $gold = 5>>
<<declare $mood = "grumpy">>
Guard: HALT, traveller!
Guard: State your business.
===
)";
    const char* kScriptV3 = R"(title: Start
---
Guard: Different node only.
===
)";
} // namespace

TEST_CASE("DialogueRunner::reload keeps variables and visits and restarts the node (#362)") {
    DialogueProgram v1;
    REQUIRE(v1.parse(kScriptV1));
    DialogueRunner runner(v1);
    REQUIRE(runner.start("Start"));
    REQUIRE(runner.advance() == DialogueRunner::Step::Line);
    REQUIRE(runner.advance() == DialogueRunner::Step::Line);
    CHECK(runner.line().text == "Who goes there?");
    runner.set("gold", 42.0);

    DialogueProgram v2;
    REQUIRE(v2.parse(kScriptV2));
    CHECK(runner.reload(v2) == DialogueRunner::Step::Line);
    CHECK(runner.line().text == "HALT, traveller!");  // Restarted at the node's first line
    CHECK(runner.get("gold").asNumber() == 42.0);     // Kept
    CHECK(runner.get("mood").toString() == "grumpy"); // New declaration added
    CHECK(runner.visitCount("Start") == 1);           // Not a new visit
    CHECK(runner.advance() == DialogueRunner::Step::Line);
    CHECK(runner.line().text == "State your business.");

    // While on options: reload drops them and replays the node
    DialogueRunner chooser(v1);
    REQUIRE(chooser.start("Start"));
    while (chooser.advance() == DialogueRunner::Step::Line) {}
    REQUIRE(chooser.step() == DialogueRunner::Step::Options);
    CHECK(chooser.reload(v1) == DialogueRunner::Step::Line);
    CHECK(chooser.line().text == "Halt!");

    // The current node is gone: the conversation ends
    DialogueRunner gate(v1);
    REQUIRE(gate.start("Gate"));
    REQUIRE(gate.advance() == DialogueRunner::Step::Line);
    DialogueProgram v3;
    REQUIRE(v3.parse(kScriptV3));
    CHECK(gate.reload(v3) == DialogueRunner::Step::End);
    CHECK_FALSE(gate.running());
    CHECK(gate.start("Start"));

    // Not running: only switches program
    DialogueRunner idle(v1);
    CHECK(idle.reload(v2) == DialogueRunner::Step::End);
    REQUIRE(idle.start("Start"));
    CHECK(idle.advance() == DialogueRunner::Step::Line);
    CHECK(idle.line().text == "HALT, traveller!");
}

TEST_CASE("DialogueAsset: an edited script reloads, a broken one keeps the old program (#362)") {
    TempDir dir;
    const fs::path file = dir.write("guard.yarn", kScriptV1);
    AssetManager assets;
    registerDialogueAssetLoader(assets);
    Handle<DialogueAsset> script = assets.loadNow<DialogueAsset>(file);
    REQUIRE(script.ready());
    DialogueRunner runner(script->program);
    std::uint32_t seen = script.version();
    REQUIRE(runner.start("Start"));
    REQUIRE(runner.advance() == DialogueRunner::Step::Line);

    dir.write("guard.yarn", kScriptV2, 2);
    CHECK(assets.reloadChanged() == 1);
    assets.finishAll();
    REQUIRE(script.version() != seen);
    seen = script.version();
    CHECK(runner.reload(script->program) == DialogueRunner::Step::Line);
    CHECK(runner.line().text == "HALT, traveller!");

    dir.write("guard.yarn", "title: Start\n---\n<<if $x>>\nunterminated\n===\n", 4);
    CHECK(assets.reloadChanged() == 1);
    assets.finishAll();
    CHECK(script.version() == seen); // Syntax error: old program kept
    CHECK(script->program.hasNode("Start"));
}
