#include <doctest/doctest.h>

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/serial/Scene.h>
#include <mge/physics/MeshCollider.h>
#include <mge/physics/PhysicsReflection.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/RigidBody.h>
#include <mge/physics/Vehicle.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

// Vehicles, steady forces and rays on the engine's own solver (#511)

using namespace mge;

namespace {

    constexpr float kDt = 1.0f / 60.0f;
    constexpr float kGravity = 28.0f;
    constexpr float kMass = 1200.0f;
    const glm::quat kStraight(1.0f, 0.0f, 0.0f, 0.0f);
    const glm::vec3 kUp(0.0f, 1.0f, 0.0f);

    glm::quat about(const glm::vec3& axis, float degrees) {
        return glm::angleAxis(glm::radians(degrees), axis);
    }

    struct Scene {
        Registry registry;
        PhysicsWorld physics;
        Entity car = kNullEntity;

        explicit Scene(bool voxels = true) {
            if (voxels) {
                physics.setVoxels([](const glm::ivec3& p) { return p.y < 0; });
            }
        }

        Entity put(const RigidBody& body, const glm::vec3& position, const glm::quat& rotation = kStraight) {
            const Entity entity = registry.create();
            registry.add<Transform>(entity, position);
            registry.get<Transform>(entity).rotation = rotation;
            registry.add<RigidBody>(entity, body);
            return entity;
        }
        void putCar(const glm::vec3& position, const glm::quat& rotation = kStraight,
                    Vehicle::Drive drive = Vehicle::Drive::Rear) {
            car = put(RigidBody::box({0.9f, 0.35f, 2.0f}, kMass), position, rotation);
            registry.add<Vehicle>(car, Vehicle::car(1.6f, 2.6f, -0.1f, 0.35f, drive));
        }
        Vehicle& vehicle() { return registry.get<Vehicle>(car); }
        RigidBody& body() { return registry.get<RigidBody>(car); }
        Transform& transform() { return registry.get<Transform>(car); }
        glm::vec3 up() { return transform().rotation * kUp; }
        // Degrees to the right of -z
        float heading() {
            const glm::vec3 ahead = transform().rotation * glm::vec3(0.0f, 0.0f, -1.0f);
            return glm::degrees(std::atan2(ahead.x, -ahead.z));
        }
        // Degrees between where it points and where it goes
        float sliding() {
            const glm::vec3 local = glm::conjugate(transform().rotation) * body().velocity;
            return glm::degrees(std::atan2(std::abs(local.x), -local.z));
        }
        float load() {
            float sum = 0.0f;
            for (const VehicleWheel& wheel : vehicle().wheels) {
                sum += wheel.load;
            }
            return sum;
        }
        void run(float seconds) {
            const int steps = static_cast<int>(std::lround(seconds / kDt));
            for (int i = 0; i < steps; ++i) {
                physics.step(registry, kDt);
            }
        }
        template <typename Check> void run(float seconds, Check&& check) {
            const int steps = static_cast<int>(std::lround(seconds / kDt));
            for (int i = 0; i < steps; ++i) {
                physics.step(registry, kDt);
                check();
            }
        }
    };

    // A flat square of triangles, or with hills
    std::shared_ptr<const MeshCollider> terrain(float hills) {
        auto mesh = std::make_shared<MeshCollider>();
        constexpr int kCells = 40;
        constexpr float kCell = 2.5f;
        const auto corner = [&](int x, int z) {
            const float px = static_cast<float>(x - kCells / 2) * kCell;
            const float pz = static_cast<float>(z - kCells / 2) * kCell;
            return glm::vec3(px, hills * std::cos(pz * 0.12f), pz);
        };
        for (int z = 0; z < kCells; ++z) {
            for (int x = 0; x < kCells; ++x) {
                mesh->addTriangle(corner(x, z), corner(x, z + 1), corner(x + 1, z));
                mesh->addTriangle(corner(x + 1, z), corner(x, z + 1), corner(x + 1, z + 1));
            }
        }
        mesh->build();
        return mesh;
    }

} // namespace

TEST_CASE("RigidBody::addForce pushes during the next step only (#511)") {
    Scene scene(false);
    RigidBody box = RigidBody::box({0.5f, 0.5f, 0.5f}, 2.0f);
    box.gravityScale = box.linearDamping = box.angularDamping = 0.0f;
    SUBCASE("a body that rotates") {}
    SUBCASE("one that doesn't") {
        box.rotates = false;
    }
    const Entity entity = scene.put(box, {0.0f, 0.0f, 0.0f});
    RigidBody& body = scene.registry.get<RigidBody>(entity);
    body.addForce({12.0f, 0.0f, 0.0f});
    scene.physics.step(scene.registry, kDt);
    CHECK(body.velocity.x == doctest::Approx(6.0f * kDt));
    CHECK(body.force == glm::vec3(0.0f));
    scene.run(0.5f);
    CHECK(body.velocity.x == doctest::Approx(6.0f * kDt));
    scene.run(1.0f, [&] { body.addForce({12.0f, 0.0f, 0.0f}); });
    CHECK(body.velocity.x == doctest::Approx(6.0f * (1.0f + kDt)).epsilon(0.02));
}

