#include <doctest/doctest.h>

#include "Validate.h"

#include <mge/core/AssetPack.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/serial/Reflection.h>
#include <mge/core/serial/Scene.h>
#include <mge/gameplay/AbilityData.h>
#include <mge/gameplay/ItemData.h>
#include <mge/gameplay/QuestData.h>
#include <mge/narrative/Cutscene.h>
#include <mge/narrative/ShotDirector.h>
#include <mge/physics/PhysicsReflection.h>
#include <mge/physics/RigidBody.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace mge::cli;
namespace fs = std::filesystem;

namespace {
    const fs::path kFixtures = MGE_CLI_VALIDATE_DIR;
    const fs::path kSchemaFile = fs::path(MGE_SOURCE_DIR) / "docs" / "schemas" / "scene.schema.json";

    std::string readFile(const fs::path& file) {
        std::ifstream in(file, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    }

    bool updateGolden() {
        const char* env = std::getenv("MGE_UPDATE_GOLDEN");
        return env && std::string(env) == "1";
    }

    // The fixture's diagnostics as JSON lines, with the file name only (stable across machines)
    std::string run(const std::string& name, const ValidateOptions& options = {}) {
        const std::string text = readFile(kFixtures / name);
        std::vector<Diagnostic> diagnostics;
        switch (detectFileKind(name, text)) {
        case FileKind::Scene: diagnostics = validateSceneText(text, name, options); break;
        case FileKind::Dialogue: diagnostics = validateDialogueText(text, name); break;
        case FileKind::Localization: diagnostics = validateLocalizationText(text, name); break;
        default: FAIL("unexpected kind for " << name);
        }
        std::string out;
        for (const Diagnostic& d : diagnostics) out += diagnosticJson(d) + "\n";
        return out;
    }

    void checkGolden(const std::string& name) {
        CAPTURE(name);
        const std::string actual = run(name);
        const fs::path golden = kFixtures / (name + ".expected.jsonl");
        if (updateGolden()) {
            std::ofstream(golden, std::ios::binary) << actual;
            return;
        }
        std::string expected = readFile(golden);
        expected.erase(std::remove(expected.begin(), expected.end(), '\r'), expected.end()); // CRLF checkouts
        CHECK(actual == expected);
    }
} // namespace

TEST_CASE("validate: a typo in a component name is exactly one error with its JSON pointer (#359)") {
    const std::vector<Diagnostic> d =
        validateSceneText(readFile(kFixtures / "typo.scene.json"), "typo.scene.json");
    REQUIRE(d.size() == 1);
    CHECK(d[0].severity == "error");
    CHECK(d[0].code == "scene.unknown-component");
    CHECK(d[0].path == "/entities/0/components/Transfrom");
    CHECK(d[0].line == 5);
    CHECK(d[0].column == 30);
    CHECK(d[0].message.find("did you mean \"Transform\"") != std::string::npos);
}

TEST_CASE("validate: fixtures match their golden JSON lines (#359)") {
    for (const char* name :
         {"valid.scene.json", "typo.scene.json", "broken.scene.json", "broken.syntax.scene.json",
          "valid.yarn", "broken.yarn", "valid.csv", "broken.csv"})
        checkGolden(name);
    CHECK(run("valid.scene.json").empty());
    CHECK(run("valid.yarn").empty());
    CHECK(run("valid.csv").empty());
}

TEST_CASE("validate: game components, --strict and --component (#359)") {
    const std::string scene = R"({"entities": [{"id": 0, "components": {"Health": {"hp": 3}}}]})";
    std::vector<Diagnostic> d = validateSceneText(scene, "x.scene.json");
    REQUIRE(d.size() == 1);
    CHECK(d[0].severity == "warning"); // Not close to any engine component: probably the game's
    ValidateOptions strict;
    strict.strict = true;
    d = validateSceneText(scene, "x.scene.json", strict);
    REQUIRE(d.size() == 1);
    CHECK(d[0].severity == "error");
    ValidateOptions declared;
    declared.extraComponents = {"Health"};
    CHECK(validateSceneText(scene, "x.scene.json", declared).empty());
    // A near miss of a declared game component is an error too
    d = validateSceneText(R"({"entities": [{"id": 0, "components": {"Helth": {}}}]})", "x.scene.json",
                          declared);
    REQUIRE(d.size() == 1);
    CHECK(d[0].severity == "error");
    CHECK(d[0].message.find("\"Health\"") != std::string::npos);
}

TEST_CASE("validate: every scene the engine writes passes (#359)") {
    mge::Registry registry;
    const mge::Entity root = registry.create();
    registry.add<mge::Transform>(root).position = {1, 2, 3};
    registry.add<mge::Camera>(root);
    const mge::Entity child = registry.create();
    registry.add<mge::Transform>(child);
    registry.add<mge::Parent>(child).entity = root;
    registry.add<mge::RigidBody>(child);
    mge::Reflection withPhysics;
    mge::registerCoreComponents(withPhysics);
    mge::registerPhysicsComponents(withPhysics);
    const std::string text = mge::json::write(mge::saveScene(registry, withPhysics), 2);
    const std::vector<Diagnostic> d = validateSceneText(text, "saved.scene.json");
    for (const Diagnostic& diagnostic : d) MESSAGE(diagnosticText(diagnostic));
    CHECK(d.empty());
}

TEST_CASE("validate: docs/schemas/scene.schema.json is the generated schema (#359)") {
    const std::string generated = mge::json::write(sceneSchema(validationReflection()), 2) + "\n";
    if (updateGolden()) {
        fs::create_directories(kSchemaFile.parent_path());
        std::ofstream(kSchemaFile, std::ios::binary) << generated;
        return;
    }
    CHECK_MESSAGE(generated == readFile(kSchemaFile),
                  "regenerate with MGE_UPDATE_GOLDEN=1 or `mge validate --print-schema scene`");
}

TEST_CASE("validate: schema subset keywords (#359)") {
    const mge::json::ParseResult schema = mge::json::parse(R"({
        "type": "object", "required": ["n"],
        "properties": {
            "n": {"type": "integer", "minimum": 0, "maximum": 10},
            "kind": {"enum": ["a", "b"]},
            "v": {"type": "array", "prefixItems": [{"type": "string"}], "items": {"type": "number"}, "maxItems": 3},
            "r": {"$ref": "#/$defs/thing"},
            "u": {"anyOf": [{"type": "string"}, {"type": "number"}]}
        },
        "additionalProperties": false,
        "$defs": {"thing": {"type": "object", "properties": {"x": {"const": 1}}}}
    })");
    REQUIRE(schema);
    auto check = [&](const char* text) {
        const mge::json::ParseResult value = mge::json::parse(text);
        REQUIRE(value);
        std::vector<Diagnostic> out;
        validateSchema(*schema.value, *value.value, out);
        std::string codes;
        for (const Diagnostic& d : out) codes += d.code + "@" + d.path + " ";
        return codes;
    };
    CHECK(check(R"({"n": 3, "kind": "a", "v": ["s", 1, 2], "r": {"x": 1}, "u": 4})") == "");
    CHECK(check(R"({"n": 3.5})") == "schema.type@/n ");
    CHECK(check(R"({"n": 11, "kind": "c"})") == "schema.enum@/kind schema.maximum@/n ");
    CHECK(check(R"({"kind": "a"})") == "schema.required@ ");
    CHECK(check(R"({"n": 1, "v": [1, 2, 3, 4]})") == "schema.maxItems@/v schema.type@/v/0 ");
    CHECK(check(R"({"n": 1, "r": {"x": 2}, "u": true, "zz": 0})") ==
          "schema.const@/r/x schema.anyOf@/u schema.additionalProperties@/zz ");
}

