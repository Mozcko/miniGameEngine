#include <doctest/doctest.h>
#include <mge/core/InputMath.h>

#include <cmath>

using namespace mge;

TEST_CASE("applyDeadzone: zero inside, continuous at the edges, full beyond outer, sign kept") {
    CHECK(applyDeadzone(0.05f, 0.1f) == 0.0f);
    CHECK(applyDeadzone(-0.1f, 0.1f) == 0.0f);
    CHECK(applyDeadzone(0.1001f, 0.1f) == doctest::Approx(0.0f).epsilon(1e-3)); // Just above inner ≈ 0
    CHECK(applyDeadzone(0.55f, 0.1f) == doctest::Approx(0.5f));
    CHECK(applyDeadzone(-0.55f, 0.1f) == doctest::Approx(-0.5f));
    CHECK(applyDeadzone(1.0f, 0.1f) == doctest::Approx(1.0f));
    CHECK(applyDeadzone(0.95f, 0.1f, 0.9f) == doctest::Approx(1.0f)); // Beyond outer
    CHECK(applyDeadzone(-0.95f, 0.1f, 0.9f) == doctest::Approx(-1.0f));
}

TEST_CASE("applyRadialDeadzone: keeps the angle and reaches length 1 at full deflection") {
    CHECK(applyRadialDeadzone({0.05f, 0.05f}, 0.15f) == glm::vec2(0.0f));
    const glm::vec2 diag = applyRadialDeadzone({0.7f, 0.7f}, 0.15f);
    CHECK(diag.x == doctest::Approx(diag.y)); // Still 45°
    const glm::vec2 full = applyRadialDeadzone({1.0f, 0.0f}, 0.15f);
    CHECK(glm::length(full) == doctest::Approx(1.0f));
    const glm::vec2 corner = applyRadialDeadzone({1.0f, 1.0f}, 0.15f); // Past the circle: clamped to 1
    CHECK(glm::length(corner) == doctest::Approx(1.0f));
    CHECK(corner.x == doctest::Approx(corner.y));
    const glm::vec2 small = applyRadialDeadzone({0.0f, -0.16f}, 0.15f);
    CHECK(small.x == 0.0f);
    CHECK(small.y < 0.0f);
    CHECK(small.y > -0.05f); // Continuous: just past the edge is close to 0
}

TEST_CASE("applyCurve: keeps the sign and the end points") {
    for (ResponseCurve c : {ResponseCurve::Linear, ResponseCurve::Quadratic, ResponseCurve::Cubic}) {
        CHECK(applyCurve(0.0f, c) == 0.0f);
        CHECK(applyCurve(1.0f, c) == doctest::Approx(1.0f));
        CHECK(applyCurve(-1.0f, c) == doctest::Approx(-1.0f));
        CHECK(applyCurve(-0.5f, c) < 0.0f);
    }
    CHECK(applyCurve(0.5f, ResponseCurve::Quadratic) == doctest::Approx(0.25f));
    CHECK(applyCurve(-0.5f, ResponseCurve::Cubic) == doctest::Approx(-0.125f));
    const glm::vec2 shaped = applyCurve(glm::vec2(0.3f, 0.4f), ResponseCurve::Quadratic); // Length 0.5
    CHECK(glm::length(shaped) == doctest::Approx(0.25f));
    CHECK(shaped.y / shaped.x == doctest::Approx(0.4f / 0.3f)); // Same direction
}

TEST_CASE("TriggerButton: hysteresis does not flicker around the threshold") {
    TriggerButton trigger; // Press above 0.6, release below 0.4
    CHECK_FALSE(trigger.update(0.5f));
    CHECK(trigger.update(0.65f));
    // Noise around 0.5 keeps it pressed
    for (float v : {0.55f, 0.45f, 0.58f, 0.42f}) CHECK(trigger.update(v));
    CHECK_FALSE(trigger.update(0.35f));
    // Noise around 0.5 keeps it released
    for (float v : {0.45f, 0.55f, 0.59f}) CHECK_FALSE(trigger.update(v));
}