TEST_CASE("RigidBody::addForce with an offset turns the body, holds it against gravity and wakes it (#511)") {
    Scene scene;
    const Entity entity = scene.put(RigidBody::box({0.5f, 0.5f, 0.5f}, 3.0f), {0.0f, 0.5f, 0.0f});
    RigidBody& body = scene.registry.get<RigidBody>(entity);
    Transform& transform = scene.registry.get<Transform>(entity);
    scene.run(2.0f);
    REQUIRE(body.sleeping);
    body.addForce({0.0f, 3.0f * kGravity * 1.5f, 0.0f});
    scene.physics.step(scene.registry, kDt);
    CHECK_FALSE(body.sleeping);
    CHECK(body.velocity.y > 0.0f);

    transform.position = {0.0f, 5.0f, 0.0f};
    body.velocity = glm::vec3(0.0f);
    body.angularDamping = body.linearDamping = 0.0f;
    for (int i = 0; i < 60; ++i) {
        body.addForce({0.0f, 3.0f * kGravity, 0.0f});
        body.torque.y += 0.25f;
        scene.physics.step(scene.registry, kDt);
    }
    CHECK(transform.position.y == doctest::Approx(5.0f).epsilon(1e-4));
    CHECK(body.angularVelocity.y == doctest::Approx(0.25f / body.inertia().y).epsilon(1e-3));
    body.addForce({0.0f, 0.0f, 2.0f}, {0.5f, 0.0f, 0.0f});
    CHECK(body.torque.y == doctest::Approx(-1.0f));
}

TEST_CASE("PhysicsWorld::raycast finds the nearest of voxels and bodies of every shape (#511)") {
    Scene scene;
    const Ray down({0.0f, 10.0f, 0.0f}, {0.0f, -1.0f, 0.0f});
    auto hit = scene.physics.raycast(scene.registry, down, 20.0f);
    REQUIRE(hit);
    CHECK(hit->entity == kNullEntity);
    CHECK(hit->distance == doctest::Approx(10.0f));
    CHECK(hit->normal == kUp);
    CHECK_FALSE(scene.physics.raycast(scene.registry, down, 9.0f));

    const auto hits = [&](const RigidBody& body, const glm::quat& rotation, float distance,
                          const glm::vec3& normal) {
        const Entity entity = scene.put(body, {0.0f, 5.0f, 0.0f}, rotation);
        const auto found = scene.physics.raycast(scene.registry, down, 20.0f);
        REQUIRE(found);
        CHECK(found->entity == entity);
        CHECK(found->distance == doctest::Approx(distance));
        CHECK(glm::length(found->normal - normal) < 1e-3f);
        CHECK(found->point.y == doctest::Approx(10.0f - distance));
        const auto beyond = scene.physics.raycast(scene.registry, down, 20.0f, entity);
        REQUIRE(beyond);
        CHECK(beyond->entity == kNullEntity);
        scene.registry.destroy(entity);
    };
    const glm::vec3 forward(0.0f, 0.0f, 1.0f);
    hits(RigidBody::box({1.0f, 0.5f, 1.0f}), kStraight, 4.5f, kUp);
    hits(RigidBody::box({1.0f, 0.5f, 1.0f}), about(forward, 90.0f), 4.0f, kUp);
    RigidBody straight = RigidBody::box({1.0f, 0.5f, 1.0f});
    straight.rotates = false;
    hits(straight, about(forward, 90.0f), 4.5f, kUp);
    hits(RigidBody::sphere(0.75f), kStraight, 4.25f, kUp);
    hits(RigidBody::capsule(0.25f, 2.0f), kStraight, 4.0f, kUp);
    hits(RigidBody::capsule(0.25f, 2.0f), about(forward, 90.0f), 4.75f, kUp);
    auto mesh = std::make_shared<MeshCollider>();
    mesh->addTriangle({-2.0f, 0.0f, -2.0f}, {0.0f, 0.0f, 3.0f}, {2.0f, 0.0f, -2.0f});
    mesh->build();
    const glm::quat tilted = about(forward, 30.0f);
    hits(RigidBody::staticMesh(mesh), tilted, 5.0f, tilted * kUp);

    const Entity around = scene.put(RigidBody::sphere(1.0f), {0.0f, 10.0f, 0.0f});
    hit = scene.physics.raycast(scene.registry, down, 20.0f);
    REQUIRE(hit);
    CHECK(hit->entity == around);
    CHECK(hit->distance == 0.0f);
    CHECK_FALSE(scene.physics.raycast(scene.registry, down, NAN));
}

