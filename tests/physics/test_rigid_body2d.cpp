#include <doctest/doctest.h>

#include <mge/core/Random.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/physics/PhysicsWorld2D.h>

#include <algorithm>
#include <cmath>
#include <vector>

// 2D bodies that rotate, their contacts, joints and sleep (#510). y goes down.

using namespace mge;

namespace {

    constexpr float kDt = 1.0f / 60.0f;
    constexpr float kPi = 3.14159265f;
    constexpr float kGravity = 10.0f;

    glm::quat turned(float angle) {
        return glm::angleAxis(angle, glm::vec3(0.0f, 0.0f, 1.0f));
    }

    struct Scene {
        Registry registry;
        CollisionWorld2D colliders;
        PhysicsWorld2D physics;
        TileCollisionMap tiles;

        // Solid ground from y = 0 down
        explicit Scene(bool ground = true) {
            physics.settings.gravity = {0.0f, kGravity};
            if (ground) {
                tiles.shape = [](const glm::ivec2& t) {
                    return t.y >= 0 ? TileShape::solid() : TileShape::empty();
                };
            }
        }

        Entity fixed(const Collider2D& collider, const glm::vec2& position, float angle = 0.0f) {
            const Entity entity = registry.create();
            registry.add<Transform>(entity).position = glm::vec3(position, 0.0f);
            registry.get<Transform>(entity).rotation = turned(angle);
            registry.add<Collider2D>(entity, collider);
            return entity;
        }
        Entity put(const Collider2D& collider, const glm::vec2& position, float angle = 0.0f,
                   float mass = 1.0f) {
            const Entity entity = fixed(collider.rotating(), position, angle);
            registry.add<RigidBody2D>(entity).mass = mass;
            return entity;
        }
        void run(int steps) {
            for (int i = 0; i < steps; ++i) {
                colliders.syncFromRegistry(registry);
                physics.step(registry, colliders, &tiles, kDt);
            }
        }
        RigidBody2D& body(Entity entity) { return registry.get<RigidBody2D>(entity); }
        glm::vec2 at(Entity entity) { return glm::vec2(registry.get<Transform>(entity).position); }
        float angle(Entity entity) {
            const glm::quat& q = registry.get<Transform>(entity).rotation;
            const float full = 2.0f * std::atan2(q.z, q.w);
            return full - 2.0f * kPi * std::floor(full / (2.0f * kPi) + 0.5f);
        }
    };

    const Collider2D kBox = Collider2D::box({0.5f, 0.5f});

} // namespace

TEST_CASE("2D bodies: a convex polygon is the hull of its points") {
    const auto square = ConvexPolygon2D::hull({{0, 0}, {1, 1}, {1, 0}, {0.5f, 0.5f}, {0, 1}, {0.5f, 0}});
    CHECK(square.valid());
    CHECK(square.count == 4);
    CHECK_FALSE(ConvexPolygon2D::hull({{0, 0}, {1, 1}, {2, 2}}).valid());
    CHECK_FALSE(ConvexPolygon2D::hull({}).valid());
    std::vector<glm::vec2> circle;
    for (int i = 0; i < 9; ++i) {
        circle.emplace_back(std::cos(float(i) * 0.69f), std::sin(float(i) * 0.69f));
    }
    CHECK_FALSE(ConvexPolygon2D::hull(circle).valid());
    circle.pop_back();
    CHECK(ConvexPolygon2D::hull(circle).count == 8);
}

TEST_CASE("2D bodies: overlaps, bounds and rays of turned shapes") {
    const Shape2D box = Shape2D::box(Rect2{{-1.0f, -0.1f}, {1.0f, 0.1f}});
    const Shape2D upright = box.turned(kPi * 0.5f);
    CHECK(upright.bounds().size().x == doctest::Approx(0.2f));
    CHECK(upright.bounds().size().y == doctest::Approx(2.0f));

    const Shape2D ball = Shape2D::circle({0.0f, 0.8f}, 0.1f);
    CHECK_FALSE(overlaps(box, ball));
    Contact2D contact;
    CHECK(overlaps(upright, ball, &contact));
    CHECK(std::abs(contact.normal.x) == doctest::Approx(1.0f));
    CHECK(contact.depth == doctest::Approx(0.2f));

    glm::vec2 normal(0.0f);
    const auto hit = raycastShape(box.turned(kPi * 0.25f), {-3.0f, 0.0f}, {1.0f, 0.0f}, 10.0f, &normal);
    REQUIRE(hit);
    CHECK(*hit == doctest::Approx(3.0f - 0.1f * std::sqrt(2.0f)));
    CHECK(normal.x == doctest::Approx(-std::sqrt(0.5f)));
    CHECK(normal.y == doctest::Approx(std::sqrt(0.5f)));

    // A triangle, whose corner points to the ray
    const Collider2D triangle = Collider2D::polygon({{-1, 0}, {1, -1}, {1, 1}});
    const auto corner = raycastShape(triangle.at({5.0f, 0.0f}), {0.0f, 0.0f}, {1.0f, 0.0f}, 10.0f);
    REQUIRE(corner);
    CHECK(*corner == doctest::Approx(4.0f));
    // Lying capsule
    const Collider2D capsule = Collider2D::capsule(0.2f, 2.0f).rotating();
    CHECK(overlaps(capsule.at({0, 0}, kPi * 0.5f), Shape2D::circle({1.0f, 0.0f}, 0.1f)));
    CHECK_FALSE(overlaps(capsule.at({0, 0}, kPi * 0.5f), Shape2D::circle({0.0f, 1.0f}, 0.1f)));
}

TEST_CASE("2D bodies: triggers, rays and offsets follow the rotation of the Transform") {
    Scene scene(false);
    Collider2D arm = Collider2D::box({1.0f, 0.1f}, true).rotating();
    arm.offset = {1.0f, 0.0f}; // From the hinge at the Transform to 2 units away
    const Entity door = scene.fixed(arm, {0.0f, 0.0f});
    const Entity ball = scene.fixed(Collider2D::circle(0.2f), {0.0f, 1.5f});
    scene.colliders.syncFromRegistry(scene.registry);
    CHECK(scene.colliders.stepTriggers().empty());
    scene.registry.get<Transform>(door).rotation = turned(kPi * 0.5f);
    scene.colliders.syncFromRegistry(scene.registry);
    REQUIRE(scene.colliders.stepTriggers().size() == 1);
    CHECK(scene.colliders.triggerEvents()[0].other == ball);
    const auto hit = scene.colliders.raycast({-5.0f, 0.5f}, {1.0f, 0.0f}, 10.0f, ~0u, true);
    REQUIRE(hit);
    CHECK(hit->entity == door);
    CHECK(hit->distance == doctest::Approx(4.9f));
}

