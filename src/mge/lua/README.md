# mge_lua – Lua gameplay scripting (#188, ADR 0012)

Optional module (`-DMGE_LUA=ON`): Lua 5.4.7, sandboxed, with hot reload. It is headless and links only
`mge_core`.

| File | What |
|---|---|
| `LuaScripting.h/.cpp` | Everything in the module:<br>• `LuaScripting(registry[, reflection])`: one Lua state. Load scripts with `loadString` / `loadFile`; `checkReload` picks up changed files and `update(dt)` runs the scripts. `run` and `call` are for consoles and tests.<br>• Game hooks: `attachInput` and `setPlaySound`.<br>• The `LuaScript{module}` component and `addLuaSystem(world, scripting)`, which runs in the Update phase. |

Inside scripts, the `mge` table provides:
- Entities: `entity_create`, `entity_destroy`, `entity_valid`.
- Components: `get(entity, "Component")` and `set(entity, "Component", table)`. They work for any reflected component.
- Input: `action_down`, `action_pressed`, `axis`.
- Other: `play(sound)`, `time()`, `log(...)`, `quat_axis(x, y, z, angle)`, `quat_euler(pitch, yaw, roll)`.

Errors are logged with a traceback and the game keeps running. Example: `examples/lua_spin`. Run it with
`LUA_SPIN_SCRIPT=…` to hot-reload a file. Tests: `tests/lua/`.
