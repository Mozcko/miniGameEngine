#include <doctest/doctest.h>

#include <mge/core/Random.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/physics/MeshCollider.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/RigidBody.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

// Rotating bodies at rest fall asleep in islands (#508)

using namespace mge;

namespace {

    constexpr float kDt = 1.0f / 60.0f;

    struct Scene {
        Registry registry;
        std::set<std::tuple<int, int, int>> holes; // In the ground, which is y < 0
        PhysicsWorld physics{
            {}, [this](const glm::ivec3& p) { return p.y < 0 && holes.count({p.x, p.y, p.z}) == 0; }};

        Entity put(const RigidBody& body, const glm::vec3& position) {
            const Entity entity = registry.create();
            registry.add<Transform>(entity, position);
            registry.add<RigidBody>(entity, body);
            return entity;
        }
        Entity crate(const glm::vec3& position) { return put(RigidBody::box(glm::vec3(0.5f)), position); }

        void run(int steps) {
            for (int i = 0; i < steps; ++i) {
                physics.step(registry, kDt);
            }
        }
        RigidBody& body(Entity entity) { return registry.get<RigidBody>(entity); }
        glm::vec3& position(Entity entity) { return registry.get<Transform>(entity).position; }
        bool sleeping(Entity entity) { return body(entity).sleeping; }
    };

    RigidBody plain(const glm::vec3& halfExtents, float mass) {
        RigidBody body;
        body.halfExtents = halfExtents;
        body.mass = mass;
        return body;
    }

} // namespace

TEST_CASE("Sleep: a body at rest falls asleep and stays exactly where it is (#508)") {
    Scene scene;
    const Entity crate = scene.crate({0.0f, 0.5f, 0.0f});
    scene.run(20);
    CHECK_FALSE(scene.sleeping(crate)); // Not before sleepDelay
    scene.run(40);
    REQUIRE(scene.sleeping(crate));
    CHECK(scene.physics.sleepingCount() == 1);
    CHECK(scene.body(crate).velocity == glm::vec3(0.0f));
    CHECK(scene.body(crate).angularVelocity == glm::vec3(0.0f));
    CHECK(scene.body(crate).grounded);

    const Transform before = scene.registry.get<Transform>(crate);
    scene.run(600);
    CHECK(scene.sleeping(crate));
    CHECK(scene.registry.get<Transform>(crate).position == before.position);
    CHECK(scene.registry.get<Transform>(crate).rotation == before.rotation);
}

TEST_CASE("Sleep: what moves, or floats, stays awake (#508)") {
    Scene scene;
    const Entity falling = scene.crate({0.0f, 200.0f, 0.0f});
    RigidBody weightless = RigidBody::sphere(0.5f);
    weightless.gravityScale = 0.0f;
    const Entity floating = scene.put(weightless, {5.0f, 5.0f, 0.0f});
    RigidBody rolling = RigidBody::sphere(0.5f);
    rolling.velocity.x = 2.0f;
    rolling.angularVelocity.z = -4.0f;
    const Entity ball = scene.put(rolling, {0.0f, 0.5f, 5.0f});
    const Entity hovering = scene.put(weightless, {9.0f, 0.505f, 0.0f}); // Near the ground, but not on it
    scene.run(90);
    CHECK_FALSE(scene.sleeping(hovering));
    CHECK_FALSE(scene.sleeping(falling));
    CHECK_FALSE(scene.sleeping(floating)); // Nothing holds it: a sleeping one wouldn't notice the gravity
    CHECK_FALSE(scene.sleeping(ball));
}

TEST_CASE("Sleep: canSleep and sleepVelocity turn it off (#508)") {
    Scene scene;
    const Entity never = scene.crate({0.0f, 0.5f, 0.0f});
    scene.body(never).canSleep = false;
    const Entity other = scene.crate({3.0f, 0.5f, 0.0f});
    scene.run(120);
    CHECK_FALSE(scene.sleeping(never));
    CHECK(scene.sleeping(other));

    scene.body(never).canSleep = true;
    scene.run(1);
    CHECK(scene.sleeping(never)); // It has been at rest all along

    scene.body(other).canSleep = false;
    scene.run(1);
    CHECK_FALSE(scene.sleeping(other));

    scene.physics.settings().sleepVelocity = 0.0f;
    scene.run(120);
    CHECK(scene.physics.sleepingCount() == 0);
    CHECK_FALSE(scene.sleeping(never));
}