TEST_CASE("validate: locateJson points at keys and array items (#359)") {
    const auto at = locateJson("{\n  \"a\": [1,\n    {\"b/c\": 2}]\n}");
    CHECK(at.at("") == std::make_pair(1, 1));
    CHECK(at.at("/a") == std::make_pair(2, 3));
    CHECK(at.at("/a/0") == std::make_pair(2, 9));
    CHECK(at.at("/a/1") == std::make_pair(3, 5));
    CHECK(at.at("/a/1/b~1c") == std::make_pair(3, 6));
}

TEST_CASE("validate: asset packs open and every entry reads (#359)") {
    const fs::path dir =
        fs::temp_directory_path() /
        ("mge_validate_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir / "src");
    std::ofstream(dir / "src" / "a.txt", std::ios::binary) << "hello";
    std::ofstream(dir / "src" / "b.txt", std::ios::binary) << "world";
    const fs::path pack = dir / "assets.pak";
    REQUIRE(mge::writeAssetPack(dir / "src", pack));
    CHECK(validateFile(pack).empty());

    std::ofstream(dir / "junk.pak", std::ios::binary) << "not a pack";
    const std::vector<Diagnostic> d = validateFile(dir / "junk.pak");
    REQUIRE(d.size() == 1);
    CHECK(d[0].code == "pack.invalid");
    std::error_code error;
    fs::remove_all(dir, error);
}

TEST_CASE("validate: chapter continuity and #line:id parity across files (#415)") {
    const fs::path dir = fs::temp_directory_path() / "mge_validate_chapters";
    fs::create_directories(dir);
    auto write = [&](const char* name, const std::string& text) {
        std::ofstream(dir / name, std::ios::binary | std::ios::trunc) << text;
        return dir / name;
    };
    const fs::path ch1 =
        write("ch1.chapter.json", R"({"format": "mge-chapter", "chapterId": "ch1", "order": 1,
        "exitProvides": ["met_rivas"]})");
    const fs::path ch2 =
        write("ch2.chapter.json", R"({"format": "mge-chapter", "chapterId": "ch2", "order": 2,
        "entryRequires": ["met_rivas", "knows_address"]})");
    const fs::path broken = write("bad.chapter.json", R"({"format": "mge-chapter", "entryRequires": "x"})");
    const fs::path yarn =
        write("ch1.yarn", "title: Start\n---\nDavid: Rain again. #line:a1\nRivas: Late. #line:a2\n"
                          "-> Ask about the ticket #line:a3\n    David: Later.\n===\n");
    const fs::path csv =
        write("strings.csv", "key,en,es\na1,Rain again.,Otra vez lluvia.\na3,Ask,Preguntar\n");
    const fs::path vo =
        write("ch1.vo.json", R"({"format": "mge-vo", "lines": {"a1": "vo/a1.ogg", "a2": "vo/a2.ogg",
        "a3": ""}})");

    CHECK(detectFileKind(ch1, "{}") == FileKind::Chapter);
    CHECK(detectFileKind(vo, "{}") == FileKind::VoManifest);
    CHECK(validateFile(ch1).empty());
    const std::vector<Diagnostic> bad = validateFile(broken);
    REQUIRE(bad.size() == 2); // Missing id, entryRequires not an array
    CHECK(bad[0].code == "chapter.invalid");
    const std::vector<Diagnostic> voErrors = validateFile(vo);
    REQUIRE(voErrors.size() == 1);
    CHECK(voErrors[0].path == "/lines/a3");

    const std::vector<Diagnostic> across = validateAcrossFiles({ch2, ch1, yarn, csv, vo});
    for (const Diagnostic& d : across) MESSAGE(diagnosticText(d));
    REQUIRE(across.size() == 2);
    CHECK(across[0].code == "chapter.continuity");
    CHECK(across[0].file == ch2.string());
    CHECK(across[0].message.find("knows_address") != std::string::npos);
    CHECK(across[1].code == "lines.missing-key"); // a2 isn't in strings.csv
    CHECK(across[1].file == yarn.string());
    CHECK(across[1].line == 4);
    CHECK(across[1].message.find("#line:a2") != std::string::npos);
    fs::remove_all(dir);
}

