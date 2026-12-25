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
#include <vector>

// Rigid bodies that rotate (#507)

using namespace mge;

namespace {

    constexpr float kDt = 1.0f / 60.0f;
    const glm::quat kUpright(1.0f, 0.0f, 0.0f, 0.0f);

    bool solidBelowZero(const glm::ivec3& p) {
        return p.y < 0;
    }

    Entity put(Registry& registry, const RigidBody& body, const glm::vec3& position,
               const glm::quat& rotation = kUpright) {
        const Entity entity = registry.create();
        registry.add<Transform>(entity, position, rotation);
        registry.add<RigidBody>(entity, body);
        return entity;
    }

    void run(PhysicsWorld& physics, Registry& registry, int steps) {
        for (int i = 0; i < steps; ++i) {
            physics.step(registry, kDt);
        }
    }

    glm::vec3 up(Registry& registry, Entity entity) {
        return glm::mat3_cast(registry.get<Transform>(entity).rotation)[1];
    }

    float speed(Registry& registry, Entity entity) {
        const RigidBody& body = registry.get<RigidBody>(entity);
        return glm::length(body.velocity) + glm::length(body.angularVelocity);
    }

    // Flat ground made of 1 x 1 squares, two triangles each
    std::shared_ptr<const MeshCollider> flatMesh(int half) {
        auto mesh = std::make_shared<MeshCollider>();
        for (int x = -half; x < half; ++x) {
            for (int z = -half; z < half; ++z) {
                const glm::vec3 a(x, 0, z), b(x + 1, 0, z), c(x + 1, 0, z + 1), d(x, 0, z + 1);
                mesh->addTriangle(a, c, b);
                mesh->addTriangle(a, d, c);
            }
        }
        mesh->build();
        return mesh;
    }

    // The same flat ground at y = 0 in every way it can be made
    struct Ground {
        enum Kind {
            Voxels,
            Box,
            Mesh,
            PlainBox, // A static box that doesn't rotate
            Count
        };
        std::shared_ptr<const MeshCollider> mesh = flatMesh(12);

        PhysicsWorld make(Registry& registry, int kind) {
            if (kind == Box) {
                put(registry, RigidBody::box(glm::vec3(12, 1, 12), 0.0f), glm::vec3(0, -1, 0));
            } else if (kind == Mesh) {
                put(registry, RigidBody::staticMesh(mesh), glm::vec3(0));
            } else if (kind == PlainBox) {
                RigidBody box;
                box.halfExtents = glm::vec3(12, 1, 12);
                box.mass = 0.0f;
                put(registry, box, glm::vec3(0, -1, 0));
            }
            return PhysicsWorld({}, kind == Voxels ? SolidQuery(solidBelowZero) : SolidQuery{});
        }
    };

} // namespace

TEST_CASE("Rotation: inertia of each shape matches random points inside it") {
    const RigidBody bodies[] = {RigidBody::box(glm::vec3(0.2f, 0.6f, 1.0f), 3.0f),
                                RigidBody::sphere(0.7f, 2.0f), RigidBody::capsule(0.4f, 2.0f, 5.0f)};
    Pcg32 rng(5, 1);
    for (const RigidBody& body : bodies) {
        glm::dvec3 sum(0.0);
        int count = 0;
        const glm::vec3 half = body.bounds(glm::vec3(0.0f)).extents();
        while (count < 40000) {
            const glm::vec3 p =
                (glm::vec3(rng.nextFloat01(), rng.nextFloat01(), rng.nextFloat01()) * 2.0f - 1.0f) * half;
            const float middle = body.shape == ShapeType::Capsule ? std::clamp(p.y, -0.6f, 0.6f) : 0.0f;
            if (body.shape != ShapeType::Box && glm::length(p - glm::vec3(0, middle, 0)) > body.radius) {
                continue;
            }
            sum += glm::dvec3(p.y * p.y + p.z * p.z, p.x * p.x + p.z * p.z, p.x * p.x + p.y * p.y);
            ++count;
        }
        const glm::vec3 inertia = body.inertia();
        for (int k = 0; k < 3; ++k) {
            CHECK(inertia[k] == doctest::Approx(sum[k] / count * body.mass).epsilon(0.02));
        }
        // The inverse turns with the body
        const glm::quat turn = glm::angleAxis(0.7f, glm::normalize(glm::vec3(1, 2, 3)));
        const glm::vec3 axis = turn * glm::vec3(0, 1, 0);
        CHECK(glm::length(body.inverseInertia(turn) * axis * inertia.y - axis) < 1e-4f);
    }
    CHECK(RigidBody::box(glm::vec3(1), 0.0f).inverseInertia(kUpright) == glm::mat3(0.0f));
    CHECK(RigidBody{}.inverseInertia(kUpright) == glm::mat3(0.0f));
}

TEST_CASE("Rotation: a stack of 10 boxes stays up on every kind of ground") {
    Ground ground;
    for (int kind = 0; kind < Ground::Count; ++kind) {
        CAPTURE(kind);
        Registry registry;
        PhysicsWorld physics = ground.make(registry, kind);
        std::vector<Entity> boxes;
        for (int i = 0; i < 10; ++i) {
            // Not quite straight, and dropped from a little above
            boxes.push_back(put(registry, RigidBody::box(glm::vec3(0.5f)),
                                glm::vec3(0.3f + 0.02f * static_cast<float>(i % 3),
                                          0.52f + 1.02f * static_cast<float>(i), 0.4f)));
        }
        run(physics, registry, 600);
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            CAPTURE(i);
            const glm::vec3 p = registry.get<Transform>(boxes[i]).position;
            CHECK(p.y == doctest::Approx(0.5f + static_cast<float>(i)).epsilon(0.01));
            CHECK(std::abs(p.x - 0.3f) < 0.15f);
            CHECK(std::abs(p.z - 0.4f) < 0.15f);
            CHECK(up(registry, boxes[i]).y > 0.999f);
            CHECK(speed(registry, boxes[i]) < 0.01f);
            CHECK(registry.get<RigidBody>(boxes[i]).grounded);
        }
    }
}

