#include <mge/lua/LuaScripting.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>
#include <mge/core/ecs/Transform.h>

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <fstream>
#include <sstream>
#include <system_error>

namespace mge {

    namespace {
        constexpr const char* kSelf = "mge.scripting";  // Registry key: the LuaScripting*
        constexpr const char* kModules = "mge.modules"; // Registry key: module name → table
        constexpr const char* kStates = "mge.states";   // Registry key: entity → self table

        LuaScripting& scriptingOf(lua_State* l) {
            lua_getfield(l, LUA_REGISTRYINDEX, kSelf);
            auto* s = static_cast<LuaScripting*>(lua_touserdata(l, -1));
            lua_pop(l, 1);
            return *s;
        }

        // Entities travel as integers: index | generation << 32
        lua_Integer pushableEntity(Entity e) {
            return e.isNull() ? -1 : lua_Integer((std::uint64_t(e.generation) << 32) | e.index);
        }
        Entity toEntity(lua_State* l, int index) {
            if (!lua_isinteger(l, index)) return kNullEntity;
            const auto v = std::uint64_t(lua_tointeger(l, index));
            if (lua_tointeger(l, index) < 0) return kNullEntity;
            return Entity{std::uint32_t(v & 0xffffffffu), std::uint32_t(v >> 32)};
        }

        // ---- JSON ↔ Lua (component values) ----
        void pushJson(lua_State* l, const json::Value& v) {
            switch (v.type()) {
            case json::Value::Type::Null: lua_pushnil(l); break;
            case json::Value::Type::Bool: lua_pushboolean(l, v.asBool()); break;
            case json::Value::Type::Number: lua_pushnumber(l, v.asNumber()); break;
            case json::Value::Type::String: lua_pushstring(l, v.asString().c_str()); break;
            case json::Value::Type::Array: {
                lua_createtable(l, int(v.size()), 0);
                for (std::size_t i = 0; i < v.size(); ++i) {
                    pushJson(l, v[i]);
                    lua_rawseti(l, -2, lua_Integer(i + 1));
                }
                break;
            }
            case json::Value::Type::Object: {
                lua_createtable(l, 0, int(v.size()));
                for (const auto& [key, value] : v.asObject()) {
                    pushJson(l, value);
                    lua_setfield(l, -2, key.c_str());
                }
                break;
            }
            }
        }

        json::Value toJson(lua_State* l, int index, int depth = 0) {
            index = lua_absindex(l, index);
            if (depth > 16) return {};
            switch (lua_type(l, index)) {
            case LUA_TBOOLEAN: return bool(lua_toboolean(l, index));
            case LUA_TNUMBER: return lua_tonumber(l, index);
            case LUA_TSTRING: return std::string(lua_tostring(l, index));
            case LUA_TTABLE: {
                const lua_Integer n = lua_Integer(lua_rawlen(l, index));
                if (n > 0) {
                    json::Value::Array a;
                    for (lua_Integer i = 1; i <= n; ++i) {
                        lua_rawgeti(l, index, i);
                        a.push_back(toJson(l, -1, depth + 1));
                        lua_pop(l, 1);
                    }
                    return a;
                }
                json::Value::Object o;
                lua_pushnil(l);
                while (lua_next(l, index) != 0) {
                    if (lua_type(l, -2) == LUA_TSTRING) o[lua_tostring(l, -2)] = toJson(l, -1, depth + 1);
                    lua_pop(l, 1);
                }
                return o;
            }
            default: return {};
            }
        }

        // ---- The mge table ----
        int luaEntityCreate(lua_State* l) {
            lua_pushinteger(l, pushableEntity(scriptingOf(l).registry().create()));
            return 1;
        }
        int luaEntityDestroy(lua_State* l) {
            Registry& r = scriptingOf(l).registry();
            const Entity e = toEntity(l, 1);
            if (r.valid(e)) r.destroy(e);
            return 0;
        }
        int luaEntityValid(lua_State* l) {
            lua_pushboolean(l, scriptingOf(l).registry().valid(toEntity(l, 1)));
            return 1;
        }

        SerialContext entityContext() {
            SerialContext ctx;
            ctx.idOf = [](Entity e) { return double(pushableEntity(e)); };
            ctx.entityOf = [](double id) {
                if (id < 0) return kNullEntity;
                const auto v = std::uint64_t(id);
                return Entity{std::uint32_t(v & 0xffffffffu), std::uint32_t(v >> 32)};
            };
            return ctx;
        }

        int luaGet(lua_State* l) {
            LuaScripting& s = scriptingOf(l);
            const Entity e = toEntity(l, 1);
            const char* name = luaL_checkstring(l, 2);
            const ReflectedType* type = s.reflection().find(name);
            const void* c = type && s.registry().valid(e) ? type->find(s.registry(), e) : nullptr;
            if (!c) {
                lua_pushnil(l);
                return 1;
            }
            pushJson(l, type->save(c, entityContext()));
            return 1;
        }

