#include <doctest/doctest.h>

#include <mge/core/Jobs.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/serial/Scene.h>
#include <mge/physics/CharacterController.h>
#include <mge/physics/MeshCollider.h>
#include <mge/physics/PhysicsReflection.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/Rebase.h>
#include <mge/physics/RigidBody.h>
#include <mge/physics/SoftBody.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

// Ropes and cloths (#512)

using namespace mge;

namespace {

    constexpr float kDt = 1.0f / 60.0f;

    struct Scene {
        Registry registry;
        PhysicsWorld physics;

        void floor() {
            physics.setVoxels([](const glm::ivec3& p) { return p.y < 0; });
        }
        Entity put(const SoftBody& soft) {
            const Entity entity = registry.create();
            registry.add<SoftBody>(entity, soft);
            return entity;
        }
        Entity put(const RigidBody& body, const glm::vec3& position,
                   const glm::quat& rotation = {1.0f, 0.0f, 0.0f, 0.0f}) {
            const Entity entity = registry.create();
            registry.add<Transform>(entity, position);
            registry.get<Transform>(entity).rotation = rotation;
            registry.add<RigidBody>(entity, body);
            return entity;
        }
        SoftBody& soft(Entity entity) { return registry.get<SoftBody>(entity); }
        void run(float seconds) {
            for (int i = static_cast<int>(std::lround(seconds / kDt)); i > 0; --i) {
                physics.step(registry, kDt);
            }
        }
    };

    // The links that are farthest from their length, as a share of it
    float worstLink(const SoftBody& soft) {
        float worst = 0.0f;
        const auto check = [&](std::uint32_t a, std::uint32_t b, float length) {
            worst =
                std::max(worst, std::abs(glm::length(soft.positions[b] - soft.positions[a]) / length - 1.0f));
        };
        for (int row = 0; row < soft.rows; ++row) {
            for (int column = 0; column < soft.columns; ++column) {
                if (column + 1 < soft.columns) {
                    check(soft.particle(column, row), soft.particle(column + 1, row), soft.spacing.x);
                }
                if (row + 1 < soft.rows) {
                    check(soft.particle(column, row), soft.particle(column, row + 1), soft.spacing.y);
                }
            }
        }
        return worst;
    }

    float fastest(const SoftBody& soft) {
        float speed = 0.0f;
        for (const glm::vec3& velocity : soft.velocities) {
            speed = std::max(speed, glm::length(velocity));
        }
        return speed;
    }

    float lowest(const SoftBody& soft) {
        float y = 1e9f;
        for (const glm::vec3& position : soft.positions) {
            y = std::min(y, position.y);
        }
        return y;
    }

    std::shared_ptr<const MeshCollider> hills() {
        auto mesh = std::make_shared<MeshCollider>();
        const auto height = [](int x, int z) {
            return glm::vec3(static_cast<float>(x) * 0.5f,
                             0.3f * std::sin(static_cast<float>(x) * 0.7f) * std::cos(static_cast<float>(z)),
                             static_cast<float>(z) * 0.5f);
        };
        for (int x = -8; x < 8; ++x) {
            for (int z = -8; z < 8; ++z) {
                mesh->addTriangle(height(x, z), height(x, z + 1), height(x + 1, z + 1));
                mesh->addTriangle(height(x, z), height(x + 1, z + 1), height(x + 1, z));
            }
        }
        mesh->build();
        return mesh;
    }

} // namespace

TEST_CASE("Soft body: a rope keeps its length while it swings (#512)") {
    Scene scene;
    SoftBody rope = SoftBody::rope({0.0f, 10.0f, 0.0f}, {4.0f, 10.0f, 0.0f}, 41);
    rope.pin(0);
    const Entity entity = scene.put(rope);
    float worst = 0.0f;
    for (int i = 0; i < 300; ++i) {
        scene.physics.step(scene.registry, kDt);
        worst = std::max(worst, worstLink(scene.soft(entity)));
    }
    CHECK(worst < 0.002f);
    CHECK(scene.soft(entity).positions[0] == glm::vec3(0.0f, 10.0f, 0.0f));
    scene.run(20.0f);
    // In the end it hangs straight down, and sleeps
    CHECK(scene.soft(entity).positions.back().y == doctest::Approx(6.0f).epsilon(0.001));
    CHECK(scene.soft(entity).sleeping);
}

