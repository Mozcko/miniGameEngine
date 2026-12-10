// Full rigid-body dynamics on Jolt (#222): acceptance tests from the issue plus the engine wrapper
#include <doctest/doctest.h>
#include <mge/core/anim/Skeleton.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/jolt/JoltBody.h>
#include <mge/jolt/JoltWorld.h>
#include <mge/jolt/Ragdoll.h>

#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <vector>

using namespace mge;

namespace {
    constexpr float kDt = 1.0f / 60.0f;

    BodyId ground(JoltWorld& physics) {
        return physics.addBody(BodyDesc::box({40.0f, 1.0f, 40.0f}, MotionType::Static), {0.0f, -0.5f, 0.0f});
    }
} // namespace

TEST_CASE("Jolt: a stack of 10 boxes stays standing") {
    JoltWorld physics;
    ground(physics);
    std::vector<BodyId> boxes;
    for (int i = 0; i < 10; ++i)
        boxes.push_back(
            physics.addBody(BodyDesc::box({1.0f, 1.0f, 1.0f}), {0.0f, 0.5f + float(i) * 1.001f, 0.0f}));
    for (int i = 0; i < 60 * 5; ++i) physics.step(kDt);
    for (int i = 0; i < 10; ++i) {
        const glm::vec3 p = physics.position(boxes[std::size_t(i)]);
        CHECK(glm::length(glm::vec2(p.x, p.z)) < 0.1f); // Settles with a little drift, never topples
        CHECK(p.y == doctest::Approx(0.5f + float(i)).epsilon(0.01));
        CHECK(std::abs(glm::dot(physics.rotation(boxes[std::size_t(i)]) * glm::vec3(0, 1, 0),
                                glm::vec3(0, 1, 0))) > 0.999f);
    }
    CHECK(physics.sleeping(boxes.back()));                     // Settled stacks go to sleep
    CHECK(physics.mass(boxes[0]) == doctest::Approx(1000.0f)); // 1 m³ of water
}

TEST_CASE("Jolt: a hinge motor spins its body at the set speed") {
    JoltWorld physics;
    const BodyId wheel = physics.addBody(BodyDesc::box({2.0f, 0.2f, 0.2f}), {0.0f, 2.0f, 0.0f});
    HingeJointDesc hinge;
    hinge.anchor = {0.0f, 2.0f, 0.0f};
    hinge.axis = {0.0f, 0.0f, 1.0f};
    hinge.motor = true;
    hinge.motorSpeed = 3.0f;
    const JointId joint = physics.addHingeJoint(wheel, {}, hinge);
    REQUIRE(joint.valid());
    for (int i = 0; i < 60; ++i) physics.step(kDt);
    CHECK(physics.angularVelocity(wheel).z == doctest::Approx(3.0f).epsilon(0.02));
    CHECK(glm::length(physics.position(wheel) - glm::vec3(0.0f, 2.0f, 0.0f)) < 0.01f); // Stays on its axle
    physics.setMotor(joint, true, -1.0f);
    for (int i = 0; i < 60; ++i) physics.step(kDt);
    CHECK(physics.angularVelocity(wheel).z == doctest::Approx(-1.0f).epsilon(0.02));
}

