#pragma once

#include <mge/core/Json.h>
#include <mge/core/serial/Reflection.h>

#include <string>
#include <vector>

// Scenes and prefabs (#208): entities and their reflected components as data. The text form is JSON
// (ADR 0007):
//
//     {"format": "mge-scene", "version": 1, "entities": [
//         {"id": 0, "components": {"Transform": {"position": [0, 1, 0]}}},
//         {"id": 1, "components": {"Transform": {}, "Parent": {"entity": 0}}}]}
//
// Entity references (Parent::entity, any mge::Entity field) are written as the file's ids and remapped to the
// new entities on load. Unknown components and fields are skipped with a warning; missing fields keep their
// defaults.
namespace mge {

    struct SceneSaveOptions {
        // Entities to save (empty = every entity with at least one reflected component)
        std::vector<Entity> entities;
    };

    json::Value saveScene(Registry& registry, const Reflection& reflection,
                          const SceneSaveOptions& options = {});

    struct SceneLoadResult {
        std::vector<Entity> entities; // Created, in file order
        std::vector<std::string> warnings;
        std::string error; // Set when nothing was loaded
        explicit operator bool() const { return error.empty(); }
    };
    SceneLoadResult loadScene(Registry& registry, const Reflection& reflection, const json::Value& scene);

    // One entity's components as {"Name": {fields…}} (the "components" object of a scene entry), for saving
    // an existing entity (e.g. the player) and restoring it in place. Entity fields use ctx (none: written as
    // -1 / loaded as null).
    json::Value saveComponents(Registry& registry, const Reflection& reflection, Entity entity,
                               const SerialContext& ctx = {});
    // Adds or updates the listed components on `entity`; returns warnings (unknown components, wrong-typed
    // fields)
    std::vector<std::string> loadComponents(Registry& registry, const Reflection& reflection, Entity entity,
                                            const json::Value& components, const SerialContext& ctx = {});

    // Prefab = a scene used as a template. overrides: {"<id>": {"Component": {"field": value}}} merged over
    // the prefab before spawning (components can be added this way too). Returns the created entities (the
    // first is the prefab's first entity, usually its root).
    // Read-only inspection dump (#343), e.g. for `mge inspect` (#360); not meant to be loaded back:
    //
    //     {"entityCount": 3, "truncated": false, "componentCounts": {"Transform": 3, "Camera": 1},
    //      "entities": [{"id": 0, "generation": 0, "components": {"Transform": {"position": [0, 1, 0]}}}]}
    //
    // Lists every alive entity sorted by index, including those without reflected components; ids are the
    // registry's entity indices (Entity fields are written as indices too, -1 = null). componentCounts covers
    // every entity, even past maxEntities, but only reflected types. Deterministic for the same registry.
    struct WorldDumpOptions {
        std::size_t maxEntities = 10000; // Entities listed; truncated = true when there are more
        bool includeComponents = true;   // false: entries hold only id and generation
    };
    json::Value dumpWorld(Registry& registry, const Reflection& reflection,
                          const WorldDumpOptions& options = {});

    SceneLoadResult instantiatePrefab(Registry& registry, const Reflection& reflection,
                                      const json::Value& prefab, const json::Value& overrides = {});

} // namespace mge
