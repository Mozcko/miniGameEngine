#pragma once

#include <mge/core/nav/NavAgent.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <vector>

// Orders for groups of units (#517), as in a strategy game: they walk around the obstacles of a grid (one
// FlowField per goal, whatever the number of units) and end in formation, each in its own place. Headless
// and deterministic; on the ground plane, x/z.
//
//   GroupOrders orders;
//   orders.setMap({128, 128}, costs, mapping);          // costs as for findGridPath: 0 = blocked
//   addGroupOrderSystem(world, orders);
//   registry.add<NavAgent>(unit); …                     // Speed and radius
//   orders.move(registry, selection.entities(registry), target, {Formation::Wedge});
//
// Units that got an order once keep their place: they go back when others push them aside.
namespace mge {

    enum class Formation : std::uint8_t {
        Box,    // As wide as deep
        Line,   // About four times as wide as deep
        Column, // About four times as deep as wide
        Wedge,  // One in front, then two, three, …
        Circle
    };

    // The places of a formation of `count` around (0, 0), the front ones first: x to the right, y forward.
    // Neighbours are `spacing` apart
    std::vector<glm::vec2> formationOffsets(Formation formation, std::size_t count, float spacing);

    struct UnitMove {
        glm::vec2 goal{0.0f};  // Of the group; world x/z
        glm::vec2 place{0.0f}; // The unit's own
        float pace = 0.0f;     // 0 = as fast as it can

        bool operator==(const UnitMove& o) const {
            return goal == o.goal && place == o.place && pace == o.pace;
        }
    };

    // Component, next to a NavAgent: what a unit was told. Added by GroupOrders::move
    struct UnitOrders {
        std::vector<UnitMove> moves; // The first one is what it is doing
        bool hold = false;           // Written by the game: stands still for now (it is shooting, …)
        bool hasPost = false;
        glm::vec2 post{0.0f}; // Where it stays when it has nothing to do

        bool moving() const { return !moves.empty(); }

        // The rest is what GroupOrders remembers between steps. Not saved: it finds out again
        std::optional<glm::vec2> lastGoal;
        int swaps = 0;                                     // Of places with others, since the last order
        std::vector<glm::vec2> route;                      // Around the goal, its own way
        float closest = std::numeric_limits<float>::max(); // The least that was left of the way
        float waited = 0.0f; // Since then. Too long: somebody has its place, and it stays where it is
    };

    class GroupOrders {
    public:
        struct Options {
            Formation formation = Formation::Box;
            float spacing = 0.0f;                           // Between units; 0 = 2.5 times the largest radius
            std::optional<glm::vec2> facing = std::nullopt; // World x/z. Without it, the way they are going
            bool queue = false;                             // After what they are doing, instead of now
            bool keepTogether = true;                       // All as fast as the slowest one
        };

        // costs[y * size.x + x] is the cost of entering a cell, 0 or less if it is blocked
        void setMap(glm::ivec2 size, std::vector<float> costs, NavGridMapping mapping = {});
        // Something was built or torn down. Units on their way go around it
        void setCost(glm::ivec2 cell, float cost);
        float cost(glm::ivec2 cell) const { return inside(cell) ? m_costs[index(cell)] : 0.0f; }
        glm::ivec2 size() const { return m_size; }
        const NavGridMapping& mapping() const { return m_mapping; }

        // Tells units (Transform + NavAgent; others are ignored) to go there. Those that can't get there go
        // to the closest point that they can reach. Returns how many obey
        std::size_t move(Registry& registry, const std::vector<Entity>& units, const glm::vec3& target,
                         const Options& options);
        std::size_t move(Registry& registry, const std::vector<Entity>& units, const glm::vec3& target) {
            return move(registry, units, target, Options());
        }
        // They forget their orders and stay where they are. Also for units that the game puts elsewhere
        void stop(Registry& registry, const std::vector<Entity>& units);

        // Moves all the units. `jobs` shares out the work, with the same result
        void step(Registry& registry, float dt, JobSystem* jobs = nullptr);

        std::size_t fieldCount() const { return m_fields.size(); } // Flow fields in memory

    private:
        struct Field {
            FlowField flow;
            std::uint32_t used = 0; // The last step that needed it
        };
        bool inside(glm::ivec2 cell) const {
            return cell.x >= 0 && cell.y >= 0 && cell.x < m_size.x && cell.y < m_size.y;
        }
        std::size_t index(glm::ivec2 cell) const {
            return static_cast<std::size_t>(cell.y) * static_cast<std::size_t>(m_size.x) +
                   static_cast<std::size_t>(cell.x);
        }
        bool walkable(glm::ivec2 cell) const { return inside(cell) && m_costs[index(cell)] > 0.0f; }
        glm::vec2 toGrid(glm::vec2 world) const { return (world - m_mapping.origin) / m_mapping.cellSize; }
        glm::vec2 toWorld(glm::vec2 grid) const { return m_mapping.origin + grid * m_mapping.cellSize; }
        bool clearLine(glm::vec2 a, glm::vec2 b) const; // In cells
        std::uint32_t regionAt(glm::ivec2 cell) const { return inside(cell) ? m_regions[index(cell)] : 0; }
        // The closest point of a region (0 = of any), in cells: `grid` itself if it is in it
        std::optional<glm::vec2> closestPoint(glm::vec2 grid, std::uint32_t region) const;
        void findRegions();
        std::vector<glm::vec2> places(glm::vec2 goal, const std::vector<glm::vec2>& wanted,
                                      float spacing) const;

        glm::ivec2 m_size{0};
        std::vector<float> m_costs;
        NavGridMapping m_mapping;
        // Cells between which there is a way have the same number; 0 = blocked
        std::vector<std::uint32_t> m_regions;
        bool m_changed = false;                // The regions are of another map
        bool m_newMap = false;                 // The routes of the units, too
        std::map<std::size_t, Field> m_fields; // By the cell of the goal
        std::uint32_t m_step = 0;
    };

    // Moves the units in the Fixed phase
    void addGroupOrderSystem(World& world, GroupOrders& orders);

} // namespace mge
