#include <doctest/doctest.h>
#include <mge/core/ChaseCamera.h>

#include <cmath>
#include <optional>

using namespace mge;

namespace {

    constexpr float kDt = 1.0f / 60.0f;
    const glm::vec3 kUp(0.0f, 1.0f, 0.0f);
    const glm::quat kAhead(1.0f, 0.0f, 0.0f, 0.0f);                     // -z
    const glm::quat kRight = glm::angleAxis(glm::radians(-90.0f), kUp); // +x

    void follow(ChaseCamera& camera, float seconds, const glm::vec3& position, const glm::quat& rotation,
                const glm::vec3& velocity = glm::vec3(0.0f), float dt = kDt) {
        const int steps = static_cast<int>(std::lround(seconds / dt));
        for (int i = 0; i < steps; ++i) {
            camera.update(dt, position, rotation, velocity);
        }
    }

} // namespace

TEST_CASE("ChaseCamera: starts behind the target, over it, looking at it (#511)") {
    ChaseCamera camera;
    camera.update(kDt, {10.0f, 1.0f, 5.0f}, kRight, glm::vec3(0.0f));
    CHECK(glm::length(camera.position() - glm::vec3(4.0f, 3.2f, 5.0f)) < 1e-3f);
    // At a point 2 m ahead of it and 0.8 over it
    const glm::vec3 looks = glm::normalize(glm::vec3(12.0f, 1.8f, 5.0f) - camera.position());
    CHECK(glm::length(camera.lookDirection() - looks) < 1e-3f);
    CHECK(camera.fov() == doctest::Approx(60.0f));

    Transform transform;
    camera.apply(transform);
    CHECK(transform.position == camera.position());
    CHECK(glm::length(transform.rotation * glm::vec3(0.0f, 0.0f, -1.0f) - camera.lookDirection()) < 1e-3f);

    const glm::vec3 before = camera.position();
    camera.update(0.0f, {50.0f, 0.0f, 0.0f}, kAhead, glm::vec3(0.0f)); // Paused
    CHECK(camera.position() == before);
}

TEST_CASE("ChaseCamera: gets behind a target that turns, the same at any frame rate (#511)") {
    ChaseCamera fine;
    ChaseCamera coarse;
    fine.snap(glm::vec3(0.0f), kAhead);
    coarse.snap(glm::vec3(0.0f), kAhead);
    follow(fine, 0.2f, glm::vec3(0.0f), kRight, glm::vec3(0.0f), 1.0f / 240.0f);
    follow(coarse, 0.2f, glm::vec3(0.0f), kRight, glm::vec3(0.0f), 1.0f / 30.0f);
    CHECK(glm::length(fine.position() - coarse.position()) < 1e-3f);
    CHECK(fine.position().x < -2.0f);
    CHECK(fine.position().z > 2.0f);
    follow(fine, 3.0f, glm::vec3(0.0f), kRight);
    CHECK(glm::length(fine.position() - glm::vec3(-6.0f, 2.2f, 0.0f)) < 1e-2f);
}

TEST_CASE("ChaseCamera: in a slide it looks between where the target points and where it goes (#511)") {
    ChaseCamera camera;
    const glm::vec3 slides = 20.0f * glm::normalize(glm::vec3(1.0f, 0.0f, -1.0f));
    const auto heading = [&] {
        return glm::degrees(std::atan2(camera.lookDirection().x, -camera.lookDirection().z));
    };
    follow(camera, 3.0f, glm::vec3(0.0f), kAhead, slides);
    CHECK(heading() == doctest::Approx(0.4f * 45.0f).epsilon(0.02));
    camera.config().followVelocity = 0.0f;
    follow(camera, 3.0f, glm::vec3(0.0f), kAhead, slides);
    CHECK(std::abs(heading()) < 0.1f);
    // In reverse it stays behind
    camera.config().followVelocity = 1.0f;
    follow(camera, 3.0f, glm::vec3(0.0f), kAhead, {1.0f, 0.0f, 15.0f});
    CHECK(std::abs(heading()) < 0.1f);
}

TEST_CASE("ChaseCamera: sees more at speed, goes along with hills and smooths bumps (#511)") {
    ChaseCamera camera;
    follow(camera, 4.0f, glm::vec3(0.0f), kAhead, {0.0f, 0.0f, -40.0f});
    CHECK(camera.fov() == doctest::Approx(72.0f).epsilon(1e-3));
    CHECK(camera.position().z == doctest::Approx(7.0f).epsilon(1e-3));
    follow(camera, 4.0f, glm::vec3(0.0f), kAhead, {0.0f, 0.0f, -400.0f});
    CHECK(camera.fov() == doctest::Approx(72.0f).epsilon(1e-3));

    ChaseCamera hill;
    const glm::quat climbs = glm::angleAxis(glm::radians(20.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    follow(hill, 3.0f, glm::vec3(0.0f), climbs);
    CHECK(hill.position().y < 1.2f);
    CHECK(hill.position().y > 0.5f);

    ChaseCamera bump;
    bump.snap(glm::vec3(0.0f), kAhead);
    bump.update(kDt, {0.0f, 0.5f, 0.0f}, kAhead, glm::vec3(0.0f));
    CHECK(bump.position().y > 2.2f);
    CHECK(bump.position().y < 2.35f);
}

TEST_CASE("ChaseCamera: looks back, and comes nearer than what blocks it (#511)") {
    ChaseCamera camera;
    camera.setLookBack(true);
    camera.snap(glm::vec3(0.0f), kAhead);
    CHECK(camera.lookBack());
    CHECK(camera.position().z == doctest::Approx(-6.0f));
    CHECK(camera.lookDirection().z > 0.9f);
    camera.setLookBack(false);

    float wall = 3.0f;
    camera.setCollisionProbe(
        [&](const glm::vec3& origin, const glm::vec3& direction, float most) -> std::optional<float> {
            CHECK(origin.y == doctest::Approx(0.8f));
            CHECK(glm::length(direction) == doctest::Approx(1.0f));
            return wall < most ? std::optional<float>(wall) : std::nullopt;
        });
    camera.snap(glm::vec3(0.0f), kAhead);
    CHECK(glm::length(camera.position() - glm::vec3(0.0f, 0.8f, 0.0f)) == doctest::Approx(2.7f));
    wall = 0.1f;
    camera.snap(glm::vec3(0.0f), kAhead);
    CHECK(glm::length(camera.position() - glm::vec3(0.0f, 0.8f, 0.0f)) == doctest::Approx(1.0f));
    wall = 100.0f;
    camera.snap(glm::vec3(0.0f), kAhead);
    CHECK(camera.position().z == doctest::Approx(6.0f));
}