TEST_CASE("Rotation: a sphere that slides starts to roll, without bumps") {
    Ground ground;
    for (int kind = 0; kind < Ground::Count; ++kind) {
        CAPTURE(kind);
        Registry registry;
        PhysicsWorld physics = ground.make(registry, kind);
        RigidBody ball = RigidBody::sphere(0.5f, 2.0f);
        ball.velocity = glm::vec3(4.0f, 0.0f, 1.0f);
        ball.linearDamping = ball.angularDamping = 0.0f;
        const Entity entity = put(registry, ball, glm::vec3(-9.7f, 0.5f, 0.2f));
        for (int i = 0; i < 240; ++i) {
            physics.step(registry, kDt);
            CHECK(std::abs(registry.get<Transform>(entity).position.y - 0.5f) < 0.005f);
        }
        // Friction takes 2/7 of the speed of a solid ball and gives it the spin that goes with the rest
        const RigidBody& body = registry.get<RigidBody>(entity);
        CHECK(body.velocity.x == doctest::Approx(4.0f * 5.0f / 7.0f).epsilon(0.01));
        CHECK(body.velocity.z == doctest::Approx(1.0f * 5.0f / 7.0f).epsilon(0.01));
        CHECK(body.angularVelocity.z == doctest::Approx(-body.velocity.x / 0.5f).epsilon(0.01));
        CHECK(body.angularVelocity.x == doctest::Approx(body.velocity.z / 0.5f).epsilon(0.01));
    }
}

TEST_CASE("Rotation: boxes and capsules slide over the seams of the ground without catching") {
    Ground ground;
    for (int kind = 0; kind < Ground::Count; ++kind) {
        for (const bool capsule : {false, true}) {
            CAPTURE(kind);
            CAPTURE(capsule);
            Registry registry;
            PhysicsWorld physics = ground.make(registry, kind);
            RigidBody body =
                capsule ? RigidBody::capsule(0.3f, 1.4f) : RigidBody::box(glm::vec3(0.4f, 0.3f, 0.5f));
            body.friction = 0.0f;
            body.linearDamping = 0.0f;
            body.velocity = glm::vec3(4.0f, 0.0f, 1.3f);
            // Lying down, across the seams
            const glm::quat turn = glm::angleAxis(0.4f, glm::vec3(0, 1, 0)) *
                                   glm::angleAxis(capsule ? 1.5707963f : 0.0f, glm::vec3(0, 0, 1));
            const Entity entity = put(registry, body, glm::vec3(-8.3f, 0.3f, -2.2f), turn);
            for (int i = 0; i < 240; ++i) {
                physics.step(registry, kDt);
                CHECK(std::abs(registry.get<Transform>(entity).position.y - 0.3f) < 0.01f);
            }
            const RigidBody& after = registry.get<RigidBody>(entity);
            CHECK(after.velocity.x == doctest::Approx(4.0f).epsilon(0.005));
            CHECK(after.velocity.z == doctest::Approx(1.3f).epsilon(0.005));
            CHECK(glm::length(after.angularVelocity) < 0.05f);
        }
    }
}

TEST_CASE("Rotation: a box slides over holes without tripping") {
    // Every other block of the row x = 2 is missing
    const auto solid = [](const glm::ivec3& p) { return p.y < 0 && !(p.x == 2 && p.z % 2 != 0); };
    for (int kind = 0; kind < 3; ++kind) { // Voxels, a mesh, and a box for each block
        CAPTURE(kind);
        Registry registry;
        PhysicsWorld physics({}, kind == 0 ? SolidQuery(solid) : SolidQuery{});
        auto mesh = std::make_shared<MeshCollider>();
        for (int x = -2; kind != 0 && x < 5; ++x) {
            for (int z = -12; z < 12; ++z) {
                if (!solid(glm::ivec3(x, -1, z))) {
                    continue;
                }
                const glm::vec3 a(x, 0, z), b(x + 1, 0, z), c(x + 1, 0, z + 1), d(x, 0, z + 1);
                mesh->addTriangle(a, c, b);
                mesh->addTriangle(a, d, c);
                if (kind == 2) {
                    put(registry, RigidBody::box(glm::vec3(0.5f), 0.0f),
                        (a + c) * 0.5f - glm::vec3(0, 0.5f, 0));
                }
            }
        }
        mesh->build();
        if (kind == 1) {
            put(registry, RigidBody::staticMesh(mesh), glm::vec3(0));
        }
        RigidBody body = RigidBody::box(glm::vec3(1.3f, 0.3f, 0.5f));
        body.friction = 0.0f;
        body.linearDamping = 0.0f;
        body.velocity = glm::vec3(0.0f, 0.0f, 4.0f);
        const Entity entity = put(registry, body, glm::vec3(1.0f, 0.3f, -8.2f));
        for (int i = 0; i < 240; ++i) {
            physics.step(registry, kDt);
            CHECK(std::abs(registry.get<Transform>(entity).position.y - 0.3f) < 0.01f);
        }
        CHECK(registry.get<RigidBody>(entity).velocity.z == doctest::Approx(4.0f).epsilon(0.005));
        CHECK(glm::length(registry.get<RigidBody>(entity).angularVelocity) < 0.05f);
    }
}

