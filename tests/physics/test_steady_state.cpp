// Steady state (#494): once warm, the engine's per-frame work allocates nothing. Needs the allocation counter
// (MGE_COUNT_ALLOCATIONS: dev and ci presets).
#include <doctest/doctest.h>

#include <mge/core/Allocations.h>
#include <mge/core/Application.h>
#include <mge/core/Clock.h>
#include <mge/core/Jobs.h>
#include <mge/core/LocalLights.h>
#include <mge/core/Particles.h>
#include <mge/core/anim/Animator.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/nav/NavAgent.h>
#include <mge/physics/CapsuleCharacterController.h>
#include <mge/physics/CharacterController.h>
#include <mge/physics/CollisionWorld.h>
#include <mge/physics/KinematicController2D.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/PhysicsWorld2D.h>
#include <mge/physics/SoftBody.h>
#include <mge/physics/Vehicle.h>
#include <mge/voxel/ChunkStreamer.h>

#include <cmath>
#include <memory>
#include <vector>

using namespace mge;

namespace {
    constexpr std::uint64_t kWarmUpFrames = 300;
    constexpr std::uint64_t kFrames = 600;

    struct Step {
        int foot = 0;
    };

    // Everything here moves for ever, so each system keeps doing its real work
    class SteadyGame : public Application {
    public:
        SteadyGame() : Application(makeConfig()) { setClock(std::make_unique<ManualClock>(1.0 / 60.0)); }

        std::uint64_t allocations = 0; // Of the frames after the warm-up
        std::vector<LocalLight> lights;
        int steps = 0;

    protected:
        bool onInit() override {
            Registry& registry = world().registry();
            const SolidQuery floor = [](const glm::ivec3& block) { return block.y < 0; };
            m_physics.setVoxels(floor);
            m_ground.addTriangle({-50, 0, -50}, {-50, 0, 50}, {50, 0, 50});
            m_ground.addTriangle({-50, 0, -50}, {50, 0, 50}, {50, 0, -50});
            m_ground.build();
            m_field.build({32, 32}, {{16, 16}}, [](int, int) { return 1.0f; });

            addAnimatorSystem(world());
            addNavAgentSystem(world(), m_field);
            addCharacterSystem(world(), floor);
            addCapsuleCharacterSystem(world(), m_ground);
            addPhysicsSystem(world(), m_physics);
            addCollisionWorldSystem(world(), m_colliders);
            addParticleSystem(world());
            addCharacterCameraSystem(world(), time());
            world().addSystem(SystemPhase::Render, "transforms",
                              [](World& w, float) { TransformSystem::update(w.registry()); });

            for (int i = 0; i < 24; ++i) { // Piles of resting and bouncing bodies
                const Entity e = registry.create();
                registry.add<Transform>(e).position = {float(i % 6) * 0.9f, 1.0f + float(i / 6) * 1.1f, 0.0f};
                RigidBody& body = registry.add<RigidBody>(e);
                body.shape = i % 2 ? ShapeType::Sphere : ShapeType::Box;
                body.restitution = i % 6 == 0 ? 1.0f : 0.1f;
            }
            m_walker = registry.create();
            registry.add<Transform>(m_walker).position = {10.0f, 0.0f, 0.0f};
            registry.add<CharacterController>(m_walker).input.moveForward = 1.0f;
            registry.add<Collider>(m_walker) = Collider::capsule(0.4f, 1.8f);
            m_runner = registry.create();
            registry.add<Transform>(m_runner).position = {10.0f, 0.0f, 10.0f};
            registry.add<CapsuleCharacterController>(m_runner).input.moveForward = 1.0f;
            const Entity camera = registry.create();
            registry.add<Transform>(camera);
            registry.add<CharacterCamera>(camera).target = m_walker;
            for (int i = 0; i < 8; ++i) { // Triggers along the walker's circle
                const Entity e = registry.create();
                const float angle = float(i) * 0.785f;
                registry.add<Transform>(e).position = {10.0f + 3.0f * std::cos(angle), 0.5f,
                                                       3.0f * std::sin(angle)};
                registry.add<Collider>(e) = Collider::sphere(1.0f, true);
            }
            Entity parent;
            for (int i = 0; i < 20; ++i) { // A chain of children with lights and emitters
                const Entity e = registry.create();
                registry.add<Transform>(e).position = {0.5f, 0.0f, 0.0f};
                if (i > 0) registry.add<Parent>(e).entity = parent;
                if (i % 4 == 0) registry.add<PointLight>(e);
                if (i % 5 == 0) registry.add<ParticleEmitter>(e, particles::fire());
                parent = e;
            }
            m_spinner = parent;
            for (int i = 0; i < 40; ++i) {
                const Entity e = registry.create();
                registry.add<Transform>(e).position = {float(i % 8) * 4.0f, 0.0f, float(i / 8) * 6.0f};
                registry.add<NavAgent>(e);
            }
            auto controller = std::make_shared<AnimatorController>();
            controller->addParameter("speed", AnimatorParameterType::Float);
            AnimatorLayer& layer = controller->layers[std::size_t(controller->addLayer("base"))];
            AnimatorState idle, walk;
            idle.name = "idle";
            walk.name = "walk";
            walk.events = {{0.5f, "footstep"}};
            layer.addState(idle);
            layer.addState(walk);
            layer.addTransition(0, 1).conditions = {{"speed", AnimatorConditionOp::Greater, 0.5f}};
            layer.addTransition(1, 0).conditions = {{"speed", AnimatorConditionOp::Less, 0.5f}};
            registry.add<Animator>(m_walker, Animator(controller));

            tweens().play(Tween<float>(0.0f, 1.0f, 0.5f).setLoops(-1, TweenLoop::Yoyo),
                          [this](float v) { m_glow = v; });
            events().subscribe<Step>([this](const Step& step) { steps += step.foot; });
            return true;
        }

