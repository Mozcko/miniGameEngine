// Serialization (#208): reflection, scenes with entity references, prefabs, binary encoding, save files
#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/serial/Reflection.h>
#include <mge/core/serial/SaveFile.h>
#include <mge/core/serial/Scene.h>

#include <glm/gtc/quaternion.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <vector>

using namespace mge;

namespace {
    enum class Faction : std::uint8_t {
        Neutral,
        Player,
        Enemy
    };

    // A game component using every supported field type
    struct Everything {
        bool flag = false;
        int count = 0;
        std::uint32_t mask = 0;
        float speed = 0.0f;
        double precise = 0.0;
        Faction faction = Faction::Neutral;
        std::string name;
        glm::vec2 uv{0.0f};
        glm::vec4 tint{1.0f};
        glm::ivec3 cell{0};
        glm::quat facing{1.0f, 0.0f, 0.0f, 0.0f};
        Entity target;
        std::vector<int> inventory;
        std::vector<Entity> allies;

        bool operator==(const Everything& o) const {
            return flag == o.flag && count == o.count && mask == o.mask && speed == o.speed &&
                   precise == o.precise && faction == o.faction && name == o.name && uv == o.uv &&
                   tint == o.tint && cell == o.cell && facing == o.facing && inventory == o.inventory;
        }
    };

    struct Health {
        float current = 100.0f;
        float max = 100.0f;
    };

    Reflection makeReflection() {
        Reflection reflection;
        registerCoreComponents(reflection);
        MGE_REFLECT(reflection, Everything, flag, count, mask, speed, precise, faction, name, uv, tint, cell,
                    facing, target, inventory, allies);
        MGE_REFLECT(reflection, Health, current, max);
        return reflection;
    }

    std::filesystem::path tempFile(const char* name) {
        static std::atomic<int> counter{0};
        return std::filesystem::temp_directory_path() /
               (std::string("mge_save_") +
                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" +
                std::to_string(counter++) + "_" + name);
    }

    json::Value roundTripText(const json::Value& value) {
        const json::ParseResult parsed = json::parse(json::write(value, 2));
        REQUIRE(parsed);
        return *parsed.value;
    }
} // namespace

TEST_CASE("Serialization: every built-in and reflected component round-trips through JSON text") {
    const Reflection reflection = makeReflection();
    Registry source;
    const Entity root = source.create();
    const Entity child = source.create();
    const Entity other = source.create();
    Transform t;
    t.position = {1.5f, -2.0f, 3.25f};
    t.rotation = glm::angleAxis(0.7f, glm::normalize(glm::vec3(1, 2, 3)));
    t.scale = {2.0f, 1.0f, 0.5f};
    source.add<Transform>(root) = t; // Copies: references into a pool don't survive later adds
    source.add<Transform>(child).position = {0, 1, 0};
    source.add<Parent>(child).entity = root;
    Camera cam;
    cam.projection = ProjectionType::Orthographic;
    cam.fovY = 1.1f;
    cam.orthoHeight = 24.0f;
    cam.pixelSpace = true;
    cam.autoAspect = false;
    source.add<Camera>(other) = cam;
    const Everything e{true,
                       -42,
                       0xDEADBEEFu,
                       3.5f,
                       1.0 / 3.0,
                       Faction::Enemy,
                       "Orc \"chief\" ✓",
                       {0.25f, 0.75f},
                       {0.1f, 0.2f, 0.3f, 0.4f},
                       {-3, 7, 11},
                       glm::angleAxis(1.0f, glm::vec3(0, 1, 0)),
                       root,
                       {1, 2, 3},
                       {child, root}};
    source.add<Everything>(other) = e;
    source.add<Health>(root).current = 37.0f;

    const json::Value scene = roundTripText(saveScene(source, reflection));
    CHECK(scene["format"].asString() == "mge-scene");
    CHECK(scene["entities"].size() == 3);

    // Load into a registry whose indices are already used: references must be remapped
    Registry target;
    for (int i = 0; i < 5; ++i) target.create();
    const SceneLoadResult loaded = loadScene(target, reflection, scene);
    REQUIRE(loaded);
    CHECK(loaded.warnings.empty());
    REQUIRE(loaded.entities.size() == 3);
    const Entity newRoot = loaded.entities[0], newChild = loaded.entities[1], newOther = loaded.entities[2];
    CHECK(newRoot.index >= 5);

    const Transform& lt = target.get<Transform>(newRoot);
    CHECK(lt.position == t.position);
    CHECK(lt.rotation == t.rotation);
    CHECK(lt.scale == t.scale);
    CHECK(target.get<Parent>(newChild).entity == newRoot);
    const Camera& lc = target.get<Camera>(newOther);
    CHECK(lc.projection == ProjectionType::Orthographic);
    CHECK(lc.fovY == cam.fovY);
    CHECK(lc.orthoHeight == 24.0f);
    CHECK(lc.pixelSpace);
    CHECK_FALSE(lc.autoAspect);
    const Everything& le = target.get<Everything>(newOther);
    CHECK(le == e);
    CHECK(le.target == newRoot);
    CHECK(le.allies == std::vector<Entity>{newChild, newRoot});
    CHECK(target.get<Health>(newRoot).current == 37.0f);
    CHECK_FALSE(target.has<Health>(newChild));
}