TEST_CASE("Soft body: a long rope doesn't stretch under its own weight (#512)") {
    Scene scene;
    SoftBody rope = SoftBody::rope({0.0f, 30.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 301);
    rope.canSleep = false;
    rope.pin(0);
    const Entity entity = scene.put(rope);
    scene.run(2.0f);
    CHECK(lowest(scene.soft(entity)) == doctest::Approx(0.0f).epsilon(0.02));
    CHECK(worstLink(scene.soft(entity)) < 0.002f);
}

TEST_CASE("Soft body: a pendulum of a rope swings as fast as it should (#512)") {
    // Two particles: a simple pendulum. The period of small swings is 2 pi sqrt(L / g).
    Scene scene;
    SoftBody rope = SoftBody::rope({0.0f, 5.0f, 0.0f}, {0.0998334f, 4.0049958f, 0.0f}, 2);
    rope.pin(0);
    rope.damping = 0.0f;
    rope.drag = 0.0f;
    const Entity entity = scene.put(rope);
    std::vector<float> crossings;
    float x = 0.1f;
    for (int i = 1; i <= 600; ++i) {
        scene.physics.step(scene.registry, kDt);
        const float now = scene.soft(entity).positions[1].x;
        if (x > 0.0f && now <= 0.0f) {
            crossings.push_back((static_cast<float>(i) - 1.0f + x / (x - now)) * kDt);
        }
        x = now;
    }
    REQUIRE(crossings.size() > 5);
    const float period = (crossings.back() - crossings.front()) / static_cast<float>(crossings.size() - 1);
    CHECK(period == doctest::Approx(2.0f * 3.14159265f * std::sqrt(1.0f / 28.0f)).epsilon(0.01));
}

TEST_CASE("Soft body: a rope of extra length hangs like a catenary (#512)") {
    Scene scene;
    SoftBody rope = SoftBody::rope({-1.0f, 3.0f, 0.0f}, {1.0f, 3.0f, 0.0f}, 41, 3.0f);
    CHECK(worstLink(rope) < 0.01f);
    rope.pin(0);
    rope.pin(40);
    const Entity entity = scene.put(rope);
    scene.run(8.0f);
    // Of length 3 between points at 2: 2 a sinh(1 / a) = 3, sag = a cosh(1 / a) - a
    const float a = 0.61632f;
    CHECK(3.0f - lowest(scene.soft(entity)) == doctest::Approx(a * std::cosh(1.0f / a) - a).epsilon(0.01));
}

TEST_CASE("Soft body: stretch is a share of the length per newton (#512)") {
    Scene scene;
    SoftBody rope = SoftBody::rope({0.0f, 5.0f, 0.0f}, {0.0f, 4.0f, 0.0f}, 2);
    rope.mass = 2.0f; // Half of it hangs from the link: 28 N
    rope.stretch = 0.002f;
    rope.damping = 5.0f;
    rope.pin(0);
    const Entity entity = scene.put(rope);
    scene.run(5.0f);
    CHECK(5.0f - scene.soft(entity).positions[1].y == doctest::Approx(1.056f).epsilon(0.002));
}

TEST_CASE("Soft body: stiffness is that of a beam (#512)") {
    // A beam that is held at one end, with its weight q per metre, bends by q L^4 / (8 EI) at the other
    Scene scene;
    SoftBody rod = SoftBody::rope({0.0f, 5.0f, 0.0f}, {1.0f, 5.0f, 0.0f}, 11, 0.0f, 0.02f, 0.2f);
    rod.stiffness = 14.0f;
    rod.damping = 4.0f;
    rod.pin(0);
    rod.pin(1);
    const Entity entity = scene.put(rod);
    scene.run(5.0f);
    const float weight = 0.2f * 28.0f / 1.1f; // The end particles count for a whole piece
    const float length = 0.95f;
    CHECK(5.0f - scene.soft(entity).positions.back().y ==
          doctest::Approx(weight * std::pow(length, 4.0f) / (8.0f * 14.0f)).epsilon(0.15));
}

TEST_CASE("Soft body: a rope falls on voxels and comes to rest (#512)") {
    Scene scene;
    scene.floor();
    SoftBody rope = SoftBody::rope({0.3f, 3.0f, 0.2f}, {2.3f, 1.0f, 1.2f}, 31);
    const Entity entity = scene.put(rope);
    for (int i = 0; i < 300; ++i) {
        scene.physics.step(scene.registry, kDt);
        REQUIRE(lowest(scene.soft(entity)) > 0.029f);
    }
    CHECK(worstLink(scene.soft(entity)) < 0.01f);
    CHECK(scene.soft(entity).sleeping);
    for (const glm::vec3& position : scene.soft(entity).positions) {
        CHECK(position.y < 0.06f);
    }
}

TEST_CASE("Soft body: a rope doesn't catch on the seams between blocks (#512)") {
    // It slides over them as it would over one plane
    Scene scene;
    scene.floor();
    SoftBody rope = SoftBody::rope({0.0f, 0.03f, 0.5f}, {3.0f, 0.03f, 0.5f}, 31);
    rope.friction = 0.0f;
    rope.damping = 0.0f;
    rope.drag = 0.0f;
    std::fill(rope.velocities.begin(), rope.velocities.end(), glm::vec3(4.0f, 0.0f, 1.0f));
    const Entity entity = scene.put(rope);
    scene.run(2.0f);
    const SoftBody& soft = scene.soft(entity);
    CHECK(soft.positions[0].x == doctest::Approx(8.0f).epsilon(0.01));
    CHECK(soft.positions[0].z == doctest::Approx(2.5f).epsilon(0.01));
    for (const glm::vec3& position : soft.positions) {
        CHECK(position.y == doctest::Approx(0.03f).epsilon(0.05));
    }
}

TEST_CASE("Soft body: friction stops a rope like a block (#512)") {
    Scene scene;
    scene.floor();
    SoftBody rope = SoftBody::rope({0.0f, 0.03f, 0.5f}, {3.0f, 0.03f, 0.5f}, 31);
    rope.friction = 0.5f; // With that of voxels, 0.5
    rope.damping = 0.0f;
    rope.drag = 0.0f;
    std::fill(rope.velocities.begin(), rope.velocities.end(), glm::vec3(0.0f, 0.0f, 4.0f));
    const Entity entity = scene.put(rope);
    scene.run(2.0f);
    // v^2 / (2 mu g)
    CHECK(scene.soft(entity).positions[15].z - 0.5f == doctest::Approx(16.0f / 28.0f).epsilon(0.05));
}

TEST_CASE("Soft body: a rope hangs over a box, over an edge that lies between its particles (#512)") {
    Scene scene;
    scene.put(RigidBody::box({0.2f, 0.2f, 1.0f}, 0.0f), {0.03f, 1.5f, 0.0f});
    const Entity entity = scene.put(SoftBody::rope({-1.5f, 2.0f, 0.0f}, {1.5f, 2.0f, 0.0f}, 16));
    scene.run(10.0f);
    const SoftBody& soft = scene.soft(entity);
    CHECK(worstLink(soft) < 0.03f);
    // Its middle lies on the box, and the ends hang at its sides
    CHECK(soft.positions[8].y == doctest::Approx(1.73f).epsilon(0.01));
    CHECK(soft.positions.front().y < 0.9f);
    CHECK(soft.positions.back().y < 0.9f);
    // No piece of it goes deep into the box
    for (std::size_t i = 0; i + 1 < soft.positions.size(); ++i) {
        for (float t = 0.0f; t < 1.0f; t += 0.1f) {
            const glm::vec3 place = glm::mix(soft.positions[i], soft.positions[i + 1], t);
            const glm::vec3 depth =
                glm::vec3(0.2f, 0.2f, 1.0f) - glm::abs(place - glm::vec3(0.03f, 1.5f, 0.0f));
            CHECK(std::min({depth.x, depth.y, depth.z}) < 0.01f);
        }
    }
}

TEST_CASE("Soft body: a cloth hangs from two corners and comes to rest (#512)") {
    for (const int side : {11, 31}) {
        CAPTURE(side);
        Scene scene;
        SoftBody cloth =
            SoftBody::cloth({0.0f, 3.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f}, side, side);
        cloth.pin(cloth.particle(0));
        cloth.pin(cloth.particle(side - 1));
        const Entity entity = scene.put(cloth);
        scene.run(12.0f);
        CHECK(scene.soft(entity).sleeping);
        CHECK(worstLink(scene.soft(entity)) < 0.04f);
        CHECK(lowest(scene.soft(entity)) == doctest::Approx(0.95f).epsilon(0.06));
    }
}

TEST_CASE("Soft body: a tablecloth over a box (#512)") {
    Scene scene;
    scene.put(RigidBody::box(glm::vec3(0.5f), 0.0f), {0.0f, 0.5f, 0.0f});
    const Entity entity =
        scene.put(SoftBody::cloth({-1.0f, 1.5f, -1.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f}, 21, 21));
    scene.run(8.0f);
    const SoftBody& soft = scene.soft(entity);
    CHECK(soft.sleeping);
    CHECK(worstLink(soft) < 0.05f);
    CHECK(soft.positions[soft.particle(10, 10)].y == doctest::Approx(1.02f).epsilon(0.005));
    // The sides hang 0.5 m down, and the corners farther
    CHECK(soft.positions[soft.particle(10, 0)].y == doctest::Approx(0.52f).epsilon(0.1));
    CHECK(soft.positions[soft.particle(0, 0)].y < 0.4f);
    for (const glm::vec3& position : soft.positions) {
        const glm::vec3 depth = glm::vec3(0.5f) - glm::abs(position - glm::vec3(0.0f, 0.5f, 0.0f));
        CHECK(std::min({depth.x, depth.y, depth.z}) < -0.01f);
    }
}

TEST_CASE("Soft body: a cloth collides with every shape (#512)") {
    const glm::quat tilted = glm::angleAxis(0.5f, glm::vec3(0.0f, 0.0f, 1.0f));
    struct Case {
        RigidBody body;
        glm::vec3 position;
        glm::quat rotation;
        float top;
    };
    const std::vector<Case> cases{
        {RigidBody::sphere(0.5f, 0.0f), {0.0f, 0.5f, 0.0f}, tilted, 1.0f},
        {RigidBody::capsule(0.3f, 1.4f, 0.0f), {0.0f, 0.7f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f}, 1.4f},
        {RigidBody::box({0.8f, 0.1f, 0.8f}, 0.0f), {0.0f, 1.0f, 0.0f}, tilted, 1.0f + 0.1f / std::cos(0.5f)},
        {RigidBody::staticMesh(hills()), {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f}, 1.0f},
    };
    for (const Case& shape : cases) {
        CAPTURE(static_cast<int>(shape.body.shape));
        Scene scene;
        const Entity body = scene.put(shape.body, shape.position, shape.rotation);
        SoftBody cloth =
            SoftBody::cloth({-0.8f, 2.0f, -0.8f}, {1.6f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.6f}, 17, 17);
        cloth.friction = 1.0f;
        const Entity entity = scene.put(cloth);
        scene.run(3.0f);
        // It lies on top
        const SoftBody& soft = scene.soft(entity);
        CHECK(soft.positions[soft.particle(8, 8)].y == doctest::Approx(shape.top + 0.02f).epsilon(0.03));
        CHECK(worstLink(soft) < 0.06f);
        // Nothing of it is inside: a ray from above meets the cloth before the body
        for (const glm::vec3& position : soft.positions) {
            const auto hit = scene.physics.raycast(scene.registry, Ray(position, {0.0f, 1.0f, 0.0f}), 5.0f);
            const bool under = hit && hit->entity == body && hit->distance < 0.05f;
            CHECK_FALSE(under);
        }
    }
}

TEST_CASE("Soft body: a fast cloth doesn't go through a thin plate (#512)") {
    Scene scene;
    scene.put(RigidBody::box({3.0f, 0.02f, 3.0f}, 0.0f), {0.0f, 0.0f, 0.0f});
    SoftBody cloth = SoftBody::cloth({-1.0f, 3.0f, -1.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f}, 15, 15);
    cloth.drag = 0.0f;
    std::fill(cloth.velocities.begin(), cloth.velocities.end(), glm::vec3(5.0f, -80.0f, 0.0f));
    const Entity entity = scene.put(cloth);
    for (int i = 0; i < 60; ++i) {
        scene.physics.step(scene.registry, kDt);
        REQUIRE(lowest(scene.soft(entity)) > 0.035f);
    }
}

TEST_CASE("Soft body: a cloth in the way of a character is pushed aside (#512)") {
    Scene scene;
    SoftBody cloth = SoftBody::cloth({-1.0f, 2.2f, 0.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, -2.0f, 0.0f}, 21, 21);
    for (int column = 0; column < cloth.columns; ++column) {
        cloth.pin(cloth.particle(column));
    }
    const Entity entity = scene.put(cloth);
    scene.run(1.0f);
    REQUIRE(scene.soft(entity).sleeping);

    const Entity player = scene.registry.create();
    scene.registry.add<Transform>(player).position = {0.0f, 0.0f, 2.0f};
    scene.registry.add<CharacterController>(player).previousPosition = {0.0f, 0.0f, 2.0f};
    float farthest = 0.0f;
    for (int i = 0; i < 120; ++i) {
        Transform& transform = scene.registry.get<Transform>(player);
        scene.registry.get<CharacterController>(player).previousPosition = transform.position;
        transform.position.z -= 2.0f * kDt;
        scene.physics.step(scene.registry, kDt);
        for (const glm::vec3& position : scene.soft(entity).positions) {
            farthest = std::min(farthest, position.z);
            const glm::vec2 aside(position.x - transform.position.x, position.z - transform.position.z);
            if (position.y > 0.3f && position.y < 1.5f) {
                REQUIRE(glm::length(aside) > 0.3f);
            }
        }
    }
    CHECK(farthest < -0.5f);
}

TEST_CASE("Soft body: what is pinned to an entity follows it (#512)") {
    Scene scene;
    const Entity hand = scene.registry.create();
    scene.registry.add<Transform>(hand).position = {1.0f, 4.0f, 0.0f};
    SoftBody rope = SoftBody::rope({1.5f, 4.0f, 0.0f}, {1.5f, 3.0f, 0.0f}, 11);
    rope.pin(0, scene.registry, hand);
    CHECK(rope.pinned(0));
    CHECK_FALSE(rope.pinned(1));
    const Entity entity = scene.put(rope);
    scene.run(1.0f);
    REQUIRE(scene.soft(entity).sleeping);

    // Half a turn around y takes the pin to the other side
    scene.registry.get<Transform>(hand).rotation = glm::angleAxis(3.14159265f, glm::vec3(0.0f, 1.0f, 0.0f));
    scene.physics.step(scene.registry, kDt);
    CHECK(glm::length(scene.soft(entity).positions[0] - glm::vec3(0.5f, 4.0f, 0.0f)) < 1e-4f);
    CHECK_FALSE(scene.soft(entity).sleeping);
    CHECK(scene.soft(entity).previousPositions[0].x == doctest::Approx(1.5f));

    // A child follows its parent
    const Entity child = scene.registry.create();
    scene.registry.add<Transform>(child).position = {0.0f, 1.0f, 0.0f};
    scene.registry.add<Parent>(child).entity = hand;
    TransformSystem::update(scene.registry);
    scene.soft(entity).pins[0] = {0, child, glm::vec3(0.0f)};
    scene.physics.step(scene.registry, kDt);
    CHECK(glm::length(scene.soft(entity).positions[0] - glm::vec3(1.0f, 5.0f, 0.0f)) < 1e-4f);

    // Without its hand it falls
    scene.run(4.0f);
    scene.registry.destroy(child);
    scene.run(1.0f);
    CHECK(scene.soft(entity).pins.empty());
    CHECK(scene.soft(entity).positions[0].y < 0.0f);
}

TEST_CASE("Soft body: pins can be moved and removed, and wrong ones do nothing (#512)") {
    Scene scene;
    SoftBody rope = SoftBody::rope({0.0f, 4.0f, 0.0f}, {1.0f, 4.0f, 0.0f}, 11);
    rope.pin(0);
    rope.pin(0);
    CHECK(rope.pins.size() == 1);
    rope.pin(99);
    rope.pin(10, scene.registry, kNullEntity);
    CHECK(rope.pins.size() == 1);
    rope.pins.push_back({99, kNullEntity, glm::vec3(0.0f)});
    const Entity entity = scene.put(rope);
    scene.run(0.5f);
    CHECK(scene.soft(entity).pins.size() == 1);
    CHECK(scene.soft(entity).positions[0].y == doctest::Approx(4.0f));
    scene.soft(entity).unpin(0);
    scene.run(0.5f);
    CHECK(scene.soft(entity).positions[0].y < 3.0f);
}

TEST_CASE("Soft body: wind lifts a flag, and wakes it up (#512)") {
    Scene scene;
    SoftBody flag =
        SoftBody::cloth({0.0f, 3.0f, 0.0f}, {1.5f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 16, 11, 0.2f);
    for (int row = 0; row < flag.rows; ++row) {
        flag.pin(flag.particle(0, row));
    }
    const Entity entity = scene.put(flag);
    scene.run(12.0f);
    const std::uint32_t corner = flag.particle(15, 10);
    CHECK(scene.soft(entity).positions[corner].x < 0.9f);
    REQUIRE(scene.soft(entity).sleeping);

    scene.physics.settings().wind = {25.0f, 0.0f, 3.0f};
    scene.run(0.3f);
    CHECK_FALSE(scene.soft(entity).sleeping);
    float mean = 0.0f;
    for (int i = 0; i < 240; ++i) {
        scene.physics.step(scene.registry, kDt);
        mean += scene.soft(entity).positions[corner].x / 240.0f;
    }
    CHECK(mean > 1.2f);
    CHECK(worstLink(scene.soft(entity)) < 0.05f);
}

TEST_CASE("Soft body: air can't push a cloth faster than it blows (#512)") {
    Scene scene;
    scene.physics.settings().gravity = glm::vec3(0.0f);
    scene.physics.settings().wind = {0.0f, 0.0f, 10.0f};
    // So light that the wind takes it along at once
    SoftBody cloth =
        SoftBody::cloth({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 6, 6, 0.0001f);
    cloth.damping = 0.0f;
    const Entity entity = scene.put(cloth);
    for (int i = 0; i < 60; ++i) {
        scene.physics.step(scene.registry, kDt);
        REQUIRE(fastest(scene.soft(entity)) < 10.5f);
    }
    CHECK(scene.soft(entity).velocities[0].z == doctest::Approx(10.0f).epsilon(0.05));
}

TEST_CASE("Soft body: a sleeping cloth wakes up when what it lies on moves or goes away (#512)") {
    for (const bool removed : {true, false}) {
        CAPTURE(removed);
        Scene scene;
        const Entity table = scene.put(RigidBody::box({2.0f, 0.5f, 2.0f}, 0.0f), {0.0f, 1.0f, 0.0f});
        const Entity entity =
            scene.put(SoftBody::cloth({-1.0f, 1.6f, -1.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f}, 11, 11));
        scene.run(3.0f);
        REQUIRE(scene.soft(entity).sleeping);
        const float height = scene.soft(entity).positions[0].y;
        scene.run(5.0f);
        CHECK(scene.soft(entity).positions[0].y == height); // It doesn't creep
        if (removed) {
            scene.registry.destroy(table);
            scene.run(1.0f);
            CHECK(scene.soft(entity).positions[0].y < 0.5f);
        } else {
            scene.registry.get<RigidBody>(table).velocity = {0.0f, 0.0f, 0.0f};
            scene.registry.get<Transform>(table).position.y += 0.2f;
            scene.run(0.1f);
            CHECK_FALSE(scene.soft(entity).sleeping);
            CHECK(lowest(scene.soft(entity)) > 1.71f);
        }
    }
}

TEST_CASE("Soft body: the same with worker threads, and from run to run (#512)") {
    const auto run = [](JobSystem* jobs) {
        Scene scene;
        scene.floor();
        std::vector<Entity> all;
        scene.put(RigidBody::sphere(0.4f, 0.0f), {0.0f, 0.4f, 0.0f});
        for (int i = 0; i < 6; ++i) {
            const float z = static_cast<float>(i) * 0.3f;
            all.push_back(scene.put(
                SoftBody::cloth({-1.0f, 1.0f + z, -1.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f}, 12, 12)));
            all.push_back(scene.put(SoftBody::rope({-1.0f, 2.0f, z}, {1.0f, 2.0f, z}, 20)));
        }
        for (int i = 0; i < 90; ++i) {
            scene.physics.step(scene.registry, kDt, jobs);
        }
        std::vector<glm::vec3> result;
        for (const Entity entity : all) {
            const SoftBody& soft = scene.soft(entity);
            result.insert(result.end(), soft.positions.begin(), soft.positions.end());
        }
        return result;
    };
    JobSystem jobs(3);
    const std::vector<glm::vec3> alone = run(nullptr);
    CHECK(alone == run(&jobs));
    CHECK(alone == run(nullptr));
}

TEST_CASE("Soft body: rebasing moves all of it (#512)") {
    Scene moved, still;
    const glm::vec3 shift(64.0f, 0.0f, -32.0f);
    SoftBody rope = SoftBody::rope({64.0f, 4.0f, -32.0f}, {65.0f, 4.0f, -32.0f}, 11);
    rope.pin(0);
    const Entity a = still.put(rope);
    const Entity b = moved.put(rope);
    still.run(0.5f);
    moved.run(0.5f);
    rebasePhysics(moved.registry, shift);
    CHECK(glm::length(moved.soft(b).previousPositions[5] + shift - still.soft(a).previousPositions[5]) <
          1e-4f);
    still.run(0.5f);
    moved.run(0.5f);
    CHECK(moved.soft(b).positions[0] == glm::vec3(0.0f, 4.0f, 0.0f));
    CHECK(glm::length(moved.soft(b).positions[10] + shift - still.soft(a).positions[10]) < 0.02f);
}

TEST_CASE("Soft body: broken ones are left alone, and what is missing is filled in (#512)") {
    Scene scene;
    const Entity empty = scene.put(SoftBody());
    SoftBody few = SoftBody::rope({0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, 5);
    few.positions.pop_back();
    CHECK_FALSE(few.valid());
    const Entity wrong = scene.put(few);
    SoftBody bare = SoftBody::rope({0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, 5);
    bare.velocities.clear();
    bare.previousPositions.clear();
    CHECK(bare.valid());
    const Entity good = scene.put(bare);
    // Particles in the same place have no direction, but nothing breaks
    SoftBody point = SoftBody::rope({0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, 5);
    std::fill(point.positions.begin(), point.positions.end(), glm::vec3(0.0f));
    const Entity crumpled = scene.put(point);
    scene.run(0.5f);
    CHECK(scene.soft(empty).positions.empty());
    CHECK(scene.soft(wrong).positions[0].y == 1.0f);
    CHECK(scene.soft(good).positions[0].y < 0.0f);
    CHECK(std::isfinite(scene.soft(crumpled).positions[4].x));
}

TEST_CASE("Soft body: scenes keep them, with their pins (#512)") {
    Reflection reflection;
    registerCoreComponents(reflection);
    registerPhysicsComponents(reflection);
    Scene scene;
    const Entity hand = scene.registry.create();
    scene.registry.add<Transform>(hand).position = {0.0f, 2.0f, 0.0f};
    SoftBody cloth = SoftBody::cloth({0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 4, 3);
    cloth.stiffness = 0.01f;
    cloth.pin(0, scene.registry, hand);
    cloth.pin(3);
    scene.put(cloth);

    Registry loaded;
    loaded.create(); // So that the entities get other numbers
    const SceneLoadResult result = loadScene(loaded, reflection, saveScene(scene.registry, reflection));
    REQUIRE(result);
    CHECK(result.warnings.empty());
    int count = 0;
    loaded.each<SoftBody>([&](Entity, SoftBody& soft) {
        ++count;
        CHECK(soft.positions == cloth.positions);
        CHECK(soft.rows == 3);
        CHECK(soft.stiffness == 0.01f);
        REQUIRE(soft.pins.size() == 2);
        CHECK(soft.pins[0].entity != hand);
        CHECK(loaded.get<Transform>(soft.pins[0].entity).position.y == 2.0f);
        CHECK(soft.pins[1].entity.isNull());
        CHECK(soft.pins[1].offset == cloth.positions[3]);
    });
    CHECK(count == 1);
}

TEST_CASE("Soft body: meshes to draw them (#512)") {
    SoftBody rope = SoftBody::rope({0.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f}, 5, 0.0f, 0.1f);
    SoftBody cloth = SoftBody::cloth({0.0f, 1.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 5, 3);
    for (glm::vec3& position : rope.previousPositions) {
        position.z -= 1.0f;
    }
    MeshData mesh;
    buildSoftBodyMesh(rope, 0.25f, mesh);
    CHECK(mesh.validate().empty());
    // Around its line, and between its two last steps
    for (std::size_t i = 0; i < mesh.positions.size(); ++i) {
        const glm::vec2 aside(mesh.positions[i].y - 1.0f, mesh.positions[i].z + 0.75f);
        CHECK(glm::length(aside) < 0.1001f);
        CHECK(mesh.positions[i].x > -0.001f);
        CHECK(mesh.positions[i].x < 2.001f);
        CHECK(glm::length(mesh.normals[i]) == doctest::Approx(1.0f));
    }
    // Triangles face the way of their normals
    const auto facing = [](const MeshData& data) {
        bool good = !data.indices.empty();
        for (std::size_t i = 0; i < data.indices.size(); i += 3) {
            const auto a = data.indices[i], b = data.indices[i + 1], c = data.indices[i + 2];
            const glm::vec3 normal =
                glm::cross(data.positions[b] - data.positions[a], data.positions[c] - data.positions[a]);
            good = good && glm::dot(normal, data.normals[a] + data.normals[b] + data.normals[c]) > 0.0f;
        }
        return good;
    };
    CHECK(facing(mesh));

    buildSoftBodyMesh(cloth, 1.0f, mesh, {8, 2, glm::vec4(1.0f, 0.0f, 0.0f, 1.0f), glm::vec2(2.0f, 1.0f)});
    CHECK(mesh.validate().empty());
    CHECK(mesh.positions.size() == 2 * 15);
    CHECK(mesh.triangleCount() == 2 * 2 * 8);
    CHECK(facing(mesh));
    CHECK(mesh.colors[0] == glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
    // As a picture on a wall, seen from +z: up is v
    CHECK(mesh.normals[0].z == doctest::Approx(1.0f));
    CHECK(mesh.uvs[0] == glm::vec2(0.0f, 1.0f));
    CHECK(mesh.uvs[14] == glm::vec2(2.0f, 0.0f));

    buildSoftBodyMesh(SoftBody(), 1.0f, mesh);
    CHECK(mesh.positions.empty());
}

TEST_CASE("Soft body: what lies on something that moves goes along with it (#512)") {
    Scene scene;
    RigidBody belt = RigidBody::box({4.0f, 0.5f, 4.0f}, 0.0f);
    belt.friction = 1.0f;
    belt.velocity = {1.0f, 0.5f, 0.0f};
    const Entity table = scene.put(belt, {0.0f, 1.0f, 0.0f});
    belt.friction = 0.0f; // Another that is as slippery as ice
    const Entity ice = scene.put(belt, {0.0f, 1.0f, 20.0f});
    SoftBody cloth =
        SoftBody::cloth({-0.5f, 1.53f, -0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 8, 8, 1.0f);
    cloth.drag = 0.0f;
    const Entity carried = scene.put(cloth);
    cloth.shift({0.0f, 0.0f, 20.0f});
    const Entity left = scene.put(cloth);
    scene.run(2.0f);
    CHECK(scene.registry.get<Transform>(table).position.x == doctest::Approx(2.0f).epsilon(0.01));
    CHECK(scene.registry.get<Transform>(ice).position.x == doctest::Approx(2.0f).epsilon(0.01));
    CHECK(scene.soft(carried).positions[0].x == doctest::Approx(1.5f).epsilon(0.04));
    CHECK(scene.soft(carried).positions[0].y == doctest::Approx(2.52f).epsilon(0.005));
    CHECK(scene.soft(left).positions[0].x == doctest::Approx(-0.5f).epsilon(0.05));
}

TEST_CASE("Soft body: asleep, it draws the same for ever, and wakes when its support turns or jumps (#512)") {
    for (const bool turns : {true, false}) {
        CAPTURE(turns);
        Scene scene;
        const Entity table = scene.put(RigidBody::box({2.0f, 0.5f, 2.0f}, 0.0f), {0.0f, 1.0f, 0.0f});
        SoftBody cloth =
            SoftBody::cloth({-1.0f, 1.6f, -1.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f}, 11, 11);
        cloth.pin(0);
        const Entity entity = scene.put(cloth);
        scene.run(4.0f);
        REQUIRE(scene.soft(entity).sleeping);
        CHECK(scene.soft(entity).previousPositions == scene.soft(entity).positions);
        const std::vector<glm::vec3> asleep = scene.soft(entity).positions;
        scene.run(10.0f);
        CHECK(scene.soft(entity).positions == asleep);

        Transform& transform = scene.registry.get<Transform>(table);
        if (turns) {
            transform.rotation = glm::angleAxis(0.2f, glm::vec3(0.0f, 0.0f, 1.0f));
        } else {
            transform.position.x += 0.5f;
        }
        scene.physics.step(scene.registry, kDt);
        CHECK_FALSE(scene.soft(entity).sleeping);
    }
}

TEST_CASE("Soft body: losing a pin wakes it at once (#512)") {
    for (const bool destroyed : {true, false}) {
        CAPTURE(destroyed);
        Scene scene;
        const Entity hand = scene.registry.create();
        scene.registry.add<Transform>(hand).position = {0.0f, 4.0f, 0.0f};
        SoftBody rope = SoftBody::rope({0.0f, 4.0f, 0.0f}, {0.0f, 3.0f, 0.0f}, 11);
        rope.pin(0, scene.registry, hand);
        const Entity entity = scene.put(rope);
        scene.run(2.0f);
        REQUIRE(scene.soft(entity).sleeping);
        if (destroyed) {
            scene.registry.destroy(hand);
        } else {
            scene.soft(entity).unpin(0);
        }
        scene.physics.step(scene.registry, kDt);
        CHECK_FALSE(scene.soft(entity).sleeping);
        CHECK(scene.soft(entity).velocities[0].y < -0.1f);
    }
}

TEST_CASE("Soft body: inside a wall it goes out through the nearest open side (#512)") {
    Scene scene;
    scene.physics.settings().gravity = glm::vec3(0.0f);
    // Two blocks thick, from x = 0 to 2
    scene.physics.setVoxels([](const glm::ivec3& p) { return p.x == 0 || p.x == 1; });
    const Entity left = scene.put(SoftBody::rope({0.8f, 0.2f, 0.5f}, {0.8f, 0.8f, 0.5f}, 5));
    const Entity right = scene.put(SoftBody::rope({1.2f, 0.2f, 0.5f}, {1.2f, 0.8f, 0.5f}, 5));
    scene.physics.step(scene.registry, kDt);
    CHECK(scene.soft(left).positions[2].x == doctest::Approx(0.75f)); // Little by little
    scene.run(1.0f);
    CHECK(scene.soft(left).positions[2].x < 0.0f);
    CHECK(scene.soft(right).positions[2].x > 2.0f);
    // Without getting any speed from it
    CHECK(scene.soft(left).positions[2].x > -0.05f);
    CHECK(scene.soft(right).positions[2].x < 2.05f);

    // And one exactly on the lower surface of a ceiling, that is pushed up, stays below
    scene.physics.setVoxels([](const glm::ivec3& p) { return p.y >= 3; });
    scene.physics.settings().gravity = {0.0f, 28.0f, 0.0f};
    SoftBody rope = SoftBody::rope({0.2f, 3.0f, 0.5f}, {0.8f, 3.0f, 0.5f}, 5);
    const Entity under = scene.put(rope);
    scene.run(1.0f);
    CHECK(scene.soft(under).positions[2].y == doctest::Approx(2.97f).epsilon(0.002));
}

TEST_CASE("Soft body: wind on a rope (#512)") {
    const auto blown = [](const glm::vec3& wind, float mass) {
        Scene scene;
        scene.physics.settings().gravity = glm::vec3(0.0f);
        scene.physics.settings().wind = wind;
        SoftBody rope = SoftBody::rope({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 11, 0.0f, 0.03f, mass);
        rope.damping = 0.0f;
        const Entity entity = scene.put(rope);
        scene.run(0.5f);
        return scene.soft(entity).velocities[5];
    };
    // Across it, not along it
    CHECK(blown({0.0f, 0.0f, 20.0f}, 0.5f).z > 5.0f);
    CHECK(glm::length(blown({20.0f, 0.0f, 0.0f}, 0.5f)) < 0.1f);
    // One that weighs nothing goes as fast as the air, and no faster
    CHECK(blown({0.0f, 0.0f, 20.0f}, 0.0001f).z == doctest::Approx(20.0f).epsilon(0.05));
}

TEST_CASE("Soft body: stiffness holds both sides of a cloth (#512)") {
    const auto droop = [](bool along, float stiffness) {
        Scene scene;
        SoftBody sheet =
            SoftBody::cloth({0.0f, 3.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 9, 9, 0.2f);
        sheet.stiffness = stiffness;
        sheet.damping = 4.0f;
        for (int i = 0; i < 9; ++i) { // Held by two rows, like a plank
            sheet.pin(along ? sheet.particle(0, i) : sheet.particle(i, 0));
            sheet.pin(along ? sheet.particle(1, i) : sheet.particle(i, 1));
        }
        const Entity entity = scene.put(sheet);
        scene.run(3.0f);
        return 3.0f - scene.soft(entity).positions.back().y;
    };
    CHECK(droop(true, 0.0f) > 0.7f);
    CHECK(droop(true, 20.0f) < 0.1f);
    CHECK(droop(false, 20.0f) == doctest::Approx(droop(true, 20.0f)).epsilon(0.1));
}

TEST_CASE("Soft body: a pin that jumps doesn't blow the rope up (#512)") {
    Scene scene;
    const Entity hand = scene.registry.create();
    scene.registry.add<Transform>(hand);
    SoftBody rope = SoftBody::rope({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 21);
    rope.pin(0, scene.registry, hand);
    const Entity entity = scene.put(rope);
    scene.registry.get<Transform>(hand).position = {50.0f, 20.0f, 0.0f};
    scene.physics.step(scene.registry, kDt);
    CHECK(fastest(scene.soft(entity)) < 100.1f);
    scene.run(3.0f);
    CHECK(glm::length(scene.soft(entity).positions[20] - glm::vec3(50.0f, 20.0f, 0.0f)) < 1.05f);
    CHECK(worstLink(scene.soft(entity)) < 0.03f);
}

TEST_CASE("Soft body: something fast takes a cloth along instead of crossing it (#512)") {
    for (const bool turns : {false, true}) {
        CAPTURE(turns);
        Scene scene;
        scene.physics.settings().gravity = glm::vec3(0.0f);
        const Entity cloth = scene.put(
            SoftBody::cloth({-0.4f, 0.4f, 0.0f}, {0.8f, 0.0f, 0.0f}, {0.0f, -0.8f, 0.0f}, 9, 9, 0.2f));
        const Entity bat = scene.put(RigidBody::box({1.0f, 1.0f, 0.1f}, 0.0f), {0.0f, 0.0f, 0.5f});
        if (turns) { // A long one whose far end sweeps over the cloth, 0.6 m in a step
            scene.registry.get<RigidBody>(bat) = RigidBody::box({6.0f, 1.0f, 0.1f}, 0.0f);
            scene.registry.get<Transform>(bat).position = {-5.0f, 0.0f, 0.5f};
            scene.registry.get<RigidBody>(bat).rotates = true;
            scene.registry.get<RigidBody>(bat).angularVelocity = {0.0f, 7.0f, 0.0f};
        } else {
            scene.registry.get<RigidBody>(bat).velocity = {0.0f, 0.0f, -36.0f};
        }
        scene.run(0.05f);
        const Transform& transform = scene.registry.get<Transform>(bat);
        for (const glm::vec3& position : scene.soft(cloth).positions) {
            const glm::vec3 local = glm::conjugate(transform.rotation) * (position - transform.position);
            REQUIRE(local.z < -0.1f);
        }
    }
}
