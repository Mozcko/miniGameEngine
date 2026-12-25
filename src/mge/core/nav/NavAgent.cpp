#include <mge/core/nav/NavAgent.h>

#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/nav/AgentStep.h>

#include <vector>

namespace mge {

    void stepNavAgents(Registry& registry, const FlowField& field, const NavGridMapping& mapping, float dt,
                       JobSystem* jobs) {
        struct Item {
            NavAgent* agent;
            Transform* transform;
            glm::vec2 position; // World x/z
        };
        ScratchVector<Item> items;
        registry.each<NavAgent, Transform>([&](Entity, NavAgent& agent, Transform& transform) {
            if (agent.active)
                items->push_back({&agent, &transform, {transform.position.x, transform.position.z}});
        });
        const auto desire = [&](const Item& item) {
            const glm::vec2 grid = mapping.toGrid(item.transform->position);
            const glm::ivec2 cell = nav_detail::cellOf(grid);
            item.agent->arrived = !field.reachable(cell) || field.distance(cell) == 0.0f;
            return item.agent->arrived ? glm::vec2(0.0f) : field.sample(grid) * item.agent->maxSpeed;
        };
        const auto isFree = [&](const Item&, glm::vec2 p) {
            return field.reachable(nav_detail::cellOf(mapping.toGrid({p.x, 0.0f, p.y})));
        };
        nav_detail::stepAgents(*items, dt, jobs, desire, isFree);
    }

    void addNavAgentSystem(World& world, const FlowField& field, NavGridMapping mapping) {
        const SystemAccess access = SystemAccess().writes<NavAgent, Transform>().readsShared(&field);
        world.addSystem(SystemPhase::Fixed, "NavAgentSystem", access, [&field, mapping](World& w, float dt) {
            constexpr std::size_t kWorthSharing = 128;
            JobSystem* const jobs = w.registry().count<NavAgent>() >= kWorthSharing ? w.jobs() : nullptr;
            stepNavAgents(w.registry(), field, mapping, dt, jobs);
        });
    }
} // namespace mge
