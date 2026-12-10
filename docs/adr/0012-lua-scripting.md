# 0012. Gameplay scripting: embedded Lua 5.4 bound to the C++ API

- Status: Accepted
- Date: 2026-12-10
- Issues: #188

## Context

C++ games want a scripting layer for gameplay code that designers can change while the game runs. It must not
destabilise the engine: errors stay in the log and never crash the game, and scripts are sandboxed. #188 asked to
decide three things in an ADR:

- the language (Lua or another);
- the runtime (Lua 5.4 or LuaJIT);
- whether to bind through the C API (ADR 0006) or the C++ API.

## Decision

- **Lua 5.4.7**, the reference implementation, in an **optional module `mge_lua`** (`-DMGE_LUA=ON`, off by
  default; never a dependency of `mge_core`).
  - Fetched from the official `lua/lua` GitHub mirror at a fixed tag and built as a private static C library.
  - Lua headers never appear in engine headers.
- **Bound to the C++ API directly, not through `mge_c`.** Lua is embedded in C++ games and runs on their main
  thread with their `Registry`, so a C hop would only add copies. The bindings stay small because they ride on
  component reflection (ADR 0007): `mge.get(entity, "Name")` / `mge.set(entity, "Name", table)` work for:
  - `Transform` and every other reflected component;
  - the game's own components;
  - runtime (C API) components described by field.
- **Scripts are modules.** A module is a chunk that returns a table of `on_start(self)` / `on_update(self, dt)`
  functions. A `LuaScript{module}` component attaches one to an entity, and `self` is a per-entity table that
  survives frames and hot reloads.
  - Scripts load from strings (zero-asset games, ADR 0004) or from files resolved through the asset root.
  - Files are polled for changes and reloaded. On a syntax error the previous version keeps running.
- **Errors** are caught with a traceback and logged once per distinct message. The failing script runs again next
  frame, so a fix by reload takes effect at once.
- **Sandbox:**
  - Only the base, table, string, math, utf8 and coroutine libraries are opened.
  - `io`, `os`, `package`, `debug`, `require`, `dofile`, `loadfile` and `collectgarbage` are absent.
  - `load` accepts text chunks only (no bytecode).
  - `print` goes to the engine log.

## Alternatives

- **LuaJIT.** It is faster, but it is stuck at Lua 5.1 semantics, its upstream release model is awkward to pin,
  and it doesn't support every target. For gameplay glue Lua 5.4 is fast enough. LuaJIT could become a
  compile-time alternative later behind the same API.
- **Binding through the C API.** That would be useful for C games, but C++ games, which are the audience here,
  would pay for it. It can be added later as `mge_c` functions if C games ask for scripting.
- **Other languages** (Wren, AngelScript, Squirrel, JavaScript via QuickJS). Lua is the most familiar game
  scripting language and the smallest to embed and sandbox.

## Consequences

- C++ games get hot-reloadable gameplay scripts with no effect on default builds or size budgets.
- Script access is limited to what is reflected, which is deliberate: games choose what scripts can touch by
  reflecting it.
- Each `get`/`set` call converts components to Lua tables and back. That is fine for gameplay logic, but hot
  loops over thousands of entities belong in C++ systems.
- CI builds and tests the module in the job for optional modules, and the lint job checks it.
