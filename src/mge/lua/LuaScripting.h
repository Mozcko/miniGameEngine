#pragma once

#include <mge/core/Input.h>
#include <mge/core/ecs/World.h>
#include <mge/core/serial/Reflection.h>

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>

struct lua_State;

// Lua gameplay scripting (#188, ADR 0012). One sandboxed Lua 5.4 state per LuaScripting; scripts are modules
// (a chunk that returns a table of functions) loaded from strings (zero-asset games) or files (hot reloaded
// when they change). Entities run a module through the LuaScript component:
//
//     -- spinner.lua
//     local M = {}
//     function M.on_start(self) self.speed = 1.5 end
//     function M.on_update(self, dt)
//       local t = mge.get(self.entity, "Transform")
//       t.rotation = mge.quat_axis(0, 1, 0, mge.time() * self.speed)
//       mge.set(self.entity, "Transform", t)
//     end
//     return M
//
//     scripting.loadFile("spinner", "scripts/spinner.lua");
//     registry.add<mge::LuaScript>(cube).module = "spinner";
//     mge::addLuaSystem(world(), scripting);               // Update phase
//
// The `mge` table: entity_create/destroy/valid, get/set(entity, "Component") for every reflected component
// (Transform, game and runtime components, as tables), action_down/action_pressed/axis (when an InputState
// and ActionMap are attached), play(sound) (through a game callback), time(), log(...), quat_axis,
// quat_euler. Errors are logged with a traceback and never stop the game; a failing on_update is retried
// every frame but logged once per distinct message. Sandboxed: no io, os, package, debug, require, dofile,
// loadfile; `load` accepts text only.
namespace mge {

    // Entity component: the module that drives this entity. `self` (a per-entity Lua table) keeps its state
    // across frames and reloads; self.entity is the entity handle.
    struct LuaScript {
        std::string module;
        bool started = false; // on_start ran
    };

    class LuaScripting {
    public:
        explicit LuaScripting(Registry& registry, const Reflection* reflection = nullptr);
        ~LuaScripting();
        LuaScripting(const LuaScripting&) = delete;
        LuaScripting& operator=(const LuaScripting&) = delete;

        // Loads (or replaces) a module; false on a syntax or runtime error (logged, the previous version
        // stays)
        bool loadString(const std::string& module, const std::string& source,
                        const std::string& chunkName = {});
        // From a file (relative paths resolve through the asset root); watched for hot reload
        bool loadFile(const std::string& module, const std::filesystem::path& path);
        // Reloads watched files that changed on disk; returns how many were reloaded. update() calls it every
        // `reloadInterval` seconds.
        int checkReload();
        double reloadInterval = 0.5;

        // Runs a snippet in the sandbox (debug consoles, tests); false on error
        bool run(const std::string& code);
        // Calls module.fn() with no arguments; false if missing or it failed
        bool call(const std::string& module, const std::string& function);

        // Game hooks
        void attachInput(const InputState* input, const ActionMap* actions) {
            m_input = input;
            m_actions = actions;
        }
        void setPlaySound(std::function<void(const std::string&)> play) { m_play = std::move(play); }

        // Calls on_start (once) and on_update(self, dt) on every entity with a LuaScript
        void update(float dt);

        lua_State* state() const { return m_lua; }
        int errorCount() const { return m_errors; }
        const std::string& lastError() const { return m_lastError; }
        double time() const { return m_time; }

        // Used by the Lua bindings
        Registry& registry() { return m_registry; }
        const Reflection& reflection() const { return *m_reflection; }
        const InputState* input() const { return m_input; }
        const ActionMap* actions() const { return m_actions; }
        void playSound(const std::string& name) {
            if (m_play) m_play(name);
        }
        void reportError(const std::string& message);

    private:
        bool loadModule(const std::string& module, const std::string& source, const std::string& chunkName);

        Registry& m_registry;
        std::unique_ptr<Reflection> m_ownReflection;
        const Reflection* m_reflection;
        lua_State* m_lua = nullptr;
        const InputState* m_input = nullptr;
        const ActionMap* m_actions = nullptr;
        std::function<void(const std::string&)> m_play;
        struct Watched {
            std::filesystem::path path;
            std::filesystem::file_time_type stamp;
        };
        std::map<std::string, Watched> m_files;
        double m_time = 0.0;
        double m_sinceReload = 0.0;
        int m_errors = 0;
        std::string m_lastError;
        std::map<std::string, int> m_reported; // Error message → times seen (logged once)
    };

    // Registers LuaScripting::update in the Update phase (scripting must outlive the world's systems)
    void addLuaSystem(World& world, LuaScripting& scripting);

} // namespace mge
