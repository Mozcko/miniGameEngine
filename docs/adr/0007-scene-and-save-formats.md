# 0007. Scene and save formats: reflected components, JSON text, binary saves

- Status: Proposed
- Date: 2026-12-10
- Issues: #208

## Context

Games need to save the ECS state (RPG progress, roguelite meta-progression, survival bases), describe levels and
prefabs in data, and reuse entity setups. The engine's ECS (`Registry`) stores plain C++ structs with no metadata,
so nothing can be written or read by name. #208 asks for opt-in reflection, a readable text format for scenes and
prefabs, a compact format for saves, entity references that survive a load, versioned saves with migrations, and
atomic writes. The core must stay headless and dependency-free (ADR 0003).

## Decision

1. **Reflection by member pointers, opt-in.** `Reflection::reflect<T>(name).field(name, &T::member)` (or the
   `MGE_REFLECT(reflection, Type, fields…)` macro) records per-field save/load functions. Field types are handled by
   `FieldCodec<T>` (bool, numbers, enums, strings, glm vectors and quaternions, `Entity`, `std::vector`); games
   specialize it for their own types. Nothing is registered implicitly: `registerCoreComponents` adds `Transform`,
   `Parent` and `Camera`, and modules add theirs. No `offsetof`, no code generation.
2. **Text format: JSON**, read and written with the engine's existing strict parser (`mge::json`, already used for
   Aseprite and Tiled imports). A scene is `{"format": "mge-scene", "version": 1, "entities": [{"id", "components":
   {"Name": {fields…}}}]}`. Entity references are stored as file ids and remapped to new entities on load; unknown
   components and fields are skipped with warnings and missing fields keep their defaults, so data survives code
   changes. Prefabs are scenes plus per-instance overrides (a recursive object merge).
3. **Saves: a binary container around the same JSON values.** `"MGESAVE" 1 · u32 version · u32 size · u32 CRC-32 ·
   payload`, where the payload is a lossless tagged binary encoding of a `json::Value` (bounds-checked and
   depth-limited on decode). Writes go to a temporary file renamed over the target. Reading an older version runs the
   game's `SaveMigration`s one version at a time; a newer version, a bad checksum or a failed migration is an error
   value, never a crash.

## Alternatives considered

- **TOML** for scenes: nicer to hand-edit, but needs a new vendored parser, has no natural representation for
  arrays of entity tables, and JSON is already in the core.
- **A schema-based binary format (FlatBuffers, Cap'n Proto, protobuf)**: fast and compact, but needs a code
  generator and a dependency, and every component change would need schema edits. Saves are small and written
  rarely; the tagged JSON encoding is compact enough.
- **Raw memory dumps of components**: smallest and fastest, but break on any layout change, can't remap entity
  references and aren't portable across compilers.
- **Automatic reflection (macros on the struct definition, or a clang tool)**: less typing, but intrusive for
  built-in components, harder to read, and a build-time tool goes against the plain-CMake setup.

## Consequences

- Games choose what is saved by choosing what they reflect; transient components (e.g. `WorldTransform`) simply
  aren't registered.
- One data model (`json::Value`) serves scenes, prefabs and saves; tools can convert a binary save to JSON text.
- Runtime components of the C API and Python bindings are not reflected yet: they need a field layout registered
  with the component (follow-up in the bindings).
- The per-user save directory (`SDL_GetPrefPath` in `mge_platform`), physics components and the sandbox's save
  (player, block edits as chunk deltas, thrown bodies) build on this in the next part of #208.
