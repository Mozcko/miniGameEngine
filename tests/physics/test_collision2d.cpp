#include <doctest/doctest.h>

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/physics/Collision2D.h>
#include <mge/physics/KinematicController2D.h>
#include <mge/physics/PhysicsWorld2D.h>

#include <memory>
#include <string>
#include <vector>

using namespace mge;

namespace {
    constexpr float kDt = 1.0f / 60.0f;

    TileCollisionMap asciiMap(std::vector<std::string> rows) {
        auto data = std::make_shared<std::vector<std::string>>(std::move(rows));
        TileCollisionMap map;
        map.shape = [data](const glm::ivec2& t) {
            if (t.y < 0 || t.y >= int(data->size())) return TileShape::empty();
            const std::string& row = (*data)[std::size_t(t.y)];
            if (t.x < 0 || t.x >= int(row.size())) return TileShape::solid();
            return row[std::size_t(t.x)] == '#' ? TileShape::solid() : TileShape::empty();
        };
        return map;
    }

    void checkSymmetric(const Shape2D& a, const Shape2D& b, bool expected) {
        Contact2D ab, ba;
        CHECK(overlaps(a, b, &ab) == expected);
        CHECK(overlaps(b, a, &ba) == expected);
        if (expected) {
            CHECK(ab.depth == doctest::Approx(ba.depth).epsilon(1e-4));
            CHECK(ab.normal.x == doctest::Approx(-ba.normal.x).epsilon(1e-4));
            CHECK(ab.normal.y == doctest::Approx(-ba.normal.y).epsilon(1e-4));
        }
    }

    Entity makeCollider(Registry& r, const Collider2D& c, glm::vec2 pos) {
        const Entity e = r.create();
        r.add<Transform>(e).position = glm::vec3(pos, 0.0f);
        r.add<Collider2D>(e, c);
        return e;
    }
} // namespace

TEST_CASE("Collision 2D: shape overlaps and contacts (#217)") {
    const Shape2D boxA = Shape2D::box({{0.0f, 0.0f}, {2.0f, 2.0f}});
    const Shape2D boxB = Shape2D::box({{1.5f, 0.5f}, {3.0f, 1.5f}});
    Contact2D c;
    REQUIRE(overlaps(boxA, boxB, &c));
    CHECK(c.normal == glm::vec2(1.0f, 0.0f));
    CHECK(c.depth == doctest::Approx(0.5f));
    checkSymmetric(boxA, boxB, true);
    checkSymmetric(boxA, Shape2D::box({{2.0f, 0.0f}, {3.0f, 1.0f}}), false); // Touching only

    checkSymmetric(Shape2D::circle({0, 0}, 1.0f), Shape2D::circle({1.5f, 0.0f}, 1.0f), true);
    checkSymmetric(Shape2D::circle({0, 0}, 1.0f), Shape2D::circle({2.5f, 0.0f}, 1.0f), false);
    REQUIRE(overlaps(Shape2D::circle({0, 0}, 1.0f), Shape2D::circle({1.5f, 0.0f}, 1.0f), &c));
    CHECK(c.depth == doctest::Approx(0.5f));
    CHECK(c.normal == glm::vec2(1.0f, 0.0f));

    // Box vs circle: corner, face, and centre inside the box
    checkSymmetric(boxA, Shape2D::circle({2.5f, 2.5f}, 0.8f), true);
    checkSymmetric(boxA, Shape2D::circle({2.7f, 2.7f}, 0.8f), false);
    REQUIRE(overlaps(boxA, Shape2D::circle({1.0f, 2.5f}, 1.0f), &c));
    CHECK(c.normal == glm::vec2(0.0f, 1.0f));
    CHECK(c.depth == doctest::Approx(0.5f));
    REQUIRE(overlaps(boxA, Shape2D::circle({1.9f, 1.0f}, 0.25f), &c));
    CHECK(c.normal == glm::vec2(1.0f, 0.0f));
    CHECK(c.depth == doctest::Approx(0.35f));

    // Capsules (vertical): standing on a box, side by side, stacked
    const Shape2D capsule = Shape2D::capsule({1.0f, -0.9f}, 0.5f, 2.0f); // Bottom at y = 0.1
    REQUIRE(overlaps(boxA, capsule, &c));
    CHECK(c.normal.y == doctest::Approx(-1.0f));
    CHECK(c.depth == doctest::Approx(0.1f).epsilon(1e-3));
    checkSymmetric(capsule, boxA, true);
    checkSymmetric(Shape2D::capsule({0, 0}, 0.5f, 2.0f), Shape2D::capsule({0.9f, 0.5f}, 0.5f, 2.0f), true);
    checkSymmetric(Shape2D::capsule({0, 0}, 0.5f, 2.0f), Shape2D::capsule({1.1f, 0.5f}, 0.5f, 2.0f), false);
    checkSymmetric(Shape2D::capsule({0, 0}, 0.5f, 2.0f), Shape2D::circle({0.0f, 1.4f}, 0.5f), true);
    checkSymmetric(Shape2D::capsule({0, 0}, 0.5f, 2.0f), Shape2D::circle({0.0f, 2.1f}, 0.5f), false);
    CHECK(Shape2D::capsule({0, 0}, 0.5f, 2.0f).bounds().min == glm::vec2(-0.5f, -1.0f));
}

