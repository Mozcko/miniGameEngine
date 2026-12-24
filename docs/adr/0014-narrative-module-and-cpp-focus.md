# 0014. Narrative toolkit: an opt-in headless `mge_narrative` module, C++ only

- Status: Accepted
- Date: 2026-12-24
- Issues: #405, #406

## Context

3D narrative and investigative games (fixed-camera rooms, the first one being *Protocolo ECO*) need:

- framed room cameras;
- data-driven shot direction;
- 3D hotspots and prop inspection;
- clue and stealth state machines;
- episodic chapter saves that survive game updates.

Where should this code live?

- **In `mge_core`:** every binary would pay for it, and the size budgets (`cmake/size-budget.txt`) would grow for games
  that never use it.
- **In one game:** no other game could reuse it, and the CLI could not validate its data files against schemas.

M14 (#341, #383) brings every newer C++ API to the C API and the Python, Rust and C# bindings. Narrative systems are
large and change quickly. Mirroring them in four languages would slow the toolkit down, and no binding user has asked
for them.

## Decision

- **A new static module `mge_narrative`** (`mge::narrative`, `src/mge/narrative/`).
  - It is headless (ADR 0003). It links only `mge_core`, `mge_physics` and `mge_gltf`, and includes no SDL or GPU
    headers. So it is built in every configuration, including `-DMGE_BUILD_MODULES=OFF`, and tested in the CI
    `core-only` job (`mge_narrative_tests`).
  - It is opt-in: nothing in the engine depends on it. A game links it with `MODULES narrative` in `mge_add_game` or
    `target_link_libraries(... mge::narrative)`. Binaries that don't link it don't change size.
  - Assets stay optional (ADR 0004). Every narrative system works with procedural rooms (the `examples/noir_room`
    vertical slice, #417) as well as with glTF scenes that follow its node naming conventions (#416).
  - Its data (shots, chapters, saves, traces) is JSON with schemas, so `mge validate` and `mge inspect` cover it.
    It is tested with `ManualClock` in deterministic doctest suites.
- **`mge_narrative` and the narrative-facing C++ helpers are exempt from M14 binding parity.**
  - That covers the C API, Python, Rust and C#, and the related helpers in other modules: shot and camera-zone data,
    the narrative parts of `DialogueBox`, and so on.
  - The parity report (`scripts/bindings-parity.py`) only compares what `mge_c.h` declares. It is not affected.
  - Lower-level engine primitives that M15 adds outside this module (mipmaps and samplers #407, depth of field #408,
    voice-over streaming #409) are ordinary engine features: they follow the usual parity rules.

## Alternatives considered

- **Put it in `mge_core`.** It would be simpler to include, but it breaks the size budgets and mixes genre code into
  the core.
- **Keep it in the game only.** There would be no engine maintenance, but also no reuse, no schemas and no CLI
  support.
- **Bind it to every language from the start.** That roughly quadruples the cost of every change while the design is
  still moving. Bindings can be added later through a new ADR if users ask for them.

## Consequences

- Narrative features can evolve quickly in C++ with headless tests. Games that don't use them pay nothing.
- C, Python, Rust and C# games can't use the narrative toolkit until a later ADR changes this.
- The module needs its own entries in the package (`MGE_EXPORT_TARGETS`, `mge_install_headers`), in `mge_add_game`'s
  module list and in `<mge/mge.h>` (`MGE_HAS_NARRATIVE`).
