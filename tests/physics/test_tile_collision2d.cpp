#include <doctest/doctest.h>

#include <mge/core/2d/Tilemap.h>
#include <mge/core/Random.h>
#include <mge/physics/TileCollision2D.h>

#include <memory>
#include <string>
#include <vector>

using namespace mge;

namespace {
    // ASCII tile map: '#' solid, '-' one-way, '/' '\' 45° slopes, 'a' 'b' shallow up (low, high),
    // 'c' 'd' shallow down (high, low), 'H' ladder, anything else empty. Row 0 is the top.
    TileCollisionMap asciiMap(std::vector<std::string> rows, glm::vec2 tileSize = glm::vec2(1.0f)) {
        auto data = std::make_shared<std::vector<std::string>>(std::move(rows));
        TileCollisionMap map;
        map.tileSize = tileSize;
        map.shape = [data](const glm::ivec2& t) {
            if (t.y < 0 || t.y >= int(data->size()) || t.x < 0 ||
                t.x >= int((*data)[std::size_t(t.y)].size()))
                return TileShape::empty();
            switch ((*data)[std::size_t(t.y)][std::size_t(t.x)]) {
            case '#': return TileShape::solid();
            case '-': return TileShape::oneWay();
            case '/': return TileShape::slopeUp45();
            case '\\': return TileShape::slopeDown45();
            case 'a': return TileShape::slopeUpShallowLow();
            case 'b': return TileShape::slopeUpShallowHigh();
            case 'c': return TileShape::slopeDownShallowHigh();
            case 'd': return TileShape::slopeDownShallowLow();
            case 'H': return TileShape::ladder();
            default: return TileShape::empty();
            }
        };
        return map;
    }

    Rect2 boxAt(glm::vec2 topLeft, glm::vec2 size = {0.5f, 0.8f}) {
        return {topLeft, topLeft + size};
    }
} // namespace

TEST_CASE("Tile collision 2D: floors, walls and ceilings stop the box without tunnelling (#217)") {
    const TileCollisionMap map = asciiMap({
        "..........",
        "..........",
        "..........",
        "....#.....",
        "##########",
    });
    SUBCASE("Falling lands on the floor, even with a huge step") {
        for (float dy : {2.7f, 3.0f, 1000.0f}) {
            CAPTURE(dy);
            const MoveResult2D r = moveBox2D(boxAt({1.0f, 0.5f}), {0.0f, dy}, map);
            CHECK(r.box.max.y == doctest::Approx(4.0f).epsilon(1e-3));
            CHECK(r.box.max.y <= 4.0f);
            CHECK(r.grounded);
            CHECK_FALSE(overlapsSolidTiles(r.box, map));
        }
        const MoveResult2D air = moveBox2D(boxAt({1.0f, 0.5f}), {0.0f, 0.1f}, map);
        CHECK_FALSE(air.grounded);
        CHECK(air.moved.y == doctest::Approx(0.1f));
    }
    SUBCASE("Walls block both ways; a box inside a wall can move out") {
        const MoveResult2D right = moveBox2D(boxAt({1.0f, 3.1f}), {500.0f, 0.0f}, map);
        CHECK(right.hitRight);
        CHECK(right.box.max.x == doctest::Approx(4.0f).epsilon(1e-3));
        const MoveResult2D left = moveBox2D(boxAt({7.0f, 3.1f}), {-500.0f, 0.0f}, map);
        CHECK(left.hitLeft);
        CHECK(left.box.min.x == doctest::Approx(5.0f).epsilon(1e-3));
        // Touching the wall: no movement, still a hit
        const MoveResult2D touching = moveBox2D(right.box, {0.1f, 0.0f}, map);
        CHECK(touching.hitRight);
        CHECK(touching.moved.x == doctest::Approx(0.0f).epsilon(1e-3));
        // Overlapping the wall block: free to leave
        const MoveResult2D out = moveBox2D(boxAt({4.2f, 3.1f}), {1.0f, 0.0f}, map);
        CHECK_FALSE(out.hitRight);
        CHECK(out.moved.x == doctest::Approx(1.0f));
    }
    SUBCASE("Ceilings") {
        const MoveResult2D up = moveBox2D(boxAt({4.2f, 4.5f}, {0.5f, 0.4f}), {0.0f, -50.0f},
                                          asciiMap({"#####", ".....", ".....", ".....", ".....", "....."}));
        CHECK(up.hitCeiling);
        CHECK(up.box.min.y == doctest::Approx(1.0f).epsilon(1e-3));
    }
}