TEST_CASE("2D bodies: a tilted box falls over and lies flat") {
    Scene scene;
    const Entity box = scene.put(kBox, {0.0f, -3.0f}, 0.4f);
    scene.run(180);
    CHECK(scene.at(box).y == doctest::Approx(-0.5f).epsilon(0.01));
    CHECK(std::abs(scene.angle(box)) < 0.005f);
    CHECK(scene.body(box).grounded);
    CHECK(scene.body(box).sleeping);
}

TEST_CASE("2D bodies: what lies on the ground has the height of its shape") {
    struct Case {
        Collider2D collider;
        float height; // Of its Transform over the ground
    };
    for (const Case& c : {Case{Collider2D::capsule(0.3f, 1.6f), 0.3f}, Case{Collider2D::circle(0.4f), 0.4f},
                          Case{Collider2D::polygon({{0.0f, -0.6f}, {0.6f, 0.4f}, {-0.6f, 0.4f}}), 0.4f},
                          Case{Collider2D::box({1.0f, 0.2f}), 0.2f}}) {
        Scene scene;
        const Entity body = scene.put(c.collider, {0.0f, -2.0f}, 0.2f);
        scene.run(400);
        CHECK(-scene.at(body).y == doctest::Approx(c.height).epsilon(0.02));
        CHECK(scene.body(body).sleeping);
    }
}

TEST_CASE("2D bodies: a tower and a pyramid of boxes stand still") {
    Scene scene;
    std::vector<Entity> boxes;
    for (int i = 0; i < 10; ++i) {
        boxes.push_back(scene.put(kBox, {0.0f, -0.5f - float(i)}));
    }
    for (int row = 0; row < 12; ++row) {
        for (int i = 0; i <= row; ++i) {
            boxes.push_back(scene.put(kBox, {20.0f + float(i) - 0.5f * float(row), -11.5f + float(row)}));
        }
    }
    std::vector<glm::vec2> start;
    for (const Entity box : boxes) {
        start.push_back(scene.at(box));
    }
    scene.run(600);
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        CHECK(glm::length(scene.at(boxes[i]) - start[i]) < 0.15f);
        CHECK(std::abs(scene.angle(boxes[i])) < 0.02f);
    }
    CHECK(scene.physics.sleepingCount() == boxes.size());
}

TEST_CASE("2D bodies: a box holds on a ramp less steep than its friction, and slides on a steeper one") {
    constexpr float kSlope = 0.4f; // tan = 0.42
    const glm::vec2 along(-std::cos(kSlope), -std::sin(kSlope));
    const glm::vec2 up(std::sin(kSlope), -std::cos(kSlope));
    for (const float friction : {0.5f, 0.2f}) {
        Scene scene(false);
        scene.fixed(Collider2D::box({20.0f, 0.5f}).rotating(), {0.0f, 0.0f}, kSlope);
        const Entity box = scene.put(kBox, up, kSlope);
        scene.body(box).friction = friction;
        scene.run(60);
        const float speed = -glm::dot(scene.body(box).velocity, along);
        if (friction > std::tan(kSlope)) {
            CHECK(std::abs(speed) < 1e-3f);
            CHECK(glm::length(scene.at(box) - up) < 0.03f);
        } else {
            CHECK(speed ==
                  doctest::Approx(kGravity * (std::sin(kSlope) - friction * std::cos(kSlope))).epsilon(0.02));
            CHECK(scene.angle(box) == doctest::Approx(kSlope).epsilon(0.02));
        }
    }
}

TEST_CASE("2D bodies: a ball rolls down 2/3 as fast as a box without friction slides") {
    constexpr float kSlope = 0.3f;
    Scene scene(false);
    scene.fixed(Collider2D::box({40.0f, 0.5f}).rotating(), {0.0f, 0.0f}, kSlope);
    const glm::vec2 up(std::sin(kSlope), -std::cos(kSlope));
    const Entity ball = scene.put(Collider2D::circle(0.5f), up);
    scene.run(90);
    const float expected = kGravity * std::sin(kSlope) * 1.5f * 2.0f / 3.0f;
    CHECK(glm::length(scene.body(ball).velocity) == doctest::Approx(expected).epsilon(0.02));
    CHECK(scene.body(ball).angularVelocity == doctest::Approx(expected / 0.5f).epsilon(0.02));
    CHECK(glm::dot(scene.at(ball), up) == doctest::Approx(1.0f).epsilon(0.01));
}

TEST_CASE("2D bodies: nothing trips on the seams between tiles") {
    for (const Collider2D& shape :
         {kBox, Collider2D::circle(0.5f),
          Collider2D::polygon({{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.7f, 0.5f}, {-0.7f, 0.5f}})}) {
        Scene scene;
        const Entity body = scene.put(shape, {0.0f, -0.5f});
        scene.body(body).friction = 0.0f;
        scene.body(body).velocity = {7.0f, 0.0f};
        for (int i = 0; i < 300; ++i) {
            scene.run(1);
            REQUIRE(std::abs(scene.at(body).y + 0.5f) < 0.02f);
        }
        CHECK(scene.body(body).velocity.x == doctest::Approx(7.0f).epsilon(0.001));
        CHECK(std::abs(scene.angle(body)) < 0.01f);
    }
}

TEST_CASE("2D bodies: a ball follows the slopes of the tiles") {
    Scene scene(false);
    // Down for ten tiles at 45 degrees and then flat
    scene.tiles.shape = [](const glm::ivec2& t) {
        const int surface = std::clamp(t.x, 0, 10);
        if (t.y == surface && t.x >= 0 && t.x < 10) {
            return TileShape::slopeDown45();
        }
        return t.y >= surface ? TileShape::solid() : TileShape::empty();
    };
    const Entity ball = scene.put(Collider2D::circle(0.4f), {0.5f, -0.1f});
    float deepest = 0.0f;
    for (int i = 0; i < 240; ++i) {
        scene.run(1);
        const glm::vec2 p = scene.at(ball);
        if (p.x > 1.0f && p.x < 9.0f) {
            deepest = std::max(deepest, 0.4f - (p.x - p.y) * std::sqrt(0.5f));
        }
    }
    CHECK(deepest < 0.02f);
    CHECK(scene.at(ball).x > 10.0f);
    CHECK(scene.at(ball).y == doctest::Approx(9.6f).epsilon(0.005));
    // As much as it fell: 10 units, 2/3 of which move it (v²/2 · 3/2 = g·h)
    CHECK(scene.body(ball).velocity.x > 5.0f);
}

