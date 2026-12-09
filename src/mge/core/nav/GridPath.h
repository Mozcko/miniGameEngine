#pragma once

#include <mge/core/Jobs.h>

#include <glm/glm.hpp>

#include <functional>
#include <future>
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
    };

    // cost(x, y) <= 0 → blocked; otherwise the cost of entering that cell (1 = normal ground)
    using GridCost = std::function<float(int x, int y)>;

    // Returns the cells from start to goal (both included), or an empty vector if there is no path, an end
    // point is outside the grid or blocked, or maxExpanded was reached. Diagonal steps cost √2 × cell cost.
    std::vector<glm::ivec2> findGridPath(glm::ivec2 size, glm::ivec2 start, glm::ivec2 goal,
                                         const GridCost& cost, const GridPathOptions& options = {});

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
