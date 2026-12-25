#include <doctest/doctest.h>

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/RigidBody.h>

#include <algorithm>
#include <cmath>
#include <vector>

// Joints of the engine's own solver (#509)

using namespace mge;

namespace {

    constexpr float kDt = 1.0f / 60.0f;
    constexpr float kGravity = 9.81f;
    constexpr float kPi = 3.14159265f;
    const glm::quat kLying = glm::angleAxis(kPi * 0.5f, glm::vec3(0.0f, 0.0f, 1.0f)); // Along x

    struct Scene {
        Registry registry;
        PhysicsWorld physics;

        explicit Scene(bool ground = false) {
            physics.settings().gravity = {0.0f, -kGravity, 0.0f};
            if (ground) {
                physics.setVoxels([](const glm::ivec3& p) { return p.y < 0; });
            }
        }

        // Without damping, to compare with what the formulas say
        Entity put(RigidBody body, const glm::vec3& position,
                   const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f)) {
            body.linearDamping = body.angularDamping = 0.0f;
            const Entity entity = registry.create();
            registry.add<Transform>(entity, position);
            registry.get<Transform>(entity).rotation = rotation;
            registry.add<RigidBody>(entity, body);
            return entity;
        }
        // Links of 30 cm and 1 kg along x that hang from the origin, and what is at their end
        std::vector<Entity> chain(int links, const RigidBody& load) {
            std::vector<Entity> bodies;
            Entity previous = kNullEntity;
            BallJointDesc joint;
            for (int i = 0; i < links; ++i) {
                joint.anchor = {0.3f * static_cast<float>(i), 0.0f, 0.0f};
                const glm::vec3 center = joint.anchor + glm::vec3(0.15f, 0.0f, 0.0f);
                bodies.push_back(put(RigidBody::capsule(0.05f, 0.3f), center, kLying));
                physics.addBallJoint(registry, bodies.back(), previous, joint);
                previous = bodies.back();
            }
            joint.anchor = {0.3f * static_cast<float>(links), 0.0f, 0.0f};
            bodies.push_back(put(load, joint.anchor));
            physics.addBallJoint(registry, bodies.back(), previous, joint);
            return bodies;
        }

        void run(int steps) {
            for (int i = 0; i < steps; ++i) {
                physics.step(registry, kDt);
            }
        }
        RigidBody& body(Entity entity) { return registry.get<RigidBody>(entity); }
        glm::vec3& position(Entity entity) { return registry.get<Transform>(entity).position; }
        glm::quat& rotation(Entity entity) { return registry.get<Transform>(entity).rotation; }
        // Of the point of a body that was at `offset` from its center, when it wasn't turned
        glm::vec3 pointOf(Entity entity, const glm::vec3& offset) {
            return position(entity) + rotation(entity) * offset;
        }

        float energy() {
            float total = 0.0f;
            registry.each<RigidBody, Transform>([&](Entity, RigidBody& body, Transform& transform) {
                const glm::vec3 spin = glm::conjugate(transform.rotation) * body.angularVelocity;
                total += body.mass * (kGravity * transform.position.y +
                                      0.5f * glm::dot(body.velocity, body.velocity)) +
                         0.5f * glm::dot(spin * spin, body.inertia());
            });
            return total;
        }
    };

    RigidBody plain(const glm::vec3& halfExtents, float mass) {
        RigidBody body;
        body.halfExtents = halfExtents;
        body.mass = mass;
        return body;
    }

    // A door of 1 × 2 m and 20 kg, hinged at the origin and closed along x. It opens towards +z.
    struct Door : Scene {
        Entity leaf = put(RigidBody::box({0.5f, 1.0f, 0.04f}, 20.0f), {0.5f, 1.0f, 0.0f});
        JointId hinge;

        explicit Door(bool motor = false, float speed = 0.0f, float torque = 50.0f) {
            HingeJointDesc desc;
            desc.axis = {0.0f, 1.0f, 0.0f};
            desc.minAngle = -1.5f;
            desc.maxAngle = 0.0f;
            desc.motor = motor;
            desc.motorSpeed = speed;
            desc.maxMotorTorque = torque;
            hinge = physics.addHingeJoint(registry, leaf, kNullEntity, desc);
        }
        void push(const glm::vec3& impulse) {
            const glm::vec3 handle = rotation(leaf) * glm::vec3(0.45f, 0.0f, 0.0f);
            body(leaf).applyImpulse(impulse, handle, rotation(leaf));
        }
    };

} // namespace

