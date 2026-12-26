#include "../InfinitePerspective.h"

#include <doctest/doctest.h>

#include <mge/core/LightGrid.h>
#include <mge/core/Random.h>
#include <mge/core/View.h>

#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <cmath>
#include <vector>

using namespace mge;

namespace {
    float between(Pcg32& rng, float low, float high) {
        return low + rng.nextFloat01() * (high - low);
    }

    glm::vec3 anywhere(Pcg32& rng, float size) {
        return {between(rng, -size, size), between(rng, -size, size), between(rng, -size, size)};
    }

    std::vector<LocalLight> randomLights(std::uint64_t seed, int count, float size) {
        Pcg32 rng(seed);
        std::vector<LocalLight> lights;
        for (int i = 0; i < count; i++) {
            const glm::vec3 position = anywhere(rng, size);
            const float range = between(rng, 0.5f, 5.0f);
            if (i % 2 == 0)
                lights.push_back(LocalLight::point(position, glm::vec3(1.0f), 1.0f, range));
            else
                lights.push_back(LocalLight::spot(position, anywhere(rng, 1.0f), glm::vec3(1.0f), 1.0f, range,
                                                  5.0f, between(rng, 10.0f, 150.0f)));
        }
        return lights;
    }

    // As in lighting.glsl
    bool lit(const LocalLight& light, const glm::vec3& p) {
        const glm::vec3 to = p - light.position;
        const float distance = glm::length(to);
        if (distance >= light.range) return false;
        return !light.isSpot() || glm::dot(to / distance, light.direction) > light.cosOuter;
    }

    LocalLight inView(const LightGrid& grid, LocalLight light) {
        light.position = grid.toView(light.position);
        light.direction = grid.directionToView(light.direction);
        return light;
    }

    glm::uvec3 cellOf(std::uint32_t index) {
        return {index % kLightGridSize.x, index / kLightGridSize.x % kLightGridSize.y,
                index / (kLightGridSize.x * kLightGridSize.y)};
    }

    const glm::vec3 kEye(3.0f, 4.0f, 25.0f);

    std::vector<glm::mat4> cameras() {
        const glm::mat4 view = glm::lookAt(kEye, glm::vec3(-2.0f, 1.0f, 0.0f), glm::vec3(0, 1, 0));
        ViewWindow window;
        window.center = {0.0f, 0.0f, 12.0f};
        window.right = {3.0f, 0.0f, 0.0f};
        window.up = {0.0f, 2.0f, 0.0f};
        const auto offAxis = windowCamera({5.0f, 1.0f, 20.0f}, window, 60.0f);
        REQUIRE(offAxis);
        glm::mat4 flipped = glm::perspectiveRH_ZO(1.0f, 1.5f, 0.1f, 200.0f);
        flipped[0] = -flipped[0];
        return {glm::perspectiveRH_ZO(glm::radians(60.0f), 16.0f / 9.0f, 0.05f, 500.0f) * view,
                mge_test::infinitePerspective(1.2f, 1.0f, 0.1f) * view,
                glm::perspectiveRH_ZO(1.0f, 1.0f, 0.1f, 100.0f) * 3.0f * view, // Scaled: the same picture
                glm::orthoRH_ZO(-12.0f, 12.0f, -8.0f, 8.0f, -5.0f, 60.0f) * view,
                offAxis->viewProjection,
                flipped * view};
    }
} // namespace

TEST_CASE("Light grid: a light that reaches a point is on the list of its cluster (#520)") {
    const std::vector<LocalLight> lights = randomLights(520, 60, 14.0f);
    const std::vector<glm::mat4> all = cameras();
    for (std::size_t camera = 0; camera < all.size(); camera++) {
        CAPTURE(camera);
        const LightGrid grid(all[camera], lights);
        REQUIRE_FALSE(grid.empty());
        const Frustum frustum = Frustum::fromViewProjection(all[camera]);
        Pcg32 rng(1);
        int reached = 0;
        int listed = 0;
        int seen = 0;
        for (int i = 0; i < 20000; i++) {
            const glm::vec3 p = anywhere(rng, 16.0f);
            if (!frustum.contains(p)) continue;
            seen++;
            const std::uint32_t cluster = grid.clusterAt(p);
            const bool inside = cluster < kLightClusterCount;
            const Aabb box = inside ? grid.clusterBounds(cellOf(cluster)) : Aabb{};
            if (inside) {
                const glm::vec3 v = grid.toView(p);
                REQUIRE(Sphere{v, 1e-3f}.intersects(box));
            }
            for (const LocalLight& light : lights) {
                const bool onList = inside && grid.visible(light) && lightReaches(inView(grid, light), box);
                listed += onList ? 1 : 0;
                if (!lit(light, p)) continue;
                reached++;
                REQUIRE(onList);
            }
        }
        CAPTURE(seen);
        CHECK(seen > 1000);
        CHECK(reached > 200);
        // And the lists are short: a pixel looks at few lights that don't reach it
        CAPTURE(listed);
        CHECK(listed < seen * int(lights.size()) / 20);
    }
}