        void onUpdate(float) override {
            const std::uint64_t now = totalAllocations().count;
            if (getFrameCount() > kWarmUpFrames) allocations += now - m_before;
            m_before = now;

            Registry& registry = world().registry();
            const float t = float(time().elapsed());
            registry.get<CharacterController>(m_walker).yaw = glm::degrees(t * 1.4f);
            registry.get<CharacterController>(m_walker).input.jump = getFrameCount() % 90 == 0;
            registry.get<CapsuleCharacterController>(m_runner).yaw = glm::degrees(t);
            registry.get<Transform>(m_spinner).rotation = glm::angleAxis(t, glm::vec3(0, 1, 0));
            Animator& animator = registry.get<Animator>(m_walker);
            animator.setFloat("speed", std::sin(t * 2.0f) + m_glow);
            for (int i = 0; i < 4; ++i) events().emit(Step{i % 2});
            gatherLocalLights(registry, lights);
        }

    private:
        static ApplicationConfig makeConfig() {
            ApplicationConfig config;
            config.headless = true;
            config.maxFrames = kFrames;
            return config;
        }

        PhysicsWorld m_physics;
        CollisionWorld m_colliders;
        MeshCollider m_ground;
        FlowField m_field;
        Entity m_walker, m_runner, m_spinner;
        float m_glow = 0.0f;
        std::uint64_t m_before = 0;
    };
}

TEST_CASE(
    "Steady state: the loop, ECS, physics, particles, animation and navigation allocate nothing (#494)" *
    doctest::skip(!countsAllocations())) {
    SteadyGame game;
    // On one thread: with several, a system may run on one for the first time long after the warm-up, and
    // then its temporary lists grow once more (tests/core/test_parallel_systems.cpp counts those)
    game.world().setDeterministic(true);
    REQUIRE(game.run() == 0);
    CHECK(game.steps > 0);
    CHECK(game.lights.size() == 5);
    CHECK(game.allocations == 0);
    for (const Profiler::Entry& scope : game.profiler().entries()) { // Which one, in the last frame
        CAPTURE(scope.name);
        CHECK(scope.allocations == 0);
    }
}