TEST_CASE("2D bodies: one-way platforms let through from below and hold from above") {
    for (const bool tile : {true, false}) {
        Scene scene;
        if (tile) {
            scene.tiles.shape = [](const glm::ivec2& t) {
                return t.y >= 0                         ? TileShape::solid()
                       : t.y == -4 && std::abs(t.x) < 5 ? TileShape::oneWay()
                                                        : TileShape::empty();
            };
        } else {
            Collider2D platform = Collider2D::box({5.0f, 0.2f});
            platform.oneWay = true;
            scene.fixed(platform, {0.0f, -3.8f});
        }
        const Entity box = scene.put(Collider2D::box({0.4f, 0.4f}), {0.0f, -1.5f}, 0.3f);
        const Entity ball = scene.put(Collider2D::circle(0.3f), {2.0f, -1.5f});
        scene.body(box).velocity = scene.body(ball).velocity = {0.0f, -9.0f};
        scene.body(box).angularVelocity = 1.0f;
        scene.run(400);
        CHECK(scene.at(box).y == doctest::Approx(-4.4f).epsilon(0.01));
        CHECK(scene.at(ball).y == doctest::Approx(-4.3f).epsilon(0.01));
        CHECK(scene.body(box).sleeping);

        // With not enough speed they come back
        const Entity slow = scene.put(Collider2D::circle(0.3f), {-3.0f, -1.5f});
        scene.body(slow).velocity = {0.0f, -7.0f};
        scene.run(400);
        CHECK(scene.at(slow).y == doctest::Approx(-0.3f).epsilon(0.01));
    }
}

TEST_CASE("2D bodies: a platform that moves carries what is on it, and one that turns drops it") {
    Scene scene(false);
    const Entity platform = scene.fixed(Collider2D::box({2.0f, 0.25f}).rotating(), {0.0f, 0.0f});
    const Entity box = scene.put(kBox, {0.0f, -0.75f});
    scene.run(30);
    for (int i = 0; i < 120; ++i) {
        scene.registry.get<Transform>(platform).position.x += 2.0f * kDt;
        scene.run(1);
    }
    CHECK(scene.body(box).velocity.x == doctest::Approx(2.0f).epsilon(0.01));
    CHECK(scene.at(box).x == doctest::Approx(4.0f).epsilon(0.15));
    for (int i = 0; i < 60; ++i) {
        scene.registry.get<Transform>(platform).position.y -= 1.0f * kDt;
        scene.run(1);
    }
    CHECK(scene.at(box).y == doctest::Approx(-1.75f).epsilon(0.02));
    // A jump of the platform doesn't throw it
    scene.registry.get<Transform>(platform).position.x += 100.0f;
    scene.run(10);
    CHECK(std::abs(scene.body(box).velocity.x) < 0.1f);

    Scene seesaw(false);
    const Entity plank = seesaw.fixed(Collider2D::box({2.0f, 0.25f}).rotating(), {0.0f, 0.0f});
    const Entity load = seesaw.put(kBox, {0.0f, -0.75f});
    for (int i = 0; i < 60; ++i) {
        seesaw.registry.get<Transform>(plank).rotation = turned(float(i + 1) * kDt);
        seesaw.run(1);
    }
    CHECK(seesaw.at(load).x > 0.5f);
}

TEST_CASE("2D bodies: fast ones go neither through tiles nor through thin walls") {
    for (const float speed : {40.0f, 200.0f, 1000.0f}) {
        for (const Collider2D& shape :
             {Collider2D::circle(0.1f), Collider2D::box({0.1f, 0.1f}), Collider2D::capsule(0.05f, 0.5f)}) {
            Scene scene;
            scene.physics.settings.maxSpeed = 2000.0f;
            scene.fixed(Collider2D::box({0.05f, 500.0f}).rotating(), {5.0f, -5.0f}, 0.1f);
            const Entity across = scene.put(shape, {0.0f, -5.0f});
            const Entity down = scene.put(shape, {-5.0f, -5.0f});
            scene.body(across).velocity = {speed, 0.0f};
            scene.body(down).velocity = {0.0f, speed};
            scene.body(across).angularVelocity = scene.body(down).angularVelocity = 7.0f;
            for (int i = 0; i < 60; ++i) {
                scene.run(1);
                const glm::vec2 fromWall = scene.at(across) - glm::vec2(5.0f, -5.0f);
                REQUIRE(glm::dot(fromWall, glm::vec2(std::cos(0.1f), std::sin(0.1f))) < 0.0f);
                REQUIRE(scene.at(down).y < 0.0f);
            }
        }
    }
}

TEST_CASE("2D bodies: collisions keep the momentum, and bounces the speed they should") {
    Scene scene(false);
    scene.physics.settings.gravity = {0.0f, 0.0f};
    const Entity a = scene.put(Collider2D::circle(0.5f), {-3.0f, 0.0f}, 0.0f, 1.0f);
    const Entity b = scene.put(Collider2D::circle(0.5f), {0.0f, 0.0f}, 0.0f, 3.0f);
    scene.body(a).velocity = {4.0f, 0.0f};
    scene.body(a).restitution = scene.body(b).restitution = 1.0f;
    scene.run(90);
    CHECK(scene.body(a).velocity.x == doctest::Approx(-2.0f).epsilon(0.02));
    CHECK(scene.body(b).velocity.x == doctest::Approx(2.0f).epsilon(0.02));

    // One that hits off the center makes the other turn: the angular momentum stays too
    Scene hit(false);
    hit.physics.settings.gravity = {0.0f, 0.0f};
    const Entity bar = hit.put(Collider2D::box({0.2f, 1.0f}), {0.0f, 0.0f}, 0.0f, 2.0f);
    const Entity ball = hit.put(Collider2D::circle(0.2f), {-2.0f, 0.8f});
    hit.body(bar).friction = hit.body(ball).friction = 0.0f;
    hit.body(ball).velocity = {5.0f, 0.0f};
    hit.run(40);
    const float linear = hit.body(bar).velocity.x * 2.0f + hit.body(ball).velocity.x;
    CHECK(linear == doctest::Approx(5.0f).epsilon(0.001));
    CHECK(hit.body(bar).angularVelocity < -1.0f);
    const float inertia = 2.0f * (0.4f * 0.4f + 2.0f * 2.0f) / 12.0f;
    const glm::vec2 v = hit.body(ball).velocity;
    const glm::vec2 p = hit.at(ball);
    const glm::vec2 q = hit.at(bar);
    const glm::vec2 w = hit.body(bar).velocity;
    const float angular =
        p.x * v.y - p.y * v.x + 2.0f * (q.x * w.y - q.y * w.x) + inertia * hit.body(bar).angularVelocity;
    CHECK(angular == doctest::Approx(-4.0f).epsilon(0.02));
}