TEST_CASE("Light grid: from the nearest to the farthest light (#520)") {
    const glm::mat4 projection = glm::perspectiveRH_ZO(1.0f, 1.0f, 0.1f, 1000.0f);
    const auto at = [](float z, float range) {
        return LocalLight::point({0.0f, 0.0f, -z}, glm::vec3(1.0f), 1.0f, range);
    };
    const LightGrid grid(projection, {at(20.0f, 4.0f), at(40.0f, 10.0f), at(-30.0f, 5.0f)});
    CHECK(grid.startDepth() == doctest::Approx(16.0f));
    CHECK(grid.farDepth() == doctest::Approx(50.0f));
    CHECK(grid.clusterAt({0, 0, -15.0f}) == kLightClusterCount);
    CHECK(grid.clusterAt({0, 0, -51.0f}) == kLightClusterCount);
    CHECK(cellOf(grid.clusterAt({0, 0, -16.1f})).z == 0);
    CHECK(cellOf(grid.clusterAt({0, 0, -49.9f})).z == kLightGridSize.z - 1);
    CHECK_FALSE(grid.visible(at(-30.0f, 5.0f))); // Behind the camera
    CHECK(grid.visible(at(20.0f, 4.0f)));
    // The corner of the picture
    const float edge = std::tan(0.5f) * 30.0f * 0.99f;
    CHECK(glm::uvec2(cellOf(grid.clusterAt({-edge, -edge, -30.0f}))) == glm::uvec2(0u));
    CHECK(glm::uvec2(cellOf(grid.clusterAt({edge, edge, -30.0f}))) == glm::uvec2(15u, 8u));

    // A light around the camera: the first slice covers what is right in front of it
    const LightGrid around(projection, {at(0.0f, 50.0f)});
    CHECK(around.startDepth() == 0.0f);
    CHECK(cellOf(around.clusterAt({0, 0, -0.01f})).z == 0);
    CHECK(cellOf(around.clusterAt({0, 0, -1.0f})).z > 2);
}

TEST_CASE("Light grid: nothing to see (#520)") {
    const std::vector<LocalLight> light = {LocalLight::point({0, 0, -5}, glm::vec3(1.0f), 1.0f, 2.0f)};
    const glm::mat4 projection = glm::perspectiveRH_ZO(1.0f, 1.0f, 0.1f, 100.0f);
    CHECK(LightGrid().empty());
    CHECK(LightGrid(projection, {}).empty());
    CHECK(LightGrid(glm::mat4(0.0f), light).empty());
    CHECK(LightGrid(glm::mat4(std::nanf("")), light).empty());
    const glm::mat4 turned = projection * glm::rotate(glm::mat4(1.0f), 3.14159f, glm::vec3(0, 1, 0));
    const LightGrid behind(turned, light);
    CHECK(behind.empty());
    CHECK(behind.clusterAt({0, 0, 5}) == kLightClusterCount);
    CHECK_FALSE(behind.visible(light[0]));
    CHECK_FALSE(LightGrid(projection, light).empty());
}

TEST_CASE("Light grid: cones and boxes (#520)") {
    const LocalLight lamp =
        LocalLight::spot({0, 5, 0}, {0, -1, 0}, glm::vec3(1.0f), 1.0f, 10.0f, 10.0f, 20.0f);
    const auto box = [](const glm::vec3& center) { return Aabb::fromCenterExtents(center, glm::vec3(0.5f)); };
    CHECK(lightReaches(lamp, box({0, 0, 0})));
    CHECK(lightReaches(lamp, box({0, 5, 0})));       // Around the lamp
    CHECK_FALSE(lightReaches(lamp, box({6, 0, 0}))); // Beside the cone
    CHECK_FALSE(lightReaches(lamp, box({0, 8, 0}))); // Behind the lamp
    CHECK_FALSE(lightReaches(lamp, box({0, -7, 0})));
    // Wider than a half space: only what is behind it stays dark
    const LocalLight wide =
        LocalLight::spot({0, 5, 0}, {0, -1, 0}, glm::vec3(1.0f), 1.0f, 10.0f, 10.0f, 150.0f);
    CHECK(lightReaches(wide, box({4, 7, 0})));
    CHECK_FALSE(lightReaches(wide, box({0, 9, 0})));
}