TEST_CASE("Tile collision 2D: one-way platforms and ladder tops (#217)") {
    const TileCollisionMap map = asciiMap({
        "......",
        "..---.",
        "......",
        "..H...",
        "..H...",
        "######",
    });
    // From below: passes through
    const MoveResult2D up = moveBox2D(boxAt({2.2f, 2.5f}), {0.0f, -2.0f}, map);
    CHECK_FALSE(up.hitCeiling);
    CHECK(up.box.min.y == doctest::Approx(0.5f));
    // From above: lands
    const MoveResult2D down = moveBox2D(boxAt({2.2f, 0.0f}), {0.0f, 2.0f}, map);
    CHECK(down.grounded);
    CHECK(down.box.max.y == doctest::Approx(1.0f).epsilon(1e-3));
    // Standing on it: dropThrough falls
    MoveOptions2D drop;
    drop.dropThrough = true;
    const MoveResult2D fell = moveBox2D(down.box, {0.0f, 0.5f}, map, drop);
    CHECK_FALSE(fell.grounded);
    CHECK(fell.moved.y == doctest::Approx(0.5f));
    // Sideways: never blocks
    const MoveResult2D side = moveBox2D(boxAt({0.5f, 0.6f}), {3.0f, 0.0f}, map);
    CHECK_FALSE(side.hitRight);
    // Ladder top (row 3) is a floor from above; the rung below it (row 4) is not
    const MoveResult2D ladder = moveBox2D(boxAt({2.2f, 1.5f}), {0.0f, 3.0f}, map);
    CHECK(ladder.grounded);
    CHECK(ladder.box.max.y == doctest::Approx(3.0f).epsilon(1e-3));
    const MoveResult2D through = moveBox2D(boxAt({2.2f, 1.5f}), {0.0f, 3.0f}, map, drop);
    CHECK(through.box.max.y == doctest::Approx(5.0f).epsilon(1e-3)); // Down to the floor
}

TEST_CASE("Tile collision 2D: slopes are sampled under the box centre, walked up and down without bouncing "
          "(#217)") {
    struct Case {
        const char* name;
        std::vector<std::string> rows;
        float rise; // Height gained per tile walked right
    };
    const Case cases[] = {
        {"45°", {"........", "........", "........", ".../####", "../#####", "########"}, 1.0f},
        {"shallow",
         {"..........", "..........", "..........", "....ab####", "..ab######", "##########"},
         0.5f},
    };
    for (const Case& c : cases) {
        CAPTURE(c.name);
        const TileCollisionMap map = asciiMap(c.rows);
        const float floorY = float(c.rows.size() - 1);
        // Start on the flat floor at the left
        Rect2 box = boxAt({0.2f, floorY - 0.8f - 1e-4f});
        MoveOptions2D opt;
        opt.stepHeight = 0.3f; // Half the width + margin
        const float dx = 0.05f;
        float previousBottom = box.max.y;
        for (int i = 0; i < 110; ++i) {
            opt.grounded = true;
            opt.snapDistance = dx + 0.05f;
            const MoveResult2D r = moveBox2D(box, {dx, 0.01f}, map, opt);
            REQUIRE(r.grounded);
            // Never climbs faster than the slope allows, never bounces up and down
            CHECK(previousBottom - r.box.max.y <= dx * c.rise + 2e-3f);
            CHECK(r.box.max.y <= previousBottom + 2e-3f);
            previousBottom = r.box.max.y;
            box = r.box;
        }
        CHECK(box.max.y == doctest::Approx(3.0f).epsilon(1e-2)); // On the top
        // And back down: grounded on every step, never higher than before
        for (int i = 0; i < 110; ++i) {
            opt.grounded = true;
            opt.snapDistance = dx + 0.05f;
            const MoveResult2D r = moveBox2D(box, {-dx, 0.01f}, map, opt);
            REQUIRE(r.grounded);
            CHECK(r.box.max.y >= previousBottom - 2e-3f);
            CHECK(r.box.max.y - previousBottom <= dx * c.rise + 0.011f);
            previousBottom = r.box.max.y;
            box = r.box;
        }
        CHECK(box.max.y == doctest::Approx(floorY).epsilon(1e-2));
    }
}

