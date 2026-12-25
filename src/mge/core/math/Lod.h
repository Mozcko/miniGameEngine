#pragma once

// Level-of-detail selection (#367, headless): screen-size thresholds with hysteresis.

#include <glm/glm.hpp>

#include <vector>

namespace mge {

    class JobSystem;
    class Registry;

    // Fraction of the viewport height covered by a bounding sphere of `radius` at `distance` from a
    // perspective camera with vertical field of view `fovY` (radians). 1 = as tall as the screen. Clamped to
    // [0, 1e3]; a camera inside the sphere gets the maximum.
    float lodScreenSize(float radius, float distance, float fovY);

    // ECS component: picks one of several detail levels of an entity by how large it is on screen.
    // `screenSizes[i]` = smallest screen size (lodScreenSize) at which level i is still used, descending
    // (e.g. {0.5, 0.2, 0.0}: level 0 down to 50 % of the screen height, level 1 down to 20 %, level 2 below
    // that; the last value is not used). Below `cullScreenSize` (0 = never) the entity is culled.
    // `hysteresis` widens each threshold by that fraction against the current level so an object near a
    // threshold does not pop back and forth. `radius` = bounding sphere around the entity's world position
    // (WorldTransform translation + `center`). The game (or a renderer helper such as enqueueModelEntities)
    // reads `current`: -1 = culled.
    struct LodGroup {
        std::vector<float> screenSizes;
        glm::vec3 center{0.0f}; // Bounds centre in the entity's local space
        float radius = 1.0f;    // Bounds radius (scaled by the entity's largest world scale)
        float hysteresis = 0.1f;
        float cullScreenSize = 0.0f;
        int current = 0; // Output of updateLodGroups / selectLod

        int levelCount() const { return static_cast<int>(screenSizes.size()); }
    };

    // Level for `screenSize` given the level used last frame (`group.current`): 0..levelCount()-1 (the last
    // level for anything smaller), or -1 when culled (`cullScreenSize`). Without thresholds: 0 (or -1).
    int selectLod(const LodGroup& group, float screenSize);

    // Updates `current` of every LodGroup with a WorldTransform for a perspective camera at
    // `cameraPosition` with vertical field of view `fovY`. `lodBias` scales the screen sizes (< 1 =
    // coarser levels sooner, e.g. a quality setting). Returns how many groups changed level. `jobs` shares
    // out the work, with the same result (#497).
    int updateLodGroups(Registry& registry, const glm::vec3& cameraPosition, float fovY, float lodBias = 1.0f,
                        JobSystem* jobs = nullptr);

} // namespace mge