TEST_CASE("Rotation: the ground is where the Transform of its mesh puts it") {
    auto strip = std::make_shared<MeshCollider>(); // Along +x, at the height of its body
    strip->addTriangle(glm::vec3(0, 0, -1), glm::vec3(20, 0, 1), glm::vec3(20, 0, -1));
    strip->addTriangle(glm::vec3(0, 0, -1), glm::vec3(0, 0, 1), glm::vec3(20, 0, 1));
    strip->build();
    Registry registry;
    PhysicsWorld physics;
    const glm::quat quarter = glm::angleAxis(1.5707963f, glm::vec3(0, 1, 0)); // x goes to -z
    put(registry, RigidBody::staticMesh(strip), glm::vec3(3, 2, 0), quarter);
    const Entity on = put(registry, RigidBody::sphere(0.5f), glm::vec3(3, 3, -15));
    const Entity off = put(registry, RigidBody::sphere(0.5f), glm::vec3(18, 3, 0));
    run(physics, registry, 60);
    CHECK(registry.get<Transform>(on).position.y == doctest::Approx(2.5f).epsilon(0.01));
    CHECK(registry.get<Transform>(off).position.y < 0.0f);
}

TEST_CASE("Rotation: dominoes knock each other over") {
    Registry registry;
    PhysicsWorld physics({}, solidBelowZero);
    std::vector<Entity> dominoes;
    for (int i = 0; i < 12; ++i) {
        dominoes.push_back(put(registry, RigidBody::box(glm::vec3(0.1f, 0.6f, 0.4f)),
                               glm::vec3(0.5f + 0.7f * static_cast<float>(i), 0.6f, 0.5f)));
    }
    run(physics, registry, 60);
    for (const Entity domino : dominoes) {
        CHECK(up(registry, domino).y > 0.9999f); // Nothing moves until somebody pushes
    }
    registry.get<RigidBody>(dominoes[0]).applyImpulse(glm::vec3(1.5f, 0, 0), glm::vec3(0, 0.5f, 0), kUpright);
    int fallen = 0;
    int lastStep = 0;
    for (int step = 0; step < 360 && fallen < 12; ++step) {
        physics.step(registry, kDt);
        // In order: each one only after the one before
        while (fallen < 12 && up(registry, dominoes[static_cast<std::size_t>(fallen)]).y < 0.8f) {
            CHECK(step > lastStep);
            lastStep = step;
            ++fallen;
        }
        if (fallen < 11) {
            CHECK(up(registry, dominoes[static_cast<std::size_t>(fallen) + 1]).y > 0.8f);
        }
    }
    CHECK(fallen == 12);
}

TEST_CASE("Rotation: friction holds a box on a slope until the slope is too steep") {
    // friction 0.5 on 0.5 slips over atan(0.5) = 26.6 degrees
    for (const float degrees : {24.0f, 29.0f}) {
        CAPTURE(degrees);
        Registry registry;
        PhysicsWorld physics;
        const glm::quat tilt = glm::angleAxis(glm::radians(degrees), glm::vec3(0, 0, 1));
        put(registry, RigidBody::box(glm::vec3(20, 1, 20), 0.0f), glm::vec3(0), tilt);
        const Entity box =
            put(registry, RigidBody::box(glm::vec3(0.5f, 0.2f, 0.5f)), tilt * glm::vec3(0, 1.2f, 0), tilt);
        run(physics, registry, 120);
        const float slid = glm::length(registry.get<Transform>(box).position - tilt * glm::vec3(0, 1.2f, 0));
        if (degrees < 26.0f) {
            CHECK(slid < 0.02f);
        } else {
            // a = g (sin - 0.5 cos), for 2 seconds
            const float a =
                28.0f * (std::sin(glm::radians(degrees)) - 0.5f * std::cos(glm::radians(degrees)));
            CHECK(slid == doctest::Approx(0.5f * a * 4.0f).epsilon(0.05));
        }
    }
}

TEST_CASE("Rotation: a box dropped on its corner ends flat on a face") {
    Ground ground;
    for (int kind = 0; kind < Ground::Count; ++kind) {
        CAPTURE(kind);
        Registry registry;
        PhysicsWorld physics = ground.make(registry, kind);
        const Entity box =
            put(registry, RigidBody::box(glm::vec3(0.5f, 0.3f, 0.4f)), glm::vec3(0.2f, 3, 0.3f),
                glm::angleAxis(0.9f, glm::normalize(glm::vec3(1, 0.3f, 0.8f))));
        run(physics, registry, 420);
        CHECK(speed(registry, box) < 0.02f);
        const glm::mat3 axes = glm::mat3_cast(registry.get<Transform>(box).rotation);
        const float flattest = std::max({std::abs(axes[0].y), std::abs(axes[1].y), std::abs(axes[2].y)});
        CHECK(flattest > 0.9999f);
    }
}

