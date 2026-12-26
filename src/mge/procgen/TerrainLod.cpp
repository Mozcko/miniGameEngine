#include <mge/procgen/TerrainLod.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        float distanceTo(const glm::vec3& eye, const glm::vec2& cell) {
            return glm::length(glm::vec3(cell.x - eye.x, eye.y, cell.y - eye.z));
        }

        struct Selection {
            const Heightfield& field;
            const glm::vec3 eye;
            const float detail;
            const Frustum* frustum;
            std::vector<TerrainLod::Patch>& patches;

            void visit(const TerrainLod::Patch& patch) const {
                const glm::ivec2 first = patch.firstCell();
                const glm::ivec2 end = glm::min(first + patch.cells(), field.cells());
                if (first.x >= end.x || first.y >= end.y) return;
                if (frustum) {
                    const Heightfield::Range heights = field.range({first, end});
                    const glm::vec2 lo = glm::vec2(first) * field.spacing();
                    const glm::vec2 hi = glm::vec2(end) * field.spacing();
                    const Aabb box{field.origin() + glm::vec3(lo.x, heights.min, lo.y),
                                   field.origin() + glm::vec3(hi.x, heights.max, hi.y)};
                    if (!frustum->intersects(box)) return;
                }
                const glm::vec2 nearest =
                    glm::clamp(glm::vec2(eye.x, eye.z), glm::vec2(first), glm::vec2(end));
                const int finer = patch.level - 1;
                if (finer < 0 || distanceTo(eye, nearest) >= TerrainLod::range(finer, detail)) {
                    patches.push_back(patch);
                    return;
                }
                for (int i = 0; i < 4; ++i)
                    visit({patch.position * 2 + glm::ivec2(i & 1, i >> 1), finer});
            }
        };
    } // namespace

    glm::vec3 TerrainLod::eye(const Heightfield& field, const glm::vec3& camera) {
        const glm::vec3 local = camera - field.origin();
        const float top = field.empty() ? 0.0f : field.range({{0, 0}, field.cells()}).max;
        return glm::vec3(local.x, std::max(local.y - top, 0.0f), local.z) / field.spacing();
    }

    int TerrainLod::maxLevel(const Heightfield& field) {
        const int cells = std::max(field.cells().x, field.cells().y);
        int level = 0;
        while (level + 1 < kMaxLevels && (kPatchQuads << level) < cells) ++level;
        return level;
    }

    float TerrainLod::morph(const glm::vec3& eye, const glm::vec2& cell, int level, float detail) {
        const float away = distanceTo(eye, cell) / range(level, detail);
        return std::clamp((away - kMorphStart) / (kMorphEnd - kMorphStart), 0.0f, 1.0f);
    }

    void TerrainLod::select(const Heightfield& field, const glm::vec3& camera, float detail,
                            const Frustum* frustum, std::vector<Patch>& patches) {
        patches.clear();
        if (field.empty()) return;
        const Selection selection{field, eye(field, camera), std::max(detail, kMinDetail), frustum, patches};
        const int top = maxLevel(field);
        const glm::ivec2 roots = (field.cells() + (kPatchQuads << top) - 1) / (kPatchQuads << top);
        for (int z = 0; z < roots.y; ++z)
            for (int x = 0; x < roots.x; ++x) selection.visit({{x, z}, top});
    }

} // namespace mge