TEST_CASE("2D bodies: an impulse away from the center makes it turn") {
    Scene scene(false);
    scene.physics.settings.gravity = {0.0f, 0.0f};
    const Entity box = scene.put(Collider2D::box({0.5f, 1.0f}), {0.0f, 0.0f}, 0.0f, 3.0f);
    const auto hit = [&](Entity entity, const glm::vec2& impulse, const glm::vec2& point) {
        scene.body(entity).applyImpulse(impulse, point, scene.registry.get<Collider2D>(entity),
                                        scene.registry.get<Transform>(entity));
    };
    hit(box, {6.0f, 0.0f}, {0.0f, 1.0f});
    CHECK(scene.body(box).velocity.x == doctest::Approx(2.0f));
    CHECK(scene.body(box).angularVelocity == doctest::Approx(-6.0f / (3.0f * 5.0f / 12.0f)));
    // Around its center of mass, also when that isn't where the Transform is
    Collider2D off = Collider2D::circle(0.5f);
    off.offset = {1.0f, 0.0f};
    const Entity eccentric = scene.put(off, {10.0f, 0.0f});
    hit(eccentric, {0.0f, 1.0f}, {11.0f, 0.0f}); // Right at the center: it doesn't turn
    CHECK(scene.body(eccentric).angularVelocity == 0.0f);
    CHECK(scene.body(eccentric).velocity.y == doctest::Approx(1.0f));
    scene.body(eccentric).velocity.y = 0.0f;
    scene.body(eccentric).angularVelocity = 2.0f;
    scene.run(60);
    CHECK(scene.at(eccentric).x == doctest::Approx(11.0f - std::cos(2.0f)).epsilon(0.001));
    CHECK(scene.at(eccentric).y == doctest::Approx(-std::sin(2.0f)).epsilon(0.001));
    CHECK(scene.angle(eccentric) == doctest::Approx(2.0f).epsilon(0.001));
}

TEST_CASE("2D bodies: straight ones and layers in the same world") {
    Scene scene;
    const Entity ball = scene.put(Collider2D::circle(0.5f), {0.0f, -0.5f});
    const Entity crate = scene.fixed(kBox, {0.1f, -2.0f}); // Doesn't rotate
    scene.registry.add<RigidBody2D>(crate).friction = 0.0f;
    const Entity ghost = scene.put(kBox, {8.0f, -3.0f});
    scene.registry.get<Collider2D>(ghost).mask = 2u; // Only the tiles stop it
    const Entity under = scene.put(kBox, {8.0f, -0.5f});
    scene.run(300);
    CHECK(scene.angle(crate) == 0.0f);
    CHECK(scene.at(crate).y == doctest::Approx(-1.5f).epsilon(0.01)); // Nothing tilts it off the ball
    CHECK(scene.at(ball).y == doctest::Approx(-0.5f).epsilon(0.01));
    CHECK(scene.at(ghost).y == doctest::Approx(-0.5f).epsilon(0.02));
    CHECK(scene.at(under).x == doctest::Approx(8.0f).epsilon(0.001));
}

TEST_CASE("2D bodies: a pendulum swings with the period of the formula and keeps its length") {
    Scene scene(false);
    scene.physics.settings.sleepVelocity = 0.0f;
    constexpr float kLength = 2.0f;
    constexpr float kStart = 0.2f;
    const Entity ball =
        scene.put(Collider2D::circle(0.1f), {kLength * std::sin(kStart), kLength * std::cos(kStart)});
    RevoluteJoint2DDesc pivot;
    const JointId joint = scene.physics.addRevoluteJoint(scene.registry, ball, kNullEntity, pivot);
    int crossings = 0;
    float first = 0.0f;
    float last = 0.0f;
    float highest = 0.0f;
    for (int i = 1; i <= 1800; ++i) {
        const float before = scene.at(ball).x;
        scene.run(1);
        const float after = scene.at(ball).x;
        if ((before > 0.0f) != (after > 0.0f)) {
            last = (float(i) - after / (after - before)) * kDt;
            first = crossings++ == 0 ? last : first;
        }
        highest = i > 1500 ? std::max(highest, std::abs(after)) : highest;
        REQUIRE(glm::length(scene.at(ball)) == doctest::Approx(kLength).epsilon(0.005));
    }
    // With the terms for the size of the ball and the width of the swing
    const float period = 2.0f * kPi * std::sqrt(kLength / kGravity * (1.0f + 0.005f / 4.0f)) *
                         (1.0f + kStart * kStart / 16.0f);
    CHECK(2.0f * (last - first) / float(crossings - 1) == doctest::Approx(period).epsilon(0.005));
    CHECK(highest > 0.85f * kLength * std::sin(kStart));
    CHECK(scene.physics.jointAngle(joint) == doctest::Approx(scene.angle(ball)).epsilon(0.01));
}

TEST_CASE("2D joints: limits, motor and what they do to sleep") {
    Scene scene(false);
    RevoluteJoint2DDesc hinge;
    hinge.minAngle = -0.5f;
    hinge.maxAngle = 1.0f;
    const Entity door = scene.put(Collider2D::box({1.0f, 0.1f}), {1.0f, 0.0f});
    const JointId joint = scene.physics.addRevoluteJoint(scene.registry, door, kNullEntity, hinge);
    scene.run(300);
    CHECK(scene.physics.jointAngle(joint) == doctest::Approx(1.0f).epsilon(0.01)); // It hangs from the limit
    CHECK(scene.body(door).sleeping);
    CHECK_FALSE(scene.body(door).grounded);

    scene.physics.setMotor(joint, true, -2.0f);
    scene.run(30);
    CHECK(scene.physics.jointAngle(joint) == doctest::Approx(0.0f).epsilon(0.05));
    CHECK(scene.body(door).angularVelocity == doctest::Approx(-2.0f).epsilon(0.02));
    scene.run(300);
    CHECK(scene.physics.jointAngle(joint) == doctest::Approx(-0.5f).epsilon(0.02));
    CHECK(scene.body(door).sleeping); // Stalled against the other one

    scene.physics.removeJoint(joint);
    CHECK_FALSE(scene.physics.contains(joint));
    scene.run(30);
    CHECK(scene.at(door).y > 0.5f);

    // Without a limit it goes on turning, and is never asleep
    Scene wheel(false);
    const Entity disk = wheel.put(Collider2D::circle(0.5f), {0.0f, 0.0f});
    RevoluteJoint2DDesc axle;
    axle.motor = true;
    axle.motorSpeed = 0.02f;
    wheel.physics.addRevoluteJoint(wheel.registry, disk, kNullEntity, axle);
    wheel.run(600);
    CHECK_FALSE(wheel.body(disk).sleeping);
    CHECK(wheel.angle(disk) == doctest::Approx(0.2f).epsilon(0.02));
}