TEST_CASE("Jolt: a pendulum keeps its energy within tolerance") {
    // The solver damps slightly (first order in the step): sub-steps keep a 1 m pendulum within 5 % of m·g·L
    // over 1.5 swings, and it never gains energy
    JoltSettings settings;
    settings.collisionSteps = 8;
    JoltWorld physics(settings);
    BodyDesc bob = BodyDesc::sphere(0.1f);
    bob.linearDamping = 0.0f;
    bob.angularDamping = 0.0f;
    bob.allowSleep = false;
    const BodyId body = physics.addBody(bob, {1.0f, 3.0f, 0.0f}); // 1 m from the pivot, horizontal
    BallJointDesc pivot;
    pivot.anchor = {0.0f, 3.0f, 0.0f};
    const JointId joint = physics.addBallJoint(body, {}, pivot);
    REQUIRE(joint.valid());
    const float scale = physics.mass(body) * 9.81f * 1.0f; // m·g·L
    const float start = physics.energy();
    float lowest = 1e9f;
    for (int i = 0; i < 60 * 3; ++i) {
        physics.step(kDt);
        lowest = std::min(lowest, physics.position(body).y);
        CHECK(glm::distance(physics.position(body), pivot.anchor) == doctest::Approx(1.0f).epsilon(0.01));
        CHECK(physics.energy() - start < 0.001f * scale);
    }
    CHECK(lowest < 2.05f); // It swung through the bottom
    CHECK((start - physics.energy()) / scale < 0.05f);
}

namespace {
    // A small scene: tumbling boxes on a ramp, a hinge and a spring. Returns every body's final state.
    std::vector<float> simulateScene() {
        JoltWorld physics;
        ground(physics);
        physics.addBody(BodyDesc::box({6.0f, 0.4f, 4.0f}, MotionType::Static), {0.0f, 2.0f, 0.0f},
                        glm::angleAxis(0.4f, glm::vec3(0, 0, 1)));
        std::vector<BodyId> bodies;
        for (int i = 0; i < 12; ++i)
            bodies.push_back(
                physics.addBody(BodyDesc::box({0.5f, 0.5f, 0.5f}),
                                {-1.5f + float(i % 4) * 0.6f, 5.0f + float(i / 4), float(i % 3) * 0.3f},
                                glm::angleAxis(float(i) * 0.3f, glm::normalize(glm::vec3(1, 1, 0)))));
        const BodyId arm = physics.addBody(BodyDesc::box({2.0f, 0.2f, 0.2f}), {4.0f, 3.0f, 0.0f});
        HingeJointDesc hinge;
        hinge.anchor = {3.0f, 3.0f, 0.0f};
        physics.addHingeJoint(arm, {}, hinge);
        bodies.push_back(arm);
        const BodyId weight = physics.addBody(BodyDesc::sphere(0.3f), {-4.0f, 4.0f, 0.0f});
        DistanceJointDesc spring;
        spring.anchorA = {-4.0f, 4.0f, 0.0f};
        spring.anchorB = {-4.0f, 6.0f, 0.0f};
        spring.minDistance = 0.0f;
        spring.maxDistance = 2.0f;
        spring.frequency = 2.0f;
        spring.damping = 0.1f;
        physics.addDistanceJoint(weight, {}, spring);
        bodies.push_back(weight);
        for (int i = 0; i < 240; ++i) physics.step(kDt);
        std::vector<float> state;
        for (BodyId b : bodies) {
            const glm::vec3 p = physics.position(b);
            const glm::quat q = physics.rotation(b);
            state.insert(state.end(), {p.x, p.y, p.z, q.x, q.y, q.z, q.w});
        }
        return state;
    }
} // namespace

TEST_CASE("Jolt: deterministic – the same scene twice gives bit-identical results") {
    const std::vector<float> a = simulateScene();
    const std::vector<float> b = simulateScene();
    CHECK(a == b);
}