TEST_CASE("Collision 2D: raycasts against shapes (#217)") {
    glm::vec2 n;
    auto t = raycastShape(Shape2D::box({{2, -1}, {3, 1}}), {0, 0}, {1, 0}, 10.0f, &n);
    REQUIRE(t);
    CHECK(*t == doctest::Approx(2.0f));
    CHECK(n == glm::vec2(-1.0f, 0.0f));
    t = raycastShape(Shape2D::circle({5, 0}, 1.0f), {0, 0}, {2, 0}, 10.0f, &n);
    REQUIRE(t);
    CHECK(*t == doctest::Approx(4.0f));
    CHECK(n.x == doctest::Approx(-1.0f));
    CHECK_FALSE(raycastShape(Shape2D::circle({5, 0}, 1.0f), {0, 0}, {1, 0}, 3.0f));
    CHECK_FALSE(raycastShape(Shape2D::circle({5, 3}, 1.0f), {0, 0}, {1, 0}, 10.0f));
    // Capsule from above: top cap; from the side: flat part
    t = raycastShape(Shape2D::capsule({0, 0}, 0.5f, 2.0f), {0, -5}, {0, 1}, 10.0f, &n);
    REQUIRE(t);
    CHECK(*t == doctest::Approx(4.0f));
    CHECK(n.y == doctest::Approx(-1.0f));
    t = raycastShape(Shape2D::capsule({0, 0}, 0.5f, 2.0f), {-3, 0.2f}, {1, 0}, 10.0f, &n);
    REQUIRE(t);
    CHECK(*t == doctest::Approx(2.5f));
    CHECK(n == glm::vec2(-1.0f, 0.0f));
    // Inside: distance 0
    t = raycastShape(Shape2D::box({{-1, -1}, {1, 1}}), {0, 0}, {1, 0}, 10.0f);
    REQUIRE(t);
    CHECK(*t == 0.0f);
}