TEST_CASE("2D joints: a car with motors on its wheels drives over bumps") {
    Scene scene;
    scene.fixed(Collider2D::box({0.4f, 0.4f}).rotating(), {8.0f, 0.2f}, kPi * 0.25f);
    const Entity car = scene.put(Collider2D::box({1.0f, 0.25f}), {0.0f, -0.9f}, 0.0f, 4.0f);
    for (const float x : {-0.8f, 0.8f}) {
        const Entity wheel = scene.put(Collider2D::circle(0.4f), {x, -0.4f});
        scene.body(wheel).friction = 1.0f;
        RevoluteJoint2DDesc axle;
        axle.anchor = {x, -0.4f};
        axle.motor = true;
        axle.motorSpeed = 10.0f;
        axle.maxMotorTorque = 20.0f;
        scene.physics.addRevoluteJoint(scene.registry, wheel, car, axle);
    }
    scene.run(300);
    CHECK(scene.at(car).x > 12.0f);
    CHECK(scene.at(car).y == doctest::Approx(-0.9f).epsilon(0.05));
    CHECK(scene.body(car).velocity.x == doctest::Approx(4.0f).epsilon(0.05));
}

TEST_CASE("2D joints: a rod, a rope and a spring") {
    Scene scene(false);
    DistanceJoint2DDesc desc;
    const auto hang = [&](float x) {
        const Entity ball = scene.put(Collider2D::circle(0.2f), {x, 1.0f});
        desc.anchorA = {x, 1.0f};
        desc.anchorB = {x, 0.0f};
        scene.physics.addDistanceJoint(scene.registry, ball, kNullEntity, desc);
        return ball;
    };
    const Entity rod = hang(0.0f);
    desc.minDistance = 0.0f;
    desc.maxDistance = 3.0f;
    const Entity rope = hang(5.0f);
    desc.minDistance = desc.maxDistance = -1.0f;
    desc.frequency = 1.0f;
    desc.damping = 0.7f;
    const Entity spring = hang(10.0f);
    scene.run(20);
    CHECK(scene.at(rope).y == doctest::Approx(1.0f + 0.5f * kGravity / 9.0f).epsilon(0.03)); // Free fall
    scene.run(600);
    CHECK(scene.at(rod).y == doctest::Approx(1.0f).epsilon(0.005));
    CHECK(scene.at(rope).y == doctest::Approx(3.0f).epsilon(0.005));
    CHECK(scene.at(spring).y == doctest::Approx(1.0f + kGravity / (4.0f * kPi * kPi)).epsilon(0.01));
    CHECK(scene.physics.sleepingCount() == 3);
}

TEST_CASE("2D joints: a weld holds a beam, and breaks if it is told to") {
    Scene scene(false);
    const Entity wall = scene.fixed(Collider2D::box({0.5f, 2.0f}), {0.0f, 0.0f});
    const Entity beam = scene.put(Collider2D::box({1.0f, 0.1f}), {1.5f, 0.0f});
    WeldJoint2DDesc weld;
    weld.breakForce = 30.0f;
    const JointId joint = scene.physics.addWeldJoint(scene.registry, beam, wall, weld);
    scene.run(200);
    CHECK(glm::length(scene.at(beam) - glm::vec2(1.5f, 0.0f)) < 0.01f);
    CHECK(std::abs(scene.angle(beam)) < 0.01f);
    CHECK(scene.physics.contains(joint));

    const Entity load = scene.put(kBox, {2.0f, -2.0f}, 0.0f, 10.0f);
    bool broke = false;
    for (int i = 0; i < 120; ++i) {
        scene.run(1);
        const auto& broken = scene.physics.brokenJoints();
        broke = broke || (broken.size() == 1 && broken[0] == joint);
    }
    CHECK(broke);
    CHECK(scene.physics.jointCount() == 0);
    CHECK(scene.at(beam).y > 1.0f);
    CHECK(scene.at(load).y > 0.0f);
}

TEST_CASE("2D joints: a chain with a heavy load stays together") {
    Scene scene(false);
    Entity previous = kNullEntity;
    std::vector<Entity> links;
    RevoluteJoint2DDesc pin;
    for (int i = 0; i < 12; ++i) {
        pin.anchor = {0.5f * float(i), 0.0f};
        links.push_back(
            scene.put(Collider2D::capsule(0.08f, 0.5f), pin.anchor + glm::vec2(0.25f, 0.0f), kPi * 0.5f));
        scene.physics.addRevoluteJoint(scene.registry, links.back(), previous, pin);
        previous = links.back();
    }
    pin.anchor = {6.0f, 0.0f};
    const Entity load = scene.put(Collider2D::circle(0.5f), pin.anchor, 0.0f, 10.0f);
    scene.physics.addRevoluteJoint(scene.registry, load, previous, pin);
    for (int i = 0; i < 600; ++i) {
        scene.run(1);
        REQUIRE(glm::length(scene.at(load)) < 6.25f);
    }
    // One of them goes: what hung from it falls
    scene.registry.destroy(links[5]);
    scene.run(120);
    CHECK(scene.physics.jointCount() == 11);
    CHECK(glm::length(scene.at(load)) > 10.0f);
}

TEST_CASE("2D joints: need two different solid colliders") {
    Scene scene(false);
    const Entity body = scene.put(kBox, {0.0f, 0.0f});
    const Entity trigger = scene.fixed(Collider2D::circle(1.0f, true), {0.0f, 0.0f});
    const Entity bare = scene.registry.create();
    CHECK_FALSE(scene.physics.addWeldJoint(scene.registry, body, body).valid());
    CHECK_FALSE(scene.physics.addWeldJoint(scene.registry, body, trigger).valid());
    CHECK_FALSE(scene.physics.addWeldJoint(scene.registry, bare, body).valid());
    CHECK_FALSE(scene.physics.addWeldJoint(scene.registry, kNullEntity, body).valid());
    CHECK(scene.physics.jointCount() == 0);
    // Joined ones don't collide, unless they are told to
    const Entity other = scene.put(kBox, {0.5f, 0.0f});
    RevoluteJoint2DDesc pin;
    scene.physics.settings.gravity = {0.0f, 0.0f};
    const JointId joint = scene.physics.addRevoluteJoint(scene.registry, body, other, pin);
    scene.run(60);
    CHECK(glm::length(scene.at(other) - scene.at(body)) == doctest::Approx(0.5f).epsilon(0.01));
    scene.physics.removeJoint(joint);
    scene.run(120);
    CHECK(glm::length(scene.at(other) - scene.at(body)) > 0.95f);
}