TEST_CASE("Jolt: breakable joints, sliders and distance springs") {
    JoltWorld physics;
    // A heavy box hanging from a fixed joint that can hold 20 kN: it breaks, the light one holds
    BodyDesc heavyDesc = BodyDesc::box({1.0f, 1.0f, 1.0f});
    heavyDesc.mass = 5000.0f; // 49 kN of weight
    const BodyId heavy = physics.addBody(heavyDesc, {0.0f, 10.0f, 0.0f});
    BodyDesc lightDesc = BodyDesc::box({1.0f, 1.0f, 1.0f});
    lightDesc.mass = 100.0f;
    const BodyId light = physics.addBody(lightDesc, {5.0f, 10.0f, 0.0f});
    FixedJointDesc weld;
    weld.breakForce = 20000.0f;
    const JointId heavyJoint = physics.addFixedJoint(heavy, {}, weld);
    const JointId lightJoint = physics.addFixedJoint(light, {}, weld);
    bool broke = false;
    for (int i = 0; i < 30; ++i) {
        physics.step(kDt);
        for (JointId j : physics.brokenJoints()) broke |= j == heavyJoint;
    }
    CHECK(broke);
    CHECK_FALSE(physics.contains(heavyJoint));
    CHECK(physics.contains(lightJoint));
    CHECK(physics.position(heavy).y < 9.0f);
    CHECK(physics.position(light).y == doctest::Approx(10.0f).epsilon(0.01));

    // Slider with a motor along x, limited to 2 m
    const BodyId sled = physics.addBody(BodyDesc::box({0.5f, 0.5f, 0.5f}), {0.0f, 20.0f, 0.0f});
    SliderJointDesc rail;
    rail.anchor = {0.0f, 20.0f, 0.0f};
    rail.axis = {1.0f, 0.0f, 0.0f};
    rail.minDistance = 0.0f;
    rail.maxDistance = 2.0f;
    rail.motor = true;
    rail.motorSpeed = 1.0f;
    const JointId slider = physics.addSliderJoint(sled, {}, rail);
    for (int i = 0; i < 60; ++i) physics.step(kDt);
    CHECK(physics.sliderPosition(slider) == doctest::Approx(1.0f).epsilon(0.05));
    CHECK(physics.position(sled).y == doctest::Approx(20.0f).epsilon(0.001));
    for (int i = 0; i < 120; ++i) physics.step(kDt);
    CHECK(physics.sliderPosition(slider) == doctest::Approx(2.0f).epsilon(0.02)); // Stopped by the limit

    // Removing a body removes its joints
    physics.removeBody(sled);
    CHECK_FALSE(physics.contains(slider));
}

TEST_CASE("Jolt: raycasts, sphere overlaps and contact events") {
    JoltWorld physics;
    const BodyId floor = ground(physics);
    const BodyId ball = physics.addBody(BodyDesc::sphere(0.5f), {0.0f, 3.0f, 0.0f});
    const std::optional<PhysicsRayHit> hit =
        physics.raycast(Ray({0.0f, 10.0f, 0.0f}, {0.0f, -1.0f, 0.0f}), 20.0f);
    REQUIRE(hit.has_value());
    CHECK(hit->body == ball);
    CHECK(hit->distance == doctest::Approx(6.5f).epsilon(0.01));
    CHECK(hit->normal.y == doctest::Approx(1.0f).epsilon(0.01));
    CHECK(physics.overlapSphere({0.0f, 3.0f, 0.0f}, 0.1f) == std::vector<BodyId>{ball});
    bool landed = false;
    for (int i = 0; i < 90 && !landed; ++i) {
        physics.step(kDt);
        for (const ContactEvent& c : physics.contacts())
            landed |= (c.a == floor && c.b == ball) || (c.a == ball && c.b == floor);
    }
    CHECK(landed);
}

