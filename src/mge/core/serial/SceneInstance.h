#pragma once

#include <mge/core/AssetManager.h>
#include <mge/core/Json.h>
#include <mge/core/serial/Scene.h>

#include <cstdint>
#include <map>

// Scene hot reload (#362): a scene loaded through SceneInstance remembers which entity it created for each
// file id, so loading an edited version of the file updates the world in place instead of duplicating it.
namespace mge {

    class SceneInstance {
    public:
        // First call: like loadScene. Later calls (an edited file): entries whose id is already loaded update
        // their entity in place (loadComponents; components missing from the file are left as they are), new
        // ids create entities, ids no longer in the file destroy theirs. Entities the game created itself are
        // never touched. Entity references resolve against every entity of the scene. On error (not a scene)
        // nothing changes. result.entities lists the scene's entities in file order.
        SceneLoadResult load(Registry& registry, const Reflection& reflection, const json::Value& scene);
        // Destroys every entity of the scene
        void clear(Registry& registry);

        // File id → entity (destroyed entities are dropped on the next load)
        const std::map<double, Entity>& entities() const { return m_entities; }
        Entity entity(double fileId) const;

    private:
        std::map<double, Entity> m_entities;
    };

    // A scene file as an asset: parsed JSON (a parse error fails the load; a failed reload keeps the old
    // value)
    struct SceneAsset {
        json::Value data;
    };
    void registerSceneAssetLoader(AssetManager& assets);

    // A scene asset applied to a registry and re-applied whenever the file changes (AssetManager hot reload):
    //     LiveScene level(app.assets().load<SceneAsset>("levels/arena.scene.json"));
    //     // each frame (after assets.update(), which Application::run does before onUpdate):
    //     level.update(world.registry(), reflection);
    class LiveScene {
    public:
        LiveScene() = default;
        explicit LiveScene(Handle<SceneAsset> handle) : m_handle(std::move(handle)) {}

        // Applies the asset when it is ready and its version changed; true when it did (warnings in
        // lastResult)
        bool update(Registry& registry, const Reflection& reflection);

        const Handle<SceneAsset>& handle() const { return m_handle; }
        SceneInstance& instance() { return m_instance; }
        const SceneLoadResult& lastResult() const { return m_result; }

    private:
        Handle<SceneAsset> m_handle;
        SceneInstance m_instance;
        SceneLoadResult m_result;
        std::uint32_t m_applied = 0; // Version last applied
    };

} // namespace mge
