#pragma once

#include <mge/core/Json.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/serial/Reflection.h>
#include <mge/core/world/FloatingOrigin.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <future>
#include <map>
#include <optional>
#include <string>
#include <vector>

// Large worlds (#224): world partition. A scene is split into square cells (xz, or cubes with `vertical`)
// that are loaded around the focus and unloaded with hysteresis, like ChunkStreamer does for voxels:
//   WorldPartition – which cells should be resident (pure logic, double-precision world coordinates)
//   partitionScene  – splits a scene (saveScene JSON) into one scene per cell, positions relative to the cell
//   CellStreamer    – loads cell scenes on app.jobs() (read / parse / generate on a worker), instantiates
//   them
//                     on the main thread at the right local position (FloatingOrigin), destroys unloaded
//                     cells
namespace mge {

    class JobSystem;

    struct PartitionSettings {
        double cellSize = 256.0;
        double loadRadius = 512.0;   // Cells whose nearest point is within this distance of the focus load…
        double unloadRadius = 640.0; // …and unload beyond this one (hysteresis: ≥ loadRadius)
        bool vertical = false;       // false: 2D grid on xz (cell y is always 0); true: 3D cells
        int maxLoadsPerUpdate = 4;   // New loads started per update (nearest first) – spreads the work
    };

    struct CellCoord {
        int x = 0, y = 0, z = 0;
        bool operator==(const CellCoord& o) const { return x == o.x && y == o.y && z == o.z; }
        bool operator!=(const CellCoord& o) const { return !(*this == o); }
        bool operator<(const CellCoord& o) const {
            return x != o.x ? x < o.x : (y != o.y ? y < o.y : z < o.z);
        }
    };

    class WorldPartition {
    public:
        struct Changes {
            std::vector<CellCoord> load;   // Nearest first, at most maxLoadsPerUpdate
            std::vector<CellCoord> unload; // Resident cells now beyond unloadRadius
        };

        explicit WorldPartition(const PartitionSettings& settings = {});
        const PartitionSettings& settings() const { return m_settings; }

        CellCoord cellOf(const glm::dvec3& world) const;
        glm::dvec3 cellOrigin(const CellCoord& cell) const; // Minimum corner (y = 0 for 2D cells)
        double distanceTo(const CellCoord& cell,
                          const glm::dvec3& world) const; // To the cell's nearest point

        // Cells to load / unload for this focus. Returned loads count as resident from now on; unloads are
        // removed. markUnloaded() drops a cell whose load failed or was cancelled.
        Changes update(const glm::dvec3& focus);
        bool resident(const CellCoord& cell) const { return m_resident.count(cell) != 0; }
        std::size_t residentCount() const { return m_resident.size(); }
        void markUnloaded(const CellCoord& cell) { m_resident.erase(cell); }

    private:
        PartitionSettings m_settings;
        std::map<CellCoord, bool> m_resident;
    };

    // Splits a scene (saveScene format) into cells by the position of each root entity (an entity without a
    // Parent; its children go with it). Root positions become relative to the cell origin, so each cell scene
    // keeps float precision. `origin` is the world position the scene's coordinates are relative to.
    std::map<CellCoord, json::Value> partitionScene(const json::Value& scene, const WorldPartition& partition,
                                                    const glm::dvec3& origin = glm::dvec3(0.0));

    class CellStreamer {
    public:
        // Returns the cell's scene (saveScene format, positions relative to the cell origin) or nullopt when
        // the cell is empty. Runs on a worker when a JobSystem is given: no main-thread state.
        using Loader = std::function<std::optional<json::Value>(const CellCoord& cell)>;

        struct Stats {
            std::size_t loaded = 0;    // Cells instantiated
            std::size_t pending = 0;   // Loads running
            std::size_t entities = 0;  // Entities owned by resident cells
            std::size_t discarded = 0; // Loads finished after their cell was unloaded
            std::size_t unloaded = 0;  // Cells destroyed so far
        };

        CellStreamer(Registry& registry, const Reflection& reflection, FloatingOrigin& origin,
                     const PartitionSettings& settings, Loader loader, JobSystem* jobs = nullptr);
        ~CellStreamer(); // Waits for running loads (their results are dropped)
        CellStreamer(const CellStreamer&) = delete;
        CellStreamer& operator=(const CellStreamer&) = delete;

        // Main thread, once per frame: focus in local coordinates (e.g. the player's Transform)
        void update(glm::vec3 focus); // By value: instantiating cells may move component storage
        // Blocks until every running load is done and instantiated (loading screens, tests)
        void flush(glm::vec3 focus);

        const WorldPartition& partition() const { return m_partition; }
        const std::vector<Entity>* cellEntities(const CellCoord& cell) const;
        Stats stats() const;
        const std::vector<std::string>& warnings() const { return m_warnings; }

    private:
        void startLoads(const glm::dvec3& focus);
        void finishLoads(bool wait);
        void instantiate(const CellCoord& cell, const json::Value& scene);

        Registry& m_registry;
        const Reflection& m_reflection;
        FloatingOrigin& m_origin;
        WorldPartition m_partition;
        Loader m_loader;
        JobSystem* m_jobs;
        std::map<CellCoord, std::future<std::optional<json::Value>>> m_pending;
        std::map<CellCoord, std::vector<Entity>> m_cells;
        std::vector<std::string> m_warnings;
        std::size_t m_discarded = 0;
        std::size_t m_unloaded = 0;
    };

} // namespace mge
