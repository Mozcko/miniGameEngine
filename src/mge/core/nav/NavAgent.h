#pragma once

#include <mge/core/ecs/World.h>
#include <mge/core/nav/FlowField.h>

#include <glm/glm.hpp>

// Flow-field agents (#209): an ECS component + system that moves many entities on the ground plane (x/z)
// towards a FlowField's goal, with separation so they do not stack. Headless and deterministic (entities
// are processed in registry order). Runs in the Fixed phase.
namespace mge {

    struct NavAgent {
        float maxSpeed = 3.0f;  // World units per second
        float maxAccel = 20.0f; // Units per second²
        float radius = 0.3f;    // Separation keeps agents about 2 × radius apart
        float separationStrength = 4.0f;
        glm::vec2 velocity{0.0f}; // x/z, written by the system
        bool active = true;
        bool arrived = false; // Set while standing on a goal cell (or unable to reach one)
    };

    // Maps world x/z to flow-field cells: cell (i, j) covers origin + [i, i+1) × [j, j+1) × cellSize
    struct NavGridMapping {
        glm::vec2 origin{0.0f};
        float cellSize = 1.0f;

        glm::vec2 toGrid(const glm::vec3& world) const {
            return (glm::vec2(world.x, world.z) - origin) / cellSize;
        }
        glm::vec3 toWorld(glm::vec2 grid, float y = 0.0f) const {
            const glm::vec2 p = origin + grid * cellSize;
            return {p.x, y, p.y};
        }
    };

    // Moves every NavAgent + Transform along `field` (which must outlive the world, or the system must be
    // removed first). Positions never step into unreachable/blocked cells; agents on blocked ground stop.
    // A system with a SystemAccess that changes the field needs writesShared(&field).
    void addNavAgentSystem(World& world, const FlowField& field, NavGridMapping mapping = {});

    // One step of the same logic, for tests or custom loops. `jobs` shares out the work, with the same result
    // (#497).
    void stepNavAgents(Registry& registry, const FlowField& field, const NavGridMapping& mapping, float dt,
                       JobSystem* jobs = nullptr);

} // namespace mge