TEST_CASE(
    "Serialization: references outside the saved set become null, unknown data is skipped with warnings") {
    const Reflection reflection = makeReflection();
    Registry registry;
    const Entity outside = registry.create();
    const Entity saved = registry.create();
    registry.add<Transform>(outside);
    registry.add<Transform>(saved);
    registry.add<Parent>(saved).entity = outside;
    SceneSaveOptions options;
    options.entities = {saved};
    const json::Value scene = saveScene(registry, reflection, options);
    CHECK(scene["entities"].size() == 1);
    Registry fresh;
    const SceneLoadResult loaded = loadScene(fresh, reflection, scene);
    REQUIRE(loaded.entities.size() == 1);
    CHECK(fresh.get<Parent>(loaded.entities[0]).entity.isNull());

    const json::ParseResult text = json::parse(R"({"entities": [{"id": 7, "components": {
        "Transform": {"position": [1, 2, 3], "scale": "big", "colour": "red"},
        "Wings": {"span": 3}}}]})");
    REQUIRE(text);
    Registry other;
    const SceneLoadResult partial = loadScene(other, reflection, *text.value);
    REQUIRE(partial);
    REQUIRE(partial.entities.size() == 1);
    CHECK(other.get<Transform>(partial.entities[0]).position == glm::vec3(1, 2, 3));
    CHECK(other.get<Transform>(partial.entities[0]).scale == glm::vec3(1.0f)); // Wrong type: default kept
    CHECK(partial.warnings.size() == 2); // Unknown "Wings", bad "scale" (unknown fields are silently ignored)

    CHECK_FALSE(loadScene(other, reflection, json::Value(3.0)));
    CHECK_FALSE(loadScene(other, reflection, json::Value(json::Value::Object{})));
}

