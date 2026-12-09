#include <mge/core/nav/GridPath.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <queue>

namespace mge {

    namespace {

        constexpr float kSqrt2 = 1.41421356237f;

        struct OpenNode {
            float f;
            float h;
            std::uint32_t index;
        };

        // Lowest f first; ties prefer the node closer to the goal, then the lower cell index (deterministic)
        struct OpenNodeGreater {
            bool operator()(const OpenNode& a, const OpenNode& b) const {
                if (a.f != b.f) return a.f > b.f;
                if (a.h != b.h) return a.h > b.h;
                return a.index > b.index;
            }
        };

        // Octile distance with diagonals, Manhattan without. Scaled by the cheapest possible cell cost (1).
        float heuristic(glm::ivec2 a, glm::ivec2 b, bool diagonal) {
            const float dx = static_cast<float>(std::abs(a.x - b.x));
            const float dy = static_cast<float>(std::abs(a.y - b.y));
            if (!diagonal) return dx + dy;
            return (dx + dy) + (kSqrt2 - 2.0f) * std::min(dx, dy);
        }

    } // namespace

    std::vector<glm::ivec2> findGridPath(glm::ivec2 size, glm::ivec2 start, glm::ivec2 goal,
                                         const GridCost& cost, const GridPathOptions& options) {
        if (size.x <= 0 || size.y <= 0 || !cost) return {};
        const auto inside = [&](glm::ivec2 p) {
            return p.x >= 0 && p.y >= 0 && p.x < size.x && p.y < size.y;
        };
        if (!inside(start) || !inside(goal)) return {};
        const auto cellCost = [&](glm::ivec2 p) { return cost(p.x, p.y); };
        if (cellCost(start) <= 0.0f || cellCost(goal) <= 0.0f) return {};
        if (start == goal) return {start};

        const auto toIndex = [&](glm::ivec2 p) {
            return static_cast<std::uint32_t>(p.y) * static_cast<std::uint32_t>(size.x) +
                   static_cast<std::uint32_t>(p.x);
        };
        const auto toCell = [&](std::uint32_t i) {
            return glm::ivec2(static_cast<int>(i % static_cast<std::uint32_t>(size.x)),
                              static_cast<int>(i / static_cast<std::uint32_t>(size.x)));
        };

        const std::size_t cellCount = static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y);
        constexpr std::uint32_t kNone = std::numeric_limits<std::uint32_t>::max();
        std::vector<float> gScore(cellCount, std::numeric_limits<float>::infinity());
        std::vector<std::uint32_t> cameFrom(cellCount, kNone);
        std::vector<bool> closed(cellCount, false);
        std::priority_queue<OpenNode, std::vector<OpenNode>, OpenNodeGreater> open;

        const std::uint32_t startIndex = toIndex(start);
        const std::uint32_t goalIndex = toIndex(goal);
        gScore[startIndex] = 0.0f;
        const float h0 = heuristic(start, goal, options.allowDiagonal);
        open.push({h0, h0, startIndex});

        // Fixed neighbour order (orthogonal first) keeps the result deterministic
        static constexpr glm::ivec2 kOrthogonal[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        static constexpr glm::ivec2 kDiagonal[4] = {{1, 1}, {-1, 1}, {1, -1}, {-1, -1}};

        int expanded = 0;
        while (!open.empty()) {
            const OpenNode node = open.top();
            open.pop();
            if (closed[node.index]) continue; // Stale entry (a cheaper one was already expanded)
            if (node.index == goalIndex) break;
            closed[node.index] = true;
            if (++expanded > options.maxExpanded) return {};

            const glm::ivec2 cell = toCell(node.index);
            const auto relax = [&](glm::ivec2 next, float stepFactor) {
                if (!inside(next)) return;
                const std::uint32_t nextIndex = toIndex(next);
                if (closed[nextIndex]) return;
                const float c = cellCost(next);
                if (c <= 0.0f) return;
                const float tentative = gScore[node.index] + c * stepFactor;
                if (tentative < gScore[nextIndex]) {
                    gScore[nextIndex] = tentative;
                    cameFrom[nextIndex] = node.index;
                    const float h = heuristic(next, goal, options.allowDiagonal);
                    open.push({tentative + h, h, nextIndex});
                }
            };

            for (const glm::ivec2& d : kOrthogonal) relax(cell + d, 1.0f);
            if (options.allowDiagonal) {
                for (const glm::ivec2& d : kDiagonal) {
                    const glm::ivec2 a(cell.x + d.x, cell.y);
                    const glm::ivec2 b(cell.x, cell.y + d.y);
                    const bool sideA = inside(a) && cellCost(a) > 0.0f;
                    const bool sideB = inside(b) && cellCost(b) > 0.0f;
                    // Without corner cutting both orthogonal sides must be free; with it, at least one
                    if (options.cutCorners ? (sideA || sideB) : (sideA && sideB)) relax(cell + d, kSqrt2);
                }
            }
        }

        if (cameFrom[goalIndex] == kNone) return {};
        std::vector<glm::ivec2> path;
        for (std::uint32_t i = goalIndex; i != kNone; i = cameFrom[i]) path.push_back(toCell(i));
        std::reverse(path.begin(), path.end());
        return path;
    }

} // namespace mge