TEST_CASE("2D joints: a door stops at both limits, and a weak motor doesn't lift it") {
    Scene scene(false);
    const auto hang = [&](float x, RevoluteJoint2DDesc desc) {
        const Entity bar = scene.put(Collider2D::box({0.5f, 0.05f}), {x + 0.5f, 0.0f});
        desc.anchor = {x, 0.0f};
        return std::pair(bar, scene.physics.addRevoluteJoint(scene.registry, bar, kNullEntity, desc));
    };
    RevoluteJoint2DDesc desc;
    desc.maxAngle = 0.4f; // Gravity turns it to positive angles
    const auto [low, lowJoint] = hang(0.0f, desc);
    desc.minAngle = -0.3f;
    const auto [high, highJoint] = hang(3.0f, desc);
    scene.body(high).gravityScale = -1.0f;
    desc = {};
    desc.motor = true;
    desc.motorSpeed = -1.0f;
    desc.maxMotorTorque = 0.5f * kGravity * 1.1f; // Just enough for 1 kg at half a unit
    const auto [lifted, strong] = hang(6.0f, desc);
    desc.maxMotorTorque = 0.5f * kGravity * 0.9f;
    const auto [falling, weak] = hang(9.0f, desc);
    scene.run(60);
    CHECK(scene.physics.jointAngle(lowJoint) == doctest::Approx(0.4f).epsilon(0.02));
    CHECK(scene.physics.jointAngle(highJoint) == doctest::Approx(-0.3f).epsilon(0.02));
    CHECK(scene.body(lifted).angularVelocity == doctest::Approx(-1.0f).epsilon(0.05));
    CHECK(scene.physics.jointAngle(weak) > 0.1f);
    CHECK(scene.at(lifted).y < -0.3f);
    CHECK(scene.at(falling).y > 0.05f);
    // Without its motor it falls from the first step
    scene.physics.setMotor(strong, false, 0.0f);
    const float speed = scene.body(lifted).angularVelocity;
    const float lever = 0.5f * std::cos(scene.physics.jointAngle(strong));
    scene.run(1);
    const float pull = lever * kGravity / (1.0f / 3.0f); // Of a rod held by its end
    CHECK(scene.body(lifted).angularVelocity - speed == doctest::Approx(pull * kDt).epsilon(0.05));
}

TEST_CASE("2D joints: limits work also around half a turn") {
    Scene scene(false);
    scene.physics.settings.gravity = {0.0f, 0.0f};
    const Entity disk = scene.put(Collider2D::circle(0.5f), {0.0f, 0.0f});
    RevoluteJoint2DDesc desc;
    desc.minAngle = 0.0f;
    desc.maxAngle = 1.5f * kPi;
    desc.motor = true;
    desc.motorSpeed = 4.0f;
    const JointId joint = scene.physics.addRevoluteJoint(scene.registry, disk, kNullEntity, desc);
    scene.run(200);
    CHECK(std::abs(scene.angle(disk) + 0.5f * kPi) < 0.02f); // 3/4 of a turn
    scene.physics.setMotor(joint, true, -4.0f);
    scene.run(200);
    CHECK(std::abs(scene.angle(disk)) < 0.02f);
}

TEST_CASE("2D joints: a strut holds from below, and a spring only acts out of its limits") {
    Scene scene(false);
    const Entity ball = scene.put(Collider2D::circle(0.2f), {0.0f, -2.0f});
    DistanceJoint2DDesc desc;
    desc.anchorA = {0.0f, -2.0f};
    desc.minDistance = 1.0f;
    desc.maxDistance = 3.0f;
    scene.physics.addDistanceJoint(scene.registry, ball, kNullEntity, desc);
    const Entity soft = scene.put(Collider2D::circle(0.2f), {5.0f, -2.0f});
    desc.anchorA = {5.0f, -2.0f};
    desc.anchorB = {5.0f, 0.0f};
    desc.frequency = 1.0f;
    desc.damping = 0.7f;
    scene.physics.addDistanceJoint(scene.registry, soft, kNullEntity, desc);
    scene.run(20);
    CHECK(scene.at(ball).y == doctest::Approx(-2.0f + 0.5f * kGravity / 9.0f).epsilon(0.03)); // Falls
    CHECK(scene.at(soft).y == doctest::Approx(scene.at(ball).y).epsilon(0.001));
    scene.run(400);
    CHECK(scene.at(ball).y == doctest::Approx(-1.0f).epsilon(0.01));
    CHECK(scene.at(soft).y == doctest::Approx(-1.0f + kGravity / (4.0f * kPi * kPi)).epsilon(0.02));
}

TEST_CASE("2D joints: joined bodies collide if they are told to, and what broke is told once") {
    Scene scene(false);
    scene.physics.settings.gravity = {0.0f, 0.0f};
    for (const bool collide : {false, true}) {
        const float x = collide ? 10.0f : 0.0f;
        const Entity a = scene.put(kBox, {x, 0.0f});
        const Entity b = scene.put(kBox, {x + 1.5f, 0.0f});
        scene.body(b).velocity.x = -2.0f;
        DistanceJoint2DDesc rope;
        rope.minDistance = 0.0f;
        rope.maxDistance = 5.0f;
        rope.collideConnected = collide;
        scene.physics.addDistanceJoint(scene.registry, a, b, rope);
        scene.run(60);
        CHECK((scene.at(b).x < scene.at(a).x) == !collide);
    }
    WeldJoint2DDesc weld;
    weld.breakForce = 5.0f;
    const Entity body = scene.put(kBox, {20.0f, 0.0f});
    scene.physics.addWeldJoint(scene.registry, body, kNullEntity, weld);
    scene.body(body).velocity.x = 5.0f;
    scene.run(1);
    CHECK(scene.physics.brokenJoints().size() == 1);
    scene.run(1);
    CHECK(scene.physics.brokenJoints().empty());
}

TEST_CASE("2D bodies: who is on something knows it, and only bounces if it is bouncy") {
    Scene scene;
    const Entity top = scene.put(kBox, {0.0f, -1.5f}); // Before the one below, and after it
    const Entity bottom = scene.put(kBox, {0.0f, -0.5f});
    const Entity second = scene.put(kBox, {5.0f, -0.5f});
    const Entity higher = scene.put(kBox, {5.0f, -1.5f});
    const Entity thrown = scene.put(Collider2D::circle(0.5f), {10.0f, -0.6f});
    scene.body(thrown).velocity.y = 8.0f;
    scene.run(10);
    CHECK(std::abs(scene.body(thrown).velocity.y) < 0.05f);
    for (const Entity entity : {top, bottom, second, higher, thrown}) {
        CHECK(scene.body(entity).grounded);
    }
}