TEST_CASE("Rotation: restitution") {
    Registry registry;
    PhysicsWorld physics({}, solidBelowZero);
    std::vector<Entity> balls;
    for (const float restitution : {0.0f, 0.5f, 0.9f}) {
        RigidBody ball = RigidBody::sphere(0.5f);
        ball.restitution = restitution;
        ball.linearDamping = 0.0f;
        balls.push_back(put(registry, ball, glm::vec3(3.0f * restitution * 4.0f, 4.5f, 0.5f)));
    }
    float top[3] = {};
    bool touched[3] = {};
    for (int i = 0; i < 70; ++i) {
        physics.step(registry, kDt);
        for (std::size_t k = 0; k < 3; ++k) {
            const float height = registry.get<Transform>(balls[k]).position.y - 0.5f;
            touched[k] = touched[k] || height < 0.05f;
            if (touched[k]) {
                top[k] = std::max(top[k], height);
            }
        }
    }
    // They fall 4 m and come back up restitution² of that
    CHECK(top[0] < 0.05f);
    CHECK(top[1] == doctest::Approx(1.0f).epsilon(0.1));
    CHECK(top[2] == doctest::Approx(3.24f).epsilon(0.1));

    // Slow hits don't bounce, or it would never be over
    run(physics, registry, 700);
    CHECK(glm::length(registry.get<RigidBody>(balls[2]).velocity) < 1e-3f);
}

TEST_CASE("Rotation: bodies that start inside others come out slowly") {
    Registry registry;
    PhysicsWorld physics({}, solidBelowZero);
    const Entity sunk = put(registry, RigidBody::box(glm::vec3(0.5f)), glm::vec3(0.5f, 0.0f, 0.5f));
    const Entity left = put(registry, RigidBody::box(glm::vec3(0.5f)), glm::vec3(5.0f, 0.5f, 0.5f));
    const Entity right = put(registry, RigidBody::box(glm::vec3(0.5f)), glm::vec3(5.3f, 0.5f, 0.5f));
    float fastest = 0.0f;
    float highest = 0.0f;
    glm::vec3 before[3];
    for (int i = 0; i < 180; ++i) {
        const Entity all[3] = {sunk, left, right};
        for (int k = 0; k < 3; ++k) before[k] = registry.get<Transform>(all[k]).position;
        physics.step(registry, kDt);
        for (int k = 0; k < 3; ++k) {
            const glm::vec3 after = registry.get<Transform>(all[k]).position;
            fastest = std::max(fastest, glm::length(after - before[k]) / kDt);
            highest = std::max(highest, after.y);
        }
    }
    CHECK(fastest < 3.5f);
    CHECK(highest < 0.52f); // The speed that takes them out isn't theirs to keep
    CHECK(registry.get<Transform>(sunk).position.y == doctest::Approx(0.5f).epsilon(0.02));
    const float apart = registry.get<Transform>(right).position.x - registry.get<Transform>(left).position.x;
    CHECK(apart == doctest::Approx(1.0f).epsilon(0.02));
}

TEST_CASE("Rotation: a collision in the air keeps momentum and angular momentum") {
    PhysicsSettings settings;
    settings.gravity = glm::vec3(0.0f);
    Pcg32 rng(11, 1);
    const auto between = [&](float a, float b) { return a + rng.nextFloat01() * (b - a); };
    const auto shape = [&](int i) {
        RigidBody body = i == 0   ? RigidBody::box(glm::vec3(0.5f, 0.3f, 0.7f), 2.0f)
                         : i == 1 ? RigidBody::sphere(0.5f, 1.0f)
                                  : RigidBody::capsule(0.3f, 1.8f, 3.0f);
        body.linearDamping = body.angularDamping = 0.0f;
        return body;
    };
    int hits = 0;
    for (int a = 0; a < 3; ++a) {
        for (int b = 0; b < 3; ++b) {
            CAPTURE(a);
            CAPTURE(b);
            Registry registry;
            PhysicsWorld physics(settings);
            RigidBody first = shape(a);
            RigidBody second = shape(b);
            first.velocity = glm::vec3(3.0f, 0.2f, 0.0f);
            second.velocity = glm::vec3(-3.0f, 0.0f, 0.1f);
            float random[6]; // First, since compilers evaluate arguments in different orders
            for (float& value : random) value = between(-1.0f, 1.0f);
            const Entity entities[2] = {
                put(registry, first, glm::vec3(-2, random[0] * 0.2f, 0),
                    glm::angleAxis(random[1] * 3.0f, glm::normalize(glm::vec3(1, random[2], 0.3f)))),
                put(registry, second, glm::vec3(2, 0, random[3] * 0.2f),
                    glm::angleAxis(random[4] * 3.0f, glm::normalize(glm::vec3(0.3f, 1, random[5]))))};
            const auto momentum = [&](glm::vec3& linear, glm::vec3& angular) {
                linear = angular = glm::vec3(0.0f);
                for (const Entity e : entities) {
                    const RigidBody& body = registry.get<RigidBody>(e);
                    const Transform& transform = registry.get<Transform>(e);
                    const glm::mat3 axes = glm::mat3_cast(transform.rotation);
                    linear += body.velocity * body.mass;
                    angular += glm::cross(transform.position, body.velocity * body.mass) +
                               axes * (body.inertia() * (body.angularVelocity * axes));
                }
            };
            glm::vec3 linear, angular, linearAfter, angularAfter;
            momentum(linear, angular);
            run(physics, registry, 90);
            momentum(linearAfter, angularAfter);
            CHECK(glm::length(linearAfter - linear) < 1e-3f);
            CHECK(glm::length(angularAfter - angular) < 0.3f); // Of about 1 to 20: 0.06 is typical
            hits += registry.get<RigidBody>(entities[0]).velocity.x < 2.5f ? 1 : 0;
        }
    }
    CHECK(hits == 9);
}

