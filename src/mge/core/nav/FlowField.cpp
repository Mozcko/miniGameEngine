#include <mge/core/nav/FlowField.h>

#include <algorithm>
#include <cmath>
#include <queue>

namespace mge {
    namespace {
        // Neighbour order (fixed → deterministic ties): 4 orthogonal, then 4 diagonal
        constexpr glm::ivec2 kOffsets[8] = {{1, 0}, {-1, 0}, {0, 1},  {0, -1},
                                            {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
        constexpr float kSqrt2 = 1.41421356f;

        struct Node {
            float distance;
            std::uint32_t index;
        };
        struct NodeGreater {
            bool operator()(const Node& a, const Node& b) const {
                if (a.distance != b.distance) return a.distance > b.distance;
                return a.index > b.index;
            }
        };
    }

    bool FlowField::build(glm::ivec2 size, const std::vector<glm::ivec2>& goals, const GridCost& cost,
                          const GridPathOptions& options) {
        m_size = glm::max(size, glm::ivec2(0));
        const std::size_t count = static_cast<std::size_t>(m_size.x) * static_cast<std::size_t>(m_size.y);
        m_distance.assign(count, kUnreachable);
        m_next.assign(count, -1);
        if (count == 0 || !cost) return false;

        std::vector<float> cellCost(count);
        for (int y = 0; y < m_size.y; y++)
            for (int x = 0; x < m_size.x; x++) cellCost[index({x, y})] = cost(x, y);
        const auto walkable = [&](glm::ivec2 c) { return inside(c) && cellCost[index(c)] > 0.0f; };
        // A move from `from` in direction k is allowed (same diagonal rules as findGridPath)
        const auto canMove = [&](glm::ivec2 from, int k) {
            const glm::ivec2 to = from + kOffsets[k];
            if (!walkable(to)) return false;
            if (k < 4) return true;
            if (!options.allowDiagonal) return false;
            const bool a = walkable({to.x, from.y});
            const bool b = walkable({from.x, to.y});
            return options.cutCorners ? (a || b) : (a && b);
        };

        std::priority_queue<Node, std::vector<Node>, NodeGreater> open;
        for (const glm::ivec2& goal : goals) {
            if (!walkable(goal)) continue;
            const std::size_t i = index(goal);
            if (m_distance[i] == 0.0f) continue;
            m_distance[i] = 0.0f;
            open.push({0.0f, static_cast<std::uint32_t>(i)});
        }
        if (open.empty()) return false;

        // Dijkstra backwards: moving from a neighbour n into c costs cost(c) (× √2 diagonally), the same
        // as A* charges for entering c
        while (!open.empty()) {
            const Node node = open.top();
            open.pop();
            if (node.distance > m_distance[node.index]) continue;
            const glm::ivec2 cell(static_cast<int>(node.index % static_cast<std::uint32_t>(m_size.x)),
                                  static_cast<int>(node.index / static_cast<std::uint32_t>(m_size.x)));
            const float enter = cellCost[node.index];
            for (int k = 0; k < 8; k++) {
                const glm::ivec2 from = cell - kOffsets[k];
                if (!walkable(from) || !canMove(from, k)) continue;
                const float d = node.distance + enter * (k < 4 ? 1.0f : kSqrt2);
                const std::size_t fi = index(from);
                if (d < m_distance[fi]) {
                    m_distance[fi] = d;
                    open.push({d, static_cast<std::uint32_t>(fi)});
                }
            }
        }

        // Direction: the neighbour that lies on a shortest path (distance(n) + step cost == distance(c))
        for (int y = 0; y < m_size.y; y++) {
            for (int x = 0; x < m_size.x; x++) {
                const glm::ivec2 cell(x, y);
                const std::size_t i = index(cell);
                if (m_distance[i] == kUnreachable || m_distance[i] == 0.0f) continue;
                float best = kUnreachable;
                for (int k = 0; k < 8; k++) {
                    if (!canMove(cell, k)) continue;
                    const glm::ivec2 to = cell + kOffsets[k];
                    const float through =
                        m_distance[index(to)] + cellCost[index(to)] * (k < 4 ? 1.0f : kSqrt2);
                    if (through < best - 1e-5f) {
                        best = through;
                        m_next[i] = static_cast<std::int8_t>(k);
                    }
                }
            }
        }
        return true;
    }

    float FlowField::distance(glm::ivec2 cell) const {
        return inside(cell) ? m_distance[index(cell)] : kUnreachable;
    }

    glm::ivec2 FlowField::next(glm::ivec2 cell) const {
        if (!inside(cell)) return cell;
        const std::int8_t k = m_next[index(cell)];
        return k < 0 ? cell : cell + kOffsets[k];
    }

    glm::vec2 FlowField::direction(glm::ivec2 cell) const {
        if (!inside(cell)) return glm::vec2(0.0f);
        const std::int8_t k = m_next[index(cell)];
        return k < 0 ? glm::vec2(0.0f) : glm::normalize(glm::vec2(kOffsets[k]));
    }

    glm::vec2 FlowField::sample(glm::vec2 position) const {
        const glm::ivec2 own(static_cast<int>(std::floor(position.x)),
                             static_cast<int>(std::floor(position.y)));
        // On a goal or an unreachable cell there is nowhere to go
        if (!reachable(own) || distance(own) == 0.0f) return glm::vec2(0.0f);
        // Blend the directions of the four cells whose centres surround the position
        const glm::vec2 p = position - 0.5f;
        const glm::ivec2 base(static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y)));
        const glm::vec2 f = p - glm::vec2(base);
        glm::vec2 sum(0.0f);
        for (int j = 0; j < 2; j++) {
            for (int i = 0; i < 2; i++) {
                const glm::ivec2 c = base + glm::ivec2(i, j);
                if (!reachable(c)) continue;
                sum += direction(c) * ((i ? f.x : 1.0f - f.x) * (j ? f.y : 1.0f - f.y));
            }
        }
        const float length = glm::length(sum);
        return length > 1e-4f ? sum / length : direction(own);
    }