TEST_CASE("validate: choices of the scripts, the chapters and the players (#549)") {
    const fs::path dir = fs::temp_directory_path() / "mge_validate_choices";
    fs::create_directories(dir);
    auto write = [&](const char* name, const std::string& text) {
        std::ofstream(dir / name, std::ios::binary | std::ios::trunc) << text;
        return dir / name;
    };
    const fs::path yarn = write("ch1.yarn", "title: Start\n---\n<<choice tell_ana truth>>\n"
                                            "<<choice tell_ana silence>>\n<<choice ticket {$who}>>\n"
                                            "    <<choice door open>>\n// <<choice old one>>\n===\n");
    const fs::path chapter = write(
        "ch1.chapter.json", R"({"format": "mge-chapter", "chapterId": "ch1", "choices": [{"id": "tell_ana",
        "options": [{"id": "truth"}, {"id": "lie"}]}]})");
    CHECK(validateFile(chapter).empty());
    const std::vector<Diagnostic> across = validateAcrossFiles({yarn, chapter});
    REQUIRE(across.size() == 2);
    CHECK(across[0].code == "choices.unknown");
    CHECK(across[0].line == 4);
    CHECK(across[0].message.find("silence") != std::string::npos);
    CHECK(across[1].line == 6);
    CHECK(validateAcrossFiles({yarn}).empty()); // Without chapters nothing is known

    const fs::path stats =
        write("all.json", R"({"format": "mge-choice-stats", "choices": {"a": {"x": -1}}})");
    CHECK(detectFileKind(stats, R"("mge-choice-stats")") == FileKind::ChoiceStats);
    const std::vector<Diagnostic> bad = validateFile(stats);
    REQUIRE(bad.size() == 1);
    CHECK(bad[0].code == "choices.invalid");
    CHECK(bad[0].path == "/choices/a/x");
    fs::remove_all(dir);
}

