// Loops of the engine that share out their work (#497): the same result with any number of threads
#include <doctest/doctest.h>
#include <mge/core/Application.h>
#include <mge/core/Jobs.h>
#include <mge/core/ParallelSort.h>
#include <mge/core/Particles.h>
#include <mge/core/Random.h>
#include <mge/core/anim/AnimatorPose.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/core/math/Lod.h>
#include <mge/core/math/OcclusionBuffer.h>
#include <mge/core/nav/NavAgent.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

using namespace mge;

namespace {
    constexpr float kDt = 1.0f / 60.0f;

    float between(Pcg32& rng, float low, float high) {
        return low + (high - low) * rng.nextFloat01();
    }

    bool sameBits(const glm::vec3& a, const glm::vec3& b) {
        return std::memcmp(&a, &b, sizeof(a)) == 0;
    }
}

TEST_CASE("parallelSort: like std::sort, for any size and number of threads (#497)") {
    Pcg32 rng(497);
    for (const unsigned threads : {1u, 2u, 3u, 7u}) {
        JobSystem jobs(threads);
        for (const std::size_t count : {0u, 1u, 2u, 2047u, 2048u, 2049u, 5000u, 16384u, 40001u}) {
            for (const std::uint32_t values : {2u, 100u, 0xffffffffu}) {
                std::vector<std::uint32_t> items(count);
                for (std::uint32_t& item : items) item = rng.nextU32() % values;
                std::vector<std::uint32_t> expected = items;
                std::sort(expected.begin(), expected.end());
                parallelSort(&jobs, items);
                REQUIRE(items == expected);
                parallelSort(&jobs, items); // Already in order
                REQUIRE(items == expected);
                std::reverse(expected.begin(), expected.end());
                parallelSort(&jobs, items, std::greater<>());
                REQUIRE(items == expected);
                parallelSort(nullptr, items);
                std::reverse(expected.begin(), expected.end());
                REQUIRE(items == expected);
            }
        }
    }
}

TEST_CASE("World: jobs() for the loops inside a system (#497)") {
    JobSystem jobs(1), others(1);
    World world;
    std::vector<JobSystem*> seen;
    world.addSystem(SystemPhase::Update, "loop", [&seen](World& w, float) { seen.push_back(w.jobs()); });
    CHECK(world.jobs() == nullptr);
    world.run(SystemPhase::Update, kDt);
    world.run(SystemPhase::Update, kDt, &jobs);
    CHECK(world.jobs() == nullptr);
    int asked = 0;
    world.setJobSource([&] {
        asked++;
        return &others;
    });
    world.run(SystemPhase::Update, kDt, &jobs);
    CHECK(asked == 0);
    world.run(SystemPhase::Update, kDt);
    CHECK(asked == 1);
    world.setDeterministic(true);
    world.run(SystemPhase::Update, kDt, &jobs);
    CHECK(asked == 1);
    CHECK(seen == std::vector<JobSystem*>{nullptr, &jobs, &jobs, &others, nullptr});
}

TEST_CASE("Application: gives its jobs() to the loops of its systems (#497)") {
    struct App : Application {
        explicit App(const ApplicationConfig& config) : Application(config) {}
        bool same = false;
        bool onInit() override {
            world().addSystem(SystemPhase::Update, "loop",
                              [this](World& w, float) { same = w.jobs() == &jobs(); });
            return true;
        }
    };
    ApplicationConfig config;
    config.headless = true;
    config.maxFrames = 2;
    App app(config);
    CHECK(app.run() == 0);
    CHECK(app.same);
}

TEST_CASE("stepNavAgents: the same with several threads (#497)") {
    constexpr int kSize = 64;
    FlowField field;
    field.build({kSize, kSize}, {{kSize / 2, kSize / 2}},
                [](int x, int y) { return hash2i(x, y, 3) % 8 == 0 ? 0.0f : 1.0f; });
    JobSystem jobs(3);
    Registry serial, parallel;
    std::vector<Entity> agents;
    for (Registry* const registry : {&serial, &parallel}) {
        Pcg32 rng(1);
        agents.clear();
        for (int i = 0; i < 3000; ++i) {
            const Entity e = registry->create();
            registry->add<Transform>(e).position = {between(rng, 0.0f, kSize), 0.0f,
                                                    between(rng, 0.0f, kSize)};
            NavAgent agent;
            agent.maxSpeed = between(rng, 1.0f, 4.0f);
            agent.active = i % 10 != 0;
            registry->add<NavAgent>(e, agent);
            agents.push_back(e);
        }
    }
    for (int step = 0; step < 20; ++step) {
        stepNavAgents(serial, field, {}, kDt);
        stepNavAgents(parallel, field, {}, kDt, &jobs);
    }
    bool same = true, moved = false;
    for (const Entity e : agents) {
        const NavAgent& a = serial.get<NavAgent>(e);
        const NavAgent& b = parallel.get<NavAgent>(e);
        same = same && sameBits(serial.get<Transform>(e).position, parallel.get<Transform>(e).position) &&
               a.velocity == b.velocity && a.arrived == b.arrived;
        moved = moved || a.velocity != glm::vec2(0.0f);
    }
    CHECK(same);
    CHECK(moved);
}

