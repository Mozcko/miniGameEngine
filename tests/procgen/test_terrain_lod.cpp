// Which patches of a terrain are drawn, and that they fit together (#525)
#include <doctest/doctest.h>
#include <mge/procgen/TerrainLod.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

using namespace mge;

namespace {
    Heightfield waves(const glm::ivec2& samples, float spacing = 1.0f, const glm::vec3& origin = {}) {
        Heightfield field(samples, spacing, origin);
        field.generate([](float x, float z) { return 6.0f * std::sin(x * 0.11f) * std::cos(z * 0.07f); });
        return field;
    }

    using Point = std::array<float, 3>;

    // As terrain.vert does it
    Point vertexOf(const Heightfield& field, const glm::vec3& eye, float detail,
                   const TerrainLod::Patch& patch, const glm::ivec2& corner) {
        const glm::ivec2 vertex = patch.position * TerrainLod::kPatchQuads + corner;
        const glm::ivec2 cell = glm::min(vertex * (1 << patch.level), field.cells());
        const glm::ivec2 even = glm::min((vertex / 2) * (2 << patch.level), field.cells());
        const float morph = patch.level < TerrainLod::maxLevel(field)
                                ? TerrainLod::morph(eye, glm::vec2(cell), patch.level, detail)
                                : 0.0f;
        const auto mix = [&](float a, float b) { return a * (1.0f - morph) + b * morph; };
        return {mix(float(cell.x), float(even.x)), mix(field.at(cell.x, cell.y), field.at(even.x, even.y)),
                mix(float(cell.y), float(even.y))};
    }
} // namespace

TEST_CASE("Terrain LOD: the patches cover every cell once, finer near the camera (#525)") {
    std::vector<TerrainLod::Patch> patches;
    for (const glm::ivec2& samples : {glm::ivec2(513, 513), glm::ivec2(300, 177), glm::ivec2(2, 900),
                                      glm::ivec2(1025, 40), glm::ivec2(9, 9)}) {
        const Heightfield field = waves(samples, 2.0f, {-50.0f, 3.0f, 20.0f});
        for (const glm::vec3& camera :
             {glm::vec3(-50.0f, 5.0f, 20.0f), glm::vec3(300.0f, 5.0f, 250.0f), glm::vec3(100.0f, 900.0f, 100.0f),
              glm::vec3(-4000.0f, 0.0f, 0.0f)}) {
            TerrainLod::select(field, camera, 96.0f, nullptr, patches);
            std::vector<int> covered(std::size_t(field.cells().x) * std::size_t(field.cells().y));
            const glm::vec3 eye = TerrainLod::eye(field, camera);
            bool levels = true;
            for (const TerrainLod::Patch& patch : patches) {
                const glm::ivec2 first = patch.firstCell();
                const glm::ivec2 end = glm::min(first + patch.cells(), field.cells());
                for (int z = first.y; z < end.y; ++z) {
                    for (int x = first.x; x < end.x; ++x) {
                        ++covered[std::size_t(z) * std::size_t(field.cells().x) + std::size_t(x)];
                        // Never coarser than its distance allows
                        const float away = glm::length(glm::vec3(float(x) - eye.x, eye.y, float(z) - eye.z));
                        levels = levels && (patch.level == 0 ||
                                            away >= TerrainLod::range(patch.level - 1, 96.0f) - 1e-3f);
                    }
                }
            }
            CHECK(std::all_of(covered.begin(), covered.end(), [](int count) { return count == 1; }));
            CHECK(levels);
        }
    }
}