TEST_CASE("Sleep: an impulse, a velocity, a new position and wake() wake a body (#508)") {
    for (int way = 0; way < 6; ++way) {
        CAPTURE(way);
        Scene scene;
        const Entity crate = scene.crate({0.0f, 0.5f, 0.0f});
        const Entity far = scene.crate({10.0f, 0.5f, 0.0f});
        scene.run(90);
        REQUIRE(scene.physics.sleepingCount() == 2);
        RigidBody& body = scene.body(crate);
        Transform& transform = scene.registry.get<Transform>(crate);
        switch (way) {
        case 0: body.applyImpulse({0.0f, 5.0f, 0.0f}); break;
        case 1: body.angularVelocity.y = 3.0f; break;
        case 2: transform.position.y += 3.0f; break;
        case 3: transform.rotation = glm::angleAxis(0.5f, glm::vec3(0.0f, 1.0f, 0.0f)); break;
        case 4:
            body.gravityScale = -1.0f;
            body.wake();
            break;
        default: scene.physics.settings().gravity = {0.0f, 10.0f, 0.0f}; break;
        }
        scene.run(5);
        CHECK_FALSE(scene.sleeping(crate));
        CHECK(scene.sleeping(far) == (way != 5)); // Gravity is everybody's
        CHECK(body.velocity + body.angularVelocity != glm::vec3(0.0f));
    }
}

TEST_CASE("Sleep: a stack is an island, and a hit wakes all of it and nothing else (#508)") {
    Scene scene;
    std::vector<Entity> stack;
    for (int i = 0; i < 5; ++i) {
        stack.push_back(scene.crate({0.0f, 0.5f + float(i), 0.0f}));
    }
    const Entity apart = scene.crate({4.0f, 0.5f, 0.0f});
    scene.run(150);
    REQUIRE(scene.physics.sleepingCount() == 6);

    RigidBody ball = RigidBody::sphere(0.3f, 0.2f);
    ball.velocity.x = 12.0f;
    ball.gravityScale = 0.0f;
    const Entity thrown = scene.put(ball, {-3.0f, 4.5f, 0.0f});
    scene.run(5);
    CHECK(scene.physics.sleepingCount() == 6); // Still on its way
    scene.run(15);
    for (const Entity entity : stack) {
        CHECK_FALSE(scene.sleeping(entity));
    }
    CHECK(scene.sleeping(apart));
    CHECK(scene.position(thrown).x < -0.5f); // It bounced or stopped, it didn't go through

    scene.registry.destroy(thrown);
    scene.run(300);
    CHECK(scene.physics.sleepingCount() == 6); // And back to sleep
}

TEST_CASE("Sleep: contact impulses are kept, so a stack that wakes up doesn't move (#508)") {
    Scene scene;
    std::vector<Entity> stack;
    for (int i = 0; i < 8; ++i) {
        stack.push_back(scene.crate({0.0f, 0.5f + float(i), 0.0f}));
    }
    scene.run(300);
    REQUIRE(scene.physics.sleepingCount() == 8);
    const float top = scene.position(stack.back()).y;
    scene.body(stack.front()).wake();
    scene.run(1);
    CHECK(scene.physics.sleepingCount() == 0);
    CHECK(glm::length(scene.body(stack.back()).velocity) < 0.02f);
    scene.run(20);
    CHECK(scene.position(stack.back()).y == doctest::Approx(top).epsilon(0.001));
}

