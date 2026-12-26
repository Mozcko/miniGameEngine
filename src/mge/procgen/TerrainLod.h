#pragma once

#include <mge/core/math/Geometry.h>
#include <mge/procgen/Heightfield.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace mge {

    // Which triangles of a Heightfield to draw, seen from a camera (#525), headless: Terrain (mge_graphics)
    // asks this once per frame.
    //
    // The field is cut into square patches of 16 × 16 quads. A quad of level 0 is one cell, and each further
    // level takes quads twice as long, twice as far away. Before a level ends, its vertices slide onto those
    // of the next one (`morph`), so there are neither jumps nor cracks between the levels.
    class TerrainLod {
    public:
        static constexpr int kPatchQuads = 16;
        static constexpr int kMaxLevels = 16;
        // Less would leave cracks: a patch has to end where the next level isn't morphing yet
        static constexpr float kMinDetail = 96.0f;
        // Of the distance at which a level ends. It is done a bit before, or rounding would leave cracks
        static constexpr float kMorphStart = 0.75f;
        static constexpr float kMorphEnd = 0.99f;

        struct Patch {
            glm::ivec2 position{0}; // In patches of its level
            int level = 0;
            glm::ivec2 firstCell() const { return position * (kPatchQuads << level); }
            int cells() const { return kPatchQuads << level; } // Along its side; the field may end before
            // For terrain.vert: x and z in 13 bits each, and the level
            std::uint32_t packed() const {
                return std::uint32_t(position.x) | std::uint32_t(position.y) << 13 | std::uint32_t(level)
                                                                                         << 26;
            }
        };

        // The camera, in cells: x and z in the field, and y above its highest point (0 if it isn't). The
        // distance of a place to it is what decides about the level.
        static glm::vec3 eye(const Heightfield& field, const glm::vec3& camera);
        // Up to where a level is used, in cells
        static float range(int level, float detail) { return detail * float(1 << level); }
        // The coarsest level: with one patch, it covers the field
        static int maxLevel(const Heightfield& field);
        // 0: as the level draws it … 1: like the next level
        static float morph(const glm::vec3& eye, const glm::vec2& cell, int level, float detail);

        // detail: up to how many cells from the camera every sample is drawn. Without a frustum: all patches
        static void select(const Heightfield& field, const glm::vec3& camera, float detail,
                           const Frustum* frustum, std::vector<Patch>& patches);
    };

} // namespace mge