TEST_CASE("2D bodies: contacts need both masks, and a spin fades with its damping") {
    Scene scene(false);
    scene.physics.settings.gravity = {0.0f, 0.0f};
    Collider2D ghost = Collider2D::circle(0.5f);
    ghost.mask = 2u; // Not the layer of the others
    const Entity first = scene.put(ghost, {0.0f, 0.0f});
    const Entity second = scene.put(Collider2D::circle(0.5f), {2.0f, 0.0f});
    const Entity third = scene.put(ghost, {4.0f, 0.0f});
    scene.body(first).velocity.x = 3.0f;
    scene.body(third).velocity.x = -3.0f;
    const Entity top = scene.put(kBox, {0.0f, 9.0f});
    scene.body(top).angularVelocity = 2.0f;
    scene.body(top).angularDamping = 1.0f;
    scene.run(60);
    CHECK(scene.at(first).x == doctest::Approx(3.0f));
    CHECK(scene.at(second).x == 2.0f);
    CHECK(scene.at(third).x == doctest::Approx(1.0f));
    CHECK(scene.body(top).angularVelocity == doctest::Approx(2.0f * std::exp(-1.0f)).epsilon(0.01));
}

TEST_CASE("2D bodies: turn around their center of mass, which may not be at the Transform") {
    Scene scene(false);
    scene.physics.settings.gravity = {0.0f, 0.0f};
    // Its centroid is at (1, 1)
    const Entity wedge = scene.put(Collider2D::polygon({{0, 0}, {3, 0}, {0, 3}}), {0.0f, 0.0f});
    scene.body(wedge).angularVelocity = 2.0f;
    for (int i = 0; i < 60; ++i) {
        scene.run(1);
        const float c = std::cos(scene.angle(wedge));
        const float s = std::sin(scene.angle(wedge));
        CHECK(glm::length(scene.at(wedge) + glm::vec2(c - s, s + c) - glm::vec2(1.0f)) < 1e-3f);
    }
    CHECK(scene.angle(wedge) == doctest::Approx(2.0f).epsilon(0.001));

    // Inertia of a capsule as that of the many slices it is made of
    const float radius = 0.4f;
    const float half = 0.6f; // Of its straight part
    double mass = 0.0;
    double inertia = 0.0;
    for (int i = 0; i < 20000; ++i) {
        const double y = -1.0 + (i + 0.5) / 10000.0;
        const double beyond = std::max(std::abs(y) - double(half), 0.0);
        const double width = 2.0 * std::sqrt(double(radius) * radius - beyond * beyond);
        mass += width;
        inertia += width * (y * y + width * width / 12.0);
    }
    const Entity capsule = scene.put(Collider2D::capsule(radius, 2.0f * (half + radius)), {9.0f, 0.0f});
    scene.body(capsule).applyImpulse({1.0f, 0.0f}, {9.0f, 1.0f}, scene.registry.get<Collider2D>(capsule),
                                     scene.registry.get<Transform>(capsule));
    CHECK(scene.body(capsule).angularVelocity == doctest::Approx(-mass / inertia).epsilon(0.001));

    // And a ray that hits its round end
    glm::vec2 normal(0.0f);
    const auto hit = raycastShape(Collider2D::capsule(radius, 2.0f).rotating().at({0, 0}, kPi * 0.5f),
                                  {-5.0f, 0.0f}, {1.0f, 0.0f}, 9.0f, &normal);
    REQUIRE(hit);
    CHECK(*hit == doctest::Approx(4.0f));
    CHECK(normal.x == doctest::Approx(-1.0f));
}

TEST_CASE("2D bodies: one-way platforms and ladders, for those that are fast or squeezed into them") {
    Scene scene(false);
    scene.tiles.shape = [](const glm::ivec2& t) {
        return t.y != 0   ? TileShape::empty()
               : t.x < 10 ? TileShape::oneWay()
               : t.x < 20 ? TileShape::ladder()
                          : TileShape::solid();
    };
    const Entity fast = scene.put(Collider2D::circle(0.2f), {0.5f, 2.0f});
    scene.body(fast).velocity.y = -50.0f;
    scene.run(3);
    CHECK(scene.at(fast).y < -0.2f);

    const Entity climber = scene.put(kBox, {15.0f, -0.6f});
    // Weights that push the one below into the platform more than what lets it through
    Collider2D plate = Collider2D::box({1.0f, 0.2f});
    plate.oneWay = true;
    scene.fixed(plate, {30.0f, -3.8f});
    std::vector<Entity> bases;
    for (const glm::vec2 floor : {glm::vec2(5.0f, 0.0f), glm::vec2(30.0f, -4.0f)}) {
        bases.push_back(scene.put(Collider2D::circle(0.1f), floor - glm::vec2(0.0f, 0.1f)));
        scene.registry.get<Collider2D>(bases.back()).rotates = false;
        scene.run(1);
        scene.registry.get<Transform>(bases.back()).position.y += 0.08f;
    }
    scene.run(120);
    CHECK(scene.at(climber).y == doctest::Approx(-0.5f).epsilon(0.01));
    CHECK(scene.at(bases[0]).y == doctest::Approx(-0.1f).epsilon(0.05));
    CHECK(scene.at(bases[1]).y == doctest::Approx(-4.1f).epsilon(0.01));
}

TEST_CASE("2D bodies: a turning platform takes along what is on it, and one that jumps leaves it") {
    Scene scene(false);
    const Entity wheel = scene.fixed(Collider2D::circle(2.0f).rotating(), {0.0f, 0.0f});
    const Entity box = scene.put(Collider2D::box({0.2f, 0.1f}), {0.0f, -2.1f});
    const Entity jumper = scene.fixed(kBox, {10.0f, 0.0f});
    const Entity left = scene.put(kBox, {10.0f, -1.0f});
    scene.run(30);
    for (int i = 0; i < 20; ++i) {
        scene.registry.get<Transform>(wheel).rotation = turned(0.01f * float(i + 1)); // 0.6 rad/s
        scene.run(1);
    }
    CHECK(scene.body(box).velocity.x == doctest::Approx(1.2f).epsilon(0.1));
    scene.registry.get<Transform>(jumper).position.y = -30.0f; // Through it, without touching it
    scene.run(1);
    CHECK(scene.body(left).velocity.y == doctest::Approx(kGravity * kDt).epsilon(0.05));
    CHECK(scene.at(left).y > -1.1f);
}