TEST_CASE("Joints: a pendulum keeps its length, its height and its period (#509)") {
    Scene scene;
    const float amplitude = 0.1f;
    const Entity ball = scene.put(RigidBody::sphere(0.1f), {std::sin(amplitude), -std::cos(amplitude), 0.0f});
    scene.body(ball).canSleep = false;
    REQUIRE(scene.physics.addBallJoint(scene.registry, ball, kNullEntity, BallJointDesc{}).valid());

    int crossings = 0;
    float first = 0.0f;
    float last = 0.0f;
    float farthest = 0.0f;
    float before = scene.position(ball).x;
    for (int i = 0; i < 1200; ++i) {
        scene.run(1);
        const float x = scene.position(ball).x;
        CHECK(glm::length(scene.position(ball)) == doctest::Approx(1.0f).epsilon(0.001));
        if ((x > 0.0f) != (before > 0.0f)) {
            last = static_cast<float>(i) - x / (x - before);
            first = crossings++ == 0 ? last : first;
        }
        before = x;
        farthest = i > 1000 ? std::max(farthest, x) : 0.0f;
    }
    const float period = 2.0f * (last - first) * kDt / static_cast<float>(crossings - 1);
    // The ball turns with the rod
    CHECK(period == doctest::Approx(2.0f * kPi * std::sqrt((1.0f + 0.4f * 0.01f) / kGravity)).epsilon(0.002));
    CHECK(farthest == doctest::Approx(std::sin(amplitude)).epsilon(0.02));
}

TEST_CASE("Joints: a chain holds a load, and swings without gaining energy (#509)") {
    for (const float load : {1.0f, 10.0f, 100.0f}) {
        CAPTURE(load);
        Scene scene;
        const std::vector<Entity> chain = scene.chain(20, RigidBody::sphere(0.3f, load));
        const float energy = scene.energy();
        float longest = 0.0f;
        for (int i = 0; i < 600; ++i) {
            scene.run(1);
            longest = std::max(longest, glm::length(scene.position(chain.back())));
            CHECK(scene.energy() < energy + 1.0f);
        }
        CHECK(longest < 6.0f * (load > 10.0f ? 1.2f : 1.08f));
        // Every link still reaches the next
        for (std::size_t i = 0; i + 2 < chain.size(); ++i) {
            const glm::vec3 end = scene.pointOf(chain[i], {0.0f, -0.15f, 0.0f});
            const glm::vec3 start = scene.pointOf(chain[i + 1], {0.0f, 0.15f, 0.0f});
            CHECK(glm::length(end - start) < (load > 10.0f ? 0.1f : 0.02f));
        }
    }
}

TEST_CASE("Joints: a rope along the chain lets it hold what weighs a thousand times more (#509)") {
    Scene scene;
    const std::vector<Entity> chain = scene.chain(20, RigidBody::sphere(0.3f, 1000.0f));
    DistanceJointDesc rope;
    rope.anchorA = scene.position(chain.back());
    rope.minDistance = 0.0f;
    scene.physics.addDistanceJoint(scene.registry, chain.back(), kNullEntity, rope);
    float longest = 0.0f;
    for (int i = 0; i < 300; ++i) {
        scene.run(1);
        longest = std::max(longest, glm::length(scene.position(chain.back())));
    }
    CHECK(longest < 6.0f * 1.005f);
}

TEST_CASE("Joints: a door swings between its limits (#509)") {
    Door door;
    door.push({0.0f, 0.0f, 60.0f});
    float open = 0.0f;
    for (int i = 0; i < 60; ++i) {
        door.run(1);
        const float angle = door.physics.hingeAngle(door.hinge);
        open = std::min(open, angle);
        CHECK(angle > -1.51f);
        CHECK(angle < 0.01f);
        // The hinge stays where it is and upright
        CHECK(glm::length(door.pointOf(door.leaf, {-0.5f, 0.0f, 0.0f}) - glm::vec3(0.0f, 1.0f, 0.0f)) <
              0.01f);
        CHECK((door.rotation(door.leaf) * glm::vec3(0.0f, 1.0f, 0.0f)).y > 0.9999f);
    }
    CHECK(open < -1.49f);
    CHECK(glm::length(door.body(door.leaf).velocity) < 0.3f); // It doesn't bounce
    CHECK(door.position(door.leaf).z == doctest::Approx(0.5f).epsilon(0.05));

    // It doesn't open the other way
    door.push({40.0f, 0.0f, 0.0f});
    door.run(60);
    CHECK(std::abs(door.physics.hingeAngle(door.hinge)) < 0.1f);
    door.push({0.0f, 0.0f, -60.0f});
    door.run(30);
    CHECK(door.physics.hingeAngle(door.hinge) < 0.01f);
    CHECK(door.physics.hingeAngle(door.hinge) > -0.1f);
}

TEST_CASE("Joints: a motor stops at its limit, however strong it is (#509)") {
    Door door(true, -2.0f, 1e5f);
    for (int i = 0; i < 180; ++i) {
        door.run(1);
        CHECK(door.physics.hingeAngle(door.hinge) > -1.502f);
    }
    CHECK(door.physics.hingeAngle(door.hinge) < -1.495f);
    CHECK(door.body(door.leaf).sleeping);
    door.physics.setMotor(door.hinge, true, 2.0f);
    door.run(30);
    CHECK(door.physics.hingeAngle(door.hinge) == doctest::Approx(-0.5f).epsilon(0.02));
}

TEST_CASE("Joints: limits near half a turn don't jump to the other side (#509)") {
    Scene scene;
    const Entity arm = scene.put(RigidBody::box({0.5f, 0.1f, 0.1f}), {0.5f, 0.0f, 0.0f});
    HingeJointDesc desc;
    desc.minAngle = -0.2f;
    desc.maxAngle = 3.1f;
    desc.motor = true;
    desc.motorSpeed = 6.0f;
    desc.maxMotorTorque = 100.0f;
    const JointId hinge = scene.physics.addHingeJoint(scene.registry, arm, kNullEntity, desc);
    for (int i = 0; i < 240; ++i) {
        scene.run(1);
        CHECK(scene.position(arm).y > -0.1f);
    }
    CHECK(scene.physics.hingeAngle(hinge) == doctest::Approx(3.1f).epsilon(0.01));
}