TEST_CASE("Terrain LOD: there are no cracks between patches (#525)") {
    // Every edge of a triangle has a neighbour that has exactly the same one, except at the border
    std::vector<TerrainLod::Patch> patches;
    for (const float detail : {96.0f, 110.0f}) {
        for (const glm::ivec2& samples : {glm::ivec2(1025, 1025), glm::ivec2(700, 451)}) {
            const Heightfield field = waves(samples);
            for (const glm::vec3& camera : {glm::vec3(33.0f, 8.0f, 41.0f), glm::vec3(350.3f, 60.0f, 222.7f),
                                            glm::vec3(-120.0f, 8.0f, 200.0f)}) {
                TerrainLod::select(field, camera, detail, nullptr, patches);
                const glm::vec3 eye = TerrainLod::eye(field, camera);
                std::map<std::pair<Point, Point>, int> edges;
                int coarsest = 0;
                bool up = true;
                for (const TerrainLod::Patch& patch : patches) {
                    coarsest = std::max(coarsest, patch.level);
                    const auto at = [&](int x, int z) { return vertexOf(field, eye, detail, patch, {x, z}); };
                    const auto triangle = [&](const Point& a, const Point& b, const Point& c) {
                        if (a == b || b == c || a == c) return; // Morphed away
                        const float area =
                            (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]);
                        // Where vertices of a quad slide by different amounts, a sliver may fold over
                        up = up && area > -0.01f * float(1 << (2 * patch.level));
                        for (const auto& [from, to] : {std::pair(a, b), std::pair(b, c), std::pair(c, a)}) {
                            const auto other = edges.find({to, from});
                            if (other != edges.end() && --other->second >= 0) {
                                if (other->second == 0) edges.erase(other);
                            } else {
                                ++edges[{from, to}];
                            }
                        }
                    };
                    for (int z = 0; z < TerrainLod::kPatchQuads; ++z) {
                        for (int x = 0; x < TerrainLod::kPatchQuads; ++x) {
                            triangle(at(x, z), at(x, z + 1), at(x + 1, z));
                            triangle(at(x + 1, z), at(x, z + 1), at(x + 1, z + 1));
                        }
                    }
                }
                CHECK(coarsest >= 2);
                CHECK(up);
                std::size_t open = 0;
                const glm::vec2 last(field.cells());
                for (const auto& edge : edges) {
                    const Point& a = edge.first.first;
                    const Point& b = edge.first.second;
                    const auto both = [&](std::size_t axis, float border) {
                        return std::abs(a[axis] - border) < 1e-3f && std::abs(b[axis] - border) < 1e-3f;
                    };
                    const bool border =
                        both(0, 0.0f) || both(0, last.x) || both(2, 0.0f) || both(2, last.y);
                    open += border ? 0 : 1;
                }
                CHECK(open == 0);
            }
        }
    }
}

TEST_CASE("Terrain LOD: what the camera doesn't see is left out, and 4 km² are few triangles (#525)") {
    const Heightfield field = waves({2049, 2049}, 1.0f, {-1024.0f, 0.0f, -1024.0f});
    const glm::vec3 camera(0.0f, 20.0f, 0.0f);
    std::vector<TerrainLod::Patch> all, seen;
    TerrainLod::select(field, camera, 128.0f, nullptr, all);
    CHECK(TerrainLod::maxLevel(field) == 7);
    const glm::mat4 viewProjection = glm::perspectiveRH_ZO(glm::radians(60.0f), 1.6f, 0.1f, 4000.0f) *
                                     glm::lookAt(camera, camera + glm::vec3(1, -0.1f, 0), {0, 1, 0});
    const Frustum frustum = Frustum::fromViewProjection(viewProjection);
    TerrainLod::select(field, camera, 128.0f, &frustum, seen);
    CHECK(all.size() < 1200); // 8 million triangles without levels of detail
    CHECK(seen.size() < all.size() / 2);
    CHECK(!seen.empty());
    // Nothing visible is missing
    for (const TerrainLod::Patch& patch : all) {
        const bool drawn = std::any_of(seen.begin(), seen.end(), [&](const TerrainLod::Patch& other) {
            return other.packed() == patch.packed();
        });
        if (drawn) continue;
        const glm::ivec2 end = glm::min(patch.firstCell() + patch.cells(), field.cells());
        bool visible = false;
        for (int z = patch.firstCell().y; z <= end.y; z += 1 << patch.level)
            for (int x = patch.firstCell().x; x <= end.x; x += 1 << patch.level)
                visible = visible || frustum.contains(field.position(x, z));
        CHECK(!visible);
    }
}
