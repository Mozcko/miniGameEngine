#include <doctest/doctest.h>

#include <mge/core/Random.h>
#include <mge/physics/KinematicController2D.h>

#include <memory>
#include <string>
#include <vector>

using namespace mge;

namespace {
    constexpr float kDt = 1.0f / 60.0f;

    // '#' solid, '-' one-way, '/' '\' 45° slopes, 'H' ladder; outside the rows: solid walls left/right
    TileCollisionMap asciiMap(std::vector<std::string> rows) {
        auto data = std::make_shared<std::vector<std::string>>(std::move(rows));
        TileCollisionMap map;
        map.shape = [data](const glm::ivec2& t) {
            if (t.y < 0 || t.y >= int(data->size())) return TileShape::empty();
            const std::string& row = (*data)[std::size_t(t.y)];
            if (t.x < 0 || t.x >= int(row.size())) return TileShape::solid();
            switch (row[std::size_t(t.x)]) {
            case '#': return TileShape::solid();
            case '-': return TileShape::oneWay();
            case '/': return TileShape::slopeUp45();
            case '\\': return TileShape::slopeDown45();
            case 'H': return TileShape::ladder();
            default: return TileShape::empty();
            }
        };
        return map;
    }

    const std::vector<std::string> kFlat = {
        "..............................", "..............................", "..............................",
        "..............................", "..............................", "..............................",
        "..............................", "..............................", "##############################",
    };

    // Standing on the floor of kFlat at column x
    KinematicController2D standing(float x, KinematicSettings2D settings = {}) {
        KinematicController2D body(settings, {x, 8.0f - settings.size.y - 0.01f});
        const TileCollisionMap map = asciiMap(kFlat);
        for (int i = 0; i < 10; ++i) body.step({}, map, kDt);
        REQUIRE(body.grounded());
        return body;
    }

    // Highest point (smallest y) of a jump: jump held for `holdSteps`
    float jumpApex(KinematicController2D body, const TileCollisionMap& map, int holdSteps, float dt = kDt) {
        float top = body.position().y;
        for (int i = 0; i < int(2.0f / dt); ++i) {
            KinematicInput2D in;
            in.jump = i < holdSteps;
            body.step(in, map, dt);
            top = std::min(top, body.position().y);
        }
        return top;
    }
} // namespace

TEST_CASE("Kinematic 2D: variable jump height and fixed-step independence (#217)") {
    const TileCollisionMap map = asciiMap(kFlat);
    const KinematicController2D body = standing(5.0f);
    const float ground = body.position().y;
    const float full = jumpApex(body, map, 1000);
    const float tapped = jumpApex(body, map, 1);
    // v² / 2g = 13² / 70 ≈ 2.41 tiles
    CHECK(ground - full == doctest::Approx(13.0f * 13.0f / (2.0f * 35.0f)).epsilon(0.05));
    CHECK(ground - tapped < (ground - full) * 0.5f);
    CHECK(ground - tapped > 0.3f);
    // Same jump at 120 Hz
    CHECK(jumpApex(body, map, 1000, 1.0f / 120.0f) == doctest::Approx(full).epsilon(0.02));
    // Fixed height when the cut is off
    KinematicSettings2D fixed;
    fixed.jumpCutMultiplier = 1.0f;
    const KinematicController2D fixedBody = standing(5.0f, fixed);
    CHECK(jumpApex(fixedBody, map, 1) == doctest::Approx(full).epsilon(1e-3));
}