TEST_CASE("Joints: a limit past half a turn (#509)") {
    Scene scene;
    const Entity arm = scene.put(RigidBody::box({0.5f, 0.1f, 0.1f}), {0.5f, 0.0f, 0.0f});
    HingeJointDesc desc;
    desc.minAngle = 0.0f;
    desc.maxAngle = 4.5f;
    desc.motor = true;
    desc.motorSpeed = 3.0f;
    desc.maxMotorTorque = 100.0f;
    const JointId hinge = scene.physics.addHingeJoint(scene.registry, arm, kNullEntity, desc);
    scene.run(180);
    CHECK(scene.physics.hingeAngle(hinge) == doctest::Approx(4.5f - 2.0f * kPi).epsilon(0.01));
    CHECK(scene.position(arm).y == doctest::Approx(0.5f * std::sin(4.5f)).epsilon(0.01));
}

TEST_CASE("Joints: a motor that can't go on lets the bodies sleep (#509)") {
    Door door(true, -2.0f, 20.0f);
    door.put(RigidBody::box({0.2f, 1.0f, 0.2f}, 0.0f), {0.8f, 1.0f, 0.7f}); // In the way
    door.run(240);
    CHECK(door.physics.hingeAngle(door.hinge) < -0.3f);
    CHECK(door.physics.hingeAngle(door.hinge) > -1.0f);
    CHECK(door.body(door.leaf).sleeping);
}

TEST_CASE("Joints: two free bodies on a slider keep their momentum (#509)") {
    Scene scene;
    scene.physics.settings().gravity = {};
    const Entity a = scene.put(RigidBody::box({0.3f, 0.2f, 0.1f}, 2.0f), {0.0f, 0.0f, 0.0f});
    const Entity b = scene.put(RigidBody::box({0.1f, 0.2f, 0.3f}, 5.0f), {1.0f, 0.0f, 0.0f});
    SliderJointDesc slider;
    slider.minDistance = -3.0f;
    slider.maxDistance = 1.0f;
    scene.physics.addSliderJoint(scene.registry, a, b, slider);
    scene.body(a).velocity = {-1.0f, 2.0f, 0.0f};
    scene.body(a).angularVelocity = {0.0f, 1.0f, 1.0f};
    const auto momentum = [&] {
        glm::vec3 total(0.0f);
        for (const Entity e : {a, b}) {
            const glm::vec3 spin = glm::conjugate(scene.rotation(e)) * scene.body(e).angularVelocity;
            total += scene.rotation(e) * (scene.body(e).inertia() * spin) +
                     scene.body(e).mass * glm::cross(scene.position(e), scene.body(e).velocity);
        }
        return total;
    };
    const glm::vec3 before = momentum();
    scene.run(120);
    CHECK(glm::length(scene.position(a) - scene.position(b)) > 2.0f);
    CHECK(glm::length(momentum() - before) < 0.03f * glm::length(before));
}

TEST_CASE("Joints: removing one leaves the rest (#509)") {
    Scene scene;
    std::vector<JointId> joints;
    std::vector<Entity> balls;
    for (int i = 0; i < 4; ++i) {
        const glm::vec3 position(static_cast<float>(i), 0.0f, 0.0f);
        balls.push_back(scene.put(RigidBody::sphere(0.2f), position));
        joints.push_back(scene.physics.addFixedJoint(scene.registry, balls.back(), kNullEntity));
    }
    scene.physics.removeJoint(joints[1]);
    scene.physics.removeJoint(joints[1]);
    scene.run(60);
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(scene.physics.contains(joints[i]) == (i != 1));
        CHECK((scene.position(balls[i]).y > -0.01f) == (i != 1));
    }
}

TEST_CASE("Joints: a motor turns as fast as it is told, with the torque that it has (#509)") {
    Scene scene;
    const Entity wheel = scene.put(RigidBody::sphere(0.5f, 2.0f), {0.0f, 0.0f, 0.0f});
    HingeJointDesc desc;
    desc.axis = {0.0f, 0.0f, -2.0f}; // Of any length
    desc.motor = true;
    desc.motorSpeed = 4.0f;
    desc.maxMotorTorque = 1.0f;
    const JointId hinge = scene.physics.addHingeJoint(scene.registry, wheel, kNullEntity, desc);
    scene.run(6);
    const float inertia = 0.4f * 2.0f * 0.25f;
    CHECK(scene.body(wheel).angularVelocity.z == doctest::Approx(-0.1f / inertia).epsilon(0.001));
    scene.run(120);
    CHECK(scene.body(wheel).angularVelocity.z == doctest::Approx(-4.0f).epsilon(0.001));

    const float angle = scene.physics.hingeAngle(hinge);
    scene.run(6);
    const float turned = scene.physics.hingeAngle(hinge) - angle;
    CHECK(turned - 2.0f * kPi * std::floor(turned / (2.0f * kPi)) == doctest::Approx(0.4f).epsilon(0.01));

    scene.physics.setMotor(hinge, true, -4.0f);
    scene.run(180);
    CHECK(scene.body(wheel).angularVelocity.z == doctest::Approx(4.0f).epsilon(0.001));
    // Off: it keeps turning on its own
    scene.physics.setMotor(hinge, false, 0.0f);
    scene.run(60);
    CHECK(scene.body(wheel).angularVelocity.z == doctest::Approx(4.0f).epsilon(0.001));
}

