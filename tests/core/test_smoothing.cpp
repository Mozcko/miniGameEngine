#include <doctest/doctest.h>
#include <mge/core/math/Smoothing.h>

#include <glm/gtc/quaternion.hpp>

using namespace mge;

namespace {
    // Advances from `start` to `target` over `seconds`, split into frames at `fps`
    float runDamp(float start, float target, float halfLife, float seconds, float fps) {
        const int frames = static_cast<int>(seconds * fps + 0.5f);
        float x = start;
        for (int i = 0; i < frames; ++i) x = damp(x, target, halfLife, 1.0f / fps);
        return x;
    }

    float runSmoothDamp(float start, float target, float smoothTime, float seconds, float fps) {
        const int frames = static_cast<int>(seconds * fps + 0.5f);
        float x = start;
        float velocity = 0.0f;
        for (int i = 0; i < frames; ++i) x = smoothDamp(x, target, velocity, smoothTime, 1.0f / fps);
        return x;
    }
}

TEST_CASE("damp: the same result at 30, 60 and 144 FPS") {
    const float at30 = runDamp(10.0f, 0.0f, 0.25f, 1.0f, 30.0f);
    const float at60 = runDamp(10.0f, 0.0f, 0.25f, 1.0f, 60.0f);
    const float at144 = runDamp(10.0f, 0.0f, 0.25f, 1.0f, 144.0f);
    CHECK(at30 == doctest::Approx(at60).epsilon(1e-3));
    CHECK(at144 == doctest::Approx(at60).epsilon(1e-3));
    CHECK(at60 == doctest::Approx(10.0f / 16.0f).epsilon(1e-3)); // 4 half-lives
}

TEST_CASE("damp: the distance halves in exactly halfLife seconds") {
    CHECK(damp(10.0f, 0.0f, 0.5f, 0.5f) == doctest::Approx(5.0f));
    const glm::vec3 v = damp(glm::vec3(8.0f, -4.0f, 2.0f), glm::vec3(0.0f), 1.0f, 1.0f);
    CHECK(v.x == doctest::Approx(4.0f));
    CHECK(v.y == doctest::Approx(-2.0f));
    CHECK(v.z == doctest::Approx(1.0f));
    const glm::vec2 v2 = damp(glm::vec2(2.0f), glm::vec2(0.0f), 1.0f, 2.0f);
    CHECK(v2.x == doctest::Approx(0.5f));
}

TEST_CASE("damp: dt = 0 changes nothing and halfLife <= 0 snaps") {
    CHECK(damp(3.0f, 7.0f, 0.2f, 0.0f) == doctest::Approx(3.0f));
    CHECK(damp(3.0f, 7.0f, 0.0f, 0.016f) == doctest::Approx(7.0f));
}

TEST_CASE("smoothDamp: frame-rate independent and never overshoots") {
    const float at30 = runSmoothDamp(10.0f, 0.0f, 0.3f, 1.0f, 30.0f);
    const float at60 = runSmoothDamp(10.0f, 0.0f, 0.3f, 1.0f, 60.0f);
    const float at144 = runSmoothDamp(10.0f, 0.0f, 0.3f, 1.0f, 144.0f);
    CHECK(at30 == doctest::Approx(at60).epsilon(1e-2));
    CHECK(at144 == doctest::Approx(at60).epsilon(1e-2));

    float x = 10.0f;
    float velocity = 0.0f;
    for (int i = 0; i < 600; ++i) {
        x = smoothDamp(x, 0.0f, velocity, 0.3f, 1.0f / 60.0f);
        CHECK(x >= 0.0f); // Never crosses the target
    }
    CHECK(x == doctest::Approx(0.0f).epsilon(1e-3));
}

TEST_CASE("smoothDamp: dt = 0 changes nothing; maxSpeed limits the speed; vec3 version converges") {
    float velocity = 0.0f;
    CHECK(smoothDamp(5.0f, 0.0f, velocity, 0.3f, 0.0f) == doctest::Approx(5.0f));

    velocity = 0.0f;
    const float limited = smoothDamp(100.0f, 0.0f, velocity, 0.3f, 0.1f, /*maxSpeed=*/1.0f);
    CHECK(100.0f - limited <= 1.0f * 0.1f + 1e-3f);

    glm::vec3 v(0.0f);
    glm::vec3 p(4.0f, 0.0f, -3.0f);
    for (int i = 0; i < 300; ++i) p = smoothDamp(p, glm::vec3(0.0f), v, 0.2f, 1.0f / 60.0f);
    CHECK(glm::length(p) < 1e-2f);
}

TEST_CASE("dampRotation: moves towards the target and takes the shortest path") {
    const glm::quat a(1.0f, 0.0f, 0.0f, 0.0f);
    const glm::quat b = glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::quat half = dampRotation(a, b, 1.0f, 1.0f); // Half the angle after one half-life
    CHECK(glm::degrees(glm::angle(half)) == doctest::Approx(45.0f).epsilon(1e-2));
    // -b is the same rotation: still 45° away, not the long way round
    const glm::quat viaNeg = dampRotation(a, -b, 1.0f, 1.0f);
    CHECK(glm::degrees(glm::angle(viaNeg)) == doctest::Approx(45.0f).epsilon(1e-2));
}
