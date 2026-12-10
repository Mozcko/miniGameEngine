#include <mge/core/world/WorldPartition.h>

#include <mge/core/Jobs.h>
#include <mge/core/Log.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/serial/Scene.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace mge {

    // ---- WorldPartition ----

    WorldPartition::WorldPartition(const PartitionSettings& settings) : m_settings(settings) {
        m_settings.cellSize = std::max(m_settings.cellSize, 1e-3);
        m_settings.unloadRadius = std::max(m_settings.unloadRadius, m_settings.loadRadius);
        m_settings.maxLoadsPerUpdate = std::max(m_settings.maxLoadsPerUpdate, 1);
    }

    CellCoord WorldPartition::cellOf(const glm::dvec3& world) const {
        const glm::dvec3 c = glm::floor(world / m_settings.cellSize);
        return {int(c.x), m_settings.vertical ? int(c.y) : 0, int(c.z)};
    }

    glm::dvec3 WorldPartition::cellOrigin(const CellCoord& cell) const {
        return glm::dvec3(cell.x, m_settings.vertical ? cell.y : 0, cell.z) * m_settings.cellSize;
    }

    double WorldPartition::distanceTo(const CellCoord& cell, const glm::dvec3& world) const {
        const glm::dvec3 lo = cellOrigin(cell);
        const glm::dvec3 hi = lo + glm::dvec3(m_settings.cellSize);
        glm::dvec3 d = glm::max(glm::max(lo - world, world - hi), glm::dvec3(0.0));
        if (!m_settings.vertical) d.y = 0.0;
        return glm::length(d);
    }

    WorldPartition::Changes WorldPartition::update(const glm::dvec3& focus) {
        Changes changes;
        for (auto it = m_resident.begin(); it != m_resident.end();) {
            if (distanceTo(it->first, focus) > m_settings.unloadRadius) {
                changes.unload.push_back(it->first);
                it = m_resident.erase(it);
            } else {
                ++it;
            }
        }
        const CellCoord center = cellOf(focus);
        const int r = int(std::ceil(m_settings.loadRadius / m_settings.cellSize));
        const int ry = m_settings.vertical ? r : 0;
        std::vector<std::pair<double, CellCoord>> candidates;
        for (int y = -ry; y <= ry; ++y)
            for (int z = -r; z <= r; ++z)
                for (int x = -r; x <= r; ++x) {
                    const CellCoord cell{center.x + x, center.y + y, center.z + z};
                    if (m_resident.count(cell)) continue;
                    const double d = distanceTo(cell, focus);
                    if (d <= m_settings.loadRadius) candidates.emplace_back(d, cell);
                }
        std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
            return a.first != b.first ? a.first < b.first : a.second < b.second;
        });
        for (const auto& candidate : candidates) {
            if (int(changes.load.size()) >= m_settings.maxLoadsPerUpdate) break;
            changes.load.push_back(candidate.second);
            m_resident[candidate.second] = true;
        }
        return changes;
    }

    // ---- partitionScene ----

    namespace {
        json::Value emptyScene() {
            json::Value scene;
            scene.object()["format"] = "mge-scene";
            scene.object()["version"] = 1;
            scene.object()["entities"].array();
            return scene;
        }

        glm::dvec3 readPosition(const json::Value& entity) {
            const json::Value& p = entity["components"]["Transform"]["position"];
            return {p[std::size_t(0)].asNumber(), p[std::size_t(1)].asNumber(), p[std::size_t(2)].asNumber()};
        }

        bool hasParent(const json::Value& entity) {
            const json::Value& parent = entity["components"]["Parent"];
            return parent.isObject() && parent["entity"].isNumber() && parent["entity"].asNumber() >= 0.0;
        }
    } // namespace

    std::map<CellCoord, json::Value> partitionScene(const json::Value& scene, const WorldPartition& partition,
                                                    const glm::dvec3& origin) {
        std::map<CellCoord, json::Value> cells;
        const json::Value::Array& entities = scene["entities"].asArray();
        std::map<int, const json::Value*> byId;
        for (const json::Value& e : entities) byId[e.integer("id", -1)] = &e;
        // Root of each entity (cycles and missing parents end the walk)
        auto rootOf = [&](const json::Value& e) {
            const json::Value* current = &e;
            for (std::size_t guard = 0; guard < entities.size() && hasParent(*current); ++guard) {
                const auto it = byId.find((*current)["components"]["Parent"].integer("entity", -1));
                if (it == byId.end()) break;
                current = it->second;
            }
            return current;
        };
        std::map<const json::Value*, CellCoord> rootCell;
        for (const json::Value& e : entities) {
            const json::Value* root = rootOf(e);
            auto found = rootCell.find(root);
            if (found == rootCell.end())
                found = rootCell.emplace(root, partition.cellOf(origin + readPosition(*root))).first;
            const CellCoord cell = found->second;
            json::Value& out = cells[cell];
            if (out.isNull()) out = emptyScene();
            json::Value copy = e;
            if (!hasParent(e)) {
                // Root: position relative to the cell origin
                const glm::dvec3 local = origin + readPosition(e) - partition.cellOrigin(cell);
                json::Value::Object& transform = copy.object()["components"].object()["Transform"].object();
                transform["position"] = json::Value::Array{local.x, local.y, local.z};
            }
            out.object()["entities"].array().push_back(std::move(copy));
        }
        return cells;
    }

    // ---- CellStreamer ----

    CellStreamer::CellStreamer(Registry& registry, const Reflection& reflection, FloatingOrigin& origin,
                               const PartitionSettings& settings, Loader loader, JobSystem* jobs)
        : m_registry(registry), m_reflection(reflection), m_origin(origin), m_partition(settings),
          m_loader(std::move(loader)), m_jobs(jobs) {}

    CellStreamer::~CellStreamer() {
        for (auto& entry : m_pending)
            if (entry.second.valid()) entry.second.wait();
    }

    void CellStreamer::update(glm::vec3 focus) {
        finishLoads(false);
        startLoads(m_origin.toWorld(focus));
    }

    void CellStreamer::flush(glm::vec3 focus) {
        // Until no new cell is wanted: loads run, finish, and may make room for more
        for (int guard = 0; guard < 10000; ++guard) {
            startLoads(m_origin.toWorld(focus));
            if (m_pending.empty()) break;
            finishLoads(true);
        }
    }

    void CellStreamer::startLoads(const glm::dvec3& focus) {
        const WorldPartition::Changes changes = m_partition.update(focus);
        for (const CellCoord& cell : changes.unload) {
            if (auto it = m_cells.find(cell); it != m_cells.end()) {
                for (Entity e : it->second)
                    if (m_registry.valid(e)) m_registry.destroy(e);
                m_cells.erase(it);
                ++m_unloaded;
            }
        }
        for (const CellCoord& cell : changes.load) {
            if (m_pending.count(cell)) continue; // Unloaded and wanted again while loading: reuse the load
            if (m_jobs) {
                Loader loader = m_loader;
                m_pending.emplace(cell, m_jobs->submit([loader, cell] {
                    return loader ? loader(cell) : std::optional<json::Value>{};
                }));
            } else {
                std::promise<std::optional<json::Value>> done;
                done.set_value(m_loader ? m_loader(cell) : std::nullopt);
                m_pending.emplace(cell, done.get_future());
            }
        }
    }

    void CellStreamer::finishLoads(bool wait) {
        for (auto it = m_pending.begin(); it != m_pending.end();) {
            if (!wait && it->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
                ++it;
                continue;
            }
            std::optional<json::Value> scene;
            try {
                scene = it->second.get();
            } catch (const std::exception& e) {
                MGE_LOG_WARN("World", "Cell (", it->first.x, ", ", it->first.y, ", ", it->first.z,
                             ") failed to load: ", e.what());
            }
            if (!m_partition.resident(it->first)) {
                ++m_discarded; // Unloaded while loading
            } else if (scene) {
                instantiate(it->first, *scene);
            } else {
                m_cells[it->first]; // Empty cell: resident, nothing to create
            }
            it = m_pending.erase(it);
        }
    }

    void CellStreamer::instantiate(const CellCoord& cell, const json::Value& scene) {
        SceneLoadResult result = loadScene(m_registry, m_reflection, scene);
        for (std::string& w : result.warnings) m_warnings.push_back(std::move(w));
        if (!result) {
            MGE_LOG_WARN("World", "Cell (", cell.x, ", ", cell.y, ", ", cell.z, "): ", result.error);
            m_cells[cell];
            return;
        }
        // Cell-relative roots → local coordinates of the current floating origin
        const glm::vec3 offset = m_origin.toLocal(m_partition.cellOrigin(cell));
        for (Entity e : result.entities)
            if (Transform* t = m_registry.tryGet<Transform>(e); t && !m_registry.has<Parent>(e))
                t->position += offset;
        m_cells[cell] = std::move(result.entities);
    }

    const std::vector<Entity>* CellStreamer::cellEntities(const CellCoord& cell) const {
        const auto it = m_cells.find(cell);
        return it == m_cells.end() ? nullptr : &it->second;
    }

    CellStreamer::Stats CellStreamer::stats() const {
        Stats s;
        s.loaded = m_cells.size();
        s.pending = m_pending.size();
        for (const auto& entry : m_cells) s.entities += entry.second.size();
        s.discarded = m_discarded;
        s.unloaded = m_unloaded;
        return s;
    }

} // namespace mge
