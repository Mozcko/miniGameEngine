#include <mge/core/CameraMotion.h>
#include <mge/core/math/Spline.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace mge;

namespace {
    float degreesOf(const glm::quat& rotation) {
        return glm::degrees(2.0f * std::acos(std::clamp(std::abs(rotation.w), 0.0f, 1.0f)));
    }
} // namespace

TEST_CASE("spline: it goes through its points, at an even speed") {
    const std::vector<glm::vec3> points = {{0, 0, 0}, {1, 0, 0}, {1.5f, 2, 0}, {8, 2, 3}, {8, 2, 9}};
    const Spline way(points);
    REQUIRE(way.points().size() == 5);
    for (const glm::vec3& point : points) CHECK(glm::distance(way.at(way.nearest(point)), point) < 2e-3f);
    CHECK(way.at(0.0f) == points.front());
    CHECK(glm::distance(way.at(way.length()), points.back()) < 1e-4f);
    CHECK(glm::distance(way.at(-3.0f), points.front()) < 1e-5f); // Beyond the ends
    CHECK(glm::distance(way.at(1000.0f), points.back()) < 1e-4f);
    float straight = 0.0f;
    for (std::size_t i = 1; i < points.size(); ++i) straight += glm::distance(points[i], points[i - 1]);
    CHECK(way.length() > straight);
    CHECK(way.length() < 1.15f * straight);

    const float step = way.length() / 200.0f;
    for (int i = 0; i < 200; ++i) {
        const float moved = glm::distance(way.at(float(i) * step), way.at(float(i + 1) * step));
        CHECK(moved == doctest::Approx(step).epsilon(0.02));
        CHECK(glm::length(way.direction(float(i) * step)) == doctest::Approx(1.0f));
    }
    CHECK(way.direction(0.0f).x > 0.9f);
}

TEST_CASE("spline: closed, and with next to nothing in it") {
    const Spline ring({{0, 0, 0}, {4, 0, 0}, {4, 0, 4}, {0, 0, 4}, {0, 0, 0}}, true);
    REQUIRE(ring.closed());
    CHECK(ring.points().size() == 4); // The last one is the first
    CHECK(glm::distance(ring.at(0.0f), ring.at(ring.length())) < 1e-4f);
    CHECK(glm::distance(ring.at(1.0f), ring.at(ring.length() + 1.0f)) < 1e-3f);
    CHECK(glm::distance(ring.at(-1.0f), ring.at(ring.length() - 1.0f)) < 1e-3f);
    CHECK(glm::dot(ring.direction(0.0f), ring.direction(ring.length() - 1e-3f)) > 0.99f); // Without a corner

    CHECK(Spline().at(3.0f) == glm::vec3(0.0f));
    CHECK(Spline().empty());
    const Spline point({{1, 2, 3}, {1, 2, 3}});
    CHECK(point.length() == 0.0f);
    CHECK(point.at(2.0f) == glm::vec3(1, 2, 3));
    CHECK(point.direction(0.0f) == glm::vec3(0.0f));
    CHECK(point.nearest({5, 5, 5}) == 0.0f);
    const Spline line({{0, 0, 0}, {0, 0, -5}}, true); // Two points can't be closed
    CHECK_FALSE(line.closed());
    CHECK(line.length() == doctest::Approx(5.0f));
    CHECK(glm::distance(line.at(2.0f), glm::vec3(0, 0, -2)) < 1e-4f);
}

TEST_CASE("camera noise: small, smooth, and the same for the same seed") {
    const CameraNoise noise = CameraNoise::handheld(1.0f, 7);
    CameraSway before = cameraNoise(noise, 0.0f);
    float furthest = 0.0f, most = 0.0f;
    for (int i = 1; i <= 3600; ++i) {
        const float seconds = float(i) / 60.0f;
        const CameraSway now = cameraNoise(noise, seconds);
        furthest = std::max(furthest, glm::length(now.position));
        most = std::max(most, degreesOf(now.rotation));
        CHECK(glm::distance(now.position, before.position) < 0.002f); // Of a frame
        CHECK(degreesOf(glm::inverse(before.rotation) * now.rotation) < 0.12f);
        before = now;
    }
    CHECK(furthest > 0.5f * noise.metres);
    CHECK(furthest < 1.6f * noise.metres);
    CHECK(most > 0.5f * noise.degrees);
    CHECK(most < 1.6f * noise.degrees);

    CHECK(cameraNoise(noise, 12.34f).position == cameraNoise(noise, 12.34f).position);
    CHECK(cameraNoise(noise, 12.34f).position !=
          cameraNoise(CameraNoise::handheld(1.0f, 8), 12.34f).position);
    CHECK(cameraNoise({}, 12.34f).position == glm::vec3(0.0f));
}

TEST_CASE("camera shake: it's over when it's over") {
    const auto most = [](float strength, float from, float to) {
        float out = 0.0f;
        for (float t = from; t < to; t += 0.005f)
            out = std::max(out, degreesOf(cameraShake(strength, t, 1.0f, 3).rotation));
        return out;
    };
    CHECK(most(1.0f, 0.0f, 0.3f) > 1.5f);
    CHECK(most(1.0f, 0.0f, 0.3f) > 3.0f * most(1.0f, 0.7f, 1.0f));
    CHECK(most(0.3f, 0.0f, 0.3f) == doctest::Approx(0.3f * most(1.0f, 0.0f, 0.3f)).epsilon(0.01));
    CHECK(cameraShake(1.0f, 1.0f, 1.0f).position == glm::vec3(0.0f));
    CHECK(cameraShake(1.0f, -0.1f, 1.0f).position == glm::vec3(0.0f));
    CHECK(cameraShake(1.0f, 0.0f, 0.0f).position == glm::vec3(0.0f));

    const CameraSway a = cameraShake(1.0f, 0.1f), b = cameraShake(0.5f, 0.2f);
    const glm::vec3 point(1, 2, 3);
    CHECK(glm::distance((a + b).position + (a + b).rotation * point,
                        a.position + a.rotation * (b.position + b.rotation * point)) < 1e-5f);
}
