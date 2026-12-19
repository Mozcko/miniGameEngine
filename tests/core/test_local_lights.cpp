#include <doctest/doctest.h>

#include <mge/core/LocalLights.h>
#include <mge/core/ShadowAtlas.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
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

TEST_CASE("Local lights: neighbouring batches in a well-lit room get the same lights (#457)") {
    // A dungeon room: 14 torches and candles around a 12 x 12 m floor, split into two 6 m wide batches
    std::vector<LocalLight> lights;
    for (int i = 0; i < 14; ++i)
        lights.push_back(LocalLight::point({float(i % 7) * 2.0f, 2.0f, float(i / 7) * 12.0f}, {1, 0.6f, 0.3f},
                                           0.9f, 9.0f));
    std::uint32_t left[kMaxLightsPerDraw], right[kMaxLightsPerDraw];
    const std::size_t a = selectLocalLights(lights, {3, 0, 6}, 4.5f, left);
    const std::size_t b = selectLocalLights(lights, {9, 0, 6}, 4.5f, right);
    REQUIRE(a == lights.size()); // Every light reaches both halves: none may be dropped, or the floor
    REQUIRE(b == lights.size()); // shows a straight seam where one batch meets the other
    std::sort(left, left + a);
    std::sort(right, right + b);
    CHECK(std::equal(left, left + a, right));
}

TEST_CASE("Local lights: per-draw selection keeps the strongest that reach the bounds (#212)") {
    std::vector<LocalLight> lights;
    for (int i = 0; i < 40; ++i)
        lights.push_back(LocalLight::point({float(i) * 2.0f, 0, 0}, {1, 1, 1}, 1.0f, 3.0f));
    lights.push_back(
        LocalLight::point({100, 0, 0}, {5, 5, 5}, 1.0f, 50.0f)); // Far but strong and long-ranged
    std::uint32_t chosen[kMaxLightsPerDraw];
    // A small object at x = 10: lights 4, 5, 6 reach it (2 apart, range 3) plus the far strong one? No: 90
    // away
    std::size_t n = selectLocalLights(lights, {10, 0, 0}, 0.5f, chosen);
    REQUIRE(n == 3);
    CHECK(chosen[0] == 5); // On top of it
    // A big object covers more lights than fit: kMaxLightsPerDraw, strongest first
    n = selectLocalLights(lights, {40, 0, 0}, 60.0f, chosen);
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

TEST_CASE("Shadow atlas: casters ranked by priority within the light and tile budgets (#365)") {
    auto point = [](glm::vec3 p, std::uint32_t id) {
        LocalLight l = LocalLight::point(p, {1, 1, 1}, 1.0f, 6.0f);
        l.castsShadow = true;
        l.id = id;
        return l;
    };
    auto spot = [](glm::vec3 p, std::uint32_t id) {
        LocalLight l = LocalLight::spot(p, {0, -1, 0}, {1, 1, 1}, 1.0f, 6.0f, 20.0f, 30.0f);
        l.castsShadow = true;
        l.id = id;
        return l;
    };
    std::vector<LocalLight> lights = {point({20, 0, 0}, 1), point({2, 0, 0}, 2), spot({5, 0, 0}, 3),
                                      point({8, 0, 0}, 4), spot({30, 0, 0}, 5)};
    LocalLight plain = LocalLight::point({0, 0, 0}, {1, 1, 1}, 1.0f, 50.0f); // Doesn't cast
    lights.push_back(plain);

    ShadowAtlasAllocator atlas;
    const glm::vec3 camera(0.0f);
    const std::vector<ShadowAtlasEntry>& entries = atlas.allocate(lights, camera, 8, 16);
    // Priority: point 2 (d 2), spot 3 (5), point 4 (8), point 1 (20; 6 tiles no longer fit), spot 5 (30)
    REQUIRE(entries.size() == 4u);
    CHECK(entries[0].id == 2);
    CHECK(entries[1].id == 3);
    CHECK(entries[2].id == 4);
    CHECK(entries[3].id == 5);
    CHECK(entries[0].tileCount == 6);
    CHECK(entries[1].tileCount == 1);
    std::vector<int> used;
    for (const ShadowAtlasEntry& e : entries)
        for (int t = 0; t < e.tileCount; ++t) used.push_back(e.tiles[std::size_t(t)]);
    std::sort(used.begin(), used.end());
    CHECK(std::adjacent_find(used.begin(), used.end()) == used.end()); // No tile shared
    CHECK(used.back() < 16);

    // The light budget
    CHECK(atlas.allocate(lights, camera, 2, 16).size() == 2u);
    CHECK(atlas.allocate(lights, camera, 0, 16).empty());
    CHECK(atlas.allocate(lights, camera, 8, 0).empty());
}

TEST_CASE("Shadow atlas: lights keep their tiles across frames and resist flicker (#365)") {
    auto spot = [](glm::vec3 p, std::uint32_t id) {
        LocalLight l = LocalLight::spot(p, {0, -1, 0}, {1, 1, 1}, 1.0f, 6.0f, 20.0f, 30.0f);
        l.castsShadow = true;
        l.id = id;
        return l;
    };
    ShadowAtlasAllocator atlas;
    std::vector<LocalLight> lights = {spot({4, 0, 0}, 1), spot({6, 0, 0}, 2), spot({8, 0, 0}, 3)};
    const std::vector<ShadowAtlasEntry> first = atlas.allocate(lights, glm::vec3(0.0f), 2, 16);
    REQUIRE(first.size() == 2u);
    CHECK(first[0].id == 1);
    CHECK(first[1].id == 2);

    // Light 3 moves slightly closer than light 2: stability keeps light 2's shadow
    lights[2].position = {5.8f, 0, 0};
    const std::vector<ShadowAtlasEntry> second = atlas.allocate(lights, glm::vec3(0.0f), 2, 16);
    REQUIRE(second.size() == 2u);
    CHECK(second[1].id == 2);
    CHECK(second[1].tiles[0] == first[1].tiles[0]);

    // Light 1 goes away: light 2 keeps its tile, light 3 takes a free one
    lights.erase(lights.begin());
    const std::vector<ShadowAtlasEntry> third = atlas.allocate(lights, glm::vec3(0.0f), 2, 16);
    REQUIRE(third.size() == 2u);
    const auto& two = third[0].id == 2 ? third[0] : third[1];
    const auto& three = third[0].id == 3 ? third[0] : third[1];
    CHECK(two.tiles[0] == first[1].tiles[0]);
    CHECK(three.tiles[0] != two.tiles[0]);
    CHECK(shadowPriority(lights[0], glm::vec3(0.0f)) > shadowPriority(lights[0], glm::vec3(50.0f)));
}

TEST_CASE("Shadow atlas: gatherLocalLights carries castsShadow and stable ids (#365)") {
    Registry registry;
    const Entity a = registry.create();
    registry.add<Transform>(a);
    PointLight p;
    p.castsShadow = true;
    registry.add<PointLight>(a, p);
    registry.add<SpotLight>(a);
    std::vector<LocalLight> lights;
    gatherLocalLights(registry, lights);
    REQUIRE(lights.size() == 2u);
    CHECK(lights[0].castsShadow);
    CHECK_FALSE(lights[1].castsShadow);
    CHECK(lights[0].id != 0u);
    CHECK(lights[1].id != 0u);
    CHECK(lights[0].id != lights[1].id);
}
