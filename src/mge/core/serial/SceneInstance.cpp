#include <mge/core/serial/SceneInstance.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>
#include <mge/core/ecs/Registry.h>

#include <string>
#include <unordered_map>

namespace mge {

    SceneLoadResult SceneInstance::load(Registry& registry, const Reflection& reflection,
                                        const json::Value& scene) {
        SceneLoadResult result;
        const json::Value& list = scene["entities"];
        if (!scene.isObject() || !list.isArray()) {
            result.error = "not a scene (expected an object with an \"entities\" array)";
            return result;
        }
        // Pass 1: keep or create one entity per id, destroy the ids that disappeared
        std::map<double, Entity> next;
        std::vector<double> ids(list.size());
        std::vector<bool> skip(list.size(), false);
        for (std::size_t i = 0; i < list.size(); ++i) {
            const json::Value& id = list[i]["id"];
            ids[i] = id.isNumber() ? id.asNumber() : static_cast<double>(i);
            if (next.count(ids[i])) {
                result.warnings.push_back("duplicate entity id " + std::to_string(ids[i]));
                skip[i] = true; // Its components would overwrite the first entry's
                continue;
            }
            const auto it = m_entities.find(ids[i]);
            const Entity e =
                it != m_entities.end() && registry.valid(it->second) ? it->second : registry.create();
            next.emplace(ids[i], e);
            result.entities.push_back(e);
        }
        for (const auto& [id, e] : m_entities)
            if (!next.count(id) && registry.valid(e)) registry.destroy(e);
        m_entities = std::move(next);

        SerialContext ctx;
        ctx.entityOf = [this](double id) { return entity(id); };
        // Pass 2: components, in place
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (skip[i]) continue;
            const json::Value& components = list[i]["components"];
            if (!components.isObject()) continue;
            for (std::string& warning :
                 loadComponents(registry, reflection, m_entities.at(ids[i]), components, ctx))
                result.warnings.push_back(std::move(warning));
        }
        for (const std::string& warning : result.warnings) MGE_LOG_WARN("Scene", warning);
        return result;
    }

    void SceneInstance::clear(Registry& registry) {
        for (const auto& [id, e] : m_entities)
            if (registry.valid(e)) registry.destroy(e);
        m_entities.clear();
    }

    Entity SceneInstance::entity(double fileId) const {
        const auto it = m_entities.find(fileId);
        return it == m_entities.end() ? kNullEntity : it->second;
    }

    void registerSceneAssetLoader(AssetManager& assets) {
        AssetLoader<SceneAsset> loader;
        loader.read = [](const std::filesystem::path& path) -> std::optional<SceneAsset> {
            std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
            if (!bytes) return std::nullopt;
            json::ParseResult parsed =
                json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
            if (!parsed) {
                MGE_LOG_WARN("Scene", path.string(), ": ", parsed.error);
                return std::nullopt;
            }
            return SceneAsset{std::move(*parsed.value)};
        };
        assets.registerLoader(std::move(loader));
    }

    bool LiveScene::update(Registry& registry, const Reflection& reflection) {
        if (!m_handle.ready() || m_handle.version() == m_applied) return false;
        m_applied = m_handle.version();
        m_result = m_instance.load(registry, reflection, m_handle->data);
        return true;
    }

} // namespace mge
