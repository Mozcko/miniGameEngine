#pragma once

#include <mge/core/Jobs.h>
#include <mge/core/ParallelSort.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/nav/NavAgent.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// Internal: how agents move on the ground (#209, #517), whatever tells them where to go. They keep their
// distance, turn with a limited acceleration and slide along what is blocked
namespace mge::nav_detail {

    inline glm::ivec2 cellOf(glm::vec2 grid) {
        return {static_cast<int>(std::floor(grid.x)), static_cast<int>(std::floor(grid.y))};
    }

    inline std::int64_t bucketKey(glm::ivec2 b) {
        // Shift as unsigned: left-shifting a negative signed value is undefined behaviour
        return static_cast<std::int64_t>((static_cast<std::uint64_t>(static_cast<std::uint32_t>(b.x)) << 32) |
                                         static_cast<std::uint64_t>(static_cast<std::uint32_t>(b.y)));
    }

    // Items have `agent` (NavAgent*), `transform` (Transform*) and `position` (glm::vec2, world x/z).
    // desire(item) is the velocity it wants, asked once for each one, at the same time for several of them;
    // free(item, x/z) says where it may step.
    template <typename Item, typename Desire, typename Free>
    void stepAgents(std::vector<Item>& items, float dt, JobSystem* jobs, const Desire& desire,
                    const Free& isFree) {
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
            Item& item = items[i];
            const NavAgent& agent = *item.agent;
            const glm::vec2 desired = desire(item);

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
            if (!isFree(item, next)) {
                const glm::vec2 alongX(next.x, item.position.y);
                const glm::vec2 alongZ(item.position.x, next.y);
                if (isFree(item, alongX)) {
                    next = alongX;
                    item.agent->velocity.y = 0.0f;
                } else if (isFree(item, alongZ)) {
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

} // namespace mge::nav_detail
