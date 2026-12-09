#include <mge/core/nav/HexGrid.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <queue>
#include <utility>

namespace mge {
    namespace {
        constexpr float kSqrt3 = 1.7320508f;

        struct OpenNode {
            float f;
            float h;
            std::uint64_t order; // Insertion order: deterministic tie-break
            glm::ivec2 hex;
        };
        struct OpenNodeGreater {
            bool operator()(const OpenNode& a, const OpenNode& b) const {
                if (a.f != b.f) return a.f > b.f;
                if (a.h != b.h) return a.h > b.h;
                return a.order > b.order;
            }
        };
        struct HexLess {
            bool operator()(const glm::ivec2& a, const glm::ivec2& b) const {
                return a.x != b.x ? a.x < b.x : a.y < b.y;
            }
        };
    }

    int hexDistance(glm::ivec2 a, glm::ivec2 b) {
        const glm::ivec2 d = a - b;
        return (std::abs(d.x) + std::abs(d.y) + std::abs(d.x + d.y)) / 2;
    }

    glm::vec2 hexToPoint(glm::ivec2 hex, float size, HexOrientation orientation) {
        const float q = static_cast<float>(hex.x);
        const float r = static_cast<float>(hex.y);
        if (orientation == HexOrientation::PointyTop)
            return size * glm::vec2(kSqrt3 * (q + r * 0.5f), 1.5f * r);
        return size * glm::vec2(1.5f * q, kSqrt3 * (r + q * 0.5f));
    }

    glm::ivec2 pointToHex(glm::vec2 point, float size, HexOrientation orientation) {
        if (size <= 0.0f) return {0, 0};
        const glm::vec2 p = point / size;
        float q = 0.0f;
        float r = 0.0f;
        if (orientation == HexOrientation::PointyTop) {
            q = (kSqrt3 / 3.0f) * p.x - (1.0f / 3.0f) * p.y;
            r = (2.0f / 3.0f) * p.y;
        } else {
            q = (2.0f / 3.0f) * p.x;
            r = -(1.0f / 3.0f) * p.x + (kSqrt3 / 3.0f) * p.y;
        }
        // Cube rounding: round all three, fix the one with the largest error
        const float s = -q - r;
        float rq = std::round(q);
        float rr = std::round(r);
        const float rs = std::round(s);
        const float dq = std::abs(rq - q);
        const float dr = std::abs(rr - r);
        const float ds = std::abs(rs - s);
        if (dq > dr && dq > ds)
            rq = -rr - rs;
        else if (dr > ds)
            rr = -rq - rs;
        return {static_cast<int>(rq), static_cast<int>(rr)};
    }

    std::vector<glm::ivec2> hexesInRange(glm::ivec2 center, int radius) {
        std::vector<glm::ivec2> result;
        if (radius < 0) return result;
        result.push_back(center);
        for (int ring = 1; ring <= radius; ring++) {
            // Start at direction 4 scaled by the ring, then walk the six sides
            glm::ivec2 hex = center + kHexDirections[4] * ring;
            for (int side = 0; side < 6; side++) {
                for (int step = 0; step < ring; step++) {
                    result.push_back(hex);
                    hex += kHexDirections[static_cast<std::size_t>(side)];
                }
            }
        }
        return result;
    }

    std::vector<glm::ivec2> findHexPath(glm::ivec2 start, glm::ivec2 goal, const GridCost& cost,
                                        const GridPathOptions& options) {
        if (!cost || cost(start.x, start.y) <= 0.0f || cost(goal.x, goal.y) <= 0.0f) return {};
        std::map<glm::ivec2, float, HexLess> gScore;
        std::map<glm::ivec2, glm::ivec2, HexLess> cameFrom;
        std::map<glm::ivec2, bool, HexLess> closed;
        std::priority_queue<OpenNode, std::vector<OpenNode>, OpenNodeGreater> open;
        std::uint64_t order = 0;

        gScore[start] = 0.0f;
        const float h0 = static_cast<float>(hexDistance(start, goal));
        open.push({h0, h0, order++, start});
        int expanded = 0;
        bool found = false;
        while (!open.empty()) {
            const OpenNode node = open.top();
            open.pop();
            if (closed[node.hex]) continue;
            if (node.hex == goal) {
                found = true;
                break;
            }
            closed[node.hex] = true;
            if (++expanded > options.maxExpanded) return {};
            const float g = gScore[node.hex];
            for (const glm::ivec2& d : kHexDirections) {
                const glm::ivec2 next = node.hex + d;
                if (closed.count(next) && closed[next]) continue;
                const float c = cost(next.x, next.y);
                if (c <= 0.0f) continue;
                const float tentative = g + c;
                const auto it = gScore.find(next);
                if (it != gScore.end() && tentative >= it->second) continue;
                gScore[next] = tentative;
                cameFrom[next] = node.hex;
                const float h = static_cast<float>(hexDistance(next, goal));
                open.push({tentative + h, h, order++, next});
            }
        }
        if (!found) return {};
        std::vector<glm::ivec2> path{goal};
        while (path.back() != start) path.push_back(cameFrom[path.back()]);
        std::reverse(path.begin(), path.end());
        return path;
    }
} // namespace mge
