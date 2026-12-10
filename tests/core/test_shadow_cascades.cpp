#include <doctest/doctest.h>

#include <mge/core/math/ShadowCascades.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

using namespace mge;

namespace {
    const float kFov = glm::radians(60.0f);
    const float kAspect = 16.0f / 9.0f;

    glm::vec3 lightClip(const ShadowCascade& c, const glm::vec3& p) {
        const glm::vec4 clip = c.viewProjection * glm::vec4(p, 1.0f);
        return glm::vec3(clip) / clip.w;
    }
} // namespace

TEST_CASE("Shadow cascades: split distances (#211)") {
    const auto uniform = cascadeSplits(0.1f, 100.0f, 4, 0.0f);
    CHECK(uniform[0] == doctest::Approx(0.1f));
    CHECK(uniform[2] == doctest::Approx(50.05f));
    CHECK(uniform[4] == doctest::Approx(100.0f));
    const auto logarithmic = cascadeSplits(0.1f, 100.0f, 4, 1.0f);
    CHECK(logarithmic[1] == doctest::Approx(0.1f * std::pow(1000.0f, 0.25f)));
    const auto practical = cascadeSplits(0.1f, 100.0f, 3, 0.75f);
    for (int i = 0; i < 3; ++i) CHECK(practical[std::size_t(i)] < practical[std::size_t(i + 1)]);
    CHECK(practical[3] == doctest::Approx(100.0f));
    CHECK(practical[4] == practical[3]); // Unused slots repeat the end
    CHECK(practical[1] < uniform[1]);    // Lambda puts more detail near the camera
}

TEST_CASE("Shadow cascades: every cascade covers its slice of the view frustum (#211)") {
    ShadowSettings s;
    s.cascadeCount = 3;
    s.maxDistance = 50.0f;
    const glm::mat4 view = glm::lookAt(glm::vec3(3, 4, 10), glm::vec3(0, 0, -5), glm::vec3(0, 1, 0));
    const ShadowCascades cascades =
        computeShadowCascades(view, kFov, kAspect, 0.1f, {-0.4f, -1.0f, -0.3f}, s);
    REQUIRE(cascades.count == 3);
    const glm::mat4 world = glm::inverse(view);
    for (int c = 0; c < 3; ++c) {
        const ShadowCascade& sc = cascades.cascades[std::size_t(c)];
        CAPTURE(c);
        CHECK(sc.texelSize > 0.0f);
        if (c > 0)
            CHECK(sc.texelSize > cascades.cascades[std::size_t(c - 1)].texelSize); // Coarser further away
        const float tanY = std::tan(kFov * 0.5f), tanX = tanY * kAspect;
        for (float d : {sc.splitNear, sc.splitFar})
            for (int sx : {-1, 1})
                for (int sy : {-1, 1}) {
                    const glm::vec3 p(world *
                                      glm::vec4(float(sx) * tanX * d, float(sy) * tanY * d, -d, 1.0f));
                    const glm::vec3 q = lightClip(sc, p);
                    CHECK(std::abs(q.x) <= 1.0f + 1e-4f);
                    CHECK(std::abs(q.y) <= 1.0f + 1e-4f);
                    CHECK(q.z >= 0.0f);
                    CHECK(q.z <= 1.0f);
                }
        // Something between the slice and the sun (a caster above) is still inside the depth range
        const glm::vec3 centre(world * glm::vec4(0.0f, 0.0f, -(sc.splitNear + sc.splitFar) * 0.5f, 1.0f));
        CHECK(lightClip(sc, centre - cascades.lightDirection * 20.0f).z >= 0.0f);
    }
}

TEST_CASE("Shadow cascades: stable when the camera turns or moves (no shimmering) (#211)") {
    ShadowSettings s;
    s.cascadeCount = 2;
    s.resolution = 1024;
    const glm::vec3 sun(-0.3f, -1.0f, -0.2f);
    auto at = [&](const glm::vec3& eye, float yawDegrees) {
        const glm::vec3 forward(std::sin(glm::radians(yawDegrees)), -0.2f,
                                -std::cos(glm::radians(yawDegrees)));
        return computeShadowCascades(glm::lookAt(eye, eye + forward, glm::vec3(0, 1, 0)), kFov, kAspect, 0.1f,
                                     sun, s);
    };
    // Turning doesn't change the cascade size (texel size)
    const ShadowCascades a = at({0, 2, 0}, 0.0f);
    const ShadowCascades b = at({0, 2, 0}, 37.0f);
    CHECK(a.cascades[0].texelSize == b.cascades[0].texelSize);
    CHECK(a.cascades[1].texelSize == b.cascades[1].texelSize);
    // Moving: a fixed world point keeps the same sub-texel position in the shadow map
    const glm::vec3 point(1.234f, 0.0f, -3.21f);
    auto subTexel = [&](const ShadowCascades& c) {
        const glm::vec3 q = lightClip(c.cascades[0], point);
        const glm::vec2 t = (glm::vec2(q) * 0.5f + 0.5f) * float(s.resolution);
        return t - glm::floor(t);
    };
    const glm::vec2 base = subTexel(a);
    for (float dx : {0.013f, 0.27f, 0.9f}) {
        CAPTURE(dx);
        const glm::vec2 moved = subTexel(at({dx, 2.0f, dx * 0.5f}, 0.0f));
        CHECK(std::abs(moved.x - base.x) < 0.02f);
        CHECK(std::abs(moved.y - base.y) < 0.02f);
    }
    // A sun straight down still works (up vector fallback)
    const ShadowCascades down = computeShadowCascades(glm::mat4(1.0f), kFov, kAspect, 0.1f, {0, -1, 0}, s);
    CHECK(std::isfinite(down.cascades[0].viewProjection[0][0]));
}
