#include <doctest/doctest.h>

#include <mge/core/Particles.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>

#include <cmath>
#include <vector>

using namespace mge;

TEST_CASE("Particles: curves and gradients over life (#213)") {
    const ParticleCurve lin = ParticleCurve::linear(1.0f, 3.0f);
    CHECK(lin.evaluate(0.0f) == 1.0f);
    CHECK(lin.evaluate(0.5f) == doctest::Approx(2.0f));
    CHECK(lin.evaluate(2.0f) == 3.0f);
    const ParticleCurve three{{0.0f, 0.25f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, 3};
    CHECK(three.evaluate(0.25f) == doctest::Approx(1.0f));
    CHECK(three.evaluate(0.625f) == doctest::Approx(0.5f));
    const ParticleGradient fade = ParticleGradient::fade({1, 0, 0, 1}, {0, 0, 1, 0});
    CHECK(fade.evaluate(0.5f) == glm::vec4(0.5f, 0.0f, 0.5f, 0.5f));
}

TEST_CASE("Particles: emission rate, bursts, lifetimes and the pool limit (#213)") {
    ParticleEmitterDesc d;
    d.rate = 30.0f;
    d.lifeMin = d.lifeMax = 1.0f;
    d.capacity = 1000;
    ParticleEmitter e(d);
    const float dt = 1.0f / 60.0f;
    for (int i = 0; i < 30; ++i) e.update(dt); // 0.5 s → 15 particles
    CHECK(e.aliveCount() == 15);
    for (int i = 0; i < 90; ++i) e.update(dt); // 2 s total: steady state = rate × life
    CHECK(e.aliveCount() >= 29);
    CHECK(e.aliveCount() <= 31);
    e.stop();
    for (int i = 0; i < 61; ++i) e.update(dt); // Everything dies within one life
    CHECK(e.finished());

    // Bursts: one at start, then every 0.5 s; duration limits them
    ParticleEmitterDesc b;
    b.rate = 0.0f;
    b.burstCount = 10;
    b.burstInterval = 0.5f;
    b.duration = 1.2f;
    b.lifeMin = b.lifeMax = 5.0f;
    ParticleEmitter bursts(b);
    for (int i = 0; i < 120; ++i) bursts.update(dt);
    CHECK(bursts.aliveCount() == 30); // t = 0, 0.5, 1.0
    CHECK_FALSE(bursts.emitting());

    // Pool limit: spawns beyond capacity are counted and dropped
    ParticleEmitterDesc full;
    full.capacity = 8;
    full.rate = 0.0f;
    full.burstCount = 20;
    ParticleEmitter small(full);
    small.update(dt);
    CHECK(small.aliveCount() == 8);
    CHECK(small.dropped() == 12);
    CHECK_FALSE(small.emitting()); // Single burst = done
}

TEST_CASE("Particles: shapes, gravity and drag move particles as described (#213)") {
    const float dt = 1.0f / 60.0f;
    ParticleEmitterDesc d;
    d.rate = 0.0f;
    d.burstCount = 200;
    d.lifeMin = d.lifeMax = 10.0f;
    d.speedMin = d.speedMax = 2.0f;
    d.gravity = glm::vec3(0.0f);

    SUBCASE("Cone directions stay inside the cone") {
        d.shape = EmitterShape::Cone;
        d.coneAngle = 20.0f;
        d.direction = {1, 0, 0};
        ParticleEmitter e(d);
        e.update(dt);
        for (std::size_t i = 0; i < e.aliveCount(); ++i) {
            const glm::vec3 v = glm::normalize(e.particles()[i].velocity);
            CHECK(glm::degrees(std::acos(std::min(v.x, 1.0f))) <= 20.01f);
        }
    }
    SUBCASE("Sphere starts inside the radius and flies outwards") {
        d.shape = EmitterShape::Sphere;
        d.radius = 0.5f;
        ParticleEmitter e(d);
        e.update(dt, {10, 0, 0});
        glm::vec3 mean(0.0f);
        for (std::size_t i = 0; i < e.aliveCount(); ++i) {
            const Particle& p = e.particles()[i];
            CHECK(glm::distance(p.position, glm::vec3(10, 0, 0)) <= 0.5f + 2.0f * dt + 1e-4f);
            mean += glm::normalize(p.velocity);
        }
        CHECK(glm::length(mean / float(e.aliveCount())) < 0.2f); // All directions
    }
    SUBCASE("Box: inside the half extents") {
        d.shape = EmitterShape::Box;
        d.boxHalfExtents = {2.0f, 0.1f, 1.0f};
        d.speedMin = d.speedMax = 0.0f;
        ParticleEmitter e(d);
        e.burst(100);
        for (std::size_t i = 0; i < e.aliveCount(); ++i) {
            const glm::vec3 p = e.particles()[i].position;
            CHECK(std::abs(p.x) <= 2.0f);
            CHECK(std::abs(p.y) <= 0.1f);
            CHECK(std::abs(p.z) <= 1.0f);
        }
    }
    SUBCASE("Gravity and drag") {
        d.burstCount = 1;
        d.speedMin = d.speedMax = 0.0f;
        d.gravity = {0, -10, 0};
        ParticleEmitter e(d);
        e.update(dt);
        for (int i = 0; i < 60; ++i) e.update(dt);
        CHECK(e.particles()[0].velocity.y == doctest::Approx(-10.0f).epsilon(0.02));
        d.drag = 5.0f;
        ParticleEmitter dragged(d);
        dragged.update(dt);
        for (int i = 0; i < 120; ++i) dragged.update(dt);
        CHECK(dragged.particles()[0].velocity.y ==
              doctest::Approx(-2.0f).epsilon(0.05)); // Terminal ≈ g / drag
    }
}

TEST_CASE("Particles: local space follows the emitter, colour/size/frames over life (#213)") {
    ParticleEmitterDesc d;
    d.rate = 0.0f;
    d.burstCount = 1;
    d.speedMin = d.speedMax = 0.0f;
    d.gravity = glm::vec3(0.0f);
    d.lifeMin = d.lifeMax = 2.0f;
    d.sizeMin = d.sizeMax = 1.0f;
    d.sizeOverLife = ParticleCurve::linear(1.0f, 3.0f);
    d.frames = 4;
    d.worldSpace = false;
    ParticleEmitter e(d);
    e.update(0.0f, {0, 0, 0});
    e.update(1.0f, {5, 0, 0}); // Moved: local-space particles come along
    REQUIRE(e.aliveCount() == 1);
    const Particle& p = e.particles()[0];
    CHECK(e.worldPosition(p) == glm::vec3(5, 0, 0));
    CHECK(e.sizeOf(p) == doctest::Approx(2.0f));
    CHECK(e.colorOf(p).a == doctest::Approx(0.5f));
    CHECK(e.frameOf(p) == 2);
}

TEST_CASE("Particles: deterministic per seed, and the system frees one-shot entities (#213)") {
    auto run = [](std::uint64_t seed) {
        ParticleEmitterDesc d = particles::fire();
        d.seed = seed;
        ParticleEmitter e(d);
        for (int i = 0; i < 200; ++i) e.update(1.0f / 60.0f, {0, 0, 0});
        std::vector<glm::vec3> out;
        for (std::size_t i = 0; i < e.aliveCount(); ++i) out.push_back(e.particles()[i].position);
        return out;
    };
    CHECK(run(7) == run(7));
    CHECK(run(7) != run(8));

    World world;
    addParticleSystem(world);
    const Entity hit = world.registry().create();
    world.registry().add<Transform>(hit).position = {1, 2, 3};
    ParticleEmitter& sparks = world.registry().add<ParticleEmitter>(hit, particles::sparks());
    sparks.destroyWhenFinished = true;
    const Entity fire = world.registry().create();
    world.registry().add<Transform>(fire);
    world.registry().add<ParticleEmitter>(fire, particles::fire());
    world.run(SystemPhase::Fixed, 1.0f / 60.0f);
    REQUIRE(world.registry().has<ParticleEmitter>(hit));
    CHECK(world.registry().get<ParticleEmitter>(hit).aliveCount() == 40);
    CHECK(glm::distance(world.registry().get<ParticleEmitter>(hit).particles()[0].position,
                        glm::vec3(1, 2, 3)) < 0.2f);
    for (int i = 0; i < 60; ++i) world.run(SystemPhase::Fixed, 1.0f / 60.0f);
    CHECK_FALSE(world.registry().valid(hit)); // Sparks done → entity destroyed
    CHECK(world.registry().valid(fire));      // Looping fire keeps going
    CHECK(world.registry().get<ParticleEmitter>(fire).aliveCount() > 30);
    // Every preset is sane
    for (const ParticleEmitterDesc& desc : {particles::sparks(), particles::fire(), particles::smoke(),
                                            particles::explosion(), particles::rain()}) {
        ParticleEmitter e(desc);
        for (int i = 0; i < 30; ++i) e.update(1.0f / 60.0f);
        CHECK(e.aliveCount() > 0);
        CHECK(e.dropped() == 0);
    }
}