TEST_CASE("Joints: a slider only moves along its axis, whatever hangs from it (#509)") {
    Scene scene;
    // A platform that is pushed from one of its corners
    const Entity lift = scene.put(RigidBody::box({1.0f, 0.1f, 1.0f}, 50.0f), {0.0f, 0.0f, 0.0f});
    SliderJointDesc desc;
    desc.anchor = {1.0f, 0.0f, 1.0f};
    desc.axis = {0.0f, 1.0f, 0.0f};
    desc.minDistance = 0.0f;
    desc.maxDistance = 3.0f;
    desc.motor = true;
    desc.motorSpeed = 1.0f;
    desc.maxMotorForce = 2000.0f;
    const JointId slider = scene.physics.addSliderJoint(scene.registry, lift, kNullEntity, desc);
    const Entity crate = scene.put(RigidBody::box(glm::vec3(0.3f), 30.0f), {-0.6f, 0.4f, -0.6f});
    scene.run(120);
    CHECK(scene.physics.sliderPosition(slider) == doctest::Approx(2.0f).epsilon(0.02));
    CHECK(scene.position(lift).y == doctest::Approx(2.0f).epsilon(0.02));
    CHECK(scene.position(crate).y == doctest::Approx(2.4f).epsilon(0.02));
    scene.run(120);
    CHECK(scene.physics.sliderPosition(slider) == doctest::Approx(3.0f).epsilon(0.01));
    CHECK(glm::length(glm::vec2(scene.position(lift).x, scene.position(lift).z)) < 0.01f);
    CHECK((scene.rotation(lift) * glm::vec3(0.0f, 1.0f, 0.0f)).y > 0.9999f);

    scene.physics.setMotor(slider, false, 0.0f);
    scene.run(180);
    CHECK(scene.physics.sliderPosition(slider) == doctest::Approx(0.0f).epsilon(0.01));
}

TEST_CASE("Joints: welded bodies stay as they were (#509)") {
    Scene scene;
    // A beam of five boxes out of a wall, and a pair in the air that spins
    Entity previous = kNullEntity;
    Entity end;
    for (int i = 0; i < 5; ++i) {
        end = scene.put(RigidBody::box(glm::vec3(0.5f), 10.0f), {0.5f + static_cast<float>(i), 0.0f, 0.0f});
        scene.physics.addFixedJoint(scene.registry, end, previous);
        previous = end;
    }
    const glm::quat tilted = glm::angleAxis(0.7f, glm::normalize(glm::vec3(1.0f, 2.0f, 0.5f)));
    const Entity a = scene.put(RigidBody::box({0.5f, 0.2f, 0.3f}, 2.0f), {0.0f, 50.0f, 5.0f}, tilted);
    const Entity b = scene.put(RigidBody::sphere(0.4f, 5.0f), {1.0f, 50.5f, 5.0f});
    scene.physics.addFixedJoint(scene.registry, a, b);
    scene.body(a).angularVelocity = {3.0f, 5.0f, 1.0f};
    const glm::vec3 between = glm::conjugate(tilted) * glm::vec3(1.0f, 0.5f, 0.0f);

    for (int i = 0; i < 120; ++i) {
        scene.run(1);
        const glm::vec3 now = glm::conjugate(scene.rotation(a)) * (scene.position(b) - scene.position(a));
        CHECK(glm::length(now - between) < 0.02f);
        const glm::quat turned = glm::conjugate(scene.rotation(a)) * scene.rotation(b) * tilted;
        CHECK(std::abs(turned.w) > 0.9995f);
    }
    CHECK(scene.position(end).x == doctest::Approx(4.5f).epsilon(0.01));
    CHECK(std::abs(scene.position(end).y) < 0.1f);
}