TEST_CASE("Kinematic 2D: coyote time and jump buffer are frame-exact (#217)") {
    // A ledge ending at x = 6 over a pit
    const TileCollisionMap map = asciiMap({
        "..............................",
        "..............................",
        "..............................",
        "..............................",
        "######........................",
        "######........................",
        "######........................",
        "######........................",
        "##############################",
    });
    auto offTheLedge = [&]() {
        KinematicController2D body({}, {4.0f, 4.0f - 0.9f - 0.01f});
        for (int i = 0; i < 5; ++i) body.step({}, map, kDt);
        REQUIRE(body.grounded());
        int steps = 0;
        while (body.grounded() && steps < 200) {
            body.step({1.0f}, map, kDt);
            ++steps;
        }
        REQUIRE_FALSE(body.grounded());
        return body;
    };
    SUBCASE("Jump a few frames after walking off") {
        KinematicController2D body = offTheLedge();
        body.step({1.0f}, map, kDt);
        body.step({1.0f}, map, kDt);
        KinematicInput2D jump{1.0f};
        jump.jump = true;
        CHECK(body.step(jump, map, kDt).jumped);
        CHECK(body.velocity().y < 0.0f);
    }
    SUBCASE("Too late: no jump") {
        KinematicController2D body = offTheLedge();
        for (int i = 0; i < 10; ++i) body.step({1.0f}, map, kDt);
        KinematicInput2D jump{1.0f};
        jump.jump = true;
        CHECK_FALSE(body.step(jump, map, kDt).jumped);
    }
    SUBCASE("Only one jump from coyote time") {
        KinematicController2D body = offTheLedge();
        KinematicInput2D jump{1.0f};
        jump.jump = true;
        CHECK(body.step(jump, map, kDt).jumped);
        body.step({1.0f}, map, kDt);
        CHECK_FALSE(body.step(jump, map, kDt).jumped);
    }
    SUBCASE("Jump buffer: pressed just before landing") {
        // Find the landing step of a plain fall, then press jump 3 steps earlier
        auto fall = [&](int pressAt, int& landedAt, int& jumpedAt) {
            KinematicController2D body({}, {10.0f, 1.0f});
            landedAt = jumpedAt = -1;
            for (int i = 0; i < 120; ++i) {
                KinematicInput2D in;
                in.jump = pressAt >= 0 && i >= pressAt;
                const KinematicEvents2D e = body.step(in, map, kDt);
                if (e.landed && landedAt < 0) landedAt = i;
                if (e.jumped && jumpedAt < 0) jumpedAt = i;
            }
        };
        int landed = 0, jumped = 0;
        fall(-1, landed, jumped);
        REQUIRE(landed > 10);
        int landed2 = 0;
        fall(landed - 3, landed2, jumped);
        CHECK(landed2 == landed);
        CHECK(jumped == landed + 1); // The first step on the ground
        fall(landed - 20, landed2, jumped);
        CHECK(jumped == -1); // Pressed too early: forgotten (held jump doesn't re-trigger)
    }
}

TEST_CASE("Kinematic 2D: wall slide and wall jump (#217)") {
    const TileCollisionMap map = asciiMap({
        "..........#...................",
        "..........#...................",
        "..........#...................",
        "..........#...................",
        "..........#...................",
        "..........#...................",
        "..........#...................",
        "..........#...................",
        "##############################",
    });
    KinematicSettings2D s;
    s.wallSlide = true;
    s.wallJump = true;
    KinematicController2D body(s, {9.0f, 0.5f});
    for (int i = 0; i < 20; ++i) body.step({1.0f}, map, kDt);
    CHECK(body.wallSide() == 1);
    CHECK(body.state() == KinematicState2D::WallSliding);
    CHECK(body.velocity().y == doctest::Approx(s.wallSlideSpeed));
    KinematicInput2D jump{1.0f};
    jump.jump = true;
    const KinematicEvents2D e = body.step(jump, map, kDt);
    CHECK(e.wallJumped);
    CHECK(body.velocity().x < 0.0f);
    CHECK(body.velocity().y < 0.0f);
    CHECK(body.facing() == -1);
    // Control lock: still moving away from the wall despite holding towards it
    body.step(jump, map, kDt);
    CHECK(body.velocity().x < 0.0f);
}

TEST_CASE("Kinematic 2D: dashes are limited until landing (#217)") {
    const TileCollisionMap map = asciiMap(kFlat);
    KinematicSettings2D s;
    s.airDashes = 1;
    KinematicController2D body = standing(2.0f, s);
    const float x0 = body.position().x;
    KinematicInput2D dash;
    dash.dash = true;
    CHECK(body.step(dash, map, kDt).dashed);
    for (int i = 0; i < 8; ++i) body.step(dash, map, kDt);
    CHECK(body.position().x - x0 == doctest::Approx(s.dashSpeed * s.dashTime).epsilon(0.15));
    // In the air: one dash, then none until landing
    KinematicInput2D jump;
    jump.jump = true;
    for (int i = 0; i < 30; ++i) body.step({}, map, kDt); // Land again
    REQUIRE(body.grounded());
    body.step(jump, map, kDt);
    body.step({}, map, kDt);
    KinematicInput2D up;
    up.dash = true;
    up.dashDirection = {0.0f, -1.0f};
    CHECK(body.step(up, map, kDt).dashed);
    CHECK(body.dashesLeft() == 0);
    for (int i = 0; i < 12; ++i) body.step({}, map, kDt);
    CHECK_FALSE(body.step(up, map, kDt).dashed);
    for (int i = 0; i < 120; ++i) body.step({}, map, kDt);
    CHECK(body.grounded());
    CHECK(body.dashesLeft() == 1);
}