TEST_CASE("Serialization: prefabs spawn entity trees with per-instance overrides") {
    const Reflection reflection = makeReflection();
    const json::ParseResult prefab = json::parse(R"({"entities": [
        {"id": 0, "components": {"Transform": {"position": [0, 0, 0]}, "Health": {"current": 50, "max": 50}}},
        {"id": 1, "components": {"Transform": {"position": [0, 2, 0]}, "Parent": {"entity": 0}}}]})");
    REQUIRE(prefab);
    const json::ParseResult overrides = json::parse(R"({
        "0": {"Transform": {"position": [10, 0, 5]}, "Health": {"max": 80}},
        "1": {"Everything": {"name": "lantern"}}})");
    REQUIRE(overrides);

    Registry registry;
    const SceneLoadResult a = instantiatePrefab(registry, reflection, *prefab.value);
    const SceneLoadResult b = instantiatePrefab(registry, reflection, *prefab.value, *overrides.value);
    REQUIRE(a.entities.size() == 2);
    REQUIRE(b.entities.size() == 2);
    CHECK(registry.get<Parent>(a.entities[1]).entity == a.entities[0]);
    CHECK(registry.get<Parent>(b.entities[1]).entity ==
          b.entities[0]); // Each instance points to its own root
    CHECK(registry.get<Transform>(a.entities[0]).position == glm::vec3(0.0f));
    CHECK(registry.get<Transform>(b.entities[0]).position == glm::vec3(10, 0, 5));
    CHECK(registry.get<Health>(b.entities[0]).current == 50.0f); // Fields not overridden are kept
    CHECK(registry.get<Health>(b.entities[0]).max == 80.0f);
    CHECK(registry.get<Everything>(b.entities[1]).name == "lantern"); // Added by the override
    CHECK_FALSE(registry.has<Everything>(a.entities[1]));
}

TEST_CASE("Serialization: binary encoding is lossless and rejects malformed input") {
    const json::ParseResult value = json::parse(
        R"({"a": [1, 2.5, -1e300, true, false, null, "x"], "nested": {"deep": [[[]]], "s": "héllo"}, "pi": 3.141592653589793})");
    REQUIRE(value);
    const std::vector<std::uint8_t> bytes = encodeBinary(*value.value);
    const std::optional<json::Value> back = decodeBinary(bytes.data(), bytes.size());
    REQUIRE(back);
    CHECK(*back == *value.value);
    // Every truncation and a trailing byte are rejected
    for (std::size_t n = 0; n < bytes.size(); ++n) CHECK_FALSE(decodeBinary(bytes.data(), n));
    std::vector<std::uint8_t> longer = bytes;
    longer.push_back(0);
    CHECK_FALSE(decodeBinary(longer.data(), longer.size()));
    // A huge declared array length doesn't allocate
    const std::uint8_t hostile[] = {5, 0xFF, 0xFF, 0xFF, 0x7F};
    CHECK_FALSE(decodeBinary(hostile, sizeof hostile));
    CHECK(crc32(reinterpret_cast<const std::uint8_t*>("123456789"), 9) == 0xCBF43926u);
}