TEST_CASE("Collision 2D: layers, masks, queries and trigger events (#217)") {
    Registry registry;
    CollisionWorld2D world;
    Collider2D wall = Collider2D::box({0.5f, 2.0f});
    wall.layer = 2;
    const Entity wallE = makeCollider(registry, wall, {5.0f, 0.0f});
    const Entity coin = makeCollider(registry, Collider2D::circle(0.5f, true), {2.0f, 0.0f});
    Collider2D playerCol = Collider2D::box({0.4f, 0.4f});
    playerCol.layer = 4;
    const Entity player = makeCollider(registry, playerCol, {0.0f, 0.0f});
    registry.get<Collider2D>(coin).mask = 4; // The coin only reacts to the player
    world.syncFromRegistry(registry);
    CHECK(world.size() == 3);

    // Raycasts skip triggers unless asked, and respect masks
    auto hit = world.raycast({0.0f, 0.0f}, {1.0f, 0.0f}, 20.0f, 0xFFFFFFFFu, false, player);
    REQUIRE(hit);
    CHECK(hit->entity == wallE);
    CHECK(hit->distance == doctest::Approx(4.5f));
    hit = world.raycast({0.0f, 0.0f}, {1.0f, 0.0f}, 20.0f, 0xFFFFFFFFu, true, player);
    REQUIRE(hit);
    CHECK(hit->entity == coin);
    CHECK_FALSE(world.raycast({0.0f, 0.0f}, {1.0f, 0.0f}, 20.0f, 1u, false, player));
    std::vector<Entity> found;
    world.overlap(Shape2D::circle({3.5f, 0.0f}, 2.0f), found);
    CHECK(found.size() == 2);
    world.overlap(Shape2D::circle({3.5f, 0.0f}, 2.0f), found, 2u);
    REQUIRE(found.size() == 1);
    CHECK(found[0] == wallE);

    // Walk the player through the coin: Enter, Stay, Exit
    std::vector<TriggerEvent2DType> seen;
    for (int i = 0; i <= 40; ++i) {
        registry.get<Transform>(player).position.x = float(i) * 0.1f;
        world.syncFromRegistry(registry);
        for (const TriggerEvent2D& e : world.stepTriggers()) {
            CHECK(e.trigger == coin);
            CHECK(e.other == player); // Not the wall: the coin's mask is 4
            if (seen.empty() || seen.back() != e.type) seen.push_back(e.type);
        }
    }
    CHECK(seen == std::vector<TriggerEvent2DType>{TriggerEvent2DType::Enter, TriggerEvent2DType::Stay,
                                                  TriggerEvent2DType::Exit});
    // Destroyed while inside: Exit
    registry.get<Transform>(player).position.x = 2.0f;
    world.syncFromRegistry(registry);
    world.stepTriggers();
    registry.destroy(player);
    world.syncFromRegistry(registry);
    const auto& events = world.stepTriggers();
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == TriggerEvent2DType::Exit);
    // Displacement since the previous sync
    registry.get<Transform>(wallE).position.y += 0.25f;
    world.syncFromRegistry(registry);
    CHECK(world.displacement(wallE) == glm::vec2(0.0f, 0.25f));
}