TEST_CASE("Rotation: capsules and spheres rest on their sides, on each other and on edges") {
    Ground ground;
    for (int kind = 0; kind < Ground::Count; ++kind) {
        CAPTURE(kind);
        Registry registry;
        PhysicsWorld physics = ground.make(registry, kind);
        const glm::quat lying = glm::angleAxis(1.5707963f, glm::vec3(1, 0, 0)); // Along z
        const Entity left =
            put(registry, RigidBody::capsule(0.3f, 2.0f, 5.0f), glm::vec3(0, 0.3f, 0.2f), lying);
        const Entity right =
            put(registry, RigidBody::capsule(0.3f, 2.0f, 5.0f), glm::vec3(0.62f, 0.3f, 0.2f), lying);
        // A plank across both, and a ball in the groove between them, at the other end
        const Entity plank =
            put(registry, RigidBody::box(glm::vec3(0.6f, 0.05f, 0.2f), 1.0f), glm::vec3(0.31f, 0.65f, -0.2f));
        run(physics, registry, 180);
        for (const Entity e : {left, right}) {
            CHECK(registry.get<Transform>(e).position.y == doctest::Approx(0.3f).epsilon(0.03));
            CHECK(std::abs(up(registry, e).y) < 0.01f);
            CHECK(speed(registry, e) < 0.05f);
        }
        CHECK(registry.get<Transform>(plank).position.y == doctest::Approx(0.65f).epsilon(0.03));
        CHECK(up(registry, plank).y > 0.999f);
    }
}

TEST_CASE("Rotation: fast bodies don't go through blocks, meshes or thin boxes") {
    // The same wall at x = 20, one block, one sheet of triangles or 10 cm thick
    auto sheet = std::make_shared<MeshCollider>();
    sheet->addTriangle(glm::vec3(20, -50, -50), glm::vec3(20, 50, -50), glm::vec3(20, 0, 80));
    sheet->build();
    for (int kind = 0; kind < 3; ++kind) {
        for (const float velocity : {30.0f, 150.0f, 900.0f}) {
            CAPTURE(kind);
            CAPTURE(velocity);
            Registry registry;
            PhysicsWorld physics({}, kind == 0 ? SolidQuery([](const glm::ivec3& p) { return p.x == 20; })
                                               : SolidQuery{});
            if (kind == 1) {
                put(registry, RigidBody::staticMesh(sheet), glm::vec3(0));
            } else if (kind == 2) {
                put(registry, RigidBody::box(glm::vec3(0.05f, 50, 50), 0.0f), glm::vec3(20, 0, 0));
            }
            std::vector<Entity> bodies;
            for (RigidBody body : {RigidBody::box(glm::vec3(0.2f, 0.1f, 0.3f)), RigidBody::sphere(0.2f),
                                   RigidBody::capsule(0.1f, 0.6f)}) {
                body.gravityScale = 0.0f;
                body.velocity = glm::vec3(velocity, 0.0f, 3.0f);
                body.angularVelocity = glm::vec3(3, 7, 11);
                bodies.push_back(
                    put(registry, body, glm::vec3(0.3f, 3.0f * static_cast<float>(bodies.size()), 0.0f)));
            }
            bool bounced = true;
            run(physics, registry, 60);
            for (const Entity e : bodies) {
                CHECK(registry.get<Transform>(e).position.x < 20.1f);
                bounced = bounced && registry.get<RigidBody>(e).velocity.x < 1.0f;
            }
            CHECK(bounced);
        }
    }
}

TEST_CASE("Rotation: not even a body that crosses hundreds of blocks in a step goes through the ground") {
    Registry registry;
    PhysicsWorld physics({}, solidBelowZero);
    RigidBody body = RigidBody::box(glm::vec3(0.4f));
    body.velocity = glm::vec3(4000, -3000, 5000);
    const Entity entity = put(registry, body, glm::vec3(0, 10, 0));
    run(physics, registry, 30);
    CHECK(registry.get<Transform>(entity).position.y > 0.0f);
}

TEST_CASE("Rotation: damping, and a body larger than the grid") {
    PhysicsSettings settings;
    settings.gravity = glm::vec3(0.0f, -10.0f, 0.0f);
    Registry registry;
    PhysicsWorld physics(settings);
    RigidBody board = RigidBody::box(glm::vec3(30.0f, 0.5f, 30.0f));
    board.linearDamping = 0.0f;
    board.angularDamping = 0.5f;
    board.angularVelocity = glm::vec3(0.0f, 2.0f, 0.0f);
    const Entity entity = put(registry, board, glm::vec3(0));
    run(physics, registry, 60);
    CHECK(registry.get<RigidBody>(entity).velocity.y == doctest::Approx(-10.0f).epsilon(0.001));
    CHECK(registry.get<RigidBody>(entity).angularVelocity.y ==
          doctest::Approx(2.0f * std::exp(-0.5f)).epsilon(0.005));
}