TEST_CASE("validate: visemes (#542)") {
    CHECK(detectFileKind("vo/ana_1.visemes.json", "{}") == FileKind::Visemes);
    CHECK(detectFileKind("x.json", R"({"format": "mge-visemes"})") == FileKind::Visemes);
    CHECK(validateVisemesText(R"({"format": "mge-visemes", "duration": 1, "visemes": [[0, "aa"]]})", "a")
              .empty());
    const std::vector<Diagnostic> d =
        validateVisemesText(R"({"format": "mge-visemes", "visemes": [[0, "ooh"]]})", "a.visemes.json");
    REQUIRE(d.size() == 1);
    CHECK(d[0].code == "visemes.invalid");
    CHECK(d[0].message.find("ooh") != std::string::npos);
}

TEST_CASE("validate: faces (#543)") {
    CHECK(detectFileKind("ana.face.json", "{}") == FileKind::Face);
    CHECK(detectFileKind("x.json", R"({"format": "mge-face"})") == FileKind::Face);
    CHECK(validateFaceText(R"({"format": "mge-face", "visemes": "arkit"})", "ana.face.json").empty());
    const std::vector<Diagnostic> d =
        validateFaceText(R"({"format": "mge-face", "blinks": ["a"]})", "ana.face.json");
    REQUIRE(d.size() == 1);
    CHECK(d[0].code == "face.invalid");
    CHECK(d[0].message == "/blinks: unknown member");
}

TEST_CASE("validate: gestures (#544)") {
    CHECK(detectFileKind("ana.gestures.json", "{}") == FileKind::Gestures);
    CHECK(detectFileKind("x.json", R"({"format": "mge-gestures"})") == FileKind::Gestures);
    CHECK(validateGesturesText(R"({"format": "mge-gestures", "gestures": {"wave": {"clip": "wave"}}})", "a")
              .empty());
    const std::vector<Diagnostic> d =
        validateGesturesText(R"({"format": "mge-gestures", "gestures": {"wave": {}}})", "a.gestures.json");
    REQUIRE(d.size() == 1);
    CHECK(d[0].code == "gestures.invalid");
    CHECK(d[0].message == "/gestures/wave: it needs a \"clip\" or \"turns\"");
}