TEST_CASE("Joints: distances as rods, ropes and springs (#509)") {
    DistanceJointDesc desc;
    desc.anchorB = {0.0f, 2.0f, 0.0f};

    SUBCASE("a rope only pulls") {
        Scene scene;
        const Entity ball = scene.put(RigidBody::sphere(0.2f, 3.0f), {0.0f, 1.5f, 0.0f});
        desc.anchorA = scene.position(ball);
        desc.minDistance = 0.0f;
        desc.maxDistance = 2.0f;
        scene.physics.addDistanceJoint(scene.registry, ball, kNullEntity, desc);
        scene.run(12);
        // It falls freely
        CHECK(scene.body(ball).velocity.y == doctest::Approx(-kGravity * 0.2f).epsilon(0.001));
        float lowest = 2.0f;
        for (int i = 0; i < 120; ++i) {
            scene.run(1);
            lowest = std::min(lowest, scene.position(ball).y);
        }
        CHECK(lowest > -0.005f);
        CHECK(scene.position(ball).y == doctest::Approx(0.0f).epsilon(0.01));
        scene.body(ball).velocity.y = 6.5f;
        scene.run(24);
        CHECK(scene.position(ball).y > 1.7f);
    }
    SUBCASE("a rod also pushes") {
        Scene scene;
        const Entity a = scene.put(RigidBody::sphere(0.2f), {0.0f, 0.0f, 0.0f});
        const Entity b = scene.put(RigidBody::sphere(0.2f), {3.0f, 0.0f, 0.0f});
        desc.anchorA = scene.position(a);
        desc.anchorB = scene.position(b);
        scene.physics.addDistanceJoint(scene.registry, a, b, desc);
        scene.body(a).velocity = {5.0f, 1.0f, 0.0f};
        for (int i = 0; i < 120; ++i) {
            scene.run(1);
            CHECK(glm::length(scene.position(a) - scene.position(b)) == doctest::Approx(3.0f).epsilon(0.002));
        }
    }
    SUBCASE("an elastic band") {
        desc.minDistance = 0.0f;
        desc.maxDistance = 1.0f;
        desc.frequency = 1.0f;
        Scene scene;
        const Entity ball = scene.put(RigidBody::sphere(0.1f), {0.0f, 0.0f, 0.0f});
        desc.anchorB = desc.anchorA;
        scene.physics.addDistanceJoint(scene.registry, ball, kNullEntity, desc);
        float lowest = 0.0f;
        for (int i = 0; i < 90; ++i) {
            scene.run(1);
            lowest = std::min(lowest, scene.position(ball).y);
        }
        // Falls 1 m from rest and then stretches it, as far as the energy goes
        const float stiffness = 4.0f * kPi * kPi;
        const float rest = kGravity / stiffness;
        CHECK(lowest == doctest::Approx(-1.0f - rest - std::sqrt(rest * rest + 2.0f * rest)).epsilon(0.05));
    }
    SUBCASE("a spring of 1 Hz") {
        Scene scene;
        const Entity ball = scene.put(RigidBody::sphere(0.2f, 3.0f), {0.0f, 1.0f, 0.0f});
        desc.anchorA = scene.position(ball);
        desc.frequency = 1.0f;
        desc.damping = 0.1f;
        scene.physics.addDistanceJoint(scene.registry, ball, kNullEntity, desc);
        const float sag = kGravity / (4.0f * kPi * kPi);
        scene.run(30); // Half a period: at its lowest, a bit less far each time
        CHECK(scene.position(ball).y < 1.0f - 1.6f * sag);
        CHECK(scene.position(ball).y > 1.0f - 2.0f * sag);
        scene.run(30);
        CHECK(scene.position(ball).y > 1.0f - 0.6f * sag);
        scene.run(900);
        CHECK(scene.position(ball).y == doctest::Approx(1.0f - sag).epsilon(0.01));
    }
}

TEST_CASE("Joints: a cone limits how far a body swings and twists (#509)") {
    Scene scene;
    const Entity limb = scene.put(RigidBody::capsule(0.1f, 1.0f, 2.0f), {0.0f, 0.5f, 0.0f});
    ConeJointDesc desc;
    desc.coneAngle = 0.5f;
    desc.twistMin = -0.2f;
    desc.twistMax = 0.3f;
    scene.physics.addConeJoint(scene.registry, limb, kNullEntity, desc);
    scene.body(limb).velocity = {1.0f, 0.0f, 0.0f};
    scene.body(limb).angularVelocity = {0.0f, 5.0f, 0.0f};
    float most = 0.0f;
    float least = 0.0f;
    for (int i = 0; i < 300; ++i) {
        scene.run(1);
        const glm::quat q = scene.rotation(limb);
        const float twist = 2.0f * std::atan2(q.y, q.w);
        most = std::max(most, twist);
        least = std::min(least, twist);
        CHECK((q * glm::vec3(0.0f, 1.0f, 0.0f)).y > std::cos(0.52f));
    }
    // It leans on the edge of the cone rather than fall
    CHECK((scene.rotation(limb) * glm::vec3(0.0f, 1.0f, 0.0f)).y ==
          doctest::Approx(std::cos(0.5f)).epsilon(0.01));
    CHECK(most == doctest::Approx(0.3f).epsilon(0.05));
    CHECK(least > -0.22f);
}

TEST_CASE("Joints: the twist of a cone is limited however much it leans (#509)") {
    for (const float spin : {-6.0f, 6.0f}) {
        CAPTURE(spin);
        Scene scene;
        const Entity limb = scene.put(RigidBody::capsule(0.1f, 1.0f, 2.0f), {0.0f, -0.5f, 0.0f});
        ConeJointDesc desc;
        desc.coneAngle = 2.0f;
        desc.twistMin = -0.3f;
        desc.twistMax = 0.3f;
        scene.physics.addConeJoint(scene.registry, limb, kNullEntity, desc);
        scene.body(limb).velocity = {3.0f, 0.0f, 2.0f};
        scene.body(limb).angularVelocity = {-4.0f, spin, 6.0f};
        const float energy = scene.energy();
        float most = 0.0f;
        for (int i = 0; i < 300; ++i) {
            scene.run(1);
            const glm::quat q = scene.rotation(limb);
            most = std::max(most, std::abs(2.0f * std::atan2(q.y, q.w)));
            CHECK(scene.energy() < energy + 0.1f);
        }
        CHECK(most == doctest::Approx(0.3f).epsilon(0.1));
    }
}