TEST_CASE("Vehicle: rests level on its springs, and its wheels carry its weight (#511)") {
    Scene scene;
    scene.putCar({0.0f, 1.5f, 0.0f});
    SUBCASE("four equal corners") {}
    SUBCASE("rear axle far behind") {
        scene.vehicle().wheels[2].attach.z = scene.vehicle().wheels[3].attach.z = 1.9f;
    }
    SUBCASE("three wheels") {
        scene.vehicle().wheels.pop_back();
        scene.vehicle().wheels[2].attach.x = 0.0f;
    }
    scene.run(4.0f);
    CHECK(scene.vehicle().groundedWheels == static_cast<int>(scene.vehicle().wheels.size()));
    CHECK(scene.load() == doctest::Approx(kMass * kGravity).epsilon(0.001));
    CHECK(scene.up().y > 0.99999f);
    CHECK(glm::length(scene.body().velocity) < 1e-3f);
    // Weight over stiffness
    const float sag = kGravity / std::pow(2.0f * 3.14159265f * scene.vehicle().suspensionFrequency, 2.0f);
    for (const VehicleWheel& wheel : scene.vehicle().wheels) {
        CHECK(wheel.suspensionLength - wheel.length == doctest::Approx(sag).epsilon(0.01));
        CHECK(wheel.contactPoint.y == doctest::Approx(0.0f).epsilon(1e-3));
        CHECK(wheel.ground == kNullEntity);
    }
}

TEST_CASE("Vehicle: a hard landing doesn't go through the ground nor bounce for long (#511)") {
    Scene scene;
    scene.putCar({0.0f, 10.0f, 0.0f}, about({0.0f, 0.0f, 1.0f}, 20.0f));
    float lowest = 10.0f;
    scene.run(3.0f, [&] { lowest = std::min(lowest, scene.transform().position.y); });
    CHECK(lowest > 0.3f);
    CHECK(scene.up().y > 0.999f);
    CHECK(glm::length(scene.body().velocity) < 0.05f);
}

TEST_CASE("Vehicle: accelerates, brakes and reverses, on voxels and on a mesh (#511)") {
    Scene scene(false);
    SUBCASE("voxels") {
        scene.physics.setVoxels([](const glm::ivec3& p) { return p.y < 0; });
    }
    SUBCASE("mesh") {
        auto road = std::make_shared<MeshCollider>();
        for (int i = -60; i < 10; ++i) {
            const float z = static_cast<float>(i) * 10.0f;
            road->addTriangle({-20.0f, 0.0f, z}, {-20.0f, 0.0f, z + 10.0f}, {20.0f, 0.0f, z});
            road->addTriangle({20.0f, 0.0f, z}, {-20.0f, 0.0f, z + 10.0f}, {20.0f, 0.0f, z + 10.0f});
        }
        road->build();
        scene.put(RigidBody::staticMesh(road), glm::vec3(0.0f));
    }
    scene.putCar({0.0f, 0.7f, 0.0f});
    Vehicle& vehicle = scene.vehicle();
    scene.run(1.0f);
    vehicle.throttle = 1.0f;
    scene.run(1.0f);
    // 12 m/s² that get less towards 45 m/s
    CHECK(vehicle.speed == doctest::Approx(11.5f).epsilon(0.05));
    CHECK(scene.body().velocity.z < -11.0f);
    CHECK(std::abs(scene.transform().position.x) < 0.01f);
    // The rear wheels, which drive, carry more
    CHECK(vehicle.wheels[2].load > vehicle.wheels[0].load * 1.05f);
    CHECK(vehicle.wheels[2].tireForce.y > 1000.0f);
    CHECK(vehicle.wheels[2].spin * vehicle.wheels[2].radius == doctest::Approx(vehicle.speed).epsilon(0.05));
    scene.run(9.0f);
    CHECK(vehicle.speed > 43.0f);
    CHECK(vehicle.speed < 45.0f);

    const float fast = vehicle.speed;
    const float start = scene.transform().position.z;
    vehicle.throttle = 0.0f;
    vehicle.brake = 1.0f;
    float seconds = 0.0f;
    scene.run(4.0f, [&] { seconds += vehicle.speed > 0.05f ? kDt : 0.0f; });
    CHECK(seconds == doctest::Approx(fast / vehicle.braking).epsilon(0.05));
    CHECK(start - scene.transform().position.z ==
          doctest::Approx(fast * fast / (2.0f * vehicle.braking)).epsilon(0.05));
    CHECK(std::abs(vehicle.speed) < 1e-3f);
    CHECK(vehicle.wheels[0].spin == 0.0f);

    vehicle.brake = 0.0f;
    vehicle.throttle = -1.0f;
    scene.run(5.0f);
    CHECK(vehicle.speed < -11.5f);
    CHECK(vehicle.speed > -12.0f);
    // Throttle against the movement brakes, and then drives
    vehicle.throttle = 1.0f;
    scene.run(0.3f);
    CHECK(vehicle.speed == doctest::Approx(-11.9f + 0.3f * vehicle.braking).epsilon(0.1));
    scene.run(1.0f);
    CHECK(vehicle.speed > 5.0f);
}

