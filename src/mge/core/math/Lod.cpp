#include <mge/core/math/Lod.h>

#include <mge/core/Jobs.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <atomic>
#include <cmath>

namespace mge {

    float lodScreenSize(float radius, float distance, float fovY) {
        constexpr float kMax = 1e3f;
        if (radius <= 0.0f) return 0.0f;
        if (distance <= radius) return kMax;
        const float tanHalf = std::tan(fovY * 0.5f);
        if (tanHalf <= 0.0f) return kMax;
        // Projected diameter / viewport height
        return std::min(radius / (distance * tanHalf), kMax);
    }

    int selectLod(const LodGroup& group, float screenSize) {
        const int previous = group.current;
        // A threshold between the current level and a finer one (or visibility) is raised by `hysteresis`,
        // one toward a coarser level lowered, so an object near a threshold keeps its level
        const auto threshold = [&](float value, int finerLevel) {
            return value * (previous < 0 || finerLevel < previous ? 1.0f + group.hysteresis
                                                                  : 1.0f - group.hysteresis);
        };
        if (group.cullScreenSize > 0.0f && screenSize < threshold(group.cullScreenSize, group.levelCount()))
            return -1;
        const int count = group.levelCount();
        for (int level = 0; level + 1 < count; ++level)
            if (screenSize >= threshold(group.screenSizes[std::size_t(level)], level)) return level;
        return std::max(count - 1, 0);
    }

    int updateLodGroups(Registry& registry, const glm::vec3& cameraPosition, float fovY, float lodBias,
                        JobSystem* jobs) {
        const auto update = [&](LodGroup& group, const WorldTransform& world) {
            const glm::mat4& m = world.matrix;
            const float scale = std::max(
                {glm::length(glm::vec3(m[0])), glm::length(glm::vec3(m[1])), glm::length(glm::vec3(m[2]))});
            const glm::vec3 center = glm::vec3(m * glm::vec4(group.center, 1.0f));
            const float size =
                lodScreenSize(group.radius * scale, glm::length(center - cameraPosition), fovY) * lodBias;
            const int level = selectLod(group, size);
            const bool changes = level != group.current;
            group.current = level;
            return changes ? 1 : 0;
        };
        if (!jobs) {
            int changed = 0;
            registry.each<LodGroup, WorldTransform>(
                [&](Entity, LodGroup& group, const WorldTransform& world) {
                    changed += update(group, world);
                });
            return changed;
        }

        struct Item {
            LodGroup* group;
            const WorldTransform* world;
        };
        ScratchVector<Item> items;
        registry.each<LodGroup, WorldTransform>([&](Entity, LodGroup& group, const WorldTransform& world) {
            items->push_back({&group, &world});
        });
        std::atomic<int> changed{0};
        jobs->parallelFor(items->size(), 256, [&](std::size_t first, std::size_t last) {
            int here = 0;
            for (std::size_t i = first; i < last; ++i) here += update(*(*items)[i].group, *(*items)[i].world);
            changed.fetch_add(here, std::memory_order_relaxed);
        });
        return changed.load();
    }

} // namespace mge