TEST_CASE("Joints: too much weight breaks one, and it is told once (#509)") {
    Scene scene;
    FixedJointDesc weld;
    weld.breakForce = 95.0f;
    const Entity heavy = scene.put(RigidBody::box(glm::vec3(0.5f), 10.0f), {0.0f, 0.0f, 0.0f});
    const JointId weak = scene.physics.addFixedJoint(scene.registry, heavy, kNullEntity, weld);
    weld.breakForce = 101.0f;
    const Entity same = scene.put(RigidBody::box(glm::vec3(0.5f), 10.0f), {5.0f, 0.0f, 0.0f});
    const JointId strong = scene.physics.addFixedJoint(scene.registry, same, kNullEntity, weld);
    int told = 0;
    for (int i = 0; i < 60; ++i) {
        scene.run(1);
        for (const JointId broken : scene.physics.brokenJoints()) {
            CHECK(broken == weak);
            ++told;
        }
    }
    CHECK(told == 1);
    CHECK_FALSE(scene.physics.contains(weak));
    CHECK(scene.physics.contains(strong));
    CHECK(scene.physics.jointCount() == 1);
    CHECK(scene.position(heavy).y < -4.0f);
    CHECK(std::abs(scene.position(same).y) < 0.01f);
}

TEST_CASE("Joints: joined bodies only collide with each other if asked (#509)") {
    for (const bool collide : {false, true}) {
        for (const bool rotates : {false, true}) {
            CAPTURE(collide);
            CAPTURE(rotates);
            Scene scene;
            scene.physics.settings().gravity = glm::vec3(0.0f);
            RigidBody box = RigidBody::box(glm::vec3(0.5f));
            box.rotates = rotates;
            const Entity a = scene.put(box, {0.0f, 0.0f, 0.0f});
            const Entity b = scene.put(box, {1.5f, 0.0f, 0.0f});
            DistanceJointDesc rope;
            rope.minDistance = 0.0f;
            rope.maxDistance = 5.0f;
            rope.collideConnected = collide;
            scene.physics.addDistanceJoint(scene.registry, a, b, rope);
            scene.body(a).velocity = {1.0f, 0.0f, 0.0f};
            scene.run(120);
            CHECK((scene.position(a).x > scene.position(b).x) == !collide);
        }
    }
}

TEST_CASE("Joints: bodies that don't rotate hang too (#509)") {
    Scene scene;
    const Entity lamp = scene.put(plain(glm::vec3(0.2f), 2.0f), {1.0f, 0.0f, 0.0f});
    const Entity below = scene.put(plain(glm::vec3(0.2f), 2.0f), {2.0f, 0.0f, 0.0f});
    DistanceJointDesc rope;
    rope.anchorA = scene.position(lamp);
    scene.physics.addDistanceJoint(scene.registry, lamp, kNullEntity, rope);
    rope.anchorA = scene.position(below);
    rope.anchorB = scene.position(lamp);
    scene.physics.addDistanceJoint(scene.registry, below, lamp, rope);
    float lowest = 0.0f;
    for (int i = 0; i < 240; ++i) {
        scene.run(1);
        CHECK(glm::length(scene.position(lamp)) == doctest::Approx(1.0f).epsilon(0.01));
        CHECK(glm::length(scene.position(lamp) - scene.position(below)) ==
              doctest::Approx(1.0f).epsilon(0.01));
        lowest = std::min(lowest, scene.position(below).y);
    }
    CHECK(lowest < -1.8f);
    CHECK(scene.rotation(lamp).w == 1.0f);
}

TEST_CASE("Joints: joined bodies fall asleep and wake up together (#509)") {
    Scene scene(true);
    // Three capsules in a row, whose ends don't touch, on the ground
    std::vector<Entity> links;
    std::vector<JointId> joints;
    for (int i = 0; i < 3; ++i) {
        const float x = static_cast<float>(i);
        links.push_back(scene.put(RigidBody::capsule(0.1f, 0.8f), {x, 0.1f, 0.0f}, kLying));
        if (i > 0) {
            BallJointDesc joint;
            joint.anchor = {x - 0.5f, 0.1f, 0.0f};
            joints.push_back(scene.physics.addBallJoint(scene.registry, links[links.size() - 1],
                                                        links[links.size() - 2], joint));
        }
    }
    scene.run(120);
    REQUIRE(scene.physics.sleepingCount() == 3);

    SUBCASE("a push at one end") {
        scene.body(links[0]).velocity = {0.0f, 2.0f, 0.0f};
        scene.run(1);
        CHECK(scene.physics.sleepingCount() == 0);
        scene.run(300);
        CHECK(scene.physics.sleepingCount() == 3);
    }
    SUBCASE("removing a joint") {
        scene.physics.removeJoint(joints[1]);
        CHECK_FALSE(scene.physics.contains(joints[1]));
        scene.run(1);
        CHECK(scene.physics.sleepingCount() == 0);
        scene.run(120);
        REQUIRE(scene.physics.sleepingCount() == 3);
        // There are two islands now
        scene.body(links[2]).velocity = {0.0f, 2.0f, 0.0f};
        scene.run(1);
        CHECK(scene.physics.sleepingCount() == 2);
    }
    SUBCASE("removing a body") {
        scene.registry.destroy(links[1]);
        scene.run(1);
        CHECK(scene.physics.jointCount() == 0);
        CHECK(scene.physics.sleepingCount() == 0);
    }
    SUBCASE("a new joint") {
        scene.physics.addBallJoint(scene.registry, links[2], kNullEntity, BallJointDesc{});
        scene.run(1);
        CHECK(scene.physics.sleepingCount() == 0);
    }
}

