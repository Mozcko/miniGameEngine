#pragma once

#include <mge/core/nav/GridPath.h>

#include <glm/glm.hpp>

#include <array>
#include <vector>

// Hex grids (#209): axial coordinates (q, r) for strategy, 4X and board games. Headless and deterministic.
// Layout conversions take the hex size (centre to corner) and the orientation.
namespace mge {

    enum class HexOrientation {
        PointyTop, // Rows offset horizontally
        FlatTop    // Columns offset vertically
    };

    // The six neighbours in a fixed order (east, then counter-clockwise for pointy-top)
    inline constexpr std::array<glm::ivec2, 6> kHexDirections = {glm::ivec2{1, 0},  glm::ivec2{1, -1},
                                                                 glm::ivec2{0, -1}, glm::ivec2{-1, 0},
                                                                 glm::ivec2{-1, 1}, glm::ivec2{0, 1}};

    // Number of steps between two hexes
    int hexDistance(glm::ivec2 a, glm::ivec2 b);
    // Centre of a hex in 2D world/pixel space, and the hex containing a point (cube rounding)
    glm::vec2 hexToPoint(glm::ivec2 hex, float size, HexOrientation orientation = HexOrientation::PointyTop);
    glm::ivec2 pointToHex(glm::vec2 point, float size,
                          HexOrientation orientation = HexOrientation::PointyTop);
    // All hexes within `radius` steps of `center` (center first, then ring by ring)
    std::vector<glm::ivec2> hexesInRange(glm::ivec2 center, int radius);

    // A* on an unbounded hex grid: cost(q, r) <= 0 → blocked (return 0 outside your map); every step costs
    // the cost of the hex entered. Returns start..goal inclusive, or empty if there is no path or
    // options.maxExpanded is reached (allowDiagonal / cutCorners do not apply to hexes).
    std::vector<glm::ivec2> findHexPath(glm::ivec2 start, glm::ivec2 goal, const GridCost& cost,
                                        const GridPathOptions& options = {});

} // namespace mge