TEST_CASE("Collision 2D: movers stop at solid and one-way boxes, not round colliders (#217)") {
    CollisionWorld2D world;
    const Entity floor{1, 0}, platform{2, 0}, ball{3, 0};
    world.upsert(floor, Collider2D::box({10.0f, 0.5f}), {0.0f, 10.5f}); // Top at y = 10
    Collider2D oneWay = Collider2D::box({1.0f, 0.1f});
    oneWay.oneWay = true;
    world.upsert(platform, oneWay, {0.0f, 6.1f}); // Top at y = 6
    world.upsert(ball, Collider2D::circle(0.5f), {3.0f, 8.0f});
    Collision2DScene scene;
    scene.colliders = &world;
    const Rect2 box{{-0.3f, 0.0f}, {0.3f, 1.0f}};
    MoveResult2D r = moveBox2D(box, {0.0f, 50.0f}, scene);
    CHECK(r.grounded);
    CHECK(r.groundEntity == platform);
    CHECK(r.box.max.y == doctest::Approx(6.0f).epsilon(1e-3));
    MoveOptions2D drop;
    drop.dropThrough = true;
    r = moveBox2D(r.box, {0.0f, 50.0f}, scene, drop);
    CHECK(r.groundEntity == floor);
    CHECK(r.box.max.y == doctest::Approx(10.0f).epsilon(1e-3));
    // Up through the one-way from below
    r = moveBox2D(Rect2{{-0.3f, 6.5f}, {0.3f, 7.5f}}, {0.0f, -3.0f}, scene);
    CHECK_FALSE(r.hitCeiling);
    // Circles don't block movers (but raycasts see them)
    r = moveBox2D(Rect2{{0.0f, 7.5f}, {0.6f, 8.5f}}, {5.0f, 0.0f}, scene);
    CHECK_FALSE(r.hitRight);
    // Tiles and colliders together: the nearer one stops the box
    const TileCollisionMap tiles = asciiMap({"..........", "..........", "..........", "......####"});
    scene.tiles = &tiles;
    r = moveBox2D(Rect2{{4.0f, 1.0f}, {4.6f, 2.0f}}, {0.0f, 20.0f}, scene);
    CHECK(r.groundEntity == floor); // No tile under x = 4: down to the floor collider
    CHECK(r.box.max.y == doctest::Approx(10.0f).epsilon(1e-3));
    r = moveBox2D(Rect2{{6.2f, 1.0f}, {6.8f, 2.0f}}, {0.0f, 20.0f}, scene);
    CHECK(r.grounded);
    CHECK(r.groundEntity.isNull());
    CHECK(r.box.max.y == doctest::Approx(3.0f).epsilon(1e-3));
    const auto ray = raycast2D(scene, {6.5f, 0.0f}, {0.0f, 1.0f}, 100.0f);
    REQUIRE(ray);
    CHECK(ray->hitTile);
    CHECK(ray->distance == doctest::Approx(3.0f));
}

TEST_CASE("Collision 2D: moving platforms carry the kinematic controller (#217)") {
    CollisionWorld2D world;
    const Entity lift{1, 0};
    glm::vec2 liftPos(5.0f, 6.25f); // 4 × 0.5 box, top at y = 6
    world.upsert(lift, Collider2D::box({2.0f, 0.25f}), liftPos);
    Collision2DScene scene;
    scene.colliders = &world;
    KinematicController2D body({}, {4.6f, 4.0f});
    for (int i = 0; i < 60; ++i) {
        world.upsert(lift, Collider2D::box({2.0f, 0.25f}), liftPos);
        body.step({}, scene, kDt);
    }
    REQUIRE(body.grounded());
    CHECK(body.groundEntity() == lift);
    // Sideways, then up, then down: the body rides along and stays grounded
    const glm::vec2 start = body.position();
    for (const glm::vec2 velocity : {glm::vec2(3.0f, 0.0f), glm::vec2(0.0f, -2.0f), glm::vec2(0.0f, 2.0f)}) {
        for (int i = 0; i < 60; ++i) {
            liftPos += velocity * kDt;
            world.upsert(lift, Collider2D::box({2.0f, 0.25f}), liftPos);
            body.step({}, scene, kDt);
            CAPTURE(i);
            CHECK(body.grounded());
            CHECK(body.box().max.y == doctest::Approx(liftPos.y - 0.25f).epsilon(1e-3));
        }
    }
    CHECK(body.position().x - start.x == doctest::Approx(3.0f).epsilon(1e-3));
}