TEST_CASE("Vehicle: steers to its side, tighter when slow, along the circle of its wheels (#511)") {
    Scene scene;
    scene.putCar({0.0f, 0.7f, 0.0f});
    Vehicle& vehicle = scene.vehicle();
    scene.run(0.5f);
    float side = 1.0f;
    SUBCASE("right") {}
    SUBCASE("left") {
        side = -1.0f;
    }
    vehicle.steer = side;
    vehicle.topSpeed = 3.0f;
    vehicle.throttle = 0.6f;
    scene.run(3.0f);
    CHECK(vehicle.wheels[0].steerAngle * side > 0.4f);
    // The inside wheel turns more
    const std::size_t inside = side > 0.0f ? 1 : 0;
    CHECK(std::abs(vehicle.wheels[inside].steerAngle) >
          std::abs(vehicle.wheels[1 - inside].steerAngle) + 0.05f);
    CHECK(vehicle.wheels[2].steerAngle == 0.0f);
    const float slowTurn = -scene.body().angularVelocity.y * side;
    CHECK(slowTurn > 0.0f);
    const float radius = glm::length(scene.body().velocity) / slowTurn;
    CHECK(radius == doctest::Approx(2.6f / std::tan(vehicle.maxSteer)).epsilon(0.15));
    CHECK(scene.sliding() < 25.0f); // The center isn't over the rear axle

    vehicle.topSpeed = 45.0f;
    vehicle.steer = 0.0f;
    vehicle.throttle = 1.0f;
    scene.run(3.0f);
    vehicle.steer = side;
    vehicle.throttle = 0.5f;
    const float before = scene.heading();
    scene.run(0.25f);
    CHECK(std::remainder(scene.heading() - before, 360.0f) * side > 1.0f);
    scene.run(0.75f);
    const float wide = glm::length(scene.body().velocity) / -(scene.body().angularVelocity.y * side);
    // As tight as its grip allows: v² / (grip * gravity)
    const float speed = glm::length(scene.body().velocity);
    CHECK(wide > 0.9f * speed * speed / (1.4f * kGravity));
    CHECK(wide < 1.5f * speed * speed / (1.2f * kGravity));
    CHECK(std::abs(vehicle.wheels[0].steerAngle) < 0.45f);
}

TEST_CASE("Vehicle: changing direction at full speed doesn't spin it around, with any drive (#511)") {
    for (const auto drive : {Vehicle::Drive::Rear, Vehicle::Drive::Front, Vehicle::Drive::All}) {
        CAPTURE(static_cast<int>(drive));
        Scene scene;
        scene.putCar({0.0f, 0.7f, 0.0f}, kStraight, drive);
        CHECK(scene.vehicle().wheels[0].driven == (drive != Vehicle::Drive::Rear));
        CHECK(scene.vehicle().wheels[3].driven == (drive != Vehicle::Drive::Front));
        scene.vehicle().throttle = 1.0f;
        scene.run(5.0f);
        CHECK(scene.vehicle().speed > 30.0f);
        int step = 0;
        float most = 0.0f;
        scene.run(8.0f, [&] {
            scene.vehicle().steer = (step++ / 60) % 2 ? 1.0f : -1.0f;
            most = std::max(most, scene.sliding());
        });
        CHECK(most < 15.0f);
        CHECK(scene.up().y > 0.99f);
    }
}

TEST_CASE("Vehicle: parked on a slope it stays, until the slope is steeper than its grip (#511)") {
    const auto crept = [](float degrees, float braking) {
        Scene scene(false);
        const glm::quat tilt = about({1.0f, 0.0f, 0.0f}, degrees);
        scene.put(RigidBody::box({30.0f, 1.0f, 60.0f}, 0.0f), glm::vec3(0.0f), tilt);
        const glm::quat rotation = tilt * about(kUp, 30.0f);
        scene.putCar(rotation * glm::vec3(0.0f, 1.65f, 0.0f), rotation);
        scene.vehicle().brake = 1.0f;
        scene.run(2.0f);
        scene.vehicle().brake = braking; // autoHold does the rest
        const glm::vec3 before = scene.transform().position;
        scene.run(20.0f);
        return glm::length(scene.transform().position - before);
    };
    CHECK(crept(10.0f, 0.0f) < 0.002f);
    CHECK(crept(30.0f, 0.0f) < 0.002f);
    CHECK(crept(48.0f, 1.0f) > 1.0f);
}

