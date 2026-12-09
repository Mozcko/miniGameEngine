#include <doctest/doctest.h>
#include <mge/core/Jobs.h>
#include <mge/core/nav/NavMesh.h>

#include <cmath>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

using namespace mge;

namespace {

    struct Soup {
        std::vector<glm::vec3> positions;
        std::vector<std::uint32_t> indices;

        // One unit quad per open cell, with its own (unshared) vertices so the build has to weld them
        void addQuad(float x, float z, float y = 0.0f) {
            const auto base = static_cast<std::uint32_t>(positions.size());
            positions.push_back({x, y, z});
            positions.push_back({x, y, z + 1.0f});
            positions.push_back({x + 1.0f, y, z + 1.0f});
            positions.push_back({x + 1.0f, y, z});
            indices.insert(indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        }
    };

    Soup grid(int w, int h, const std::function<bool(int, int)>& blocked = {}, float x0 = 0.0f) {
        Soup soup;
        for (int z = 0; z < h; ++z) {
            for (int x = 0; x < w; ++x) {
                if (!blocked || !blocked(x, z)) {
                    soup.addQuad(x0 + static_cast<float>(x), static_cast<float>(z));
                }
            }
        }
        return soup;
    }

    bool near(const glm::vec3& a, const glm::vec3& b, float eps = 1e-4f) {
        return glm::distance(a, b) < eps;
    }