TEST_CASE("Steady state: bodies that rotate and their joints allocate nothing (#507, #509)" *
          doctest::skip(!countsAllocations())) {
    Registry registry;
    PhysicsWorld physics({}, [](const glm::ivec3& p) {
        return p.y < 0 || p.x < 0 || p.x >= 8 || p.z < 0 || p.z >= 8; // A pit
    });
    auto ground = std::make_shared<MeshCollider>();
    ground->addTriangle({0, 1, 0}, {0, 0, 8}, {8, 1, 0});
    ground->addTriangle({0, 0, 8}, {8, 0, 8}, {8, 1, 0});
    ground->build();
    registry.add<Transform>(registry.create()); // Entity 0 has no body
    const Entity slope = registry.create();
    registry.add<Transform>(slope);
    registry.add<RigidBody>(slope, RigidBody::staticMesh(ground));
    const Entity mixer = registry.create(); // Keeps everything moving
    registry.add<Transform>(mixer).position = {4.0f, 1.0f, 4.0f};
    registry.add<RigidBody>(mixer, RigidBody::box({3.0f, 0.2f, 0.2f}, 0.0f)).angularVelocity.y = 3.0f;
    for (int i = 0; i < 40; ++i) {
        const Entity e = registry.create();
        registry.add<Transform>(e).position = {1.0f + float(i % 5) * 1.4f, 3.0f + float(i / 10) * 1.2f,
                                               1.5f + float(i / 5 % 2) * 4.0f};
        registry.add<RigidBody>(e, i % 4 == 0   ? RigidBody::sphere(0.4f)
                                   : i % 4 == 1 ? RigidBody::capsule(0.25f, 1.0f)
                                   : i % 4 == 2 ? RigidBody::box({0.4f, 0.3f, 0.5f})
                                                : RigidBody{});
    }
    for (int doll = 0; doll < 4; ++doll) { // Chains that fall into the pit, held by every kind of joint
        Entity previous = kNullEntity;
        for (int i = 0; i < 7; ++i) {
            const Entity e = registry.create();
            const glm::vec3 position(1.0f + float(doll) * 2.0f, 8.0f + 0.5f * float(i), 4.0f);
            registry.add<Transform>(e).position = position;
            registry.add<RigidBody>(e, RigidBody::capsule(0.12f, 0.5f)).angularDamping = 1.0f;
            const glm::vec3 anchor = position - glm::vec3(0.0f, 0.25f, 0.0f);
            if (i == 1) physics.addFixedJoint(registry, e, previous);
            if (i == 2) physics.addHingeJoint(registry, e, previous, {{}, anchor});
            if (i == 3) physics.addBallJoint(registry, e, previous, {{}, anchor});
            if (i == 4) physics.addConeJoint(registry, e, previous, {{}, anchor});
            if (i == 5) physics.addDistanceJoint(registry, e, previous, {{}, anchor, anchor});
            if (i == 6) physics.addSliderJoint(registry, e, previous, {{}, anchor, {0, 1, 0}, -0.1f, 0.1f});
            previous = e;
        }
    }
    CHECK(physics.jointCount() == 24);
    std::uint64_t before = 0;
    std::size_t mostAsleep = 0;
    for (std::uint64_t frame = 0; frame < 5 * kFrames; ++frame) { // Longer: a heap takes time to settle
        if (frame == 3 * kFrames) before = threadAllocations().count;
        if (frame == 4 * kFrames) registry.get<RigidBody>(mixer).angularVelocity.y = 0.0f; // They fall asleep
        physics.step(registry, 1.0f / 60.0f);
        mostAsleep = std::max(mostAsleep, physics.sleepingCount());
    }
    CHECK(threadAllocations().count - before == 0);
    CHECK(mostAsleep > 20);
}