TEST_CASE("Vehicle: autoHold off lets it roll down (#511)") {
    Scene scene(false);
    const glm::quat tilt = about({1.0f, 0.0f, 0.0f}, -10.0f); // Down to -z
    scene.put(RigidBody::box({30.0f, 1.0f, 60.0f}, 0.0f), glm::vec3(0.0f), tilt);
    scene.putCar(tilt * glm::vec3(0.0f, 1.65f, 0.0f), tilt);
    scene.vehicle().autoHold = false;
    scene.run(2.0f);
    CHECK(scene.vehicle().speed ==
          doctest::Approx(2.0f * (kGravity * std::sin(glm::radians(10.0f)) - 1.0f)).epsilon(0.1));
}

TEST_CASE("Vehicle: less grip brakes and turns worse, and anti-lock keeps the wheels turning (#511)") {
    const auto brakes = [](float grip, bool antiLock) {
        Scene scene;
        scene.putCar({0.0f, 0.7f, 0.0f});
        scene.vehicle().throttle = 1.0f;
        scene.run(2.0f);
        for (VehicleWheel& wheel : scene.vehicle().wheels) {
            wheel.grip = grip;
        }
        scene.vehicle().antiLock = antiLock;
        scene.vehicle().throttle = 0.0f;
        scene.vehicle().brake = 1.0f;
        scene.run(0.25f);
        const float before = scene.vehicle().speed;
        scene.run(0.5f);
        const VehicleWheel& wheel = scene.vehicle().wheels[0];
        CHECK((wheel.spin > 0.0f) == antiLock);
        CHECK((wheel.skid > 5.0f) == !antiLock);
        return (before - scene.vehicle().speed) / 0.5f;
    };
    const float good = brakes(0.6f, true);
    const float locked = brakes(0.6f, false);
    CHECK(good == doctest::Approx(0.95f * 0.6f * kGravity).epsilon(0.05));
    CHECK(locked == doctest::Approx(0.8f * 0.6f * kGravity).epsilon(0.05)); // slideGrip
    CHECK(brakes(0.1f, true) == doctest::Approx(0.95f * 0.1f * kGravity).epsilon(0.1));
}

TEST_CASE("Vehicle: traction control drives off faster than spinning wheels (#511)") {
    const auto drivesOff = [](bool control) {
        Scene scene;
        scene.putCar({0.0f, 0.7f, 0.0f});
        for (VehicleWheel& wheel : scene.vehicle().wheels) {
            wheel.grip = 0.3f;
        }
        scene.vehicle().tractionControl = control;
        scene.run(0.5f);
        scene.vehicle().throttle = 1.0f;
        scene.run(1.0f);
        const VehicleWheel& wheel = scene.vehicle().wheels[2];
        CHECK((wheel.skid > 5.0f) == !control);
        // Not beyond the top speed, however little holds them
        CHECK(wheel.spin * wheel.radius < 45.1f);
        return scene.vehicle().speed;
    };
    const float control = drivesOff(true);
    CHECK(control > 3.5f);
    CHECK(drivesOff(false) < 0.95f * control);
}

TEST_CASE("Vehicle: the handbrake locks the rear wheels and swings the back out (#511)") {
    Scene scene;
    scene.putCar({0.0f, 0.7f, 0.0f});
    Vehicle& vehicle = scene.vehicle();
    vehicle.throttle = 1.0f;
    scene.run(2.0f);
    vehicle.throttle = 0.0f;
    vehicle.steer = 1.0f;
    vehicle.handbrake = 1.0f;
    float most = 0.0f;
    scene.run(1.0f, [&] { most = std::max(most, scene.sliding()); });
    CHECK(vehicle.wheels[2].spin == 0.0f);
    CHECK(most > 40.0f);
    CHECK(scene.heading() > 60.0f);
    CHECK(scene.up().y > 0.99f);
}

TEST_CASE("Vehicle: stability keeps it from tipping over (#511)") {
    const auto lowestUp = [](float stability) {
        Scene scene;
        scene.putCar({0.0f, 0.7f, 0.0f});
        Vehicle& vehicle = scene.vehicle();
        vehicle.stability = stability;
        vehicle.steerAssist = false;
        for (VehicleWheel& wheel : vehicle.wheels) {
            wheel.grip = 1.8f;
        }
        vehicle.throttle = 1.0f;
        scene.run(2.5f);
        vehicle.steer = 1.0f;
        float lowest = 1.0f;
        scene.run(3.0f, [&] { lowest = std::min(lowest, scene.up().y); });
        return lowest;
    };
    CHECK(lowestUp(0.0f) < 0.5f);
    CHECK(lowestUp(1.0f) > 0.998f);
}

TEST_CASE("Vehicle: downforce presses it with its speed (#511)") {
    Scene scene;
    scene.putCar({0.0f, 0.7f, 0.0f});
    scene.vehicle().downforce = 0.5f;
    scene.run(1.0f);
    CHECK(scene.load() == doctest::Approx(kMass * kGravity).epsilon(0.01));
    scene.vehicle().throttle = 1.0f;
    scene.run(8.0f);
    const float pace = scene.vehicle().speed / scene.vehicle().topSpeed;
    CHECK(scene.load() == doctest::Approx(kMass * kGravity * (1.0f + 0.5f * pace * pace)).epsilon(0.01));
}