TEST_CASE("Particles: emitters step the same with several threads, and end in the same order (#497)") {
    JobSystem jobs(3);
    World serial, parallel;
    std::vector<Entity> emitters;
    for (World* const world : {&serial, &parallel}) {
        Pcg32 rng(2);
        emitters.clear();
        for (int i = 0; i < 60; ++i) {
            const Entity e = world->registry().create();
            Transform transform;
            transform.position = {between(rng, -5.0f, 5.0f), 1.0f, between(rng, -5.0f, 5.0f)};
            world->registry().add<Transform>(e, transform);
            ParticleEmitterDesc desc = i % 3 == 0   ? particles::sparks()
                                       : i % 3 == 1 ? particles::fire()
                                                    : particles::explosion();
            desc.seed = static_cast<std::uint64_t>(i);
            world->registry().add<ParticleEmitter>(e, ParticleEmitter(desc)).destroyWhenFinished = i % 6 != 0;
            if (i % 5 == 0) world->registry().add<WorldTransform>(e).matrix = transform.localMatrix();
            emitters.push_back(e);
        }
        addParticleSystem(*world);
    }
    for (int step = 0; step < 90; ++step) {
        serial.run(SystemPhase::Fixed, kDt);
        parallel.run(SystemPhase::Fixed, kDt, &jobs);
        bool same = true;
        for (const Entity e : emitters) {
            const ParticleEmitter* a = serial.registry().tryGet<ParticleEmitter>(e);
            const ParticleEmitter* b = parallel.registry().tryGet<ParticleEmitter>(e);
            same = same && (a == nullptr) == (b == nullptr);
            if (!a || !b) continue;
            same = same && a->aliveCount() == b->aliveCount();
            for (std::size_t i = 0; same && i < a->aliveCount(); ++i)
                same = sameBits(a->particles()[i].position, b->particles()[i].position);
        }
        REQUIRE(same);
    }
    CHECK(serial.registry().aliveCount() == 30); // The fires, and the sparks to keep
    // The indices of the others were freed in the same order
    for (int i = 0; i < 30; ++i) REQUIRE(serial.registry().create() == parallel.registry().create());
}

TEST_CASE("updateLodGroups: the same with several threads (#497)") {
    JobSystem jobs(3);
    Registry serial, parallel;
    std::vector<Entity> groups;
    for (Registry* const registry : {&serial, &parallel}) {
        Pcg32 rng(3);
        groups.clear();
        for (int i = 0; i < 5000; ++i) {
            const Entity e = registry->create();
            LodGroup group;
            group.screenSizes = {0.4f, 0.1f, 0.0f};
            group.cullScreenSize = 0.02f;
            group.radius = between(rng, 0.2f, 2.0f);
            registry->add<LodGroup>(e, group);
            const glm::vec3 at(between(rng, -50.0f, 50.0f), 0.0f, between(rng, -50.0f, 50.0f));
            registry->add<WorldTransform>(e).matrix = glm::translate(glm::mat4(1.0f), at);
            groups.push_back(e);
        }
    }
    for (int step = 0; step < 10; ++step) {
        const glm::vec3 eye(static_cast<float>(step) * 5.0f, 2.0f, 0.0f);
        const int changed = updateLodGroups(serial, eye, 1.0f, 0.8f);
        CHECK(changed > 0);
        CHECK(updateLodGroups(parallel, eye, 1.0f, 0.8f, &jobs) == changed);
        bool same = true;
        for (const Entity e : groups)
            same = same && serial.get<LodGroup>(e).current == parallel.get<LodGroup>(e).current;
        REQUIRE(same);
    }
}

TEST_CASE("OcclusionBuffer: findVisible is the test of each sphere, with any number of threads (#497)") {
    const glm::mat4 viewProjection = glm::perspectiveRH_ZO(1.0f, 1.5f, 0.1f, 200.0f) *
                                     glm::lookAt(glm::vec3(0, 2, 10), glm::vec3(0, 2, 0), glm::vec3(0, 1, 0));
    const Frustum frustum = Frustum::fromViewProjection(viewProjection);
    OcclusionBuffer oneByOne, together;
    for (OcclusionBuffer* const buffer : {&oneByOne, &together}) {
        buffer->begin(viewProjection);
        buffer->addOccluder(Aabb({-6.0f, 0.0f, -1.0f}, {2.0f, 6.0f, 0.0f}));
        buffer->finish();
    }
    Pcg32 rng(4);
    std::vector<Sphere> spheres;
    for (int i = 0; i < 5000; ++i) {
        spheres.push_back(
            {{between(rng, -40.0f, 40.0f), between(rng, 0.0f, 5.0f), between(rng, -80.0f, 20.0f)},
             i % 50 == 0 ? -1.0f : between(rng, 0.1f, 1.0f)});
    }
    JobSystem jobs(3);
    for (const bool withFrustum : {true, false}) {
        for (const bool withBuffer : {true, false}) {
            std::vector<std::uint8_t> expected;
            for (const Sphere& sphere : spheres) {
                const bool visible = sphere.radius < 0.0f || ((!withFrustum || frustum.intersects(sphere)) &&
                                                              (!withBuffer || oneByOne.isVisible(sphere)));
                expected.push_back(visible ? 1 : 0);
            }
            const auto hidden = std::count(expected.begin(), expected.end(), std::uint8_t(0));
            CHECK((hidden > 100 || (!withFrustum && !withBuffer)));
            std::vector<std::uint8_t> visible(spheres.size(), 7);
            OcclusionBuffer::findVisible(spheres.data(), spheres.size(), withFrustum ? &frustum : nullptr,
                                         withBuffer ? &together : nullptr, visible.data(), &jobs);
            CHECK(visible == expected);
            CHECK(together.stats().tested == oneByOne.stats().tested);
            CHECK(together.stats().culled == oneByOne.stats().culled);
        }
    }
}