TEST_CASE("Steady state: vehicles allocate nothing (#511)" * doctest::skip(!countsAllocations())) {
    Registry registry;
    PhysicsWorld physics({}, [](const glm::ivec3& block) { return block.y < 0; });
    std::vector<Entity> cars;
    for (int i = 0; i < 6; ++i) {
        const Entity car = registry.create();
        registry.add<Transform>(car).position = {6.0f * float(i), 0.8f, 0.0f};
        registry.add<RigidBody>(car, RigidBody::box({0.9f, 0.35f, 2.0f}, 1200.0f));
        registry.add<Vehicle>(car, Vehicle::car(1.6f, 2.6f, -0.1f, 0.35f)).throttle = 0.5f;
        cars.push_back(car);
    }
    const Entity ramp = registry.create();
    registry.add<Transform>(ramp).position = {0.0f, 0.0f, -10.0f};
    registry.add<RigidBody>(ramp, RigidBody::box({50.0f, 0.1f, 2.0f}, 0.0f));

    std::uint64_t before = 0;
    for (std::uint64_t frame = 0; frame < kFrames; ++frame) {
        if (frame == kWarmUpFrames) before = threadAllocations().count;
        for (const Entity car : cars) {
            registry.get<Vehicle>(car).steer = std::sin(float(frame) * 0.03f);
        }
        physics.step(registry, 1.0f / 60.0f);
    }
    CHECK(threadAllocations().count - before == 0);
    CHECK(registry.get<Vehicle>(cars[0]).speed > 5.0f);
}

