#include <doctest/doctest.h>

#include <mge/core/LocalLights.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <vector>

using namespace mge;

TEST_CASE("Local lights: attenuation is smooth and reaches 0 at the range (#212)") {
    CHECK(localLightAttenuation(0.0f, 5.0f) == 1.0f);
    CHECK(localLightAttenuation(5.0f, 5.0f) == 0.0f);
    CHECK(localLightAttenuation(9.0f, 5.0f) == 0.0f);
    CHECK(localLightAttenuation(2.5f, 5.0f) == doctest::Approx(0.5625f)); // (1 - 0.25)²
    float previous = 1.0f;
    for (float d = 0.0f; d <= 5.0f; d += 0.1f) {
        const float a = localLightAttenuation(d, 5.0f);
        CHECK(a <= previous + 1e-6f);
        previous = a;
    }
    const LocalLight spot = LocalLight::spot({0, 0, 0}, {0, -2, 0}, {1, 1, 1}, 2.0f, 8.0f, 15.0f, 25.0f);
    CHECK(spot.isSpot());
    CHECK(spot.direction == glm::vec3(0, -1, 0));
    CHECK(spot.color == glm::vec3(2.0f));
    CHECK(spot.cosInner > spot.cosOuter);
    CHECK_FALSE(LocalLight::point({0, 0, 0}, {1, 1, 1}, 1.0f, 3.0f).isSpot());
}

TEST_CASE("Local lights: gathered from components in entity order (#212)") {
    Registry registry;
    const Entity torch = registry.create();
    registry.add<Transform>(torch).position = {1, 2, 3};
    registry.add<PointLight>(torch, PointLight{{1, 0.5f, 0.2f}, 2.0f, 5.0f, true});
    const Entity off = registry.create();
    registry.add<Transform>(off);
    registry.add<PointLight>(off).enabled = false;
    const Entity flashlight = registry.create();
    Transform& t = registry.add<Transform>(flashlight);
    t.rotation = glm::angleAxis(glm::radians(-90.0f), glm::vec3(1, 0, 0)); // −Z turned to −Y
    registry.add<SpotLight>(flashlight);
    std::vector<LocalLight> lights;
    gatherLocalLights(registry, lights);
    REQUIRE(lights.size() == 2);
    CHECK(lights[0].position == glm::vec3(1, 2, 3));
    CHECK(lights[0].color == glm::vec3(2.0f, 1.0f, 0.4f));
    CHECK(lights[1].isSpot());
    CHECK(lights[1].direction.y == doctest::Approx(-1.0f).epsilon(1e-4));
    // WorldTransform wins when present
    registry.add<WorldTransform>(torch).matrix = glm::translate(glm::mat4(1.0f), glm::vec3(7, 0, 0));
    gatherLocalLights(registry, lights);
    CHECK(lights[0].position == glm::vec3(7, 0, 0));
}

TEST_CASE("Local lights: per-draw selection keeps the strongest that reach the bounds (#212)") {
    std::vector<LocalLight> lights;
    for (int i = 0; i < 20; ++i)
        lights.push_back(LocalLight::point({float(i) * 2.0f, 0, 0}, {1, 1, 1}, 1.0f, 3.0f));
    lights.push_back(
        LocalLight::point({100, 0, 0}, {5, 5, 5}, 1.0f, 50.0f)); // Far but strong and long-ranged
    std::uint32_t chosen[kMaxLightsPerDraw];
    // A small object at x = 10: lights 4, 5, 6 reach it (2 apart, range 3) plus the far strong one? No: 90
    // away
    std::size_t n = selectLocalLights(lights, {10, 0, 0}, 0.5f, chosen);
    REQUIRE(n == 3);
    CHECK(chosen[0] == 5); // On top of it
    // A big object covers more lights than fit: 8, strongest first
    n = selectLocalLights(lights, {20, 0, 0}, 30.0f, chosen);
    CHECK(n == kMaxLightsPerDraw);
    // Fewer slots requested
    CHECK(selectLocalLights(lights, {10, 0, 0}, 0.5f, chosen, 2) == 2);
    // Spot: only objects inside its cone
    const std::vector<LocalLight> spot = {
        LocalLight::spot({0, 5, 0}, {0, -1, 0}, {1, 1, 1}, 1.0f, 10.0f, 10.0f, 20.0f)};
    CHECK(selectLocalLights(spot, {0, 0, 0}, 0.5f, chosen) == 1);
    CHECK(selectLocalLights(spot, {6, 0, 0}, 0.5f, chosen) == 0);
    CHECK(selectLocalLights(spot, {6, 0, 0}, 6.0f, chosen) == 1); // A big object pokes into the cone
    CHECK(selectLocalLights({}, {0, 0, 0}, 1.0f, chosen) == 0);
}
