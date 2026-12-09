#pragma once

#include <mge/core/nav/GridPath.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <limits>
#include <vector>

// Flow fields (#209): one Dijkstra pass from the goal(s) gives every cell its distance and the direction to
// walk, so any number of agents can head for the same goal with a lookup each (tower defense, RTS, bullet
// heaven hordes). Headless and deterministic. Rebuild it when the goal moves to another cell or the grid
// changes; on large maps that is a good job for app.jobs().
namespace mge {

    class FlowField {
    public:
        static constexpr float kUnreachable = std::numeric_limits<float>::infinity();

        // Builds the field towards the nearest of `goals` (cells outside the grid or blocked are ignored).
        // Uses the same cost and diagonal rules as findGridPath. Returns false if no goal is usable.
        bool build(glm::ivec2 size, const std::vector<glm::ivec2>& goals, const GridCost& cost,
                   const GridPathOptions& options = {});

        glm::ivec2 size() const { return m_size; }
        bool inside(glm::ivec2 cell) const {
            return cell.x >= 0 && cell.y >= 0 && cell.x < m_size.x && cell.y < m_size.y;
        }

        // Path cost from the cell to the nearest goal (kUnreachable if blocked, outside or cut off)
        float distance(glm::ivec2 cell) const;
        bool reachable(glm::ivec2 cell) const { return distance(cell) != kUnreachable; }
        // The next cell on a shortest path (the cell itself at a goal or when unreachable)
        glm::ivec2 next(glm::ivec2 cell) const;
        // Unit direction to the next cell's centre ((0, 0) at a goal or when unreachable)
        glm::vec2 direction(glm::ivec2 cell) const;
        // Direction at a continuous position (cell (x, y) covers [x, x+1) × [y, y+1)): bilinear blend of the
        // four nearest cell directions, renormalised, so agents turn smoothly instead of in 45° steps.
        // Unreachable neighbours are skipped; returns (0, 0) when none is reachable.
        glm::vec2 sample(glm::vec2 position) const;

        // Follows next() from a cell to a goal (inclusive); empty if unreachable. Useful for tests and debug
        std::vector<glm::ivec2> trace(glm::ivec2 start) const;

    private:
        std::size_t index(glm::ivec2 cell) const {
            return static_cast<std::size_t>(cell.y) * static_cast<std::size_t>(m_size.x) +
                   static_cast<std::size_t>(cell.x);
        }

        glm::ivec2 m_size{0, 0};
        std::vector<float> m_distance;
        std::vector<std::int8_t> m_next; // Neighbour index 0..7, or -1 (goal / unreachable)
    };

    // Steering helpers (#209) for top-down agents in 2D (use x/z for 3D ground agents). Each returns a
    // desired velocity or a correction; combine them, then apply with steer().
    namespace steering {
        // Full speed towards the target
        glm::vec2 seek(glm::vec2 position, glm::vec2 target, float maxSpeed);
        // Like seek, slowing down linearly inside slowRadius and stopping on the target
        glm::vec2 arrive(glm::vec2 position, glm::vec2 target, float maxSpeed, float slowRadius);
        // Push away from neighbours closer than `radius`, stronger the closer they are (local avoidance
        // between agents). Neighbours exactly on `position` are skipped (that includes the agent itself).
        glm::vec2 separation(glm::vec2 position, const std::vector<glm::vec2>& neighbours, float radius,
                             float strength);
        // Turns the current velocity towards the desired one with at most maxAccel × dt change, then clamps
        // the speed to maxSpeed
        glm::vec2 steer(glm::vec2 velocity, glm::vec2 desired, float maxAccel, float maxSpeed, float dt);
    } // namespace steering

} // namespace mge