TEST_CASE("Rotation: bodies that don't rotate share the world with those that do") {
    SUBCASE("a rotating box rests on a plain one, and a plain one on it") {
        for (int kind = 0; kind < 4; ++kind) {
            const bool voxels = kind % 2 == 0;
            const bool topFirst = kind >= 2; // The order of the entities is the order in the contacts
            CAPTURE(voxels);
            CAPTURE(topFirst);
            Registry registry;
            PhysicsWorld physics({}, voxels ? SolidQuery(solidBelowZero) : SolidQuery{});
            if (!voxels) {
                RigidBody floor;
                floor.halfExtents = glm::vec3(10, 1, 10);
                floor.mass = 0.0f;
                put(registry, floor, glm::vec3(0, -1, 0));
            }
            RigidBody plain;
            plain.halfExtents = glm::vec3(0.5f);
            const Entity first = put(registry, plain, glm::vec3(0.1f, topFirst ? 2.5f : 0.5f, 0));
            const Entity middle = put(registry, RigidBody::box(glm::vec3(0.5f)), glm::vec3(0, 1.5f, 0));
            const Entity last = put(registry, plain, glm::vec3(0.1f, topFirst ? 0.5f : 2.5f, 0));
            const Entity bottom = topFirst ? last : first;
            const Entity top = topFirst ? first : last;
            run(physics, registry, 300);
            CHECK(registry.get<Transform>(bottom).position.y == doctest::Approx(0.5f).epsilon(0.03));
            CHECK(registry.get<Transform>(middle).position.y == doctest::Approx(1.5f).epsilon(0.03));
            CHECK(registry.get<Transform>(top).position.y == doctest::Approx(2.5f).epsilon(0.03));
            CHECK(registry.get<Transform>(bottom).rotation == kUpright);
            CHECK(registry.get<Transform>(top).rotation == kUpright);
            for (const Entity e : {bottom, middle, top}) {
                CHECK(registry.get<RigidBody>(e).grounded);
                CHECK(glm::length(registry.get<RigidBody>(e).velocity) < 0.05f);
            }
        }
    }
    SUBCASE("a plain box pushes a rotating one off balance") {
        Registry registry;
        PhysicsWorld physics({}, solidBelowZero);
        RigidBody plain;
        plain.halfExtents = glm::vec3(0.3f);
        plain.mass = 4.0f;
        plain.velocity = glm::vec3(8, 0, 0);
        const Entity hammer = put(registry, plain, glm::vec3(-3, 1.6f, 0));
        registry.get<RigidBody>(hammer).gravityScale = 0.0f;
        const Entity tower = put(registry, RigidBody::box(glm::vec3(0.3f, 1.0f, 0.3f)), glm::vec3(0, 1, 0));
        run(physics, registry, 90);
        CHECK(up(registry, tower).y < 0.5f);
        CHECK(registry.get<RigidBody>(hammer).velocity.x < 7.5f);
        CHECK(registry.get<RigidBody>(hammer).velocity.x > 1.0f);
    }
}

TEST_CASE("Rotation: a static body with a velocity is a moving platform") {
    Registry registry;
    PhysicsWorld physics;
    RigidBody platform = RigidBody::box(glm::vec3(3, 0.5f, 3), 0.0f);
    platform.velocity = glm::vec3(2.0f, 0.5f, 0.0f);
    const Entity floor = put(registry, platform, glm::vec3(0, -0.5f, 0));
    const Entity box = put(registry, RigidBody::box(glm::vec3(0.5f)), glm::vec3(0, 0.5f, 0));
    run(physics, registry, 120);
    const glm::vec3 base = registry.get<Transform>(floor).position;
    CHECK(base.x == doctest::Approx(4.0f).epsilon(0.001));
    CHECK(base.y == doctest::Approx(0.5f).epsilon(0.001));
    const glm::vec3 rider = registry.get<Transform>(box).position;
    CHECK(rider.x == doctest::Approx(4.0f).epsilon(0.05));
    CHECK(rider.y == doctest::Approx(1.5f).epsilon(0.02));

    // A turntable takes it around
    registry.get<RigidBody>(floor).velocity = glm::vec3(0.0f);
    registry.get<RigidBody>(floor).angularVelocity = glm::vec3(0.0f, 1.0f, 0.0f);
    run(physics, registry, 60);
    CHECK(registry.get<RigidBody>(box).angularVelocity.y == doctest::Approx(1.0f).epsilon(0.05));
}

TEST_CASE("Rotation: two runs give the same bits, with bodies that come and go") {
    const auto simulate = [](std::vector<float>& out) {
        Registry registry;
        // Blocks at one side, a sheet of triangles at the other, and walls around
        PhysicsWorld physics({}, [](const glm::ivec3& p) {
            return (p.y < 0 && p.x < 0) || p.x < -5 || p.x > 5 || p.z < -5 || p.z > 4;
        });
        put(registry, RigidBody::staticMesh(flatMesh(6)), glm::vec3(6, -1, 0));
        Pcg32 rng(3, 1);
        const auto between = [&](float a, float b) { return a + rng.nextFloat01() * (b - a); };
        std::vector<Entity> bodies;
        for (int step = 0; step < 300; ++step) {
            if (step % 4 == 0) {
                RigidBody body = step % 3 == 0   ? RigidBody::box(glm::vec3(between(0.2f, 0.5f), 0.3f, 0.4f))
                                 : step % 3 == 1 ? RigidBody::sphere(between(0.2f, 0.5f))
                                                 : RigidBody::capsule(0.25f, between(0.6f, 1.5f));
                if (step % 20 == 0) {
                    body = RigidBody{}; // One that doesn't rotate
                }
                bodies.push_back(put(registry, body, glm::vec3(between(-3, 3), 5, between(-3, 3)),
                                     glm::angleAxis(between(0, 3), glm::vec3(0, 0, 1))));
            }
            if (step % 25 == 24) {
                const std::size_t gone = rng.nextU32() % bodies.size();
                registry.destroy(bodies[gone]);
                bodies.erase(bodies.begin() + static_cast<std::ptrdiff_t>(gone));
            }
            if (step == 150) {
                physics = PhysicsWorld(physics); // A copy goes on as the original
            }
            physics.step(registry, kDt);
        }
        for (const Entity e : bodies) {
            const Transform& t = registry.get<Transform>(e);
            const RigidBody& b = registry.get<RigidBody>(e);
            CHECK(t.position.y > -1.5f);
            CHECK(glm::length(b.velocity) < 30.0f);
            for (const float value : {t.position.x, t.position.y, t.position.z, t.rotation.w, t.rotation.x,
                                      b.velocity.x, b.velocity.y, b.angularVelocity.z}) {
                CHECK(std::isfinite(value));
                out.push_back(value);
            }
        }
    };
    std::vector<float> first;
    std::vector<float> second;
    simulate(first);
    simulate(second);
    CHECK(first.size() > 400);
    CHECK(first == second);
}