TEST_CASE("Collision 2D: rigid bodies fall, rest, stack, bounce and push each other (#217)") {
    const TileCollisionMap tiles = asciiMap({
        "....................",
        "....................",
        "....................",
        "....................",
        "....................",
        "....................",
        "....................",
        "....................",
        "####################",
    });
    PhysicsWorld2D physics;
    auto simulate = [&](Registry& registry, CollisionWorld2D& world, int steps) {
        for (int i = 0; i < steps; ++i) {
            world.syncFromRegistry(registry);
            physics.step(registry, world, &tiles, kDt);
        }
    };
    SUBCASE("A crate stack settles on the floor") {
        Registry registry;
        CollisionWorld2D world;
        const Entity low = makeCollider(registry, Collider2D::box({0.5f, 0.5f}), {3.0f, 5.0f});
        const Entity high = makeCollider(registry, Collider2D::box({0.5f, 0.5f}), {3.2f, 2.0f});
        registry.add<RigidBody2D>(low);
        registry.add<RigidBody2D>(high);
        simulate(registry, world, 180);
        CHECK(registry.get<Transform>(low).position.y == doctest::Approx(7.5f).epsilon(1e-3));
        CHECK(registry.get<Transform>(high).position.y == doctest::Approx(6.5f).epsilon(1e-2));
        CHECK(registry.get<RigidBody2D>(low).grounded);
        CHECK(registry.get<RigidBody2D>(high).grounded);
        CHECK(glm::length(registry.get<RigidBody2D>(high).velocity) < 0.05f);
    }
    SUBCASE("A bouncing ball loses height each bounce and never sinks into the floor") {
        Registry registry;
        CollisionWorld2D world;
        const Entity ball = makeCollider(registry, Collider2D::circle(0.5f), {10.0f, 1.0f});
        registry.add<RigidBody2D>(ball).restitution = 0.6f;
        float lowest = 0.0f;
        std::vector<float> peaks;
        float previousVy = 0.0f;
        for (int i = 0; i < 400; ++i) {
            simulate(registry, world, 1);
            const RigidBody2D& b = registry.get<RigidBody2D>(ball);
            const float y = registry.get<Transform>(ball).position.y;
            lowest = std::max(lowest, y);
            if (previousVy < 0.0f && b.velocity.y >= 0.0f) peaks.push_back(y);
            previousVy = b.velocity.y;
        }
        CHECK(lowest <= 7.5f + 1e-3f);
        REQUIRE(peaks.size() >= 2);
        CHECK(peaks[1] > peaks[0]); // y down: later peaks are lower
        CHECK(registry.get<Transform>(ball).position.y == doctest::Approx(7.5f).epsilon(1e-3));
    }
    SUBCASE("Head-on elastic collision of equal balls swaps velocities") {
        Registry registry;
        CollisionWorld2D world;
        const Entity a = makeCollider(registry, Collider2D::circle(0.5f), {5.0f, 7.5f});
        const Entity b = makeCollider(registry, Collider2D::circle(0.5f), {6.05f, 7.5f});
        RigidBody2D& ba = registry.add<RigidBody2D>(a);
        ba.velocity = {4.0f, 0.0f};
        ba.restitution = 1.0f;
        ba.friction = 0.0f;
        RigidBody2D& bb = registry.add<RigidBody2D>(b);
        bb.restitution = 1.0f;
        bb.friction = 0.0f;
        simulate(registry, world, 10);
        CHECK(registry.get<RigidBody2D>(a).velocity.x == doctest::Approx(0.0f).epsilon(1e-3));
        CHECK(registry.get<RigidBody2D>(b).velocity.x == doctest::Approx(4.0f).epsilon(1e-3));
    }
    SUBCASE("Deterministic") {
        auto run = [&]() {
            Registry registry;
            CollisionWorld2D world;
            for (int i = 0; i < 12; ++i) {
                const Entity e =
                    makeCollider(registry, i % 2 ? Collider2D::circle(0.4f) : Collider2D::box({0.4f, 0.4f}),
                                 {2.0f + float(i % 6) * 0.7f, 1.0f + float(i / 6) * 1.1f});
                registry.add<RigidBody2D>(e).velocity = {float(i % 3) - 1.0f, 0.0f};
            }
            simulate(registry, world, 240);
            std::vector<glm::vec3> out;
            registry.each<Transform, RigidBody2D>(
                [&](Entity, const Transform& t, const RigidBody2D&) { out.push_back(t.position); });
            return out;
        };
        const auto first = run();
        CHECK(first == run());
        for (const glm::vec3& p : first) CHECK(p.y <= 8.0f);
    }
}