TEST_CASE("validate: cutscenes (#541)") {
    const fs::path schemaFile = fs::path(MGE_SOURCE_DIR) / "docs" / "schemas" / "cutscene.schema.json";
    const std::string generated = mge::json::write(mge::narrative::cutsceneSchema(), 2) + "\n";
    if (updateGolden())
        std::ofstream(schemaFile, std::ios::binary) << generated;
    else
        CHECK_MESSAGE(generated == readFile(schemaFile),
                      "regenerate with MGE_UPDATE_GOLDEN=1 or `mge validate --print-schema cutscene`");
    CHECK(detectFileKind("intro.cutscene.json", "{}") == FileKind::Cutscene);
    CHECK(detectFileKind("x.json", R"({"format": "mge-cutscene"})") == FileKind::Cutscene);

    CHECK(validateCutsceneText(R"({"format": "mge-cutscene", "shots": {"a": {"fov": 40}}, "tracks": [
        {"type": "camera", "keys": [{"time": 0, "shot": "a", "ease": "outSine"}, {"time": 2, "shot": {"fov": 30}}]},
        {"type": "event", "cues": [{"time": 1, "name": "bang", "args": [1, "x"]}]}]})",
                               "a.cutscene.json")
              .empty());
    // By the schema
    std::vector<Diagnostic> d = validateCutsceneText(
        R"({"format": "mge-cutscene", "tracks": [{"type": "dance", "cues": [{"id": "x"}]}]})",
        "a.cutscene.json");
    REQUIRE(d.size() == 2);
    CHECK(d[0].path == "/tracks/0/cues/0");
    CHECK(d[1].path == "/tracks/0/type");
    // And what it can't say
    d = validateCutsceneText(R"({"format": "mge-cutscene", "shots": "no-such.shots.json", "tracks": [
        {"type": "sound", "cues": [{"time": 0, "text": "x"}]}]})",
                             "a.cutscene.json");
    REQUIRE(d.size() == 3);
    CHECK(d[0].path == "/shots");
    CHECK(d[1].code == "cutscene.invalid");
    CHECK(d[1].path == "/tracks/0/cues/0");
    CHECK(d[2].path == "/tracks/0/cues/0/text");
}

TEST_CASE("validate: shot manifests – schema file, detection and reference errors (#413)") {
    const fs::path schemaFile = fs::path(MGE_SOURCE_DIR) / "docs" / "schemas" / "shots.schema.json";
    const std::string generated = mge::json::write(mge::narrative::shotManifestSchema(), 2) + "\n";
    if (updateGolden()) {
        std::ofstream(schemaFile, std::ios::binary) << generated;
    } else {
        CHECK_MESSAGE(generated == readFile(schemaFile),
                      "regenerate with MGE_UPDATE_GOLDEN=1 or `mge validate --print-schema shots`");
    }
    CHECK(detectFileKind("office.shots.json", "{}") == FileKind::Shots);
    CHECK(detectFileKind("x.json", R"({"format": "mge-shots"})") == FileKind::Shots);

    const std::string good = R"({"format": "mge-shots", "grades": {"noir": {"saturation": 0}},
        "shots": {"desk": {"position": [0, 1, 2], "fov": 40, "ease": "inOutSine", "grade": "noir"}},
        "timelines": {"intro": [["cut", "desk"], ["wait", 1.5], ["sfx", "rain"]]}})";
    std::vector<Diagnostic> d = validateShotsText(good, "office.shots.json");
    for (const Diagnostic& diagnostic : d) MESSAGE(diagnosticText(diagnostic));
    CHECK(d.empty());

    d = validateShotsText(R"({"format": "mge-shots", "shots": {"desk": {"fov": "wide", "zoom": 2}}})",
                          "a.shots.json");
    REQUIRE(d.size() == 2);
    CHECK(d[0].path == "/shots/desk/fov");
    CHECK(d[1].code == "schema.additionalProperties");

    d = validateShotsText(R"({"format": "mge-shots", "shots": {"desk": {"grade": "noir"}},
        "timelines": {"intro": [["shot", "window"]]}})",
                          "b.shots.json");
    REQUIRE(d.size() == 2);
    CHECK(d[0].code == "shots.reference");
    CHECK(d[0].path == "/shots/desk/grade");
    CHECK(d[1].path == "/timelines/intro/0");
}