TEST_CASE("Rotation: a capsule that doesn't rotate keeps standing") {
    Registry registry;
    PhysicsWorld physics({}, solidBelowZero);
    RigidBody person = RigidBody::capsule(0.3f, 1.8f, 70.0f);
    person.rotates = false;
    const Entity entity = put(registry, person, glm::vec3(0, 0.9f, 0));
    const Entity ball = put(registry, RigidBody::sphere(0.3f, 10.0f), glm::vec3(-3, 1.5f, 0));
    registry.get<RigidBody>(ball).velocity = glm::vec3(10, 0, 0);
    run(physics, registry, 60);
    CHECK(registry.get<Transform>(entity).rotation == kUpright);
    CHECK(registry.get<Transform>(entity).position.x > 0.05f);
    CHECK(registry.get<Transform>(entity).position.y == doctest::Approx(0.9f).epsilon(0.02));
}

TEST_CASE("Rotation: a long body in the air flips over its middle axis and gains no energy") {
    PhysicsSettings settings;
    settings.gravity = glm::vec3(0.0f);
    PhysicsWorld physics(settings);
    Registry registry;
    RigidBody racket = RigidBody::box(glm::vec3(1.0f, 0.1f, 0.4f));
    racket.linearDamping = racket.angularDamping = 0.0f;
    racket.angularVelocity = glm::vec3(0.01f, 0.01f, 10.0f); // z is the middle one
    const Entity entity = put(registry, racket, glm::vec3(0));
    const auto energy = [&] {
        const RigidBody& body = registry.get<RigidBody>(entity);
        const glm::vec3 w = body.angularVelocity * glm::mat3_cast(registry.get<Transform>(entity).rotation);
        return 0.5f * glm::dot(w * w, body.inertia());
    };
    const float before = energy();
    float lowest = 1.0f;
    for (int i = 0; i < 240; ++i) {
        physics.step(registry, kDt);
        lowest = std::min(lowest, glm::mat3_cast(registry.get<Transform>(entity).rotation)[2].z);
        CHECK(energy() < before * 1.01f);
    }
    CHECK(lowest < -0.9f);
}

TEST_CASE("Rotation: impulses") {
    RigidBody body = RigidBody::box(glm::vec3(0.5f), 2.0f);
    body.applyImpulse(glm::vec3(4, 0, 0));
    CHECK(body.velocity == glm::vec3(2, 0, 0));
    CHECK(body.angularVelocity == glm::vec3(0));
    body.applyImpulse(glm::vec3(0, 0, 1), glm::vec3(0.5f, 0, 0), kUpright);
    CHECK(body.angularVelocity.y == doctest::Approx(-0.5f / body.inertia().y));
    // The point that was hit moves with the impulse
    CHECK(body.velocityAt(glm::vec3(0.5f, 0, 0)).z > body.velocity.z);

    RigidBody wall = RigidBody::box(glm::vec3(1), 0.0f);
    wall.applyImpulse(glm::vec3(100), glm::vec3(1, 0, 0), kUpright);
    CHECK(wall.velocity == glm::vec3(0));
    CHECK(wall.angularVelocity == glm::vec3(0));
}

TEST_CASE("MeshCollider: which edges are sharp") {
    // A roof along z, open at the ends, on top of a flat square cut in two
    MeshCollider mesh;
    const glm::vec3 a(-1, 0, 0), b(-1, 0, 2), c(0, 1, 0), d(0, 1, 2), f(1, 0, 2);
    mesh.addTriangle(a, b, d); // Left slope: normal up and to the left
    mesh.addTriangle(a, d, c);
    mesh.addTriangle(c, d, f); // Right slope
    REQUIRE(mesh.triangle(0).normal.y > 0.0f);
    REQUIRE(mesh.triangle(2).normal.y > 0.0f);
    CHECK(mesh.isSharpEdge(0, 0)); // Before build() all are
    mesh.build();
    CHECK(mesh.isSharpEdge(0, 0));              // a-b: a border
    CHECK_FALSE(mesh.isSharpEdge(0, 2));        // d-a: flat, with the other half of the slope
    CHECK_FALSE(mesh.isSharpEdge(1, 0));        // a-d
    CHECK_FALSE(mesh.isSharpEdge(0, 2, false)); // From below too
    CHECK(mesh.isSharpEdge(1, 1));              // d-c: the ridge
    CHECK(mesh.isSharpEdge(2, 0));
    CHECK_FALSE(mesh.isSharpEdge(1, 1, false)); // From below it is a corner that goes in
    CHECK_FALSE(mesh.isSharpEdge(2, 0, false));
    CHECK(mesh.neighbor(0, 0) == MeshCollider::kNoTriangle);
    CHECK(mesh.neighbor(0, 2) == 1);
    CHECK(mesh.neighbor(1, 0) == 0);
    CHECK(mesh.neighbor(1, 1) == 2);
    CHECK(mesh.neighbor(2, 0) == 1);
}

