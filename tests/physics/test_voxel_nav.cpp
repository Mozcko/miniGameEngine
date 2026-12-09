#include <doctest/doctest.h>
#include <mge/core/nav/GridPath.h>
#include <mge/physics/VoxelNav.h>

#include <set>
#include <tuple>

using namespace mge;

TEST_CASE("voxelWalkableCost: floor, walls, low ceilings and holes") {
    // Floor at y = 0 everywhere except a hole at (3, 2); a wall column at x == 2 (y 1..2) except z == 4;
    // a low ceiling at (5, 1) (block at y = 2, so only one free block above the floor)
    std::set<std::tuple<int, int, int>> solid;
    for (int x = 0; x < 8; x++)
        for (int z = 0; z < 6; z++)
            if (!(x == 3 && z == 2)) solid.insert({x, 0, z});
    for (int z = 0; z < 6; z++)
        if (z != 4) {
            solid.insert({2, 1, z});
            solid.insert({2, 2, z});
        }
    solid.insert({5, 2, 1});
    const SolidQuery isSolid = [&](const glm::ivec3& b) { return solid.count({b.x, b.y, b.z}) > 0; };

    const GridCost cost = voxelWalkableCost(isSolid, {0, 1, 0});
    CHECK(cost(0, 0) == 1.0f);
    CHECK(cost(2, 0) == 0.0f); // Wall
    CHECK(cost(2, 4) == 1.0f); // Gap in the wall
    CHECK(cost(3, 2) == 0.0f); // Hole in the floor
    CHECK(cost(5, 1) == 0.0f); // Ceiling too low for clearance 2
    CHECK(voxelWalkableCost(isSolid, {0, 1, 0}, 1)(5, 1) == 1.0f);

    const auto path = findGridPath({8, 6}, {0, 0}, {7, 0}, cost);
    REQUIRE_FALSE(path.empty());
    bool throughGap = false;
    for (const glm::ivec2& c : path) {
        CHECK(cost(c.x, c.y) > 0.0f);
        throughGap = throughGap || (c == glm::ivec2(2, 4));
    }
    CHECK(throughGap);

    // Offset origin: grid (0, 0) = block column (2, 4)
    CHECK(voxelWalkableCost(isSolid, {2, 1, 4})(0, 0) == 1.0f);
    CHECK(voxelWalkableCost(isSolid, {2, 1, 4})(0, 1) == 0.0f);
}