TEST_CASE("Serialization: save files are versioned, migrated, atomic and checked") {
    const std::filesystem::path path = tempFile("slot1.sav");
    json::Value::Object state;
    state["gold"] = 120;
    state["name"] = "Ash";
    REQUIRE(writeSaveFile(path, json::Value(state), 1));
    CHECK_FALSE(std::filesystem::exists(path.string() + ".tmp"));

    // Same version: as written
    SaveReadResult same = readSaveFile(path, 1);
    REQUIRE(same);
    CHECK(same.fileVersion == 1);
    CHECK_FALSE(same.migrated);
    CHECK((*same.data)["gold"].asInt() == 120);

    // v1 → v3 through two migrations
    const std::vector<SaveMigration> migrations = {{1,
                                                    [](json::Value& v) {
                                                        v.object()["coins"] = v["gold"]; // Renamed field
                                                        v.object().erase("gold");
                                                        return true;
                                                    }},
                                                   {2, [](json::Value& v) {
                                                        v.object()["coins"] = v["coins"].asNumber() *
                                                                              10.0; // New currency scale
                                                        return true;
                                                    }}};
    SaveReadResult upgraded = readSaveFile(path, 3, migrations);
    REQUIRE_MESSAGE(upgraded, upgraded.error);
    CHECK(upgraded.migrated);
    CHECK(upgraded.fileVersion == 1);
    CHECK((*upgraded.data)["coins"].asInt() == 1200);
    CHECK_FALSE(upgraded.data->contains("gold"));

    // Errors: missing migration, failing migration, newer file, missing file
    CHECK_FALSE(readSaveFile(path, 3, {migrations[0]}));
    CHECK_FALSE(readSaveFile(path, 2, {{1, [](json::Value&) { return false; }}}));
    REQUIRE(writeSaveFile(path, json::Value(state), 5));
    const SaveReadResult newer = readSaveFile(path, 3, migrations);
    CHECK_FALSE(newer);
    CHECK(newer.error.find("newer") != std::string::npos);
    CHECK_FALSE(readSaveFile(tempFile("missing.sav"), 1));

    // Corruption: every flipped byte and every truncation is an error, never a crash
    REQUIRE(writeSaveFile(path, json::Value(state), 1));
    std::vector<char> bytes;
    {
        std::ifstream in(path, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        std::vector<char> damaged = bytes;
        damaged[i] = static_cast<char>(damaged[i] ^ 0x5A);
        std::ofstream(path, std::ios::binary | std::ios::trunc)
            .write(damaged.data(), std::streamsize(damaged.size()));
        const SaveReadResult r = readSaveFile(path, 1);
        // Flipping the version byte gives a valid file of another version (newer → error, older → no
        // migration)
        CHECK_FALSE(r);
    }
    for (std::size_t n = 0; n < bytes.size(); n += 3) {
        std::ofstream(path, std::ios::binary | std::ios::trunc).write(bytes.data(), std::streamsize(n));
        CHECK_FALSE(readSaveFile(path, 1));
    }
    std::filesystem::remove(path);
}

TEST_CASE("Serialization: a whole scene goes through a save file") {
    const Reflection reflection = makeReflection();
    Registry registry;
    const Entity a = registry.create();
    registry.add<Transform>(a).position = {4, 5, 6};
    registry.add<Health>(a).current = 12.0f;
    const std::filesystem::path path = tempFile("scene.sav");
    REQUIRE(writeSaveFile(path, saveScene(registry, reflection), 1));
    const SaveReadResult read = readSaveFile(path, 1);
    REQUIRE(read);
    Registry restored;
    const SceneLoadResult loaded = loadScene(restored, reflection, *read.data);
    REQUIRE(loaded.entities.size() == 1);
    CHECK(restored.get<Transform>(loaded.entities[0]).position == glm::vec3(4, 5, 6));
    CHECK(restored.get<Health>(loaded.entities[0]).current == 12.0f);
    std::filesystem::remove(path);
}

namespace {
    // A component laid out like a C struct (as a C game registers it through the C API)
    struct RawStats {
        float health;
        std::int32_t level;
        bool poisoned;
        glm::vec3 home;
        std::uint64_t target; // C API entity handle
        glm::quat facing;
    };
} // namespace

TEST_CASE("Reflection: runtime components round-trip through scenes by their raw field layout (#208)") {
    Reflection reflection;
    registerCoreComponents(reflection);
    reflection.reflectRuntime("Stats")
        .field("health", RuntimeFieldType::Float, offsetof(RawStats, health))
        .field("level", RuntimeFieldType::Int32, offsetof(RawStats, level));
    // Adding fields later keeps the earlier ones
    reflection.reflectRuntime("Stats")
        .field("poisoned", RuntimeFieldType::Bool, offsetof(RawStats, poisoned))
        .field("home", RuntimeFieldType::Vec3, offsetof(RawStats, home))
        .field("target", RuntimeFieldType::Entity, offsetof(RawStats, target))
        .field("facing", RuntimeFieldType::Quat, offsetof(RawStats, facing));
    REQUIRE(reflection.find("Stats") != nullptr);
    CHECK(reflection.find("Stats")->fields.size() == 6);
    CHECK(reflection.find("Stats")->runtime);

    Registry source;
    const ComponentTypeId stats =
        source.registerRuntimeComponent("Stats", sizeof(RawStats), alignof(RawStats));
    const Entity hero = source.create();
    const Entity foe = source.create();
    source.add<Transform>(foe).position = {3.0f, 0.0f, 1.0f};
    auto* raw = static_cast<RawStats*>(source.addRaw(hero, stats));
    raw->health = 42.5f;
    raw->level = 7;
    raw->poisoned = true;
    raw->home = {1.0f, 2.0f, 3.0f};
    raw->target = (std::uint64_t(foe.generation) << 32) | foe.index;
    raw->facing = glm::quat(0.5f, 0.5f, 0.5f, 0.5f);
    const json::Value scene = saveScene(source, reflection);
    CHECK(json::write(scene).find("\"Stats\"") != std::string::npos);

    // Another registry, with other entities created first so ids differ
    Registry target;
    target.create();
    target.create();
    const ComponentTypeId stats2 =
        target.registerRuntimeComponent("Stats", sizeof(RawStats), alignof(RawStats));
    SceneLoadResult loaded = loadScene(target, reflection, scene);
    REQUIRE(loaded);
    CHECK(loaded.warnings.empty());
    REQUIRE(loaded.entities.size() == 2);
    const auto* copy = static_cast<const RawStats*>(target.getRaw(loaded.entities[0], stats2));
    REQUIRE(copy != nullptr);
    CHECK(copy->health == 42.5f);
    CHECK(copy->level == 7);
    CHECK(copy->poisoned);
    CHECK(copy->home == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK(copy->facing == glm::quat(0.5f, 0.5f, 0.5f, 0.5f));
    const Entity remapped{std::uint32_t(copy->target & 0xffffffffu), std::uint32_t(copy->target >> 32)};
    CHECK(remapped == loaded.entities[1]); // Entity references survive the remap
    CHECK(target.get<Transform>(remapped).position == glm::vec3(3.0f, 0.0f, 1.0f));

    // A registry without the component: skipped with a warning, the rest loads
    Registry plain;
    SceneLoadResult partial = loadScene(plain, reflection, scene);
    REQUIRE(partial);
    CHECK(partial.warnings.size() == 1);
    CHECK(plain.has<Transform>(partial.entities[1]));

    // A component smaller than the reflected fields is never read or written past its end
    Registry tiny;
    tiny.registerRuntimeComponent("Stats", 8, 4);
    SceneLoadResult rejected = loadScene(tiny, reflection, scene);
    CHECK(rejected.warnings.size() == 1);
}

TEST_CASE("dumpWorld: lists every alive entity by index with component counts (#343)") {
    Reflection reflection;
    registerCoreComponents(reflection);
    Registry registry;
    const Entity a = registry.create();
    const Entity gone = registry.create();
    const Entity b = registry.create();
    const Entity bare = registry.create(); // no reflected components
    registry.add<Transform>(a).position = {0.0f, 1.0f, 0.0f};
    registry.add<Transform>(b);
    registry.add<Camera>(b);
    registry.add<Parent>(b).entity = a;
    registry.destroy(gone);
    const Entity reused = registry.create(); // takes gone's index with a new generation
    registry.add<Transform>(reused);

    const json::Value dump = dumpWorld(registry, reflection);
    CHECK(dump["entityCount"].asNumber() == 4.0);
    CHECK_FALSE(dump["truncated"].asBool());
    CHECK(dump["componentCounts"]["Transform"].asNumber() == 3.0);
    CHECK(dump["componentCounts"]["Camera"].asNumber() == 1.0);
    CHECK(dump["componentCounts"]["Parent"].asNumber() == 1.0);
    const json::Value& entities = dump["entities"];
    REQUIRE(entities.size() == 4);
    CHECK(entities[0]["id"].asNumber() == double(a.index));
    CHECK(entities[1]["id"].asNumber() == double(reused.index));
    CHECK(entities[1]["generation"].asNumber() == double(reused.generation));
    CHECK(entities[1]["generation"].asNumber() == 1.0);
    CHECK(entities[3]["id"].asNumber() == double(bare.index));
    CHECK(entities[3]["components"].size() == 0);
    CHECK(entities[0]["components"]["Transform"]["position"][1].asNumber() == 1.0);
    CHECK(entities[2]["components"]["Parent"]["entity"].asNumber() == double(a.index));

    // Deterministic
    CHECK(json::write(dump) == json::write(dumpWorld(registry, reflection)));
}

TEST_CASE("dumpWorld: maxEntities truncates the list but not the counts, components can be left out") {
    Reflection reflection;
    registerCoreComponents(reflection);
    Registry registry;
    for (int i = 0; i < 5; ++i) registry.add<Transform>(registry.create());
    WorldDumpOptions options;
    options.maxEntities = 2;
    options.includeComponents = false;
    const json::Value dump = dumpWorld(registry, reflection, options);
    CHECK(dump["truncated"].asBool());
    CHECK(dump["entityCount"].asNumber() == 5.0);
    CHECK(dump["componentCounts"]["Transform"].asNumber() == 5.0);
    REQUIRE(dump["entities"].size() == 2);
    CHECK(dump["entities"][1]["id"].asNumber() == 1.0);
    CHECK_FALSE(dump["entities"][0].contains("components"));
}

TEST_CASE("dumpWorld: runtime components described with reflectRuntime appear") {
    Reflection reflection;
    reflection.reflectRuntime("Stats")
        .field("health", RuntimeFieldType::Float, offsetof(RawStats, health))
        .field("level", RuntimeFieldType::Int32, offsetof(RawStats, level));
    Registry registry;
    const ComponentTypeId stats =
        registry.registerRuntimeComponent("Stats", sizeof(RawStats), alignof(RawStats));
    const Entity hero = registry.create();
    auto* raw = static_cast<RawStats*>(registry.addRaw(hero, stats));
    raw->health = 12.5f;
    raw->level = 3;
    const json::Value dump = dumpWorld(registry, reflection);
    CHECK(dump["componentCounts"]["Stats"].asNumber() == 1.0);
    CHECK(dump["entities"][0]["components"]["Stats"]["health"].asNumber() == 12.5);
    CHECK(dump["entities"][0]["components"]["Stats"]["level"].asNumber() == 3.0);
}

TEST_CASE("Reflection: a custom component stored outside the registry goes through scenes (#383)") {
    std::map<std::uint32_t, int> scores; // By entity index, like a language binding's own storage
    Reflection reflection;
    registerCoreComponents(reflection);
    ReflectedType& type = reflection.reflectCustom("Score");
    type.each = [&](Registry& registry, const std::function<void(Entity, const void*)>& fn) {
        registry.each<Transform>([&](Entity e, Transform&) {
            if (const auto it = scores.find(e.index); it != scores.end()) fn(e, &it->second);
        });
    };
    type.find = [&](Registry&, Entity e) -> const void* {
        const auto it = scores.find(e.index);
        return it == scores.end() ? nullptr : &it->second;
    };
    type.getOrAdd = [&](Registry&, Entity e) -> void* { return &scores[e.index]; };
    ReflectedField value;
    value.name = "value";
    value.save = [](const void* c, const SerialContext&) -> json::Value {
        return *static_cast<const int*>(c);
    };
    value.load = [](void* c, const json::Value& j, const SerialContext&) {
        *static_cast<int*>(c) = j.asInt();
        return j.isNumber();
    };
    type.fields.push_back(value);
    REQUIRE(reflection.find("Score") == &type);
    CHECK(type.custom);

    Registry registry;
    const Entity e = registry.create();
    registry.add<Transform>(e);
    scores[e.index] = 42;
    const json::Value scene = saveScene(registry, reflection);
    CHECK(scene["entities"][0]["components"]["Score"].number("value") == 42.0);

    const SceneLoadResult loaded = loadScene(registry, reflection, scene);
    REQUIRE(loaded.entities.size() == 1);
    CHECK(loaded.warnings.empty());
    CHECK(scores.at(loaded.entities[0].index) == 42);

    // Registering the name again starts from an empty entry
    CHECK(reflection.reflectCustom("Score").fields.empty());
}
