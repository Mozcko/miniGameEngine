// Waves of water and the boxes of reflection probes (#526)
#include <doctest/doctest.h>
#include <mge/core/ReflectionProbe.h>
#include <mge/core/Water.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <vector>

using namespace mge;

TEST_CASE("Water: the waves stay within their height, and move (#526)") {
    WaterWaves waves;
    waves.height = 0.8f;
    waves.length = 6.0f;
    float highest = 0.0f, lowest = 0.0f, mean = 0.0f;
    int count = 0;
    for (int i = 0; i < 60; i++) {
        for (int k = 0; k < 60; k++) {
            const float h = waterHeight(waves, {float(i) * 1.7f, float(k) * 2.3f}, double(i) * 0.31);
            highest = std::max(highest, h);
            lowest = std::min(lowest, h);
            mean += h;
            count++;
        }
    }
    CHECK(highest <= 0.8f);
    CHECK(highest > 0.45f);
    CHECK(lowest >= -0.8f);
    CHECK(lowest < -0.45f);
    CHECK(std::abs(mean / float(count)) < 0.05f);
    CHECK(waterHeight(waves, {1.0f, 2.0f}, 0.0) != waterHeight(waves, {1.0f, 2.0f}, 0.5));

    waves.height = 0.0f;
    CHECK(waterHeight(waves, {1.0f, 2.0f}, 3.0) == 0.0f);
    CHECK(waterNormal(waves, {1.0f, 2.0f}, 3.0) == glm::vec3(0.0f, 1.0f, 0.0f));
}

TEST_CASE("Water: its normal is that of its heights (#526)") {
    WaterWaves waves;
    waves.height = 0.5f;
    waves.length = 5.0f;
    waves.direction = {-0.4f, 1.0f};
    for (int i = 0; i < 40; i++) {
        const glm::vec2 p(float(i) * 1.37f - 20.0f, float(i) * -0.83f + 7.0f);
        const double time = double(i) * 0.77;
        const float e = 0.01f;
        const float dx =
            waterHeight(waves, p + glm::vec2(e, 0), time) - waterHeight(waves, p - glm::vec2(e, 0), time);
        const float dz =
            waterHeight(waves, p + glm::vec2(0, e), time) - waterHeight(waves, p - glm::vec2(0, e), time);
        const glm::vec3 expected = glm::normalize(glm::vec3(-dx / (2 * e), 1.0f, -dz / (2 * e)));
        CHECK(glm::distance(waterNormal(waves, p, time), expected) < 0.002f);
    }
}

TEST_CASE("Water: the longest wave goes the way of the wind, as fast as in the sea (#526)") {
    WaterWaves waves;
    waves.length = 10.0f;
    waves.direction = {0.0f, 3.0f};
    const auto now = waves.components(0.0), later = waves.components(1.0);
    CHECK(now[0].wave.x == doctest::Approx(0.0f));
    CHECK(now[0].wave.y == doctest::Approx(0.62832f));
    // A crest is where the phase is constant: it moves along +z by turned / wave
    const float moved = (now[0].phase - later[0].phase) / now[0].wave.y;
    CHECK(moved == doctest::Approx(std::sqrt(9.81f * 10.0f / 6.28319f)).epsilon(0.001));
    // As exact after a day
    const double day = 86400.0;
    const auto a = waves.components(day), b = waves.components(day + 0.01);
    for (std::size_t i = 0; i < a.size(); i++) {
        float turned = a[i].phase - b[i].phase;
        if (turned < 0.0f) turned += 6.2831853f;
        const float expected = std::sqrt(9.81f * glm::length(a[i].wave)) * 0.01f;
        CHECK(turned == doctest::Approx(expected).epsilon(0.001));
    }
}

TEST_CASE("ReflectionProbe: the smallest first, with where they are (#526)") {
    Registry registry;
    const auto add = [&](const glm::vec3& position, const glm::vec3& size) {
        const Entity e = registry.create();
        registry.add<Transform>(e).position = position;
        ReflectionProbe probe;
        probe.size = size;
        registry.add<ReflectionProbe>(e, probe);
        return e;
    };
    const Entity large = add({0, 0, 0}, {20, 10, 20});
    const Entity small = add({5, 1, 0}, {4, 2, 8});
    add({0, 0, 0}, {0, 1, 1}); // Flat
    registry.get<ReflectionProbe>(add({0, 0, 0}, {1, 1, 1})).enabled = false;
    registry.get<Transform>(small).rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0));
    registry.get<ReflectionProbe>(small).offset = {1.0f, 0.5f, 0.0f};
    std::vector<PlacedReflectionProbe> probes;
    gatherReflectionProbes(registry, probes);
    REQUIRE(probes.size() == 2);
    CHECK(probes[0].entity == small);
    CHECK(probes[1].entity == large);
    CHECK(glm::distance(probes[0].position, glm::vec3(5.0f, 1.5f, -1.0f)) < 1e-5f); // +x turned to -z
    CHECK(glm::distance(probes[0].halfSize, glm::vec3(2, 1, 4)) < 1e-5f);

    SUBCASE("fades outside of its box") {
        const PlacedReflectionProbe& p = probes[0]; // Turned: 8 long along x, 4 along z
        CHECK(reflectionProbeWeight(p, {8.9f, 1.0f, 1.9f}) == 1.0f);
        CHECK(reflectionProbeWeight(p, {9.25f, 1.0f, 0.0f}) == doctest::Approx(0.5f));
        CHECK(reflectionProbeWeight(p, {5.0f, 1.0f, -2.25f}) == doctest::Approx(0.5f));
        CHECK(reflectionProbeWeight(p, {5.0f, 2.6f, 0.0f}) == 0.0f);
    }
    SUBCASE("looks at the point of the box that the ray meets") {
        const PlacedReflectionProbe& p = probes[1];
        const glm::vec3 from(2.0f, -5.0f, 3.0f), along = glm::normalize(glm::vec3(1.0f, 1.0f, 0.0f));
        // Leaves through x = 10, after 8 m along x
        const glm::vec3 lookup = reflectionProbeLookup(p, from, along);
        CHECK(glm::distance(lookup, glm::vec3(10.0f, 3.0f, 3.0f)) < 1e-4f);
        registry.get<ReflectionProbe>(large).boxProjection = false;
        gatherReflectionProbes(registry, probes);
        CHECK(reflectionProbeLookup(probes[1], from, along) == along);
    }
}