TEST_CASE("Vehicle: hills, curbs and voxel steps don't stop it nor turn it over (#511)") {
    Scene scene(false);
    float highest = 0.0f;
    SUBCASE("hills") {
        scene.put(RigidBody::staticMesh(terrain(2.0f)), glm::vec3(0.0f));
        scene.putCar({0.0f, 1.0f, 40.0f});
    }
    SUBCASE("curbs") {
        scene.physics.setVoxels([](const glm::ivec3& p) { return p.y < 0; });
        for (int i = 0; i < 4; ++i) {
            scene.put(RigidBody::box({5.0f, 0.5f, 2.0f}, 0.0f),
                      {0.0f, -0.3f, 20.0f - 10.0f * static_cast<float>(i)});
        }
        scene.putCar({0.0f, 0.7f, 40.0f});
    }
    scene.vehicle().throttle = 0.8f;
    scene.run(6.0f, [&] { highest = std::max(highest, scene.transform().position.y); });
    CHECK(scene.transform().position.z < -20.0f);
    CHECK(std::abs(scene.transform().position.x) < 3.0f);
    CHECK(highest < 4.0f);
}

TEST_CASE("Vehicle: a wall of blocks stops it (#511)") {
    Scene scene;
    scene.physics.setVoxels([](const glm::ivec3& p) { return p.y < 0 || (p.y < 3 && p.z < -30); });
    scene.putCar({0.0f, 0.7f, 0.0f});
    scene.vehicle().throttle = 1.0f;
    scene.run(6.0f);
    CHECK(scene.transform().position.z > -30.0f + 1.95f - 1.0f);
    CHECK(scene.transform().position.z < -20.0f);
    CHECK(scene.up().y > 0.99f);
}

TEST_CASE("Vehicle: pushes down and back on what it stands on (#511)") {
    SUBCASE("light crates stay under it") {
        Scene scene;
        std::vector<Entity> crates;
        for (int i = 0; i < 4; ++i) {
            crates.push_back(scene.put(RigidBody::box({0.3f, 0.25f, 0.3f}, 20.0f),
                                       {i % 2 ? 0.8f : -0.8f, 0.25f, i < 2 ? -1.3f : 1.3f}));
        }
        scene.putCar({0.0f, 1.25f, 0.0f});
        scene.run(4.0f);
        CHECK(scene.transform().position.y > 1.05f);
        CHECK(scene.vehicle().wheels[3].ground == crates[3]);
        for (const Entity crate : crates) {
            CHECK(glm::length(scene.registry.get<RigidBody>(crate).velocity) < 0.05f);
            CHECK(scene.registry.get<Transform>(crate).position.y > 0.23f);
        }
    }
    SUBCASE("a floating raft keeps the momentum") {
        Scene scene(false);
        RigidBody raft = RigidBody::box({5.0f, 0.5f, 20.0f}, 3.0f * kMass);
        raft.linearDamping = raft.angularDamping = 0.0f;
        const Entity entity = scene.put(raft, glm::vec3(0.0f));
        scene.putCar({0.0f, 1.14f, 0.0f});
        scene.body().linearDamping = scene.body().angularDamping = 0.0f;
        scene.vehicle().throttle = 1.0f;
        const float weight = 4.0f * kMass * kGravity;
        scene.run(1.0f, [&] {
            // Held up from its center as if by water that keeps it level
            RigidBody& body = scene.registry.get<RigidBody>(entity);
            body.addForce({0.0f, weight, 0.0f});
            body.angularVelocity = glm::vec3(0.0f);
        });
        const RigidBody& body = scene.registry.get<RigidBody>(entity);
        CHECK(body.velocity.z > 1.0f);
        CHECK(std::abs(body.velocity.y) < 1.0f);
        CHECK(scene.body().velocity.z < -5.0f);
        CHECK(body.velocity.z * 3.0f == doctest::Approx(-scene.body().velocity.z).epsilon(0.02));
    }
}

TEST_CASE("Vehicle: its wheels stop at the ground with the springs fully compressed (#511)") {
    Scene scene;
    scene.putCar({0.0f, 3.0f, 0.0f});
    scene.vehicle().suspensionFrequency = 0.5f;
    float lowest = 3.0f;
    scene.run(2.0f, [&] { lowest = std::min(lowest, scene.transform().position.y); });
    CHECK(lowest > 0.36f); // The chassis would stop it at 0.35, the wheels do at 0.45
    CHECK(scene.transform().position.y == doctest::Approx(0.45f).epsilon(0.02));
}