TEST_CASE("Joints: what hangs still sleeps until its anchor moves or its motor starts (#509)") {
    SUBCASE("anchor") {
        Scene scene;
        const Entity beam = scene.put(RigidBody::box({2.0f, 0.1f, 0.1f}, 0.0f), {0.0f, 0.0f, 0.0f});
        const Entity sign = scene.put(RigidBody::box({0.5f, 0.3f, 0.05f}, 4.0f), {0.0f, -1.0f, 0.0f});
        BallJointDesc desc;
        desc.anchor = {0.0f, -0.1f, 0.0f};
        scene.physics.addBallJoint(scene.registry, sign, beam, desc);
        scene.run(120);
        REQUIRE(scene.body(sign).sleeping);
        scene.position(beam).x += 0.5f;
        scene.run(30);
        CHECK_FALSE(scene.body(sign).sleeping);
        CHECK(glm::length(scene.pointOf(sign, {0.0f, 0.9f, 0.0f}) - glm::vec3(0.5f, -0.1f, 0.0f)) < 0.01f);
    }
    SUBCASE("motor") {
        Door door;
        door.run(120);
        REQUIRE(door.body(door.leaf).sleeping);
        door.physics.setMotor(door.hinge, true, -1.0f);
        door.run(60);
        CHECK(door.physics.hingeAngle(door.hinge) == doctest::Approx(-0.935f).epsilon(0.02));
        // Against its limit it stops
        door.run(180);
        CHECK(door.physics.hingeAngle(door.hinge) == doctest::Approx(-1.5f).epsilon(0.01));
        CHECK(door.body(door.leaf).sleeping);
    }
    SUBCASE("a motor as slow as the hand of a clock never sleeps") {
        Door door(true, -0.02f);
        door.run(1200);
        CHECK_FALSE(door.body(door.leaf).sleeping);
        CHECK(door.physics.hingeAngle(door.hinge) == doctest::Approx(-0.4f).epsilon(0.01));
    }
    SUBCASE("a body that doesn't rotate, and never sleeps") {
        Scene scene(true);
        const Entity crate = scene.put(plain(glm::vec3(0.5f), 5.0f), {0.0f, 0.5f, 0.0f});
        const Entity ball = scene.put(RigidBody::box(glm::vec3(0.2f)), {2.0f, 0.2f, 0.0f});
        DistanceJointDesc rope;
        rope.anchorA = scene.position(ball);
        rope.anchorB = scene.position(crate);
        rope.minDistance = 0.0f;
        scene.physics.addDistanceJoint(scene.registry, ball, crate, rope);
        scene.run(120);
        CHECK(scene.physics.sleepingCount() == 0);
        scene.body(crate).velocity = {-8.0f, 0.0f, 0.0f};
        scene.run(60);
        CHECK(scene.position(ball).x < 1.9f); // Dragged along
        CHECK(glm::length(scene.position(ball) - scene.position(crate)) < 2.05f);
    }
}