TEST_CASE("Sleep: without its support a body falls (#508)") {
    for (int kind = 0; kind < 5; ++kind) {
        for (int way = 0; way < 4; ++way) {
            const bool removed = way % 2 == 1;
            const bool crateFirst = way >= 2; // Bodies are handled in the order of their entities
            CAPTURE(kind);
            CAPTURE(removed);
            CAPTURE(crateFirst);
            Scene scene;
            const glm::vec3 half(2.0f, 0.25f, 2.0f);
            auto mesh = std::make_shared<MeshCollider>();
            mesh->addTriangle({-2.0f, 0.25f, -2.0f}, {0.0f, 0.25f, 4.0f}, {4.0f, 0.25f, -2.0f});
            mesh->build();
            const RigidBody supports[] = {
                RigidBody::box(half, 0.0f), plain(half, 0.0f), RigidBody::staticMesh(mesh),
                RigidBody::box({0.5f, 2.0f, 0.5f}), // Stands on the ground, in the same island
                plain({0.5f, 2.0f, 0.5f}, 5.0f)};
            const float height = kind < 3 ? 6.0f : 2.0f;
            const glm::vec3 above(0.0f, height + (kind < 3 ? 0.75f : 2.5f), 0.0f);
            Entity crate = crateFirst ? scene.crate(above) : Entity{};
            const Entity support = scene.put(supports[kind], {0.0f, height, 0.0f});
            crate = crateFirst ? crate : scene.crate(above);
            scene.run(150);
            REQUIRE(scene.sleeping(crate));
            const float y = scene.position(crate).y;
            CHECK(y == doctest::Approx(height + (kind < 3 ? 0.75f : 2.5f)).epsilon(0.01));
            if (removed) {
                scene.registry.destroy(support);
            } else {
                scene.position(support).x += 20.0f;
            }
            scene.run(30);
            CHECK_FALSE(scene.sleeping(crate));
            CHECK(scene.position(crate).y < y - 1.0f);
        }
    }
}

TEST_CASE("Sleep: a body falls when the block under it is dug out, and wakes when one appears (#508)") {
    Scene scene;
    const Entity crate = scene.put(RigidBody::box(glm::vec3(0.4f)), {0.5f, 0.4f, 0.5f});
    const Entity far = scene.put(RigidBody::box(glm::vec3(0.4f)), {8.5f, 0.4f, 0.5f});
    scene.run(90);
    REQUIRE(scene.physics.sleepingCount() == 2);
    scene.holes.insert({0, -1, 0});
    scene.run(45);
    CHECK(scene.position(crate).y < 0.1f);
    CHECK(scene.sleeping(far));
    scene.run(150);
    REQUIRE(scene.sleeping(crate)); // On the block below
    CHECK(scene.position(crate).y == doctest::Approx(-0.6f).epsilon(0.02));
    scene.holes.clear(); // Around it, too
    scene.run(20);
    CHECK_FALSE(scene.sleeping(crate));
}

TEST_CASE("Sleep: a platform that starts to move carries what slept on it (#508)") {
    for (const bool rotates : {false, true}) {
        CAPTURE(rotates);
        Scene scene;
        RigidBody lift = plain({2.0f, 0.25f, 2.0f}, 0.0f);
        lift.rotates = rotates;
        const Entity platform = scene.put(lift, {0.0f, 3.0f, 0.0f});
        const Entity crate = scene.crate({0.0f, 3.75f, 0.0f});
        scene.run(90);
        REQUIRE(scene.sleeping(crate));
        for (int i = 0; i < 120; ++i) {
            if (rotates) {
                scene.body(platform).velocity.y = 1.0f;
            } else {
                scene.position(platform).y += kDt; // These don't move by themselves
            }
            scene.run(1);
        }
        CHECK_FALSE(scene.sleeping(crate)); // Not while it is carried
        CHECK(scene.position(crate).y == doctest::Approx(5.75f).epsilon(0.02));
        scene.body(platform).velocity.y = 0.0f;
        scene.run(120);
        CHECK(scene.sleeping(crate));
    }
}

TEST_CASE("Sleep: a support that turns away, or slides under a body, wakes it (#508)") {
    Scene scene;
    const Entity plank = scene.put(RigidBody::box({2.0f, 0.25f, 0.4f}, 0.0f), {0.0f, 3.0f, 0.0f});
    const Entity crate = scene.crate({1.4f, 3.75f, 0.0f});
    scene.run(90);
    REQUIRE(scene.sleeping(crate));
    scene.registry.get<Transform>(plank).rotation =
        glm::angleAxis(1.5708f, glm::vec3(0.0f, 1.0f, 0.0f)); // Now it's along z
    scene.run(30);
    CHECK(scene.position(crate).y < 3.0f);

    RigidBody belt = RigidBody::box({20.0f, 0.25f, 2.0f}, 0.0f);
    belt.velocity.x = 1.0f;
    RigidBody slippery = RigidBody::box(glm::vec3(0.5f));
    slippery.friction = 0.0f;
    scene.put(belt, {0.0f, 3.0f, 10.0f});
    const Entity still = scene.put(slippery, {0.0f, 3.75f, 10.0f});
    for (int i = 0; i < 120; ++i) {
        scene.run(1);
        CHECK_FALSE(scene.sleeping(still));
    }
    CHECK(std::abs(scene.position(still).x) < 0.01f);
}

