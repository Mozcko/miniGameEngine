#pragma once

#include <mge/core/Jobs.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <vector>

// A* pathfinding on a 2D grid (#231): the first piece of navigation (#209) for top-down, tactics, colony and
// tile-based games. Headless and deterministic: the same input always gives the same path.
namespace mge {

    struct GridPathOptions {
        bool allowDiagonal = true;
        // Diagonal moves need both orthogonal neighbours free; with cutCorners, one free neighbour is enough
        // (moving between two blocked cells is never allowed)
        bool cutCorners = false;
        int maxExpanded = 100000; // Give up (empty path) after expanding this many cells
        // Every free cell costs 1, whatever its cost says. Finds the path with Jump Point Search (#498): as
        // short as the one of A*, though it can be another one of the shortest. Many times faster when the
        // way leads around large obstacles, through rooms or nowhere, which makes A* look at most of the map.
        // For short ways across open ground A* is faster. (findGridPath only, not hex grids or flow fields.)
        bool uniformCost = false;
    };

    // cost(x, y) <= 0 → blocked; otherwise the cost of entering that cell (1 = normal ground). A search asks
    // once for each cell it gets to (with uniformCost: for whole blocks of 64 × 64 cells), and once more for
    // both ends.
    using GridCost = std::function<float(int x, int y)>;

    // The working memory of the searches (#498), to reuse between queries: each one only has to reset the
    // rows that the one before touched. For one thread at a time.
    class GridPathScratch {
    public:
        GridPathScratch();
        ~GridPathScratch();
        GridPathScratch(GridPathScratch&& other) noexcept;
        GridPathScratch& operator=(GridPathScratch&& other) noexcept;

        std::size_t memoryBytes() const; // About 9 per cell of the largest grid, plus the open list

        struct Data; // Internal
        Data& data();

    private:
        std::unique_ptr<Data> m_data;
    };

    // Returns the cells from start to goal (both included), or an empty vector if there is no path, an end
    // point is outside the grid or blocked, or maxExpanded was reached. Diagonal steps cost √2 × cell cost.
    // Without a scratch, each thread reuses its own (freed after each search when it needs more than 16 MB).
    std::vector<glm::ivec2> findGridPath(glm::ivec2 size, glm::ivec2 start, glm::ivec2 goal,
                                         const GridCost& cost, const GridPathOptions& options = {},
                                         GridPathScratch* scratch = nullptr);

    // The same with the costs in an array: costs[y * size.x + x], size.x * size.y values
    std::vector<glm::ivec2> findGridPath(glm::ivec2 size, glm::ivec2 start, glm::ivec2 goal,
                                         const float* costs, const GridPathOptions& options = {},
                                         GridPathScratch* scratch = nullptr);

    // The same on a worker thread (app.jobs()). `cost` is copied and called from that thread, so it must
    // only read data that nobody changes until the future is ready (e.g. a snapshot of the map).
    inline std::future<std::vector<glm::ivec2>> findGridPathAsync(JobSystem& jobs, glm::ivec2 size,
                                                                  glm::ivec2 start, glm::ivec2 goal,
                                                                  GridCost cost,
                                                                  GridPathOptions options = {}) {
        return jobs.submit([size, start, goal, cost = std::move(cost), options] {
            return findGridPath(size, start, goal, cost, options);
        });
    }

} // namespace mge