        int luaSet(lua_State* l) {
            LuaScripting& s = scriptingOf(l);
            const Entity e = toEntity(l, 1);
            const char* name = luaL_checkstring(l, 2);
            luaL_checktype(l, 3, LUA_TTABLE);
            const ReflectedType* type = s.reflection().find(name);
            if (!type) return luaL_error(l, "unknown component '%s'", name);
            if (!s.registry().valid(e)) return luaL_error(l, "invalid entity");
            void* c = type->getOrAdd(s.registry(), e);
            if (!c) return luaL_error(l, "component '%s' is not registered", name);
            const int wrong = type->load(c, toJson(l, 3), entityContext());
            if (wrong > 0) return luaL_error(l, "%s: %d field(s) with the wrong type", name, wrong);
            return 0;
        }

        int luaActionDown(lua_State* l) {
            LuaScripting& s = scriptingOf(l);
            lua_pushboolean(l, s.input() && s.actions() &&
                                   s.actions()->isDown(*s.input(), luaL_checkstring(l, 1)));
            return 1;
        }
        int luaActionPressed(lua_State* l) {
            LuaScripting& s = scriptingOf(l);
            lua_pushboolean(l, s.input() && s.actions() &&
                                   s.actions()->wasPressed(*s.input(), luaL_checkstring(l, 1)));
            return 1;
        }
        int luaAxis(lua_State* l) {
            LuaScripting& s = scriptingOf(l);
            lua_pushnumber(l, s.input() && s.actions() ? s.actions()->axis(*s.input(), luaL_checkstring(l, 1))
                                                       : 0.0);
            return 1;
        }
        int luaPlay(lua_State* l) {
            scriptingOf(l).playSound(luaL_checkstring(l, 1));
            return 0;
        }
        int luaTime(lua_State* l) {
            lua_pushnumber(l, scriptingOf(l).time());
            return 1;
        }
        int luaLog(lua_State* l) {
            std::string line;
            const int n = lua_gettop(l);
            for (int i = 1; i <= n; ++i) {
                if (i > 1) line += ' ';
                line += luaL_tolstring(l, i, nullptr);
                lua_pop(l, 1);
            }
            MGE_LOG_INFO("Lua", line);
            return 0;
        }
        void pushQuat(lua_State* l, const glm::quat& q) {
            lua_createtable(l, 4, 0);
            const double v[4] = {q.x, q.y, q.z, q.w};
            for (int i = 0; i < 4; ++i) {
                lua_pushnumber(l, v[i]);
                lua_rawseti(l, -2, i + 1);
            }
        }
        int luaQuatAxis(lua_State* l) {
            const glm::vec3 axis(float(luaL_checknumber(l, 1)), float(luaL_checknumber(l, 2)),
                                 float(luaL_checknumber(l, 3)));
            const float angle = float(luaL_checknumber(l, 4));
            pushQuat(l, glm::length(axis) > 0.0f ? glm::angleAxis(angle, glm::normalize(axis))
                                                 : glm::quat(1, 0, 0, 0));
            return 1;
        }
        int luaQuatEuler(lua_State* l) {
            pushQuat(l, glm::quat(glm::vec3(float(luaL_checknumber(l, 1)), float(luaL_checknumber(l, 2)),
                                            float(luaL_checknumber(l, 3)))));
            return 1;
        }
        // load() restricted to text chunks
        int luaLoadText(lua_State* l) {
            size_t size = 0;
            const char* code = luaL_checklstring(l, 1, &size);
            const char* name = luaL_optstring(l, 2, "=(load)");
            if (luaL_loadbufferx(l, code, size, name, "t") != LUA_OK) {
                lua_pushnil(l);
                lua_insert(l, -2);
                return 2;
            }
            return 1;
        }

        int traceback(lua_State* l) {
            const char* message = lua_tostring(l, 1);
            luaL_traceback(l, l, message ? message : "(error object)", 1);
            return 1;
        }

        // Calls the function on the stack top with `args` arguments below it; logs errors
        bool protectedCall(lua_State* l, LuaScripting& s, int args) {
            const int base = lua_gettop(l) - args;
            lua_pushcfunction(l, traceback);
            lua_insert(l, base);
            const int status = lua_pcall(l, args, 0, base);
            lua_remove(l, base);
            if (status != LUA_OK) {
                s.reportError(lua_tostring(l, -1) ? lua_tostring(l, -1) : "unknown error");
                lua_pop(l, 1);
                return false;
            }
            return true;
        }
    } // namespace