    std::vector<glm::ivec2> FlowField::trace(glm::ivec2 start) const {
        std::vector<glm::ivec2> path;
        if (!reachable(start)) return path;
        glm::ivec2 cell = start;
        path.push_back(cell);
        const std::size_t limit = m_distance.size();
        while (distance(cell) > 0.0f && path.size() <= limit) {
            cell = next(cell);
            path.push_back(cell);
        }
        return path;
    }

    namespace steering {
        glm::vec2 seek(glm::vec2 position, glm::vec2 target, float maxSpeed) {
            const glm::vec2 to = target - position;
            const float length = glm::length(to);
            return length > 1e-6f ? to * (maxSpeed / length) : glm::vec2(0.0f);
        }

        glm::vec2 arrive(glm::vec2 position, glm::vec2 target, float maxSpeed, float slowRadius) {
            const glm::vec2 to = target - position;
            const float length = glm::length(to);
            if (length <= 1e-6f) return glm::vec2(0.0f);
            const float speed = slowRadius > 0.0f ? maxSpeed * std::min(length / slowRadius, 1.0f) : maxSpeed;
            return to * (speed / length);
        }

        glm::vec2 separation(glm::vec2 position, const std::vector<glm::vec2>& neighbours, float radius,
                             float strength) {
            glm::vec2 push(0.0f);
            if (radius <= 0.0f) return push;
            for (const glm::vec2& other : neighbours) {
                const glm::vec2 away = position - other;
                const float distance = glm::length(away);
                if (distance <= 1e-6f || distance >= radius) continue;
                push += away / distance * (strength * (1.0f - distance / radius));
            }
            return push;
        }

        glm::vec2 steer(glm::vec2 velocity, glm::vec2 desired, float maxAccel, float maxSpeed, float dt) {
            glm::vec2 change = desired - velocity;
            const float maxChange = maxAccel * dt;
            const float length = glm::length(change);
            if (length > maxChange && length > 0.0f) change *= maxChange / length;
            glm::vec2 result = velocity + change;
            const float speed = glm::length(result);
            if (speed > maxSpeed && speed > 0.0f) result *= maxSpeed / speed;
            return result;
        }
    } // namespace steering
} // namespace mge