TEST_CASE("Jolt ECS: JoltBody entities get bodies, move their Transforms and are cleaned up") {
    JoltWorld physics;
    World world;
    addJoltSystem(world, physics);
    Registry& registry = world.registry();
    const Entity floor = registry.create();
    registry.add<Transform>(floor).position = {0.0f, -0.5f, 0.0f};
    registry.add<JoltBody>(floor).desc = BodyDesc::box({20.0f, 1.0f, 20.0f}, MotionType::Static);
    const Entity crate = registry.create();
    registry.add<Transform>(crate).position = {0.0f, 4.0f, 0.0f};
    registry.add<Transform>(crate).rotation = glm::angleAxis(0.5f, glm::vec3(1, 0, 0));
    registry.add<JoltBody>(crate).desc = BodyDesc::box({1.0f, 1.0f, 1.0f});
    const Entity lift = registry.create();
    registry.add<Transform>(lift).position = {5.0f, 0.0f, 0.0f};
    registry.add<JoltBody>(lift).desc = BodyDesc::box({2.0f, 0.2f, 2.0f}, MotionType::Kinematic);

    for (int i = 0; i < 180; ++i) {
        registry.get<Transform>(lift).position.y += 0.01f; // The game moves kinematic bodies
        world.run(SystemPhase::Fixed, kDt);
    }
    CHECK(physics.bodyCount() == 3);
    CHECK(registry.get<Transform>(crate).position.y ==
          doctest::Approx(0.5f).epsilon(0.02)); // Fell and settled
    CHECK(physics.position(registry.get<JoltBody>(lift).body).y == doctest::Approx(1.8f).epsilon(0.02));
    CHECK(physics.userData(registry.get<JoltBody>(crate).body) == crate.index);

    registry.destroy(crate);
    registry.remove<JoltBody>(lift);
    world.run(SystemPhase::Fixed, kDt);
    CHECK(physics.bodyCount() == 1);
}

TEST_CASE("Jolt ragdoll: a skeleton falls limp, stays connected and comes back as a pose") {
    // A small T-shaped figure: hips → spine → head, spine → two arms, hips → two legs
    std::vector<Joint> joints(9);
    auto set = [&](int i, const char* name, int parent, glm::vec3 local) {
        joints[std::size_t(i)].name = name;
        joints[std::size_t(i)].parent = parent;
        joints[std::size_t(i)].rest.position = local;
    };
    set(0, "hips", -1, {0.0f, 1.0f, 0.0f});
    set(1, "spine", 0, {0.0f, 0.3f, 0.0f});
    set(2, "head", 1, {0.0f, 0.3f, 0.0f});
    set(3, "armL", 1, {-0.2f, 0.2f, 0.0f});
    set(4, "handL", 3, {-0.5f, 0.0f, 0.0f});
    set(5, "armR", 1, {0.2f, 0.2f, 0.0f});
    set(6, "handR", 5, {0.5f, 0.0f, 0.0f});
    set(7, "legL", 0, {-0.1f, 0.0f, 0.0f});
    set(8, "footL", 7, {0.0f, -0.9f, 0.0f});
    const Skeleton skeleton(joints);
    const Pose rest = skeleton.restPose();

    JoltWorld physics;
    ground(physics);
    const glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    Ragdoll ragdoll = createRagdoll(physics, skeleton, rest, model);
    REQUIRE(ragdoll.valid());
    CHECK(ragdoll.joints.size() >= 4);

    // At creation the read-back pose is the input pose
    const Pose start = ragdollPose(physics, ragdoll, skeleton, rest);
    for (int j = 0; j < skeleton.jointCount(); ++j)
        CHECK(glm::distance(start.local[std::size_t(j)].position, rest.local[std::size_t(j)].position) <
              1e-3f);

    setRagdollVelocity(physics, ragdoll, {1.0f, 0.0f, 0.0f});
    for (int i = 0; i < 60 * 4; ++i) physics.step(kDt);
    const Pose fallen = ragdollPose(physics, ragdoll, skeleton, rest);
    std::vector<glm::mat4> global;
    computeGlobalMatrices(skeleton, fallen, global);
    // Lying on the ground, every joint still at its bone's length from its parent
    for (int j = 0; j < skeleton.jointCount(); ++j) {
        const glm::vec3 world = glm::vec3(model * global[std::size_t(j)][3]);
        CHECK(world.y < 0.8f);
        CHECK(world.y > -0.1f);
        const int parent = skeleton.joint(j).parent;
        if (parent < 0) continue;
        CHECK(glm::length(fallen.local[std::size_t(j)].position) ==
              doctest::Approx(glm::length(rest.local[std::size_t(j)].position)).epsilon(0.05));
    }
    removeRagdoll(physics, ragdoll);
    CHECK(physics.bodyCount() == 1);
}