TEST_CASE("Vehicle: a slippery body under it takes grip away (#511)") {
    const auto speedOn = [](float friction) {
        Scene scene(false);
        RigidBody floor = RigidBody::box({10.0f, 0.5f, 60.0f}, 0.0f);
        floor.friction = friction;
        scene.put(floor, glm::vec3(0.0f));
        scene.putCar({0.0f, 1.14f, 0.0f});
        scene.vehicle().throttle = 1.0f;
        scene.run(1.5f);
        return scene.vehicle().speed;
    };
    const float usual = speedOn(0.5f);
    CHECK(speedOn(1.0f) == usual);
    CHECK(speedOn(0.05f) < 0.4f * usual);
}

TEST_CASE("Vehicle: the steering assist lets it steer against a skid (#511)") {
    Scene scene;
    float side = 1.0f;
    SUBCASE("to the right") {}
    SUBCASE("to the left") {
        side = -1.0f;
    }
    scene.putCar({0.0f, 0.6f, 0.0f});
    Vehicle& vehicle = scene.vehicle();
    vehicle.steer = side;
    // The one inside the curve turns more
    const auto steered = [&] {
        return side * 0.5f * (vehicle.wheels[0].steerAngle + vehicle.wheels[1].steerAngle);
    };
    scene.body().velocity = {0.0f, 0.0f, -30.0f};
    scene.run(0.2f);
    CHECK(steered() < 0.5f);
    scene.body().velocity = scene.transform().rotation * glm::vec3(side * 20.0f, 0.0f, -30.0f);
    scene.run(0.1f);
    CHECK(steered() > 0.55f);
}

TEST_CASE("Vehicle: goes along with a moving platform, and its speed is relative to it (#511)") {
    Scene scene(false);
    RigidBody deck = RigidBody::box({6.0f, 0.5f, 12.0f}, 0.0f);
    deck.velocity = {3.0f, 0.0f, 1.0f};
    const Entity ship = scene.put(deck, glm::vec3(0.0f));
    scene.putCar({0.0f, 1.14f, 0.0f});
    scene.body().velocity = deck.velocity;
    scene.run(1.0f);
    const auto place = [&] {
        return scene.transform().position - scene.registry.get<Transform>(ship).position;
    };
    const glm::vec3 before = place();
    scene.run(4.0f);
    CHECK(glm::length(place() - before) < 0.02f);
    CHECK(std::abs(scene.vehicle().speed) < 0.01f);
    CHECK(scene.vehicle().wheels[0].ground == ship);

    // Going up as well, its springs are as long as on something still
    const float length = scene.vehicle().wheels[0].length;
    scene.registry.get<RigidBody>(ship).velocity.y = 2.0f;
    scene.run(3.0f);
    CHECK(scene.body().velocity.y == doctest::Approx(2.0f).epsilon(0.001));
    CHECK(scene.vehicle().wheels[0].length == doctest::Approx(length).epsilon(0.01));
}

TEST_CASE("Vehicle: on its roof the wheels turn in the air, and it falls asleep until it's used (#511)") {
    Scene scene;
    scene.putCar({0.0f, 0.4f, 0.0f}, about({0.0f, 0.0f, 1.0f}, 180.0f));
    scene.run(3.0f);
    CHECK(scene.vehicle().groundedWheels == 0);
    CHECK(scene.body().sleeping);
    CHECK(scene.vehicle().wheels[0].length == scene.vehicle().wheels[0].suspensionLength);
    scene.vehicle().throttle = 1.0f;
    scene.run(1.0f);
    CHECK_FALSE(scene.body().sleeping);
    CHECK(scene.vehicle().wheels[2].spin * scene.vehicle().wheels[2].radius ==
          doctest::Approx(45.0f).epsilon(0.05));
    CHECK(scene.vehicle().wheels[0].spin == 0.0f);
}

TEST_CASE("Vehicle: needs a body that rotates and moves, and wheels (#511)") {
    Scene scene;
    scene.putCar({0.0f, 1.0f, 0.0f});
    scene.vehicle().throttle = 1.0f;
    SUBCASE("static") {
        scene.body().mass = 0.0f;
    }
    SUBCASE("without rotation") {
        scene.body().rotates = false;
    }
    SUBCASE("without wheels") {
        scene.vehicle().wheels.clear();
    }
    scene.run(1.0f);
    CHECK(scene.body().velocity.z == 0.0f);
    CHECK(scene.vehicle().groundedWheels == 0);
}

