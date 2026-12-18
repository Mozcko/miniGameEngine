#include <mge/core/serial/Scene.h>

#include <mge/core/Log.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace mge {

    namespace {
        std::uint64_t key(Entity e) {
            return (std::uint64_t(e.generation) << 32) | e.index;
        }

        // Recursive object merge: objects merge key by key, everything else replaces
        void merge(json::Value& target, const json::Value& patch) {
            if (!patch.isObject() || !target.isObject()) {
                target = patch;
                return;
            }
            json::Value::Object& object = target.object();
            for (const auto& [name, value] : patch.asObject()) merge(object[name], value);
        }
    } // namespace

    json::Value saveScene(Registry& registry, const Reflection& reflection, const SceneSaveOptions& options) {
        // Entity order: the requested list, or every entity with a reflected component (by index)
        std::vector<Entity> entities = options.entities;
        if (entities.empty()) {
            std::unordered_map<std::uint64_t, Entity> found;
            for (const auto& type : reflection.types())
                type->each(registry, [&](Entity e, const void*) { found.emplace(key(e), e); });
            for (const auto& [k, e] : found) entities.push_back(e);
            std::sort(entities.begin(), entities.end(), [](Entity a, Entity b) { return a.index < b.index; });
        }
        std::unordered_map<std::uint64_t, double> ids;
        for (std::size_t i = 0; i < entities.size(); ++i) ids[key(entities[i])] = static_cast<double>(i);
        SerialContext ctx;
        ctx.idOf = [&ids](Entity e) {
            const auto it = ids.find(key(e));
            return it == ids.end() ? -1.0 : it->second; // References outside the saved set become null
        };

        json::Value::Array list;
        for (std::size_t i = 0; i < entities.size(); ++i) {
            json::Value::Object components;
            for (const auto& type : reflection.types())
                if (const void* c = type->find(registry, entities[i]))
                    components[type->name] = type->save(c, ctx);
            json::Value::Object entry;
            entry["id"] = static_cast<double>(i);
            entry["components"] = std::move(components);
            list.emplace_back(std::move(entry));
        }
        json::Value::Object scene;
        scene["format"] = "mge-scene";
        scene["version"] = 1;
        scene["entities"] = std::move(list);
        return scene;
    }

    SceneLoadResult loadScene(Registry& registry, const Reflection& reflection, const json::Value& scene) {
        SceneLoadResult result;
        const json::Value& list = scene["entities"];
        if (!scene.isObject() || !list.isArray()) {
            result.error = "not a scene (expected an object with an \"entities\" array)";
            return result;
        }
        // Pass 1: one entity per entry, ids → entities
        std::unordered_map<double, Entity> byId;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const Entity e = registry.create();
            result.entities.push_back(e);
            const json::Value& id = list[i]["id"];
            const double fileId = id.isNumber() ? id.asNumber() : static_cast<double>(i);
            if (!byId.emplace(fileId, e).second)
                result.warnings.push_back("duplicate entity id " + std::to_string(fileId));
        }
        SerialContext ctx;
        ctx.entityOf = [&byId](double id) {
            const auto it = byId.find(id);
            return it == byId.end() ? kNullEntity : it->second;
        };
        // Pass 2: components (entity references resolve against every new entity)
        for (std::size_t i = 0; i < list.size(); ++i) {
            const json::Value& components = list[i]["components"];
            if (!components.isObject()) continue;
            for (const auto& [name, value] : components.asObject()) {
                const ReflectedType* type = reflection.find(name);
                if (!type) {
                    result.warnings.push_back("unknown component \"" + name + "\" skipped");
                    continue;
                }
                void* component = type->getOrAdd(registry, result.entities[i]);
                if (!component) {
                    result.warnings.push_back("component \"" + name + "\" is not registered here, skipped");
                    continue;
                }
                if (const int wrong = type->load(component, value, ctx); wrong > 0)
                    result.warnings.push_back(name + ": " + std::to_string(wrong) +
                                              " field(s) with the wrong type");
            }
        }
        for (const std::string& warning : result.warnings) MGE_LOG_WARN("Scene", warning);
        return result;
    }

    json::Value saveComponents(Registry& registry, const Reflection& reflection, Entity entity,
                               const SerialContext& ctx) {
        json::Value::Object components;
        for (const auto& type : reflection.types())
            if (const void* c = type->find(registry, entity)) components[type->name] = type->save(c, ctx);
        return components;
    }

    std::vector<std::string> loadComponents(Registry& registry, const Reflection& reflection, Entity entity,
                                            const json::Value& components, const SerialContext& ctx) {
        std::vector<std::string> warnings;
        if (!components.isObject()) {
            warnings.push_back("components: expected an object");
            return warnings;
        }
        for (const auto& [name, value] : components.asObject()) {
            const ReflectedType* type = reflection.find(name);
            if (!type) {
                warnings.push_back("unknown component \"" + name + "\" skipped");
                continue;
            }
            void* component = type->getOrAdd(registry, entity);
            if (!component) {
                warnings.push_back("component \"" + name + "\" is not registered here, skipped");
                continue;
            }
            if (const int wrong = type->load(component, value, ctx); wrong > 0)
                warnings.push_back(name + ": " + std::to_string(wrong) + " field(s) with the wrong type");
        }
        return warnings;
    }

    json::Value dumpWorld(Registry& registry, const Reflection& reflection, const WorldDumpOptions& options) {
        const std::vector<Entity> entities = registry.aliveEntities();
        SerialContext ctx;
        ctx.idOf = [&registry](Entity e) { return registry.valid(e) ? static_cast<double>(e.index) : -1.0; };

        json::Value::Object counts;
        for (const auto& type : reflection.types()) {
            double count = 0.0;
            type->each(registry, [&count](Entity, const void*) { count += 1.0; });
            if (count > 0.0) counts[type->name] = count;
        }

        const std::size_t listed = std::min(entities.size(), options.maxEntities);
        json::Value::Array list;
        list.reserve(listed);
        for (std::size_t i = 0; i < listed; ++i) {
            json::Value::Object entry;
            entry["id"] = static_cast<double>(entities[i].index);
            entry["generation"] = static_cast<double>(entities[i].generation);
            if (options.includeComponents)
                entry["components"] = saveComponents(registry, reflection, entities[i], ctx);
            list.emplace_back(std::move(entry));
        }

        json::Value::Object dump;
        dump["entityCount"] = static_cast<double>(entities.size());
        dump["truncated"] = listed < entities.size();
        dump["componentCounts"] = std::move(counts);
        dump["entities"] = std::move(list);
        return dump;
    }

    SceneLoadResult instantiatePrefab(Registry& registry, const Reflection& reflection,
                                      const json::Value& prefab, const json::Value& overrides) {
        if (!overrides.isObject() || overrides.size() == 0) return loadScene(registry, reflection, prefab);
        json::Value merged = prefab;
        if (merged.isObject() && merged["entities"].isArray()) {
            json::Value::Array& list = merged.object()["entities"].array();
            for (std::size_t i = 0; i < list.size(); ++i) {
                const json::Value& id = list[i]["id"];
                const double fileId = id.isNumber() ? id.asNumber() : static_cast<double>(i);
                const std::string idText = std::to_string(static_cast<long long>(std::llround(fileId)));
                if (overrides.contains(idText)) merge(list[i].object()["components"], overrides[idText]);
            }
        }
        return loadScene(registry, reflection, merged);
    }

} // namespace mge