TEST_CASE("2D bodies: only what rests on something still falls asleep") {
    Scene scene(false);
    const Entity floating = scene.put(kBox, {0.0f, -10.0f});
    scene.body(floating).gravityScale = 0.0f;
    // Slower than what counts as still, but it goes on
    const Entity lift = scene.fixed(Collider2D::box({1.0f, 0.1f}), {10.0f, 0.0f});
    const Entity carried = scene.put(kBox, {10.0f, -0.6f});
    const Entity floor = scene.fixed(Collider2D::box({50.0f, 0.5f}), {60.0f, 5.5f});
    const Entity ball = scene.put(Collider2D::circle(0.5f), {40.0f, 4.5f});
    scene.body(ball).velocity.x = 0.8f;
    scene.body(ball).angularVelocity = 1.6f;
    for (int i = 0; i < 1200; ++i) {
        scene.registry.get<Transform>(lift).position.y += 0.02f * kDt;
        scene.run(1);
    }
    CHECK_FALSE(scene.body(floating).sleeping);
    CHECK(scene.at(carried).y == doctest::Approx(-0.2f).epsilon(0.05));
    CHECK(scene.body(ball).sleeping); // It would never stop by itself
    CHECK(scene.at(ball).x > 41.0f);
    // What turns under it wakes it up
    scene.registry.get<Transform>(floor).rotation = turned(0.05f);
    scene.registry.get<Collider2D>(floor).rotates = true;
    scene.run(2);
    CHECK_FALSE(scene.body(ball).sleeping);
}

TEST_CASE("2D bodies: sleeping ones wake up when something changes") {
    Scene scene;
    const Entity shelf = scene.fixed(Collider2D::box({2.0f, 0.2f}).rotating(), {0.0f, -4.0f});
    const Entity low = scene.put(kBox, {0.0f, -4.7f});
    const Entity high = scene.put(kBox, {0.0f, -5.7f});
    const Entity far = scene.put(kBox, {50.0f, -0.5f});
    const auto settle = [&] {
        scene.run(200);
        REQUIRE(scene.physics.sleepingCount() == 3);
    };
    settle();
    const glm::vec2 before = scene.at(high);
    scene.run(100);
    CHECK(scene.at(high) == before);

    SUBCASE("a push") {
        scene.body(high).velocity.x = 0.5f;
        scene.run(1);
        CHECK_FALSE(scene.body(low).sleeping);
        CHECK(scene.body(far).sleeping);
    }
    SUBCASE("moving it") {
        scene.registry.get<Transform>(low).position.x += 0.1f;
        scene.run(1);
        CHECK_FALSE(scene.body(high).sleeping);
    }
    SUBCASE("moving what holds it") {
        scene.registry.get<Transform>(shelf).position.x += 0.01f;
        scene.run(1);
        CHECK_FALSE(scene.body(high).sleeping);
        CHECK(scene.body(far).sleeping);
    }
    SUBCASE("removing what holds it") {
        scene.registry.destroy(shelf);
        scene.run(120);
        CHECK(scene.at(low).y > -1.0f);
    }
    SUBCASE("removing one") {
        scene.registry.destroy(low);
        scene.run(120);
        CHECK(scene.at(high).y == doctest::Approx(-4.7f).epsilon(0.01));
    }
    SUBCASE("a hit") {
        const Entity ball = scene.put(Collider2D::circle(0.3f), {-5.0f, -4.7f});
        scene.body(ball).velocity = {20.0f, 0.0f};
        scene.run(30);
        CHECK(scene.at(low).x > 0.1f);
        CHECK(scene.body(far).sleeping);
    }
    SUBCASE("the tiles below") {
        scene.tiles.shape = [](const glm::ivec2& t) {
            return t.y >= 5 ? TileShape::solid() : TileShape::empty();
        };
        scene.run(200);
        CHECK(scene.at(far).y == doctest::Approx(4.5f).epsilon(0.01));
    }
    SUBCASE("gravity") {
        scene.physics.settings.gravity = {0.0f, -kGravity};
        scene.run(30);
        CHECK(scene.at(far).y < -1.0f);
    }
    SUBCASE("wake()") {
        scene.body(far).gravityScale = -1.0f;
        scene.body(far).wake();
        scene.run(30);
        CHECK(scene.at(far).y < -1.0f);
    }
    SUBCASE("canSleep") {
        scene.body(low).canSleep = false;
        scene.run(200);
        CHECK(scene.physics.sleepingCount() == 1);
    }
    SUBCASE("never") {
        scene.physics.settings.sleepVelocity = 0.0f;
        scene.run(200);
        CHECK(scene.physics.sleepingCount() == 0);
        CHECK(glm::length(scene.at(high) - before) < 0.01f);
    }
}

TEST_CASE("2D bodies: the same world gives the same result, also in a copy") {
    const auto fill = [](Scene& scene) {
        Pcg32 random(7, 1);
        std::vector<Entity> bodies;
        const auto between = [&](float low, float high) { return low + (high - low) * random.nextFloat01(); };
        for (int i = 0; i < 80; ++i) {
            const float size = between(0.2f, 0.6f);
            const Collider2D shape = i % 4 == 0   ? Collider2D::circle(size)
                                     : i % 4 == 1 ? Collider2D::capsule(size * 0.5f, size * 3.0f)
                                     : i % 4 == 2
                                         ? Collider2D::polygon({{0, -size}, {size, size}, {-size, size}})
                                         : Collider2D::box({size, size * 0.6f});
            bodies.push_back(
                scene.put(shape, {between(-4.0f, 4.0f), between(-20.0f, -1.0f)}, between(-3.0f, 3.0f)));
        }
        return bodies;
    };
    Scene first;
    Scene second;
    const auto a = fill(first);
    const auto b = fill(second);
    first.run(100);
    second.run(50);
    PhysicsWorld2D copy = second.physics;
    second.physics = copy;
    second.run(50);
    for (std::size_t i = 0; i < a.size(); ++i) {
        REQUIRE(first.at(a[i]) == second.at(b[i]));
        REQUIRE(first.angle(a[i]) == second.angle(b[i]));
    }
    first.run(1500);
    for (const Entity body : a) {
        CHECK(first.at(body).y < 0.0f);
    }
    CHECK(first.physics.sleepingCount() > 70);
}

TEST_CASE("2D bodies: a world in pixels works like one in units") {
    constexpr float kScale = 32.0f;
    Scene scene;
    scene.tiles.tileSize = glm::vec2(kScale);
    scene.physics.settings.gravity *= kScale;
    scene.physics.settings.maxSpeed *= kScale;
    scene.physics.settings.restingSpeed *= kScale;
    scene.physics.settings.unit = kScale;
    std::vector<Entity> boxes;
    for (int i = 0; i < 6; ++i) {
        boxes.push_back(
            scene.put(Collider2D::box({16.0f, 16.0f}), {0.0f, kScale * (-0.6f - 1.1f * float(i))}, 0.02f));
    }
    scene.run(400);
    CHECK(scene.physics.sleepingCount() == boxes.size());
    CHECK(scene.at(boxes.back()).y == doctest::Approx(-5.5f * kScale).epsilon(0.02));
}