TEST_CASE("Tile collision 2D: falling onto a slope lands on its surface with its normal (#217)") {
    const TileCollisionMap map = asciiMap({"....", "....", "./..", "####"});
    // Centre at x = 1.5 → 45° surface half way: y = 2 + 1 - 0.5 = 2.5
    const MoveResult2D r = moveBox2D(boxAt({1.25f, 0.0f}), {0.0f, 5.0f}, map);
    CHECK(r.grounded);
    CHECK(r.onSlope);
    CHECK(r.box.max.y == doctest::Approx(2.5f).epsilon(1e-3));
    CHECK(r.groundNormal.x == doctest::Approx(-0.7071f).epsilon(1e-3));
    CHECK(r.groundNormal.y == doctest::Approx(-0.7071f).epsilon(1e-3));
    // Slopes don't block sideways or from below
    CHECK_FALSE(moveBox2D(boxAt({0.0f, 2.1f}, {0.5f, 0.5f}), {3.0f, 0.0f}, map).hitRight);
}

TEST_CASE("Tile collision 2D: step height climbs short ledges only while grounded (#217)") {
    const TileCollisionMap halfStep = asciiMap({"......", "......", "...###", "######"});
    MoveOptions2D opt;
    opt.grounded = true;
    opt.stepHeight = 1.05f;
    const MoveResult2D climbed = moveBox2D(boxAt({1.0f, 2.2f - 1e-4f}), {2.0f, 0.0f}, halfStep, opt);
    CHECK(climbed.stepped);
    CHECK(climbed.box.max.y == doctest::Approx(2.0f).epsilon(1e-3));
    CHECK(climbed.box.min.x == doctest::Approx(3.0f));
    opt.stepHeight = 0.5f;
    const MoveResult2D blocked = moveBox2D(boxAt({1.0f, 2.2f - 1e-4f}), {2.0f, 0.0f}, halfStep, opt);
    CHECK(blocked.hitRight);
    CHECK_FALSE(blocked.stepped);
    opt.grounded = false;
    opt.stepHeight = 1.05f;
    CHECK(moveBox2D(boxAt({1.0f, 2.2f - 1e-4f}), {2.0f, 0.0f}, halfStep, opt).hitRight);
}

TEST_CASE("Tile collision 2D: raycasts hit solids, slopes and one-way tops from above (#217)") {
    const TileCollisionMap map = asciiMap({
        "........",
        "........",
        "..--....",
        "......#.",
        "....../.",
        "########",
    });
    const auto floor = raycastTiles(map, {0.5f, 0.5f}, {0.0f, 1.0f}, 100.0f);
    REQUIRE(floor);
    CHECK(floor->tile == glm::ivec2(0, 5));
    CHECK(floor->distance == doctest::Approx(4.5f));
    CHECK(floor->normal == glm::vec2(0.0f, -1.0f));
    const auto oneWay = raycastTiles(map, {2.5f, 0.5f}, {0.0f, 1.0f}, 100.0f);
    REQUIRE(oneWay);
    CHECK(oneWay->tile == glm::ivec2(2, 2));
    CHECK(oneWay->distance == doctest::Approx(1.5f));
    const auto skipped = raycastTiles(map, {2.5f, 0.5f}, {0.0f, 1.0f}, 100.0f, TileRayOptions{false, true});
    REQUIRE(skipped);
    CHECK(skipped->tile == glm::ivec2(2, 5));
    const auto fromBelow = raycastTiles(map, {2.5f, 4.5f}, {0.0f, -1.0f}, 100.0f);
    CHECK_FALSE(fromBelow); // One-way tops don't stop rays going up
    const auto slope = raycastTiles(map, {6.25f, 4.01f}, {0.0f, 1.0f}, 100.0f);
    REQUIRE(slope); // Starts right under the solid tile (6, 3), lands on the 45° slope (6, 4)
    CHECK(slope->tile == glm::ivec2(6, 4));
    CHECK(slope->point.y == doctest::Approx(4.75f).epsilon(1e-3));
    CHECK(slope->normal.y < 0.0f);
    const auto wall = raycastTiles(map, {0.5f, 3.5f}, {1.0f, 0.0f}, 100.0f);
    REQUIRE(wall);
    CHECK(wall->tile == glm::ivec2(6, 3));
    CHECK(wall->normal == glm::vec2(-1.0f, 0.0f));
    CHECK(wall->distance == doctest::Approx(5.5f));
    CHECK_FALSE(raycastTiles(map, {0.5f, 3.5f}, {1.0f, 0.0f}, 5.0f)); // Too short
    const auto inside = raycastTiles(map, {3.5f, 5.5f}, {1.0f, 0.0f}, 10.0f);
    REQUIRE(inside);
    CHECK(inside->distance == 0.0f);
    CHECK_FALSE(raycastTiles(map, {0.5f, 0.5f}, {0.0f, 0.0f}, 10.0f));
}