    LuaScripting::LuaScripting(Registry& registry, const Reflection* reflection)
        : m_registry(registry), m_reflection(reflection) {
        if (!m_reflection) {
            m_ownReflection = std::make_unique<Reflection>();
            registerCoreComponents(*m_ownReflection);
            m_reflection = m_ownReflection.get();
        }
        m_lua = luaL_newstate();
        // Sandbox: only the safe standard libraries
        const luaL_Reg libs[] = {{LUA_GNAME, luaopen_base},        {LUA_TABLIBNAME, luaopen_table},
                                 {LUA_STRLIBNAME, luaopen_string}, {LUA_MATHLIBNAME, luaopen_math},
                                 {LUA_UTF8LIBNAME, luaopen_utf8},  {LUA_COLIBNAME, luaopen_coroutine}};
        for (const luaL_Reg& lib : libs) {
            luaL_requiref(m_lua, lib.name, lib.func, 1);
            lua_pop(m_lua, 1);
        }
        for (const char* removed : {"dofile", "loadfile", "require", "collectgarbage"}) {
            lua_pushnil(m_lua);
            lua_setglobal(m_lua, removed);
        }
        lua_pushcfunction(m_lua, luaLoadText);
        lua_setglobal(m_lua, "load");
        lua_pushcfunction(m_lua, luaLog);
        lua_setglobal(m_lua, "print");

        lua_pushlightuserdata(m_lua, this);
        lua_setfield(m_lua, LUA_REGISTRYINDEX, kSelf);
        lua_newtable(m_lua);
        lua_setfield(m_lua, LUA_REGISTRYINDEX, kModules);
        lua_newtable(m_lua);
        lua_setfield(m_lua, LUA_REGISTRYINDEX, kStates);

        const luaL_Reg api[] = {{"entity_create", luaEntityCreate},
                                {"entity_destroy", luaEntityDestroy},
                                {"entity_valid", luaEntityValid},
                                {"get", luaGet},
                                {"set", luaSet},
                                {"action_down", luaActionDown},
                                {"action_pressed", luaActionPressed},
                                {"axis", luaAxis},
                                {"play", luaPlay},
                                {"time", luaTime},
                                {"log", luaLog},
                                {"quat_axis", luaQuatAxis},
                                {"quat_euler", luaQuatEuler},
                                {nullptr, nullptr}};
        luaL_newlib(m_lua, api);
        lua_setglobal(m_lua, "mge");
    }

    LuaScripting::~LuaScripting() {
        if (m_lua) lua_close(m_lua);
    }

    void LuaScripting::reportError(const std::string& message) {
        ++m_errors;
        m_lastError = message;
        if (m_reported[message]++ == 0) MGE_LOG_ERROR("Lua", message);
    }

    bool LuaScripting::loadModule(const std::string& module, const std::string& source,
                                  const std::string& chunkName) {
        const std::string name = "@" + (chunkName.empty() ? module : chunkName);
        if (luaL_loadbufferx(m_lua, source.data(), source.size(), name.c_str(), "t") != LUA_OK) {
            reportError(lua_tostring(m_lua, -1));
            lua_pop(m_lua, 1);
            return false;
        }
        lua_pushcfunction(m_lua, traceback);
        lua_insert(m_lua, -2);
        if (lua_pcall(m_lua, 0, 1, -2) != LUA_OK) {
            reportError(lua_tostring(m_lua, -1));
            lua_pop(m_lua, 2);
            return false;
        }
        if (!lua_istable(m_lua, -1)) {
            reportError(module + ": a script module must return a table");
            lua_pop(m_lua, 2);
            return false;
        }
        lua_getfield(m_lua, LUA_REGISTRYINDEX, kModules);
        lua_insert(m_lua, -2);
        lua_setfield(m_lua, -2, module.c_str());
        lua_pop(m_lua, 2);  // modules table, traceback
        m_reported.clear(); // A new version may fix (or change) the errors
        return true;
    }

    bool LuaScripting::loadString(const std::string& module, const std::string& source,
                                  const std::string& chunkName) {
        return loadModule(module, source, chunkName);
    }

    bool LuaScripting::loadFile(const std::string& module, const std::filesystem::path& path) {
        const std::filesystem::path resolved = path.is_absolute() ? path : assetPath(path.generic_string());
        std::ifstream in(resolved, std::ios::binary);
        if (!in) {
            reportError("cannot read script " + resolved.generic_string());
            return false;
        }
        std::stringstream buffer;
        buffer << in.rdbuf();
        std::error_code error;
        m_files[module] = Watched{resolved, std::filesystem::last_write_time(resolved, error)};
        return loadModule(module, buffer.str(), resolved.filename().generic_string());
    }