TEST_CASE("Joints: a ragdoll falls down some steps in one piece (#509)") {
    Scene scene;
    scene.physics.setVoxels([](const glm::ivec3& p) { return p.y < std::max(3 - p.x, 0); });
    scene.physics.settings().gravity = {0.0f, -20.0f, 0.0f};
    struct Limb {
        Entity body;
        Entity parent;
        glm::vec3 inBody{0.0f};
        glm::vec3 inParent{0.0f};
        float bend = 0.0f;
    };
    std::vector<Limb> limbs;
    const glm::vec3 at{0.3f, 4.6f, 0.5f};
    const Entity chest = scene.put(RigidBody::box({0.2f, 0.3f, 0.12f}, 30.0f), at + glm::vec3(0, 0.3f, 0));
    const auto limb = [&](Entity parent, const glm::vec3& joint, float length, float radius, float mass,
                          float bend) {
        // Hangs from its joint
        const glm::vec3 center = joint - glm::vec3(0.0f, length * 0.5f, 0.0f);
        const Entity body = scene.put(RigidBody::capsule(radius, length, mass), at + center);
        ConeJointDesc desc;
        desc.anchor = at + joint;
        desc.coneAngle = bend;
        scene.physics.addConeJoint(scene.registry, body, parent, desc);
        // One that hangs over an edge would swing for a minute
        scene.body(body).angularDamping = 1.0f;
        scene.body(body).linearDamping = 0.5f;
        limbs.push_back(
            {body, parent, {0.0f, length * 0.5f, 0.0f}, desc.anchor - scene.position(parent), bend});
        return body;
    };
    for (const float side : {-1.0f, 1.0f}) {
        const Entity arm = limb(chest, {side * 0.3f, 0.55f, 0.0f}, 0.3f, 0.05f, 2.0f, 1.5f);
        limb(arm, {side * 0.3f, 0.25f, 0.0f}, 0.3f, 0.04f, 1.5f, 1.2f);
        const Entity thigh = limb(chest, {side * 0.12f, 0.0f, 0.0f}, 0.4f, 0.07f, 8.0f, 1.0f);
        limb(thigh, {side * 0.12f, -0.4f, 0.0f}, 0.4f, 0.05f, 4.0f, 1.2f);
    }
    scene.body(chest).velocity = {3.0f, 0.0f, 0.4f};
    for (int i = 0; i < 600; ++i) {
        scene.run(1);
        for (const Limb& l : limbs) {
            const glm::vec3 apart = scene.pointOf(l.body, l.inBody) - scene.pointOf(l.parent, l.inParent);
            CHECK(glm::length(apart) < 0.06f);
            const glm::vec3 up(0.0f, 1.0f, 0.0f);
            const float cosine = glm::dot(scene.rotation(l.body) * up, scene.rotation(l.parent) * up);
            CHECK(cosine > std::cos(l.bend + 0.25f));
        }
    }
    CHECK(scene.position(chest).x > 1.0f);
    CHECK(scene.position(chest).y > 0.0f);
    // A limb in the air rocks for a while, more or less depending on how it fell
    scene.physics.setVoxels([](const glm::ivec3& p) { return p.y < 0; });
    scene.run(1500);
    CHECK(scene.physics.sleepingCount() == 9);
}

TEST_CASE("Joints: what can't be joined isn't (#509)") {
    Scene scene;
    const Entity a = scene.put(RigidBody::sphere(0.5f), {0.0f, 0.0f, 0.0f});
    const Entity b = scene.put(RigidBody::sphere(0.5f), {2.0f, 0.0f, 0.0f});
    const Entity empty = scene.registry.create();
    CHECK_FALSE(scene.physics.addBallJoint(scene.registry, a, a, {}).valid());
    CHECK_FALSE(scene.physics.addBallJoint(scene.registry, empty, a, {}).valid());
    CHECK_FALSE(scene.physics.addBallJoint(scene.registry, a, empty, {}).valid());
    HingeJointDesc noAxis;
    noAxis.axis = glm::vec3(0.0f);
    CHECK_FALSE(scene.physics.addHingeJoint(scene.registry, a, b, noAxis).valid());
    CHECK(scene.physics.jointCount() == 0);

    // Calls with a joint that is gone do nothing
    const JointId joint = scene.physics.addBallJoint(scene.registry, a, b, {});
    REQUIRE(joint.valid());
    scene.physics.removeJoint(joint);
    scene.physics.removeJoint(joint);
    scene.physics.setMotor(joint, true, 1.0f);
    CHECK(scene.physics.hingeAngle(joint) == 0.0f);
    CHECK(scene.physics.sliderPosition(joint) == 0.0f);
    CHECK(scene.physics.addBallJoint(scene.registry, a, b, {}) != joint);
    scene.run(1);
    scene.registry.remove<RigidBody>(b);
    scene.run(1);
    CHECK(scene.physics.jointCount() == 0);
    CHECK(scene.physics.brokenJoints().empty());

    // Two that can't move
    const Entity wall = scene.put(RigidBody::box(glm::vec3(1.0f), 0.0f), {5.0f, 0.0f, 0.0f});
    scene.physics.addFixedJoint(scene.registry, wall, kNullEntity);
    scene.run(2);
    CHECK(scene.position(wall) == glm::vec3(5.0f, 0.0f, 0.0f));
}

TEST_CASE("Joints: a copy of the world goes on alike, and the origin can move (#509)") {
    Scene scene;
    const std::vector<Entity> chain = scene.chain(5, RigidBody::sphere(0.2f, 5.0f));
    scene.run(20);

    // Back to a copy of the bodies and the world, as rollback does
    PhysicsWorld saved = scene.physics;
    std::vector<std::pair<Transform, RigidBody>> bodies;
    for (const Entity entity : chain) {
        bodies.emplace_back(scene.registry.get<Transform>(entity), scene.body(entity));
    }
    scene.run(60);
    const glm::vec3 end = scene.position(chain.back());
    for (std::size_t i = 0; i < chain.size(); ++i) {
        scene.registry.get<Transform>(chain[i]) = bodies[i].first;
        scene.body(chain[i]) = bodies[i].second;
    }
    scene.physics = saved;
    scene.run(60);
    CHECK(scene.position(chain.back()) == end);

    const glm::vec3 shift{100.0f, -40.0f, 8.0f};
    for (const Entity entity : chain) {
        scene.position(entity) -= shift;
    }
    scene.physics.shiftOrigin(shift);
    scene.run(1);
    CHECK(glm::length(scene.pointOf(chain.front(), {0.0f, 0.15f, 0.0f}) + shift) < 0.01f);
    CHECK(glm::length(scene.body(chain.front()).velocity) < 20.0f);
}
