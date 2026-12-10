// Lua scripting (#188)
#include <doctest/doctest.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/lua/LuaScripting.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace mge;

namespace {
    const char* kSpinner = R"(
        local M = {}
        function M.on_start(self) self.speed = 2.0; self.frames = 0 end
        function M.on_update(self, dt)
            self.frames = self.frames + 1
            local t = mge.get(self.entity, "Transform")
            t.position[1] = t.position[1] + self.speed * dt
            t.rotation = mge.quat_axis(0, 1, 0, mge.time())
            mge.set(self.entity, "Transform", t)
        end
        return M
    )";
} // namespace

TEST_CASE("Lua: scripts move their entity, keep per-entity state and run on_start once") {
    World world;
    Registry& registry = world.registry();
    LuaScripting lua(registry);
    addLuaSystem(world, lua);
    REQUIRE(lua.loadString("spinner", kSpinner));
    const Entity a = registry.create();
    registry.add<Transform>(a);
    registry.add<LuaScript>(a).module = "spinner";
    const Entity b = registry.create();
    registry.add<Transform>(b).position = {10.0f, 0.0f, 0.0f};
    registry.add<LuaScript>(b).module = "spinner";
    for (int i = 0; i < 60; ++i) world.run(SystemPhase::Update, 1.0f / 60.0f);
    CHECK(registry.get<Transform>(a).position.x == doctest::Approx(2.0f).epsilon(0.001));
    CHECK(registry.get<Transform>(b).position.x == doctest::Approx(12.0f).epsilon(0.001));
    const glm::quat expected = glm::angleAxis(1.0f, glm::vec3(0, 1, 0));
    CHECK(std::abs(glm::dot(registry.get<Transform>(a).rotation, expected)) ==
          doctest::Approx(1.0f).epsilon(1e-4));
    CHECK(lua.errorCount() == 0);
    CHECK(lua.run("assert(mge.entity_valid(" + std::to_string((std::uint64_t(a.generation) << 32) | a.index) +
                  "))"));
}

TEST_CASE("Lua: errors are logged and the game keeps running, the sandbox hides io and os") {
    Registry registry;
    LuaScripting lua(registry);
    REQUIRE(lua.loadString("broken", R"(
        local M = {}
        function M.on_update(self, dt) local x = nil; return x.field end
        return M
    )"));
    const Entity e = registry.create();
    registry.add<LuaScript>(e).module = "broken";
    for (int i = 0; i < 10; ++i) lua.update(0.1f);
    CHECK(lua.errorCount() == 10); // Every frame fails…
    CHECK(lua.lastError().find("attempt to index") != std::string::npos);
    CHECK(lua.lastError().find("stack traceback") != std::string::npos);
    CHECK_FALSE(lua.loadString("syntax", "return {")); // …and nothing crashes
    CHECK_FALSE(lua.loadString("notable", "return 42"));
    CHECK(lua.run("assert(io == nil and os == nil and package == nil and debug == nil)"));
    CHECK(lua.run("assert(dofile == nil and loadfile == nil and require == nil)"));
    CHECK(lua.run("assert(load('return 1 + 1')() == 2)"));
    CHECK(lua.run("assert(load(string.dump(function() end)) == nil)")); // No bytecode
    CHECK_FALSE(lua.run("error('boom')"));
}

namespace {
    struct Health {
        float current = 100.0f;
        bool alive = true;
    };
} // namespace

TEST_CASE("Lua: reflected game components, input actions, sounds and entity creation") {
    Registry registry;
    Reflection reflection;
    registerCoreComponents(reflection);
    MGE_REFLECT(reflection, Health, current, alive);
    LuaScripting lua(registry, &reflection);
    InputState input;
    ActionMap actions;
    actions.bind("Jump", Key::Space);
    lua.attachInput(&input, &actions);
    std::vector<std::string> sounds;
    lua.setPlaySound([&](const std::string& name) { sounds.push_back(name); });
    REQUIRE(lua.loadString("player", R"(
        local M = {}
        function M.on_update(self, dt)
            local h = mge.get(self.entity, "Health")
            if mge.action_pressed("Jump") then
                h.current = h.current - 10
                mge.play("jump")
                local spark = mge.entity_create()
                mge.set(spark, "Transform", {position = {1, 2, 3}})
            end
            if h.current <= 80 then h.alive = false end
            mge.set(self.entity, "Health", h)
        end
        return M
    )"));
    const Entity hero = registry.create();
    registry.add<Health>(hero);
    registry.add<LuaScript>(hero).module = "player";
    for (int i = 0; i < 3; ++i) {
        input.beginFrame();
        input.setKey(Key::Space, true); // Pressed this frame
        lua.update(1.0f / 60.0f);
        input.beginFrame();
        input.setKey(Key::Space, false);
        lua.update(1.0f / 60.0f);
    }
    CHECK(registry.get<Health>(hero).current == doctest::Approx(70.0f));
    CHECK_FALSE(registry.get<Health>(hero).alive);
    CHECK(sounds.size() == 3);
    int sparks = 0;
    registry.each<Transform>([&](Entity, Transform& t) { sparks += t.position == glm::vec3(1, 2, 3); });
    CHECK(sparks == 3);
    CHECK(lua.errorCount() == 0);
}

TEST_CASE("Lua: editing a script file reloads it while running, keeping entity state") {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "mge_lua_reload_test";
    std::filesystem::create_directories(dir);
    const std::filesystem::path file = dir / "mover.lua";
    auto write = [&](const char* step) {
        std::ofstream(file)
            << "local M = {}\nfunction M.on_start(self) self.count = 0 end\n"
               "function M.on_update(self, dt)\n  self.count = self.count + 1\n"
               "  local t = mge.get(self.entity, 'Transform')\n  t.position[1] = t.position[1] + "
            << step << "\n  mge.set(self.entity, 'Transform', t)\nend\nreturn M\n";
    };
    write("1");
    Registry registry;
    LuaScripting lua(registry);
    REQUIRE(lua.loadFile("mover", file));
    const Entity e = registry.create();
    registry.add<Transform>(e);
    registry.add<LuaScript>(e).module = "mover";
    for (int i = 0; i < 5; ++i) lua.update(0.01f);
    CHECK(registry.get<Transform>(e).position.x == doctest::Approx(5.0f));

    std::this_thread::sleep_for(std::chrono::milliseconds(20)); // A different modification time
    write("100");
    std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) + std::chrono::seconds(1));
    CHECK(lua.checkReload() == 1);
    for (int i = 0; i < 2; ++i) lua.update(0.01f);
    CHECK(registry.get<Transform>(e).position.x == doctest::Approx(205.0f));
    CHECK(lua.run("return true"));
    std::filesystem::remove_all(dir);
}