TEST_CASE("Tile collision 2D: Tilemap layers in pixels (#217)") {
    Tilemap tiles({8, 4}, {32, 32});
    const int layer = tiles.addLayer("collision");
    tiles.fill(layer, {0, 3}, {7, 3}, 1); // Floor
    tiles.set(layer, {5, 2}, 2);          // One-way block
    const TileCollisionMap map = tileCollisionFromTilemap(
        tiles, layer, [](std::uint32_t id) { return id == 1 ? TileShape::solid() : TileShape::oneWay(); },
        TileShape::solid());
    CHECK(map.tileSize == glm::vec2(32.0f));
    const MoveResult2D land = moveBox2D(Rect2{{10.0f, 0.0f}, {30.0f, 40.0f}}, {0.0f, 500.0f}, map);
    CHECK(land.grounded);
    CHECK(land.box.max.y == doctest::Approx(96.0f).epsilon(1e-3));
    const MoveResult2D wall = moveBox2D(land.box, {-500.0f, 0.0f}, map); // Outside = solid
    CHECK(wall.hitLeft);
    CHECK(wall.box.min.x == doctest::Approx(0.0f).epsilon(1e-2));
    const MoveResult2D onOneWay = moveBox2D(Rect2{{165.0f, 0.0f}, {185.0f, 40.0f}}, {0.0f, 500.0f}, map);
    CHECK(onOneWay.box.max.y == doctest::Approx(64.0f).epsilon(1e-3));
}

TEST_CASE("Tile collision 2D: random moves never end inside a solid tile (no tunnelling fuzz) (#217)") {
    // Random terrain of solids, one-ways and slopes; boxes that start free stay free whatever the delta
    Pcg32 rng(2024, 7);
    std::vector<std::string> rows(24, std::string(24, '.'));
    for (auto& row : rows)
        for (char& ch : row) {
            const float r = rng.nextFloat01();
            ch = r < 0.18f   ? '#'
                 : r < 0.24f ? '-'
                 : r < 0.28f ? '/'
                 : r < 0.32f ? '\\'
                 : r < 0.34f ? 'a'
                             : '.';
        }
    const TileCollisionMap map = asciiMap(rows);
    int moves = 0;
    for (int i = 0; i < 4000; ++i) {
        const glm::vec2 size(0.2f + rng.nextFloat01() * 1.6f, 0.2f + rng.nextFloat01() * 1.6f);
        const Rect2 box = boxAt({rng.nextFloat01() * 22.0f, rng.nextFloat01() * 22.0f}, size);
        if (overlapsSolidTiles(box, map)) continue;
        const glm::vec2 delta((rng.nextFloat01() - 0.5f) * 30.0f, (rng.nextFloat01() - 0.5f) * 30.0f);
        MoveOptions2D opt;
        opt.grounded = rng.chance(0.5f);
        opt.stepHeight = opt.grounded ? size.x * 0.52f : 0.0f;
        opt.snapDistance = rng.nextFloat01();
        opt.dropThrough = rng.chance(0.2f);
        const MoveResult2D r = moveBox2D(box, delta, map, opt);
        CAPTURE(i);
        // Lifting onto a slope may leave a lower corner in the tile beside it; everything else must be free
        Rect2 upper = r.box;
        upper.max.y -= opt.stepHeight + std::abs(r.moved.x) + 2e-3f;
        if (upper.max.y > upper.min.y) CHECK_FALSE(overlapsSolidTiles(upper, map));
        if (!r.stepped && !r.onSlope) CHECK_FALSE(overlapsSolidTiles(r.box, map));
        CHECK(std::abs(r.moved.x) <= std::abs(delta.x) + 1e-4f);
        ++moves;
    }
    CHECK(moves > 2000);
}
