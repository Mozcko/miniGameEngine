#pragma once

#include <mge/core/nav/GridPath.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>

// What A* (GridPath.cpp) and Jump Point Search (JumpPoints.cpp) share (#498). Internal to mge_core.
namespace mge::nav_detail {

    constexpr float kSqrt2 = 1.41421356237f;
    constexpr float kInfinity = std::numeric_limits<float>::infinity();

    // One search: both ends are free cells of the grid, and not the same one
    struct GridQuery {
        glm::ivec2 size;
        glm::ivec2 start;
        glm::ivec2 goal;
        const float* values;      // The costs row by row, or null
        const GridCost* function; // The costs when there are no values
        GridPathOptions options;
        std::ptrdiff_t stride = size.x; // From a row of values to the next one: larger for a part of a grid

        float cost(int x, int y) const {
            return values ? values[static_cast<std::ptrdiff_t>(y) * stride + x] : (*function)(x, y);
        }

        // Octile distance to the goal with diagonals, Manhattan without. Scaled by the cheapest possible cell
        // cost (1).
        float heuristic(int x, int y) const {
            const float dx = static_cast<float>(std::abs(x - goal.x));
            const float dy = static_cast<float>(std::abs(y - goal.y));
            if (!options.allowDiagonal) return dx + dy;
            return (dx + dy) + (kSqrt2 - 2.0f) * std::min(dx, dy);
        }
    };

    // Cells as one number, y above x: they sort like y * width + x, and give x and y back without dividing
    struct CellPacking {
        explicit CellPacking(glm::ivec2 size) {
            while ((std::int64_t{1} << xBits) < size.x) xBits++;
            int yBits = 0;
            while ((std::int64_t{1} << yBits) < size.y) yBits++;
            bits = std::max(xBits + yBits, 1);
            xMask = (1u << xBits) - 1u;
        }

        std::uint32_t pack(int x, int y) const {
            return (static_cast<std::uint32_t>(y) << xBits) | static_cast<std::uint32_t>(x);
        }
        int x(std::uint32_t cell) const { return static_cast<int>(cell & xMask); }
        int y(std::uint32_t cell) const { return static_cast<int>(cell >> xBits); }

        int xBits = 0; // Below 32: x is an int
        int bits = 0;  // Of the whole number; grids that need more than 32 have too many cells anyway
        std::uint32_t xMask = 0;
    };

} // namespace mge::nav_detail
