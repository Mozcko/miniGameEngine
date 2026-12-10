# Lua scripting (#188, -DMGE_LUA=ON): cubes animated by an embedded Lua script, or a file with hot reload
# (LUA_SPIN_SCRIPT=path). Smoke test: 120 frames offscreen.
mge_add_game(lua_spin
    SOURCES LuaSpinApp.cpp
    LIBRARIES mge_lua
    MODULES platform gpu graphics
    SMOKE_FRAMES 120)