TEST_CASE("wheelPose follows the spring, the steering and the turn of the wheel (#511)") {
    Vehicle vehicle = Vehicle::car(1.6f, 2.6f, -0.1f, 0.35f);
    vehicle.wheels[1].length = 0.2f;
    vehicle.wheels[1].steerAngle = glm::radians(90.0f);
    const glm::quat turned = about(kUp, 90.0f); // Points to -x
    WheelPose pose = wheelPose(vehicle, 1, {1.0f, 2.0f, 3.0f}, turned);
    CHECK(glm::length(pose.position -
                      (glm::vec3(1.0f, 2.0f, 3.0f) + turned * glm::vec3(0.8f, -0.3f, -1.3f))) < 1e-5f);
    // Steered to the right it points to -z, and its axle to the right of that
    CHECK(glm::length(pose.rotation * glm::vec3(0.0f, 0.0f, -1.0f) - glm::vec3(0.0f, 0.0f, -1.0f)) < 1e-5f);
    // A quarter of a turn forward brings what was on top to the front
    vehicle.wheels[1].spinAngle = glm::radians(90.0f);
    pose = wheelPose(vehicle, 1, {1.0f, 2.0f, 3.0f}, turned);
    CHECK(glm::length(pose.rotation * kUp - glm::vec3(0.0f, 0.0f, -1.0f)) < 1e-5f);
    CHECK(wheelPose(vehicle, 9, {1.0f, 2.0f, 3.0f}, turned).position == glm::vec3(1.0f, 2.0f, 3.0f));
}

TEST_CASE("Vehicle: the same steps give the same result, and a scene keeps it (#511)") {
    const auto drives = [](Scene& scene, float seconds) {
        int step = 0;
        scene.run(seconds, [&] {
            scene.registry.each<Vehicle>([&](Entity, Vehicle& vehicle) {
                vehicle.throttle = 0.8f;
                vehicle.steer = std::sin(static_cast<float>(step) * 0.05f);
            });
            ++step;
        });
    };
    Scene first;
    first.putCar({0.0f, 0.8f, 0.0f});
    Scene second;
    second.putCar({0.0f, 0.8f, 0.0f});
    drives(first, 3.0f);
    drives(second, 3.0f);
    CHECK(first.transform().position == second.transform().position);
    CHECK(first.body().velocity == second.body().velocity);

    Reflection reflection;
    registerCoreComponents(reflection);
    registerPhysicsComponents(reflection);
    const json::Value saved = saveScene(first.registry, reflection);
    Scene third;
    const SceneLoadResult loaded = loadScene(third.registry, reflection, saved);
    REQUIRE(loaded.entities.size() == 1);
    CHECK(loaded.warnings.empty());
    third.car = loaded.entities[0];
    REQUIRE(third.vehicle().wheels.size() == 4);
    CHECK(third.vehicle().wheels[2].grip == first.vehicle().wheels[2].grip);
    CHECK(third.vehicle().wheels[3].spin == doctest::Approx(first.vehicle().wheels[3].spin));
    CHECK(third.vehicle().wheels[1].attach == first.vehicle().wheels[1].attach);
    CHECK(third.transform().position == first.transform().position);
    CHECK(third.transform().rotation == first.transform().rotation);
    CHECK(third.body().velocity == first.body().velocity);
    CHECK(third.body().angularVelocity == first.body().angularVelocity);
    // The input isn't in the file
    third.vehicle().throttle = first.vehicle().throttle;
    third.vehicle().steer = first.vehicle().steer;
    drives(first, 1.0f);
    drives(third, 1.0f);
    CHECK(third.transform().position == first.transform().position);
    CHECK(third.transform().rotation == first.transform().rotation);
}

TEST_CASE("Joints: a bridge of planks with two hinges each holds a car, and settles (#511)") {
    Scene scene(false);
    std::vector<Entity> planks;
    const auto hinges = [&](Entity a, Entity b, float z) {
        for (const float x : {-1.8f, 1.8f}) {
            HingeJointDesc hinge;
            hinge.anchor = {x, 0.0f, z};
            hinge.axis = {1.0f, 0.0f, 0.0f};
            scene.physics.addHingeJoint(scene.registry, a, b, hinge);
        }
    };
    for (int i = 0; i < 12; ++i) {
        const float z = 5.5f - static_cast<float>(i);
        planks.push_back(scene.put(RigidBody::box({2.0f, 0.1f, 0.48f}, 80.0f), {0.0f, 0.0f, z}));
        hinges(planks.back(), i == 0 ? kNullEntity : planks[static_cast<std::size_t>(i) - 1], z + 0.5f);
    }
    hinges(planks.back(), kNullEntity, -6.0f);
    scene.run(6.0f);
    const auto fastest = [&] {
        float most = 0.0f;
        for (const Entity plank : planks) {
            most = std::max(most, glm::length(scene.registry.get<RigidBody>(plank).velocity));
        }
        return most;
    };
    CHECK(fastest() < 0.5f); // It went wild: 150 m/s
    scene.put(RigidBody::box({4.0f, 0.5f, 10.0f}, 0.0f), {0.0f, -0.4f, 16.1f});
    scene.put(RigidBody::box({4.0f, 0.5f, 10.0f}, 0.0f), {0.0f, -0.4f, -16.1f});
    scene.putCar({0.0f, 0.9f, 14.0f});
    scene.vehicle().throttle = 0.3f;
    scene.run(5.0f);
    CHECK(scene.transform().position.z < -8.0f);
    CHECK(std::abs(scene.transform().position.x) < 2.0f); // Still over the planks
    CHECK(scene.up().y > 0.9f);
}