TEST_CASE("Rotation: a fast box that passes low over an edge doesn't hit it (#511)") {
    Registry registry;
    PhysicsWorld physics;
    physics.settings().gravity = glm::vec3(0.0f);
    float clearance = 0.0f;
    SUBCASE("folds of a mesh, slightly under it") {
        // Ridges of 3 degrees on each side every 4 m
        auto mesh = std::make_shared<MeshCollider>();
        for (int i = 0; i < 20; ++i) {
            const float z = 2.0f * static_cast<float>(i);
            const float from = i % 2 == 0 ? 0.0f : 0.1f;
            const glm::vec3 a(-5, from, z), b(5, from, z), c(5, 0.1f - from, z + 2),
                d(-5, 0.1f - from, z + 2);
            mesh->addTriangle(a, c, b);
            mesh->addTriangle(a, d, c);
        }
        mesh->build();
        REQUIRE(mesh->triangle(0).normal.y > 0.9f);
        const Entity ground = registry.create();
        registry.add<Transform>(ground);
        registry.add<RigidBody>(ground, RigidBody::staticMesh(mesh));
        clearance = 0.18f;
    }
    SUBCASE("other boxes") {
        for (int i = 0; i < 10; ++i) {
            const Entity box = registry.create();
            registry.add<Transform>(box).position = {0.0f, -0.5f, 2.0f + 4.0f * static_cast<float>(i)};
            RigidBody& body = registry.add<RigidBody>(box, RigidBody::box({3.0f, 0.5f, 1.0f}, 0.0f));
            body.rotates = true;
        }
        clearance = 0.08f;
    }
    for (const float turn : {0.0f, 0.4f, -0.7f}) {
        for (const float start : {-3.0f, -3.1f, -3.2f, -3.3f}) {
            const Entity flies = registry.create();
            Transform& transform = registry.add<Transform>(flies);
            transform.position = {0.0f, clearance + 0.3f, start};
            transform.rotation = glm::angleAxis(turn, glm::vec3(0, 1, 0)) *
                                 glm::angleAxis(0.02f, glm::normalize(glm::vec3(1, 0, 1)));
            RigidBody& body = registry.add<RigidBody>(flies, RigidBody::box({0.9f, 0.3f, 2.0f}, 1000.0f));
            body.velocity = {0.0f, 0.0f, 25.0f};
            body.linearDamping = 0.0f;
            for (int i = 0; i < 90; ++i) physics.step(registry, kDt);
            CHECK(body.velocity.z == doctest::Approx(25.0f));
            CHECK(std::abs(body.velocity.y) < 1e-3f);
            CHECK(glm::length(body.angularVelocity) < 1e-3f);
            registry.destroy(flies);
        }
    }
}

TEST_CASE("Rotation: a box rests on a small bump in a flat mesh (#508)") {
    auto mesh = std::make_shared<MeshCollider>();
    const auto square = [&](float half, float y) {
        mesh->addTriangle({-half, y, -half}, {half, y, half}, {half, y, -half});
        mesh->addTriangle({-half, y, -half}, {-half, y, half}, {half, y, half});
    };
    square(5.0f, 0.0f);
    square(0.4f, 0.015f); // So little that the flat part, wider, counts as touching too
    mesh->build();
    Registry registry;
    PhysicsWorld physics;
    put(registry, RigidBody::staticMesh(mesh), glm::vec3(0.0f));
    const Entity box = put(registry, RigidBody::box(glm::vec3(1.0f, 0.25f, 1.0f)), {0.0f, 0.3f, 0.0f});
    run(physics, registry, 120);
    CHECK(registry.get<Transform>(box).position.y == doctest::Approx(0.265f).epsilon(0.01));
}

TEST_CASE("Rotation: a capsule that rocks on another doesn't gain energy (#508)") {
    Registry registry;
    PhysicsWorld physics;
    const auto lying = [](float angle, const glm::vec3& axis) {
        return glm::angleAxis(1.5708f + angle, axis);
    };
    const auto lossless = [](RigidBody body) {
        body.angularDamping = body.linearDamping = 0.0f;
        body.canSleep = false; // Nor what stops the slow ones
        return body;
    };
    put(registry, lossless(RigidBody::capsule(0.6f, 3.0f, 0.0f)), glm::vec3(0.0f), lying(0.0f, {1, 0, 0}));
    const Entity rocking = put(registry, lossless(RigidBody::capsule(0.25f, 1.2f)), {0.0f, 0.86f, 0.0f},
                               lying(0.15f, {0, 0, 1}));
    const auto widest = [&](int steps) {
        float most = 0.0f;
        for (int i = 0; i < steps; ++i) {
            physics.step(registry, kDt);
            most = std::max(most, std::abs(up(registry, rocking).y));
        }
        return most;
    };
    const float first = widest(120);
    widest(360);
    const float last = widest(120);
    CHECK(first > 0.3f);
    CHECK(last < first * 1.08f); // With normals from the start of the step it has fallen off by now
    CHECK(last > first * 0.8f);
}
