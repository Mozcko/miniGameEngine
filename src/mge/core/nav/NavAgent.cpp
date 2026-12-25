#include <mge/core/nav/NavAgent.h>

#include <mge/core/Jobs.h>
#include <mge/core/ParallelSort.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace mge {
    namespace {
        std::int64_t bucketKey(glm::ivec2 b) {
            // Shift as unsigned: left-shifting a negative signed value is undefined behaviour
            return static_cast<std::int64_t>(
                (static_cast<std::uint64_t>(static_cast<std::uint32_t>(b.x)) << 32) |
                static_cast<std::uint64_t>(static_cast<std::uint32_t>(b.y)));
        }
        glm::ivec2 cellOf(glm::vec2 grid) {
            return {static_cast<int>(std::floor(grid.x)), static_cast<int>(std::floor(grid.y))};
        }
    }

    void stepNavAgents(Registry& registry, const FlowField& field, const NavGridMapping& mapping, float dt,
                       JobSystem* jobs) {
        struct Item {
            NavAgent* agent;
            Transform* transform;
            glm::vec2 position; // World x/z
        };
        ScratchVector<Item> scratchItems;
        std::vector<Item>& items = *scratchItems;
        registry.each<NavAgent, Transform>([&](Entity, NavAgent& agent, Transform& transform) {
            if (agent.active)
                items.push_back({&agent, &transform, {transform.position.x, transform.position.z}});
        });
        if (items.empty() || dt <= 0.0f) return;

        // Buckets for separation: size = the largest separation distance
        float bucketSize = 0.0f;
        for (const Item& item : items) bucketSize = std::max(bucketSize, item.agent->radius * 2.0f);
        bucketSize = std::max(bucketSize, 1e-3f);
        ScratchVector<std::pair<std::int64_t, std::size_t>> buckets; // Sorted by bucket, then item
        const auto bucketOf = [&](glm::vec2 p) { return cellOf(p / bucketSize); };
        for (std::size_t i = 0; i < items.size(); i++)
            buckets->emplace_back(bucketKey(bucketOf(items[i].position)), i);
        parallelSort(jobs, *buckets);

        ScratchVector<glm::vec2> scratchVelocity;
        std::vector<glm::vec2>& newVelocity = *scratchVelocity;
        newVelocity.resize(items.size());
        const auto decide = [&](std::size_t i, std::vector<glm::vec2>& neighbours) {
            const Item& item = items[i];
            NavAgent& agent = *item.agent;
            const glm::vec2 grid = mapping.toGrid(item.transform->position);
            const glm::ivec2 cell = cellOf(grid);
            agent.arrived = !field.reachable(cell) || field.distance(cell) == 0.0f;
            const glm::vec2 desired = agent.arrived ? glm::vec2(0.0f) : field.sample(grid) * agent.maxSpeed;

            neighbours.clear();
            const glm::ivec2 b = bucketOf(item.position);
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    const std::int64_t key = bucketKey(b + glm::ivec2(dx, dy));
                    auto it = std::lower_bound(buckets->begin(), buckets->end(),
                                               std::pair<std::int64_t, std::size_t>(key, 0));
                    for (; it != buckets->end() && it->first == key; ++it)
                        if (it->second != i) neighbours.push_back(items[it->second].position);
                }
            }
            const glm::vec2 push = steering::separation(item.position, neighbours, agent.radius * 2.0f,
                                                        agent.separationStrength);
            newVelocity[i] =
                steering::steer(agent.velocity, desired + push, agent.maxAccel, agent.maxSpeed, dt);
        };
        parallelFor(jobs, items.size(), 32, [&](std::size_t first, std::size_t last) {
            ScratchVector<glm::vec2> neighbours;
            for (std::size_t i = first; i < last; i++) decide(i, *neighbours);
        });

        // Apply after all agents decided (order-independent within a step)
        const auto apply = [&](std::size_t i) {
            Item& item = items[i];
            item.agent->velocity = newVelocity[i];
            glm::vec2 next = item.position + newVelocity[i] * dt;
            // Never enter a blocked or unreachable cell: slide along the free axis, else stay
            const auto free = [&](glm::vec2 p) {
                return field.reachable(cellOf(mapping.toGrid({p.x, 0.0f, p.y})));
            };
            if (!free(next)) {
                const glm::vec2 alongX(next.x, item.position.y);
                const glm::vec2 alongZ(item.position.x, next.y);
                if (free(alongX)) {
                    next = alongX;
                    item.agent->velocity.y = 0.0f;
                } else if (free(alongZ)) {
                    next = alongZ;
                    item.agent->velocity.x = 0.0f;
                } else {
                    next = item.position;
                    item.agent->velocity = glm::vec2(0.0f);
                }
            }
            item.transform->position.x = next.x;
            item.transform->position.z = next.y;
        };
        parallelFor(jobs, items.size(), 256, [&](std::size_t first, std::size_t last) {
            for (std::size_t i = first; i < last; i++) apply(i);
        });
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