TEST_CASE("Sleep: an island is held up by any of its bodies (#508)") {
    Scene scene;
    scene.put(RigidBody::box({5.0f, 0.5f, 5.0f}, 0.0f), {0.0f, 5.0f, 0.0f});
    const Entity upper = scene.crate({0.0f, 7.0f, 0.0f});
    const Entity lower = scene.crate({0.0f, 6.0f, 0.0f});
    scene.run(120);
    CHECK(scene.sleeping(upper));
    CHECK(scene.sleeping(lower));
}

TEST_CASE("Sleep: something static that is moved into a sleeping body wakes it (#508)") {
    Scene scene;
    const Entity crate = scene.crate({0.0f, 0.5f, 0.0f});
    const Entity wall = scene.put(RigidBody::box({0.5f, 1.0f, 2.0f}, 0.0f), {5.0f, 1.0f, 0.0f});
    scene.run(90);
    REQUIRE(scene.sleeping(crate));
    scene.position(wall).x = 0.9f;
    scene.run(60);
    CHECK(scene.position(crate).x < -0.05f);
}

TEST_CASE("Sleep: bodies that don't rotate rest on sleeping ones without waking them (#508)") {
    Scene scene;
    const Entity crate = scene.crate({0.0f, 0.5f, 0.0f});
    scene.run(90);
    REQUIRE(scene.sleeping(crate));
    const Entity box = scene.put(plain(glm::vec3(0.3f), 1.0f), {0.0f, 3.0f, 0.0f});
    scene.run(20);
    CHECK(scene.sleeping(crate));
    bool woke = false;
    for (int i = 0; i < 60; ++i) {
        scene.run(1);
        woke = woke || !scene.sleeping(crate);
    }
    CHECK(woke); // By the hit
    scene.run(120);
    CHECK(scene.sleeping(crate));
    CHECK_FALSE(scene.sleeping(box)); // They never sleep
    CHECK(scene.position(box).y == doctest::Approx(1.3f).epsilon(0.02));
    scene.run(600);
    CHECK(scene.sleeping(crate));
    CHECK(scene.position(box).y == doctest::Approx(1.3f).epsilon(0.02));
}

TEST_CASE("Sleep: round bodies don't twirl in place for ever (#508)") {
    Scene scene;
    RigidBody ball = RigidBody::sphere(0.5f);
    ball.angularVelocity.y = 0.35f;
    const Entity slow = scene.put(ball, {0.0f, 0.5f, 0.0f});
    ball.angularVelocity.y = 10.0f;
    const Entity fast = scene.put(ball, {5.0f, 0.5f, 0.0f});
    scene.run(180);
    CHECK(scene.sleeping(slow));
    CHECK(scene.body(fast).angularVelocity.y > 8.0f); // A top keeps going
}

TEST_CASE("Sleep: tall boxes don't tremble on their corners (#508)") {
    for (const float height : {2.0f, 3.0f, 4.4f, 6.0f}) {
        for (const float width : {0.6f, 1.0f, 1.6f}) {
            for (const bool loaded : {false, true}) {
                CAPTURE(height);
                CAPTURE(width);
                CAPTURE(loaded);
                Scene scene;
                const Entity tower = scene.put(RigidBody::box(glm::vec3(width, height, width) * 0.5f),
                                               {0.13f, height * 0.5f, 0.13f});
                if (loaded) {
                    scene.crate({0.13f, height + 0.5f, 0.13f});
                }
                scene.body(tower).canSleep = false; // A little trembling would count as being at rest
                scene.run(200);
                float fastest = 0.0f;
                for (int i = 0; i < 60; ++i) {
                    scene.run(1);
                    const RigidBody& body = scene.body(tower);
                    fastest =
                        std::max(fastest, glm::length(body.velocity) + glm::length(body.angularVelocity));
                }
                CHECK(fastest < 0.01f); // It was 0.05 to 0.1
                CHECK(scene.position(tower).y == doctest::Approx(height * 0.5f).epsilon(0.005));
            }
        }
    }
}