TEST_CASE("Kinematic 2D: ladders, one-way drop-through and slopes (#217)") {
    const TileCollisionMap map = asciiMap({
        "..............................",
        "..............................",
        "....------....................",
        ".....H........................",
        ".....H........................",
        ".....H.................../####",
        ".....H................../#####",
        ".....H................./######",
        "##############################",
    });
    SUBCASE("Climb a ladder and stand on its top") {
        KinematicController2D body({}, {5.1f, 8.0f - 0.9f - 0.01f});
        KinematicInput2D up;
        up.climb = -1.0f;
        body.step(up, map, kDt);
        CHECK(body.state() == KinematicState2D::Climbing);
        CHECK(body.box().center().x == doctest::Approx(5.5f)); // Centred on the ladder
        for (int i = 0; i < 120; ++i) body.step(up, map, kDt);
        for (int i = 0; i < 30; ++i) body.step({}, map, kDt);
        CHECK(body.grounded());
        CHECK(body.box().max.y == doctest::Approx(3.0f).epsilon(1e-3)); // Ladder top = row 3
        // Down again through the top
        KinematicInput2D down;
        down.climb = 1.0f;
        body.step(down, map, kDt);
        CHECK(body.state() == KinematicState2D::Climbing);
        for (int i = 0; i < 20; ++i) body.step(down, map, kDt);
        CHECK(body.box().max.y > 3.5f);
    }
    SUBCASE("Drop through a one-way platform") {
        KinematicController2D body({}, {7.0f, 0.0f});
        for (int i = 0; i < 60; ++i) body.step({}, map, kDt);
        CHECK(body.grounded());
        CHECK(body.box().max.y == doctest::Approx(2.0f).epsilon(1e-3));
        KinematicInput2D drop;
        drop.dropDown = true;
        for (int i = 0; i < 60; ++i) body.step(drop, map, kDt);
        CHECK(body.box().max.y == doctest::Approx(8.0f).epsilon(1e-3));
    }
    SUBCASE("Run up and down a 45° slope without leaving the ground") {
        KinematicController2D body({}, {20.0f, 8.0f - 0.9f - 0.01f});
        body.step({}, map, kDt);
        float highest = body.box().max.y;
        for (int i = 0; i < 70; ++i) {
            body.step({1.0f}, map, kDt);
            CAPTURE(i);
            CHECK(body.grounded());
            CHECK(body.state() == KinematicState2D::Grounded);
            highest = std::min(highest, body.box().max.y);
        }
        CHECK(highest == doctest::Approx(5.0f).epsilon(1e-2)); // On the plateau
        for (int i = 0; i < 70; ++i) {
            body.step({-1.0f}, map, kDt);
            CAPTURE(i);
            CHECK(body.grounded());
        }
        CHECK(body.box().max.y == doctest::Approx(8.0f).epsilon(1e-2));
    }
}

TEST_CASE("Kinematic 2D: deterministic and never inside walls under random input (#217)") {
    const TileCollisionMap map = asciiMap({
        "..............................",
        "......###.........#...........",
        "..........----....#.....H.....",
        "...#..............#.....H.....",
        "...#.....///......#.....H.....",
        "...#....////....------..H...\\.",
        "...#...#####............H...#\\",
        "...#..######.......#....H...##",
        "##############################",
    });
    KinematicSettings2D s;
    s.wallSlide = s.wallJump = true;
    s.airDashes = 1;
    s.groundAcceleration = 60.0f;
    s.airAcceleration = 40.0f;
    KinematicController2D a(s, {1.0f, 6.0f});
    KinematicController2D b(s, {1.0f, 6.0f});
    Pcg32 rng(99, 3);
    KinematicInput2D in;
    for (int i = 0; i < 6000; ++i) {
        if (i % 12 == 0) {
            in.move = rng.nextFloat01() * 2.0f - 1.0f;
            in.climb = rng.chance(0.2f) ? (rng.chance(0.5f) ? -1.0f : 1.0f) : 0.0f;
            in.jump = rng.chance(0.4f);
            in.dash = rng.chance(0.05f);
            in.dashDirection = {rng.nextFloat01() * 2.0f - 1.0f, rng.nextFloat01() * 2.0f - 1.0f};
            in.dropDown = rng.chance(0.1f);
        }
        a.step(in, map, kDt);
        b.step(in, map, kDt);
        CAPTURE(i);
        // The upper part of the box (above step height) is never inside a solid tile
        Rect2 upper = a.box();
        upper.max.y -= s.size.x * 0.52f + 0.02f;
        CHECK_FALSE(overlapsSolidTiles(upper, map));
    }
    CHECK(a == b);
}
