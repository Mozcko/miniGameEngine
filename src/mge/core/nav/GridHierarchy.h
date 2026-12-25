#pragma once

#include <mge/core/Jobs.h>
#include <mge/core/nav/GridPath.h>

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <vector>

// Hierarchical pathfinding (#518; HPA*, Botea et al. 2004) for large grids that many units walk on. The grid
// is split into chunks. Where two of them touch there are portals, and the distances between the portals of a
// chunk are known beforehand. A search goes through the portals first, and then finds the cells in between
// with small searches that look past the next portals, so the way isn't bound to them. The paths are at most
// a few percent longer than those of findGridPath. Headless and deterministic.
namespace mge {

    namespace nav_detail {
        class AStar;
    }

    struct GridHierarchyOptions {
        int chunkSize = 32; // Cells along each side of a chunk, 8–64
        // As in GridPathOptions
        bool allowDiagonal = true;
        bool cutCorners = false;
    };

    class GridHierarchy {
    public:
        GridHierarchy() = default;
        // costs: size.x * size.y values, row by row, as for findGridPath (<= 0: blocked, otherwise >= 1; with
        // cheaper cells the paths get longer than they had to be). The jobs only make it faster.
        GridHierarchy(glm::ivec2 size, std::vector<float> costs, const GridHierarchyOptions& options = {},
                      JobSystem* jobs = nullptr);

        glm::ivec2 size() const { return m_size; }
        const GridHierarchyOptions& options() const { return m_options; }
        float cost(glm::ivec2 cell) const { return inside(cell) ? m_costs[index(cell)] : 0.0f; }

        // Changes the map: a new building, a broken door. Takes effect with the next update(), which only
        // looks at the chunks around the changes.
        void setCost(glm::ivec2 cell, float cost);
        void update(JobSystem* jobs = nullptr);

        // The cells from start to goal (both included), or empty when there is no way or an end is blocked.
        // Several threads can search at the same time, while nobody calls update().
        std::vector<glm::ivec2> findPath(glm::ivec2 start, glm::ivec2 goal,
                                         GridPathScratch* scratch = nullptr) const;
        // Whether there is a way between two cells. Costs next to nothing
        bool connected(glm::ivec2 a, glm::ivec2 b) const;

        std::size_t portalCount() const { return m_portals.size(); }
        std::size_t memoryBytes() const;

    private:
        // The cells of a border between two chunks where ways cross it, counted from its first cell
        using Border = std::vector<std::uint8_t>;
        struct Chunk {
            // Portals: left, right, upper and lower border; first[i] is the first one of each, first[4] the
            // count
            std::array<std::uint32_t, 5> first{};
            std::vector<float> ways;           // From each portal (row) to each other
            std::vector<std::uint16_t> labels; // Per cell: those with the same are connected inside the
                                               // chunk. Empty when all are free. kBlocked: none
            std::uint32_t labelCount = 0;
            std::uint32_t firstPortal = 0; // In m_portals
            std::uint32_t firstLabel = 0;  // In m_regions
        };
        struct Portal {
            glm::ivec2 cell{0};
            std::uint32_t other = 0; // The portal on the other side of the border
            std::uint32_t chunk = 0;
        };
        struct Change {
            glm::ivec2 cell{0};
            float cost = 0.0f;
        };
        static constexpr std::uint16_t kBlocked = 0xffff;

        bool inside(glm::ivec2 cell) const {
            return cell.x >= 0 && cell.y >= 0 && cell.x < m_size.x && cell.y < m_size.y;
        }
        std::size_t index(glm::ivec2 cell) const {
            return static_cast<std::size_t>(cell.y) * static_cast<std::size_t>(m_size.x) +
                   static_cast<std::size_t>(cell.x);
        }
        glm::ivec2 chunkOf(glm::ivec2 cell) const { return cell / m_options.chunkSize; }
        std::size_t chunkIndex(glm::ivec2 chunk) const {
            return static_cast<std::size_t>(chunk.y) * static_cast<std::size_t>(m_chunkCount.x) +
                   static_cast<std::size_t>(chunk.x);
        }
        glm::ivec2 chunkSize(glm::ivec2 chunk) const {
            return glm::min(glm::ivec2(m_options.chunkSize), m_size - chunk * m_options.chunkSize);
        }
        const float* chunkCosts(glm::ivec2 chunk) const {
            return m_costs.data() + index(chunk * m_options.chunkSize);
        }

        Border findBorder(glm::ivec2 chunk, bool lower) const;
        void buildChunks(const std::vector<std::uint32_t>& chunks, JobSystem* jobs);
        void buildChunk(std::size_t index, GridPathScratch::Data& data);
        void labelCells(glm::ivec2 chunk, Chunk& to) const;
        void connectChunks();
        std::uint32_t regionOf(glm::ivec2 cell) const;
        GridPathOptions stepRules(int maxExpanded) const;
        float straight(glm::ivec2 from, glm::ivec2 to) const;
        float pathCost(const std::vector<glm::ivec2>& path) const;
        std::vector<glm::ivec2> findRoute(glm::ivec2 start, glm::ivec2 goal,
                                          GridPathScratch::Data& data) const;
        std::vector<glm::ivec2> findIn(nav_detail::AStar& search, glm::ivec2 corner, int chunks,
                                       int maxExpanded, glm::ivec2 from, glm::ivec2 to,
                                       GridPathScratch::Data& data) const;
        std::vector<glm::ivec2> follow(const std::vector<glm::ivec2>& route,
                                       GridPathScratch::Data& data) const;

        glm::ivec2 m_size{0};
        GridHierarchyOptions m_options;
        std::vector<float> m_costs;
        std::vector<Change> m_changes;
        glm::ivec2 m_chunkCount{0};
        std::vector<Chunk> m_chunks;
        std::vector<Border> m_right; // Per chunk: to the next one on the right, and to the one below
        std::vector<Border> m_lower;
        std::vector<Portal> m_portals;        // Of all chunks
        std::vector<std::uint32_t> m_regions; // Per label of all chunks: equal when there is a way
    };

    // A search on a worker thread (app.jobs()): no update() until the future is ready
    inline std::future<std::vector<glm::ivec2>> findGridPathAsync(JobSystem& jobs,
                                                                  std::shared_ptr<const GridHierarchy> map,
                                                                  glm::ivec2 start, glm::ivec2 goal) {
        return jobs.submit([map = std::move(map), start, goal] { return map->findPath(start, goal); });
    }

} // namespace mge