    // Every point along the path (sampled densely) is on the walkable surface
    void checkOnMesh(const NavMesh& mesh, const NavPath& path) {
        for (std::size_t i = 1; i < path.points.size(); ++i) {
            if (path.links[i] >= 0) {
                continue; // Link hops leave the mesh on purpose
            }
            for (int s = 0; s <= 20; ++s) {
                const glm::vec3 p =
                    glm::mix(path.points[i - 1], path.points[i], static_cast<float>(s) / 20.0f);
                const NavPoint q = mesh.findNearest(p, 1.0f);
                REQUIRE(q.valid());
                CHECK(glm::distance(q.position, p) < 1e-3f);
            }
        }
    }

} // namespace

TEST_CASE("NavMesh: build welds vertices and links shared edges") {
    const Soup soup = grid(4, 3);
    const NavMesh mesh = NavMesh::build(soup.positions, soup.indices);
    CHECK(mesh.triangleCount() == 24);
    CHECK(mesh.vertexCount() == 5 * 4);
    CHECK(mesh.regionCount() == 1);

    int links = 0;
    for (int t = 0; t < mesh.triangleCount(); ++t) {
        for (int e = 0; e < 3; ++e) {
            const int n = mesh.neighbour(t, e);
            if (n >= 0) {
                ++links;
                bool back = false;
                for (int k = 0; k < 3; ++k) back = back || mesh.neighbour(n, k) == t;
                CHECK(back);
            }
        }
    }
    // Interior edges: 4×3 quads → 12 diagonals + 3×3 vertical + 4×2 horizontal = 29, counted from both sides
    CHECK(links == 2 * 29);
}

TEST_CASE("NavMesh: slope filter drops steep and downward triangles") {
    Soup soup;
    soup.addQuad(0.0f, 0.0f);
    // A 60° ramp and a ceiling (clockwise from above)
    soup.positions.insert(soup.positions.end(), {{2, 0, 0}, {2, 0, 1}, {3, 1.732f, 1}});
    soup.positions.insert(soup.positions.end(), {{0, 3, 0}, {1, 3, 0}, {0, 3, 1}});
    soup.indices.insert(soup.indices.end(), {4, 5, 6, 7, 8, 9});
    soup.indices.insert(soup.indices.end(), {0, 1, 99}); // Index out of range: skipped
    soup.indices.insert(soup.indices.end(), {0, 0, 1});  // Degenerate: skipped

    CHECK(NavMesh::build(soup.positions, soup.indices).triangleCount() == 2);
    NavMeshBuildSettings steep;
    steep.maxSlopeDegrees = 70.0f;
    CHECK(NavMesh::build(soup.positions, soup.indices, steep).triangleCount() == 3);
}

TEST_CASE("NavMesh: open floor gives a straight path") {
    const Soup soup = grid(10, 10);
    const NavMesh mesh = NavMesh::build(soup.positions, soup.indices);
    const NavPath path = mesh.findPath({0.5f, 0.0f, 0.5f}, {9.2f, 0.0f, 7.7f});
    REQUIRE(path.found());
    REQUIRE(path.points.size() == 2);
    CHECK(near(path.points.front(), {0.5f, 0.0f, 0.5f}));
    CHECK(near(path.points.back(), {9.2f, 0.0f, 7.7f}));
    CHECK(path.length() == doctest::Approx(glm::distance(glm::vec2(0.5f, 0.5f), glm::vec2(9.2f, 7.7f))));
    CHECK(path.links == std::vector<int>{-1, -1});

    // Points above the floor snap down
    const NavPath snapped = mesh.findPath({1.5f, 0.8f, 1.5f}, {1.5f, 0.3f, 1.5f});
    REQUIRE(snapped.points.size() == 2);
    CHECK(near(snapped.points[0], {1.5f, 0.0f, 1.5f}));
    CHECK(near(snapped.points[1], {1.5f, 0.0f, 1.5f}));
}

TEST_CASE("NavMesh: string pulling hugs the corners of a wall") {
    // Wall at x = 5, z in [0, 8): the path must go around its end at z = 8
    const Soup soup = grid(10, 10, [](int x, int z) { return x == 5 && z < 8; });
    const NavMesh mesh = NavMesh::build(soup.positions, soup.indices);
    const glm::vec3 start{2.5f, 0.0f, 1.0f};
    const glm::vec3 end{8.5f, 0.0f, 1.0f};
    const NavPath path = mesh.findPath(start, end);
    REQUIRE(path.found());
    REQUIRE(path.points.size() == 4);
    CHECK(near(path.points[1], {5.0f, 0.0f, 8.0f}));
    CHECK(near(path.points[2], {6.0f, 0.0f, 8.0f}));
    const float expected =
        glm::distance(start, glm::vec3(5, 0, 8)) + 1.0f + glm::distance(glm::vec3(6, 0, 8), end);
    CHECK(path.length() == doctest::Approx(expected));
    checkOnMesh(mesh, path);

    // Same query, same answer
    const NavPath again = mesh.findPath(start, end);
    REQUIRE(again.points.size() == path.points.size());
    for (std::size_t i = 0; i < path.points.size(); ++i) CHECK(again.points[i] == path.points[i]);
}

TEST_CASE("NavMesh: winding corridor stays on the mesh") {
    // Serpentine: rows of walls with alternating gaps
    const Soup soup = grid(12, 12, [](int x, int z) {
        if (z % 3 != 1) return false;
        return (z / 3) % 2 == 0 ? x < 10 : x > 1;
    });
    const NavMesh mesh = NavMesh::build(soup.positions, soup.indices);
    const NavPath path = mesh.findPath({0.5f, 0.0f, 0.5f}, {0.5f, 0.0f, 11.5f});
    REQUIRE(path.found());
    CHECK(path.points.size() > 4);
    checkOnMesh(mesh, path);
    // Never shorter than straight, never longer than walking every row end to end
    CHECK(path.length() > 11.0f);
    CHECK(path.length() < 11.0f + 4 * 12.0f);
}

TEST_CASE("NavMesh: no path, snapping limits and off-mesh links") {
    // Two islands with a 2-unit gap
    Soup soup = grid(3, 3);
    const Soup right = grid(3, 3, {}, 5.0f);
    const auto offset = static_cast<std::uint32_t>(soup.positions.size());
    soup.positions.insert(soup.positions.end(), right.positions.begin(), right.positions.end());
    for (std::uint32_t i : right.indices) soup.indices.push_back(i + offset);

    NavMesh mesh = NavMesh::build(soup.positions, soup.indices);
    CHECK(mesh.regionCount() == 2);
    const glm::vec3 a{0.5f, 0.0f, 1.5f};
    const glm::vec3 b{7.5f, 0.0f, 1.5f};
    CHECK_FALSE(mesh.findPath(a, b).found());
    CHECK_FALSE(mesh.findPath(a, {20.0f, 0.0f, 0.0f}).found()); // End too far from the mesh
    CHECK_FALSE(mesh.findNearest({1.0f, 5.0f, 1.0f}, 2.0f).valid());

    CHECK(mesh.addOffMeshLink({{40.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 1.0f}}) == -1);
    OffMeshLink jump;
    jump.start = {2.9f, 0.0f, 1.5f};
    jump.end = {5.1f, 0.0f, 1.5f};
    jump.userId = 7;
    REQUIRE(mesh.addOffMeshLink(jump) == 0);
    CHECK(mesh.regionCount() == 1);
    CHECK(mesh.offMeshLinks()[0].userId == 7);

    const NavPath path = mesh.findPath(a, b);
    REQUIRE(path.found());
    REQUIRE(path.points.size() == 4);
    CHECK(near(path.points[1], jump.start));
    CHECK(near(path.points[2], jump.end));
    CHECK(path.links == std::vector<int>{-1, -1, 0, -1});
    checkOnMesh(mesh, path);

    // One-way: no way back
    CHECK_FALSE(mesh.findPath(b, a).found());
    OffMeshLink back;
    back.start = {5.1f, 0.0f, 0.5f};
    back.end = {2.9f, 0.0f, 0.5f};
    back.bidirectional = true;
    back.cost = 100.0f;
    REQUIRE(mesh.addOffMeshLink(back) == 1);
    const NavPath home = mesh.findPath(b, a);
    REQUIRE(home.found());
    CHECK(home.links[2] == 1);
    // The expensive link is still the only way, and the cheap one is preferred going forwards
    CHECK(mesh.findPath(a, b).links[2] == 0);
}

TEST_CASE("NavMesh: links can be taken mid-floor and chained") {
    // A ladder from the floor up to a platform, the platform has no other way up
    Soup soup = grid(6, 2);
    for (int x = 0; x < 3; ++x) soup.addQuad(static_cast<float>(x), 4.0f, 3.0f);
    NavMesh mesh = NavMesh::build(soup.positions, soup.indices);
    CHECK(mesh.regionCount() == 2);
    OffMeshLink ladder;
    ladder.start = {1.5f, 0.0f, 1.9f};
    ladder.end = {1.5f, 3.0f, 4.1f};
    REQUIRE(mesh.addOffMeshLink(ladder) == 0);
    const NavPath path = mesh.findPath({5.5f, 0.0f, 0.5f}, {0.5f, 3.0f, 4.5f});
    REQUIRE(path.found());
    CHECK(path.points.back().y == doctest::Approx(3.0f));
    int linkHops = 0;
    for (int l : path.links) linkHops += l >= 0 ? 1 : 0;
    CHECK(linkHops == 1);
    checkOnMesh(mesh, path);
}

TEST_CASE("NavMesh: advanceAlongPath and async queries") {
    const Soup soup = grid(10, 10, [](int x, int z) { return x == 5 && z < 8; });
    auto mesh = std::make_shared<NavMesh>(NavMesh::build(soup.positions, soup.indices));
    const NavPath path = mesh->findPath({2.5f, 0.0f, 1.0f}, {8.5f, 0.0f, 1.0f});
    REQUIRE(path.found());

    glm::vec3 position = path.points[0];
    std::size_t cursor = 1;
    float walked = 0.0f;
    int steps = 0;
    while (!advanceAlongPath(path, cursor, position, 0.25f)) {
        walked += 0.25f;
        REQUIRE(++steps < 1000);
    }
    CHECK(near(position, path.points.back()));
    CHECK(walked <= path.length());
    CHECK(walked + 0.25f >= path.length());

    JobSystem jobs(2);
    auto future = findNavPathAsync(jobs, mesh, {2.5f, 0.0f, 1.0f}, {8.5f, 0.0f, 1.0f});
    const NavPath async = future.get();
    REQUIRE(async.points.size() == path.points.size());
    for (std::size_t i = 0; i < path.points.size(); ++i) CHECK(async.points[i] == path.points[i]);
}

TEST_CASE("NavMesh: raycast reports where the line leaves the mesh") {
    const Soup soup = grid(10, 10, [](int x, int z) { return x == 5 && z < 8; });
    const NavMesh mesh = NavMesh::build(soup.positions, soup.indices);

    const NavRaycastHit clear = mesh.raycast({0.5f, 0.0f, 9.5f}, {9.5f, 0.0f, 8.5f});
    CHECK_FALSE(clear.hit);
    CHECK(clear.fraction == 1.0f);

    const NavRaycastHit wall = mesh.raycast({2.0f, 0.0f, 3.0f}, {8.0f, 0.0f, 3.0f});
    CHECK(wall.hit);
    CHECK(wall.fraction == doctest::Approx(0.5f));
    CHECK(near(wall.position, {5.0f, 0.0f, 3.0f}));

    // Along an edge and through vertices, starting on a vertex at a corner of the wall
    CHECK_FALSE(mesh.raycast({5.0f, 0.0f, 8.0f}, {9.0f, 0.0f, 8.0f}).hit);
    CHECK_FALSE(mesh.raycast({5.0f, 0.0f, 8.0f}, {1.0f, 0.0f, 4.0f}).hit);
    CHECK(mesh.raycast({5.0f, 0.0f, 8.0f}, {6.0f, 0.0f, 7.0f}).hit);
    CHECK_FALSE(mesh.raycast({1.0f, 0.0f, 1.0f}, {4.0f, 0.0f, 4.0f}).hit);

    // Off the edge of the map, and from off the mesh
    const NavRaycastHit edge = mesh.raycast({8.0f, 0.0f, 5.0f}, {12.0f, 0.0f, 5.0f});
    CHECK(edge.hit);
    CHECK(edge.position.x == doctest::Approx(10.0f));
    const NavRaycastHit off = mesh.raycast({30.0f, 0.0f, 5.0f}, {8.0f, 0.0f, 5.0f});
    CHECK(off.hit);
    CHECK(off.fraction == 0.0f);
}

TEST_CASE("NavMesh: shortcut can be turned off") {
    const Soup soup = grid(10, 10, [](int x, int z) { return x == 5 && z < 8; });
    const NavMesh mesh = NavMesh::build(soup.positions, soup.indices);
    NavQueryOptions raw;
    raw.shortcut = false;
    const NavPath pulled = mesh.findPath({2.5f, 0.0f, 1.0f}, {8.5f, 0.0f, 1.0f}, raw);
    const NavPath smooth = mesh.findPath({2.5f, 0.0f, 1.0f}, {8.5f, 0.0f, 1.0f});
    REQUIRE(pulled.found());
    CHECK(pulled.points.size() >= smooth.points.size());
    CHECK(pulled.length() >= smooth.length() - 1e-4f);
    checkOnMesh(mesh, pulled);
}

TEST_CASE("NavMesh: nearest point queries agree with a brute-force search") {
    const Soup soup = grid(40, 30, [](int x, int z) { return (x * 7 + z * 3) % 11 == 0; });
    const NavMesh mesh = NavMesh::build(soup.positions, soup.indices);
    for (int i = 0; i < 200; ++i) {
        const glm::vec3 p{static_cast<float>((i * 37) % 47) - 3.3f, static_cast<float>(i % 5) * 0.4f,
                          static_cast<float>((i * 53) % 37) - 3.1f};
        for (float radius : {0.3f, 2.0f, 1e9f}) {
            const NavPoint q = mesh.findNearest(p, radius);
            float best = radius;
            for (int t = 0; t < mesh.triangleCount(); ++t) {
                const glm::ivec3 v = mesh.triangle(t);
                // On this flat mesh, the closest point is the clamped x/z inside one of the unit quads
                const glm::vec3 a = mesh.vertices()[static_cast<std::size_t>(v.x)];
                const glm::vec3 b = mesh.vertices()[static_cast<std::size_t>(v.y)];
                const glm::vec3 c = mesh.vertices()[static_cast<std::size_t>(v.z)];
                const glm::vec3 lo = glm::min(a, glm::min(b, c));
                const glm::vec3 hi = glm::max(a, glm::max(b, c));
                best = std::min(best, glm::distance(p, glm::clamp(p, lo, hi)));
            }
            // Triangles are half quads, so the box distance is a lower bound; the quad pair matches it
            if (best < radius) {
                REQUIRE(q.valid());
                CHECK(glm::distance(p, q.position) == doctest::Approx(best).epsilon(1e-4));
            } else {
                CHECK_FALSE(q.valid());
            }
        }
    }
    CHECK(mesh.findNearest({1.5f, 0.0f, 1.5f}, std::numeric_limits<float>::infinity()).valid());
}