TEST_CASE("Steady state: ropes, cloths and their meshes allocate nothing (#512)" *
          doctest::skip(!countsAllocations())) {
    Registry registry;
    PhysicsWorld physics({}, [](const glm::ivec3& block) { return block.y < 0; });
    std::vector<Entity> softs;
    const auto put = [&](const SoftBody& soft) {
        softs.push_back(registry.create());
        registry.add<SoftBody>(softs.back(), soft);
    };
    SoftBody flag = SoftBody::cloth({0.0f, 3.0f, 0.0f}, {1.5f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 16, 11);
    for (int row = 0; row < 11; ++row) {
        flag.pin(flag.particle(0, row));
    }
    put(flag);
    SoftBody curtain = SoftBody::cloth({0.0f, 2.0f, 2.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, -2.5f, 0.0f}, 17, 21);
    curtain.stiffness = 0.01f;
    for (int column = 0; column < 17; column += 2) {
        curtain.pin(curtain.particle(column));
    }
    put(curtain);
    SoftBody rope = SoftBody::rope({0.0f, 2.0f, 4.0f}, {2.0f, 2.0f, 4.0f}, 31, 5.0f);
    rope.pin(0);
    rope.pin(30);
    put(rope);
    const Entity ball = registry.create(); // It rolls to and fro through all of them
    registry.add<Transform>(ball);
    registry.add<RigidBody>(ball, RigidBody::sphere(0.4f, 0.0f));

    MeshData mesh;
    std::uint64_t before = 0;
    for (std::uint64_t frame = 0; frame < kFrames; ++frame) {
        if (frame == kWarmUpFrames) before = threadAllocations().count;
        const float time = float(frame) / 60.0f;
        registry.get<Transform>(ball).position = {1.0f, 1.0f, 2.0f + 2.5f * std::sin(2.0f * time)};
        physics.settings().wind = {10.0f + 5.0f * std::sin(3.0f * time), 0.0f, 3.0f};
        physics.step(registry, 1.0f / 60.0f);
        for (const Entity soft : softs) {
            buildSoftBodyMesh(registry.get<SoftBody>(soft), 0.5f, mesh);
        }
    }
    CHECK(threadAllocations().count - before == 0);
    CHECK(registry.get<SoftBody>(softs[0]).positions[15].x > 0.7f);
}

TEST_CASE("Steady state: 2D bodies, triggers and characters allocate nothing (#494)" *
          doctest::skip(!countsAllocations())) {
    Registry registry;
    CollisionWorld2D colliders;
    PhysicsWorld2D physics;
    const TileCollisionMap tiles{[](const glm::ivec2& tile) {
        const bool wall = tile.y >= 10 || tile.x < 0 || tile.x >= 20;
        return wall ? TileShape::solid() : TileShape::empty();
    }};
    for (int i = 0; i < 30; ++i) {
        const Entity e = registry.create();
        registry.add<Transform>(e).position = {1.0f + float(i % 10) * 1.8f, 8.0f - float(i / 10) * 1.5f,
                                               0.0f};
        registry.add<Collider2D>(e) = i % 3 ? Collider2D::circle(0.5f) : Collider2D::box({0.5f, 0.5f});
        registry.add<RigidBody2D>(e).restitution = i % 4 ? 0.2f : 1.0f;
    }
    const Entity trigger = registry.create();
    registry.add<Transform>(trigger);
    registry.add<Collider2D>(trigger) = Collider2D::box({2.0f, 2.0f}, true);
    KinematicController2D player({}, {5.0f, 5.0f});

    std::uint64_t before = 0;
    constexpr float kDt = 1.0f / 60.0f;
    for (std::uint64_t frame = 0; frame < kFrames; ++frame) {
        if (frame == kWarmUpFrames) before = threadAllocations().count;
        const float t = float(frame) * kDt;
        registry.get<Transform>(trigger).position = {10.0f + 8.0f * std::sin(t * 3.0f), 8.0f, 0.0f};
        colliders.syncFromRegistry(registry);
        physics.step(registry, colliders, &tiles, kDt);
        colliders.stepTriggers();
        Collision2DScene scene;
        scene.tiles = &tiles;
        scene.colliders = &colliders;
        KinematicInput2D input;
        input.move = std::sin(t);
        input.jump = frame % 60 < 20;
        player.step(input, scene, kDt);
    }
    CHECK(threadAllocations().count - before == 0);
}

TEST_CASE("Steady state: 2D bodies that rotate allocate nothing, also with joints and asleep (#510)" *
          doctest::skip(!countsAllocations())) {
    Registry registry;
    CollisionWorld2D colliders;
    PhysicsWorld2D physics;
    const TileCollisionMap tiles{[](const glm::ivec2& tile) {
        const bool wall = tile.y >= 10 || tile.x < 0 || tile.x >= 20;
        return wall ? TileShape::solid() : TileShape::empty();
    }};
    std::vector<Entity> bodies;
    for (int i = 0; i < 30; ++i) {
        const Entity e = registry.create();
        registry.add<Transform>(e).position = {1.0f + float(i % 10) * 1.8f, 8.0f - float(i / 10) * 1.5f,
                                               0.0f};
        const Collider2D shape = i % 3 ? Collider2D::capsule(0.2f, 1.0f) : Collider2D::box({0.5f, 0.5f});
        registry.add<Collider2D>(e) = shape.rotating();
        registry.add<RigidBody2D>(e);
        bodies.push_back(e);
    }
    RevoluteJoint2DDesc pin;
    pin.anchor = {1.0f, 6.0f};
    physics.addRevoluteJoint(registry, bodies[0], kNullEntity, pin);
    physics.addWeldJoint(registry, bodies[5], bodies[6]);

    std::uint64_t before = 0;
    for (std::uint64_t frame = 0; frame < 4 * kFrames; ++frame) {
        if (frame == 2 * kFrames) before = threadAllocations().count;
        const float t = float(frame) / 60.0f;
        // A push now and then
        if (frame % 60 == 0 && frame < 3 * kFrames) {
            registry.get<RigidBody2D>(bodies[(frame / 60) % 30]).velocity = {5.0f * std::sin(t), -8.0f};
        }
        colliders.syncFromRegistry(registry);
        physics.step(registry, colliders, &tiles, 1.0f / 60.0f);
    }
    CHECK(threadAllocations().count - before == 0);
}

TEST_CASE("Steady state: a ChunkStreamer with nothing to load allocates nothing (#503)" *
          doctest::skip(!countsAllocations())) {
    BlockRegistry blocks;
    VoxelWorld world(blocks);
    JobSystem jobs(1);
    for (JobSystem* threads : {static_cast<JobSystem*>(nullptr), &jobs}) {
        ChunkStreamer streamer(world, {}, threads);
        while (!streamer.idle()) {
            streamer.update({});
            jobs.waitIdle();
        }
        const std::uint64_t before = threadAllocations().count;
        for (int i = 0; i < 100; ++i) streamer.update({});
        CHECK(threadAllocations().count - before == 0);
        CHECK(world.chunkCount() > 0);
        streamer.remeshAll();
    }
}