    int LuaScripting::checkReload() {
        int reloaded = 0;
        for (auto& [module, watched] : m_files) {
            std::error_code error;
            const auto stamp = std::filesystem::last_write_time(watched.path, error);
            if (error || stamp == watched.stamp) continue;
            watched.stamp = stamp;
            std::ifstream in(watched.path, std::ios::binary);
            std::stringstream buffer;
            buffer << in.rdbuf();
            if (loadModule(module, buffer.str(), watched.path.filename().generic_string())) {
                MGE_LOG_INFO("Lua", "Reloaded ", watched.path.generic_string());
                ++reloaded;
            }
        }
        return reloaded;
    }

    bool LuaScripting::run(const std::string& code) {
        if (luaL_loadbufferx(m_lua, code.data(), code.size(), "=(run)", "t") != LUA_OK) {
            reportError(lua_tostring(m_lua, -1));
            lua_pop(m_lua, 1);
            return false;
        }
        return protectedCall(m_lua, *this, 0);
    }

    bool LuaScripting::call(const std::string& module, const std::string& function) {
        lua_getfield(m_lua, LUA_REGISTRYINDEX, kModules);
        lua_getfield(m_lua, -1, module.c_str());
        if (!lua_istable(m_lua, -1)) {
            lua_pop(m_lua, 2);
            return false;
        }
        lua_getfield(m_lua, -1, function.c_str());
        if (!lua_isfunction(m_lua, -1)) {
            lua_pop(m_lua, 3);
            return false;
        }
        const bool ok = protectedCall(m_lua, *this, 0);
        lua_pop(m_lua, 2);
        return ok;
    }

    void LuaScripting::update(float dt) {
        m_time += double(dt);
        m_sinceReload += double(dt);
        if (m_sinceReload >= reloadInterval) {
            m_sinceReload = 0.0;
            checkReload();
        }
        // Copy first: scripts may create or destroy entities
        std::vector<std::pair<Entity, LuaScript*>> scripted;
        m_registry.each<LuaScript>([&](Entity e, LuaScript& s) { scripted.emplace_back(e, &s); });
        lua_getfield(m_lua, LUA_REGISTRYINDEX, kModules);
        lua_getfield(m_lua, LUA_REGISTRYINDEX, kStates);
        const int modules = lua_absindex(m_lua, -2), states = lua_absindex(m_lua, -1);
        for (const auto& [entity, unused] : scripted) {
            (void)unused;
            LuaScript* script = m_registry.valid(entity) ? m_registry.tryGet<LuaScript>(entity) : nullptr;
            if (!script) continue;
            lua_getfield(m_lua, modules, script->module.c_str());
            if (!lua_istable(m_lua, -1)) {
                lua_pop(m_lua, 1);
                reportError("no script module '" + script->module + "'");
                continue;
            }
            // self: one table per entity, kept across frames and reloads
            const lua_Integer key = pushableEntity(entity);
            lua_rawgeti(m_lua, states, key);
            if (!lua_istable(m_lua, -1)) {
                lua_pop(m_lua, 1);
                lua_newtable(m_lua);
                lua_pushinteger(m_lua, key);
                lua_setfield(m_lua, -2, "entity");
                lua_pushvalue(m_lua, -1);
                lua_rawseti(m_lua, states, key);
            }
            const int self = lua_absindex(m_lua, -1), module = lua_absindex(m_lua, -2);
            if (!script->started) {
                script->started = true;
                lua_getfield(m_lua, module, "on_start");
                if (lua_isfunction(m_lua, -1)) {
                    lua_pushvalue(m_lua, self);
                    protectedCall(m_lua, *this, 1);
                } else {
                    lua_pop(m_lua, 1);
                }
            }
            lua_getfield(m_lua, module, "on_update");
            if (lua_isfunction(m_lua, -1)) {
                lua_pushvalue(m_lua, self);
                lua_pushnumber(m_lua, double(dt));
                protectedCall(m_lua, *this, 2);
            } else {
                lua_pop(m_lua, 1);
            }
            lua_pop(m_lua, 2); // self, module
        }
        // Forget the state of entities that are gone
        lua_pushnil(m_lua);
        std::vector<lua_Integer> stale;
        while (lua_next(m_lua, states) != 0) {
            lua_pop(m_lua, 1);
            if (lua_isinteger(m_lua, -1)) {
                const Entity e = toEntity(m_lua, -1);
                if (!m_registry.valid(e) || !m_registry.has<LuaScript>(e))
                    stale.push_back(lua_tointeger(m_lua, -1));
            }
        }
        for (const lua_Integer key : stale) {
            lua_pushnil(m_lua);
            lua_rawseti(m_lua, states, key);
        }
        lua_pop(m_lua, 2);
    }

    void addLuaSystem(World& world, LuaScripting& scripting) {
        world.addSystem(SystemPhase::Update, "LuaScripts",
                        [&scripting](World&, float dt) { scripting.update(dt); });
    }

} // namespace mge