TEST_CASE("validate: abilities – schema file, detection and errors (#514)") {
    const fs::path schemaFile = fs::path(MGE_SOURCE_DIR) / "docs" / "schemas" / "abilities.schema.json";
    const std::string generated = mge::json::write(mge::abilitySchema(), 2) + "\n";
    if (updateGolden()) {
        std::ofstream(schemaFile, std::ios::binary) << generated;
    } else {
        CHECK_MESSAGE(generated == readFile(schemaFile),
                      "regenerate with MGE_UPDATE_GOLDEN=1 or `mge validate --print-schema abilities`");
    }
    CHECK(detectFileKind("spells.abilities.json", "{}") == FileKind::Abilities);
    CHECK(detectFileKind("x.json", R"({"format": "mge-abilities"})") == FileKind::Abilities);
    const auto check = [](const std::string& text) {
        return validateGameplayText(text, "a.abilities.json", FileKind::Abilities);
    };

    CHECK(check(R"({"$schema": "abilities.schema.json", "format": "mge-abilities", "version": 1,
        "effects": {"burning": {"duration": 4, "period": 1, "tags": ["hot"], "stacking": "stack",
                                "maxStacks": 3, "changes": [{"attribute": "health", "by": -5}],
                                "modifiers": [{"attribute": "speed", "op": "percent", "value": -0.5}]}},
        "abilities": {"fireball": {"costs": {"mana": 20}, "cooldown": 3, "charges": 2, "castTime": 0.5,
                                   "blockedBy": ["stunned"], "effects": ["burning"]}}})")
              .empty());

    // The schema, with the place in the file
    std::vector<Diagnostic> d = check("{\"format\": \"mge-abilities\",\n"
                                      " \"effects\": {\"burning\": {\"duration\": \"long\",\n"
                                      "                         \"perod\": 1}}}");
    REQUIRE(d.size() == 2);
    CHECK(d[0].path == "/effects/burning/duration");
    CHECK(d[0].line == 2);
    CHECK(d[1].code == "schema.additionalProperties");
    CHECK(d[1].line == 3);

    // What only the engine knows
    d = check("{\"format\": \"mge-abilities\",\n \"abilities\": {\"fireball\": {\n"
              "  \"effects\": [\"burning\"]}}}");
    REQUIRE(d.size() == 1);
    CHECK(d[0].code == "abilities.invalid");
    CHECK(d[0].path == "/abilities/fireball/effects/0");
    CHECK(d[0].line == 3);
    CHECK(check("{").at(0).code == "json.syntax");
}