TEST_CASE("Sleep: a ball that rolls slowly gets somewhere, and doesn't stop on a slope (#508)") {
    Scene scene;
    RigidBody ball = RigidBody::sphere(0.5f);
    ball.velocity.x = 0.2f;
    ball.angularVelocity.z = -0.4f;
    const Entity rolling = scene.put(ball, {0.0f, 0.5f, 0.0f});
    const Entity slope = scene.put(RigidBody::box({10.0f, 0.5f, 2.0f}, 0.0f), {0.0f, 3.0f, 10.0f});
    scene.registry.get<Transform>(slope).rotation = glm::angleAxis(-0.02f, glm::vec3(0.0f, 0.0f, 1.0f));
    const Entity downhill = scene.put(RigidBody::sphere(0.5f), {-5.0f, 4.11f, 10.0f});
    scene.run(300);
    CHECK(scene.position(rolling).x > 0.2f);
    CHECK_FALSE(scene.sleeping(downhill));
    CHECK(scene.position(downhill).x > -4.0f);
    scene.run(120);
    CHECK(scene.sleeping(rolling));
}

TEST_CASE("Sleep: a heap of every shape comes to rest, and in the same way every time (#508)") {
    std::vector<glm::vec3> first;
    for (int round = 0; round < 2; ++round) {
        Scene scene;
        Pcg32 random(11, 3);
        for (int x = -4; x <= 4; ++x) {
            for (int z : {-4, 4}) {
                scene.put(plain({0.5f, 4.0f, 0.5f}, 0.0f), {float(x), 4.0f, float(z)});
                scene.put(plain({0.5f, 4.0f, 0.5f}, 0.0f), {float(z), 4.0f, float(x)});
            }
        }
        std::vector<Entity> heap;
        for (int i = 0; i < 60; ++i) {
            const float x = random.nextFloat01() * 5.0f - 2.5f;
            const float z = random.nextFloat01() * 5.0f - 2.5f;
            const RigidBody body = i % 3 == 0   ? RigidBody::sphere(0.4f)
                                   : i % 3 == 1 ? RigidBody::capsule(0.25f, 1.2f)
                                                : RigidBody::box({0.4f, 0.3f, 0.5f});
            heap.push_back(scene.put(body, {x, 1.0f + float(i) * 0.3f, z}));
        }
        scene.run(900);
        CHECK(scene.physics.sleepingCount() == heap.size());
        for (std::size_t i = 0; i < heap.size(); ++i) {
            if (round == 0) {
                first.push_back(scene.position(heap[i]));
            } else {
                CHECK(scene.position(heap[i]) == first[i]);
            }
        }
    }
}

TEST_CASE("Sleep: bodies that are removed or change into something else don't leave anything behind (#508)") {
    Scene scene;
    std::vector<Entity> crates;
    for (int i = 0; i < 6; ++i) {
        crates.push_back(scene.crate({float(i) * 3.0f, 0.5f, 0.0f}));
    }
    scene.run(90);
    REQUIRE(scene.physics.sleepingCount() == 6);
    scene.registry.destroy(crates[0]);
    scene.registry.remove<RigidBody>(crates[1]);
    scene.body(crates[2]).mass = 0.0f;
    scene.body(crates[3]).rotates = false;
    const Entity reused = scene.crate({0.0f, 5.0f, 0.0f}); // Same index as the first one
    scene.run(1);
    CHECK(scene.physics.sleepingCount() == 2);
    CHECK_FALSE(scene.sleeping(reused));
    CHECK_FALSE(scene.sleeping(crates[2]));
    CHECK_FALSE(scene.sleeping(crates[3]));
    CHECK(scene.sleeping(crates[4]));
    CHECK(scene.sleeping(crates[5]));

    for (const Entity entity : {crates[2], crates[3], crates[4], crates[5], reused}) {
        scene.registry.destroy(entity);
    }
    scene.run(2);
    CHECK(scene.physics.sleepingCount() == 0);
}