TEST_CASE("validate: items – schema file, detection and errors (#515)") {
    const fs::path schemaFile = fs::path(MGE_SOURCE_DIR) / "docs" / "schemas" / "items.schema.json";
    const std::string generated = mge::json::write(mge::itemSchema(), 2) + "\n";
    if (updateGolden()) {
        std::ofstream(schemaFile, std::ios::binary) << generated;
    } else {
        CHECK_MESSAGE(generated == readFile(schemaFile),
                      "regenerate with MGE_UPDATE_GOLDEN=1 or `mge validate --print-schema items`");
    }
    CHECK(detectFileKind("game.items.json", "{}") == FileKind::Items);
    CHECK(detectFileKind("x.json", R"({"format": "mge-items"})") == FileKind::Items);
    const auto check = [](const std::string& text) {
        return validateGameplayText(text, "a.items.json", FileKind::Items);
    };
    CHECK(check(R"({"$schema": "items.schema.json", "format": "mge-items", "version": 1, "items": {
        "potion": {"title": "Potion", "description": "Heals", "tags": ["potion"], "maxStack": 5, "weight": 0.5,
                   "use": {"effects": ["mending"], "consumed": true}, "data": {"price": 3}},
        "sword": {"equip": {"modifiers": [{"attribute": "power", "value": 5}]}, "data": "anything"}}})")
              .empty());
    std::vector<Diagnostic> d = check("{\"format\": \"mge-items\", \"items\": {\n"
                                      " \"potion\": {\"maxStack\": 0.5},\n"
                                      " \"key\": {\"use\": {}}}}");
    REQUIRE(d.size() >= 2);
    CHECK(d[0].line == 3);
    CHECK(d.back().line == 2);
    d = check("{\"format\": \"mge-items\", \"items\": {\n"
              " \"ring\": {\"maxStack\": 2,\n \"equip\": {}}}}");
    REQUIRE(d.size() == 1);
    CHECK(d[0].code == "items.invalid");
    CHECK(d[0].path == "/items/ring/equip");
    CHECK(d[0].line == 3);
}

TEST_CASE("validate: quests – schema file, detection and errors (#516)") {
    const fs::path schemaFile = fs::path(MGE_SOURCE_DIR) / "docs" / "schemas" / "quests.schema.json";
    const std::string generated = mge::json::write(mge::questSchema(), 2) + "\n";
    if (updateGolden()) {
        std::ofstream(schemaFile, std::ios::binary) << generated;
    } else {
        CHECK_MESSAGE(generated == readFile(schemaFile),
                      "regenerate with MGE_UPDATE_GOLDEN=1 or `mge validate --print-schema quests`");
    }
    CHECK(detectFileKind("game.quests.json", "{}") == FileKind::Quests);
    CHECK(detectFileKind("x.json", R"({"format": "mge-quests"})") == FileKind::Quests);
    const auto check = [](const std::string& text) {
        return validateGameplayText(text, "a.quests.json", FileKind::Quests);
    };
    // Every member that there is
    CHECK(check(R"({"$schema": "quests.schema.json", "format": "mge-quests", "version": 1, "quests": {
        "wolves": {"title": "Wolves", "description": "They took three sheep", "after": ["sheep"],
                   "when": [{"variable": "level", "atLeast": 3}], "automatic": true,
                   "failWhen": [{"variable": "war"}], "data": {"gold": 50}, "objectives": [
            {"name": "hunt", "title": "Kill the wolves", "description": "In the forest", "optional": false,
             "count": {"event": "killed", "of": "wolf", "times": 3}, "when": [{"variable": "$a", "is": "b"}],
             "failCount": {"event": "missed"}, "failWhen": [{"variable": "x", "isNot": 0},
             {"variable": "y", "atMost": -1}], "timeLimit": 60.5, "data": 1},
            {"name": "trap", "cancels": ["hunt"]},
            {"name": "reward", "after": ["hunt", "trap"], "any": true},
            {"name": "revenge", "afterFailed": ["hunt"]}]}}})")
              .empty());
    std::vector<Diagnostic> d = check("{\"format\": \"mge-quests\", \"quests\": {\n"
                                      " \"a\": {\"objectives\": [{\"title\": \"?\"}]},\n"
                                      " \"b\": {}}}");
    REQUIRE(d.size() >= 2);
    CHECK(d[0].line == 2);
    CHECK(d.back().line == 3);
    d = check("{\"format\": \"mge-quests\", \"quests\": {\n"
              " \"a\": {\"objectives\": [{\"name\": \"o\"},\n {\"name\": \"p\", \"after\": [\"q\"]}]}}}");
    REQUIRE(d.size() == 1);
    CHECK(d[0].code == "quests.invalid");
    CHECK(d[0].path == "/quests/a/objectives/1/after/0");
    CHECK(d[0].line == 3);
}
