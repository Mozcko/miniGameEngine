// Lights, shadows and occluders of 2D games (#529)
#include <doctest/doctest.h>
#include <mge/core/2d/Lighting2D.h>
#include <mge/core/Jobs.h>
#include <mge/core/LocalLights.h>
#include <mge/core/Random.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/serial/Reflection.h>

#include <cmath>
#include <set>
#include <vector>

using namespace mge;

namespace {
    const Rect2 kView{{0.0f, 0.0f}, {320.0f, 180.0f}};

    Light2D lamp(float range = 150.0f) {
        Light2D light;
        light.color = {1.0f, 1.0f, 1.0f};
        light.range = range;
        light.height = 0.0f;
        light.softness = 0.0f;
        return light;
    }

    float brightness(const Lighting2D& lighting, const glm::vec2& point) {
        return lighting.lightAt(point).x;
    }

    struct Box {
        glm::vec2 min;
        glm::vec2 max;
        bool contains(const glm::vec2& p) const {
            return p.x > min.x && p.y > min.y && p.x < max.x && p.y < max.y;
        }
        // Whether the line from a to b goes through it
        bool blocks(const glm::vec2& a, const glm::vec2& b) const {
            float enter = 0.0f;
            float leave = 1.0f;
            for (int i = 0; i < 2; ++i) {
                const float d = b[i] - a[i];
                if (d == 0.0f) {
                    if (a[i] < min[i] || a[i] > max[i]) return false;
                    continue;
                }
                float t0 = (min[i] - a[i]) / d;
                float t1 = (max[i] - a[i]) / d;
                if (t0 > t1) std::swap(t0, t1);
                enter = std::max(enter, t0);
                leave = std::min(leave, t1);
            }
            return enter < leave;
        }
    };
} // namespace

TEST_CASE("Lighting2D: lights fall off with the distance, and add up (#529)") {
    Lighting2D lighting;
    lighting.ambient = {0.1f, 0.2f, 0.3f};
    lighting.build(kView);
    CHECK(lighting.lightAt({10, 10}) == lighting.ambient);

    Light2D light = lamp(100.0f);
    light.color = {1.0f, 0.5f, 0.0f};
    light.intensity = 2.0f;
    lighting.add(light, {100.0f, 100.0f});
    lighting.build(kView);
    const glm::vec3 half = lighting.lightAt({150.0f, 100.0f});
    CHECK(half.x == doctest::Approx(0.1f + 2.0f * 0.5625f)); // (1 - 0.25)²
    CHECK(half.y == doctest::Approx(0.2f + 1.0f * 0.5625f));
    CHECK(half.z == doctest::Approx(0.3f));
    CHECK(lighting.lightAt({201.0f, 100.0f}) == lighting.ambient);

    lighting.add(light, {200.0f, 100.0f});
    lighting.build(kView);
    CHECK(lighting.lightAt({150.0f, 100.0f}).x == doctest::Approx(0.1f + 4.0f * 0.5625f));

    light.enabled = false;
    lighting.clear();
    lighting.add(light, {150.0f, 100.0f});
    lighting.add(lamp(50.0f), {-60.0f, 10.0f}); // Out of view
    lighting.build(kView);
    CHECK(lighting.lights().empty());
}

TEST_CASE("Lighting2D: the height of a light and normals (#529)") {
    Lighting2D lighting;
    lighting.ambient = {};
    Light2D light = lamp(1000.0f);
    light.height = 30.0f;
    lighting.add(light, {100.0f, 100.0f});
    lighting.build(kView);
    const float falloff = localLightAttenuation(40.0f, 1000.0f);
    // 40 to the right of it: the light comes from (-4, 0, 3) / 5
    const glm::vec2 point(140.0f, 100.0f);
    CHECK(brightness(lighting, point) == doctest::Approx(0.6f * falloff));
    CHECK(lighting.lightAt(point, {-0.8f, 0.0f, 0.6f}).x == doctest::Approx(falloff));
    CHECK(lighting.lightAt(point, {0.8f, 0.0f, 0.6f}).x == doctest::Approx(0.0f)); // Turned away
    // Under it: from above on screen
    CHECK(lighting.lightAt({100.0f, 140.0f}, {0.0f, -0.8f, 0.6f}).x == doctest::Approx(falloff));
}

TEST_CASE("Lighting2D: spots shine where they point (#529)") {
    Lighting2D lighting;
    lighting.ambient = {};
    Light2D light = lamp(100.0f);
    light.innerAngle = 20.0f;
    light.outerAngle = 40.0f;
    const auto at = [&](float degrees) {
        const float a = glm::radians(degrees);
        return brightness(lighting, glm::vec2(160.0f, 90.0f) + 50.0f * glm::vec2(std::cos(a), std::sin(a)));
    };
    for (const float direction : {0.0f, 90.0f, 170.0f, -100.0f}) { // 90: down, y goes down
        CAPTURE(direction);
        lighting.clear();
        lighting.add(light, {160.0f, 90.0f}, glm::radians(direction));
        lighting.build(kView);
        CHECK(at(direction) == doctest::Approx(0.5625f));
        CHECK(at(direction + 19.0f) == doctest::Approx(0.5625f));
        CHECK(at(direction - 19.0f) == doctest::Approx(0.5625f));
        CHECK(at(direction + 41.0f) == 0.0f);
        CHECK(at(direction - 41.0f) == 0.0f);
        CHECK(at(direction + 30.0f) > 0.1f);
        CHECK(at(direction + 30.0f) < 0.5f);
        CHECK(at(direction + 180.0f) == 0.0f);
    }
}

TEST_CASE("Lighting2D: shapes cast shadows, however their points go around (#529)") {
    Lighting2D lighting;
    lighting.ambient = {};
    lighting.depth = 0.0f;
    Pcg32 rng(529);
    int dark = 0;
    int lit = 0;
    for (int round = 0; round < 20; ++round) {
        lighting.clear();
        std::vector<Box> boxes;
        const glm::vec2 lightAt(rng.nextFloat01() * 100.0f + 100.0f, 90.0f);
        for (int i = 0; i < 6; ++i) {
            const float x = rng.nextFloat01() * 300.0f;
            const float y = rng.nextFloat01() * 160.0f;
            const Box box{{x, y}, {x + 8.0f + rng.nextFloat01() * 30.0f, y + 10.0f}};
            if (box.contains(lightAt)) continue;
            boxes.push_back(box);
            glm::vec2 points[4] = {box.min, {box.max.x, box.min.y}, box.max, {box.min.x, box.max.y}};
            if (i % 2 == 1) std::swap(points[1], points[3]); // The other way around
            lighting.addOccluder(points, 4);
        }
        lighting.add(lamp(400.0f), lightAt);
        lighting.build(kView);
        for (int i = 0; i < 300; ++i) {
            const float x = rng.nextFloat01() * 320.0f;
            const glm::vec2 point(x, rng.nextFloat01() * 180.0f);
            // Not near the edges of a shadow: they are as wide as a direction
            const float width = 2.0f * 6.2832f / 1024.0f * glm::length(point - lightAt) + 0.5f;
            bool free = true;
            bool hidden = false; // All around by the same box: there may be a gap between two
            for (const Box& box : boxes) {
                int blocked = 0;
                for (const glm::vec2& side :
                     {glm::vec2(-1, 0), glm::vec2(1, 0), glm::vec2(0, -1), glm::vec2(0, 1)})
                    blocked += box.blocks(lightAt, point + width * side) ? 1 : 0;
                free = free && blocked == 0;
                hidden = hidden || blocked == 4;
            }
            if (!free && !hidden) continue;
            const float expected =
                hidden ? 0.0f : localLightAttenuation(glm::length(point - lightAt), 400.0f);
            CAPTURE(point.x);
            CAPTURE(point.y);
            CHECK(brightness(lighting, point) == doctest::Approx(expected).epsilon(0.001));
            (hidden ? dark : lit)++;
        }
    }
    CHECK(dark > 500);
    CHECK(lit > 500);
}

TEST_CASE("Lighting2D: light gets a bit into what stops it (#529)") {
    Lighting2D lighting;
    lighting.ambient = {};
    lighting.depth = 10.0f;
    Light2D light = lamp(1000.0f);
    lighting.add(light, {100.0f, 100.0f});
    const Occluder2D box = Occluder2D::box({20.0f, 80.0f});
    std::vector<glm::vec2> points = box.points;
    for (glm::vec2& p : points) p += glm::vec2(170.0f, 100.0f); // From x = 150 to 190
    lighting.addOccluder(points.data(), points.size());
    const glm::vec2 thin[2] = {{100.0f, 40.0f}, {160.0f, 40.0f}}; // A line above
    lighting.addOccluder(thin, 2, false);
    lighting.build(kView);
    const auto part = [&](const glm::vec2& p) {
        return brightness(lighting, p) / localLightAttenuation(glm::length(p - glm::vec2(100.0f)), 1000.0f);
    };
    CHECK(part({149.0f, 100.0f}) == doctest::Approx(1.0f).epsilon(0.01));
    CHECK(part({155.0f, 100.0f}) == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(part({155.0f, 150.0f}) == doctest::Approx(0.5f).epsilon(0.03)); // As deep from the side
    CHECK(part({161.0f, 100.0f}) == 0.0f);
    CHECK(part({195.0f, 100.0f}) == 0.0f);
    CHECK(part({110.0f, 41.0f}) == doctest::Approx(1.0f).epsilon(0.01));
    CHECK(part({110.0f, 38.0f}) == 0.0f); // Not through the line

    // A light in a shape shines out of it
    lighting.clear();
    lighting.add(light, {170.0f, 100.0f});
    lighting.addOccluder(points.data(), points.size());
    lighting.build(kView);
    CHECK(brightness(lighting, {220.0f, 100.0f}) > 0.9f);

    // Thinner than the depth: nothing comes out behind it
    lighting.clear();
    lighting.add(light, {100.0f, 100.0f});
    const glm::vec2 wall[4] = {{150, 0}, {154, 0}, {154, 180}, {150, 180}};
    lighting.addOccluder(wall, 4);
    lighting.build(kView);
    CHECK(part({152.0f, 100.0f}) == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(part({155.0f, 100.0f}) == 0.0f);
}

TEST_CASE("Lighting2D: soft edges are as wide as asked (#529)") {
    Lighting2D lighting;
    lighting.ambient = {};
    Light2D light = lamp(1000.0f);
    light.softness = 20.0f;
    lighting.add(light, {0.0f, 90.0f});
    const glm::vec2 wall[2] = {{100.0f, 90.0f}, {100.0f, 1000.0f}};
    lighting.addOccluder(wall, 2, false);
    lighting.build(kView);
    const auto part = [&](float y) {
        const glm::vec2 p(200.0f, 90.0f + y);
        return brightness(lighting, p) / localLightAttenuation(glm::length(p - glm::vec2(0, 90)), 1000.0f);
    };
    CHECK(part(-12.0f) == doctest::Approx(1.0f));
    CHECK(part(-5.0f) == doctest::Approx(0.75f).epsilon(0.05));
    CHECK(part(0.0f) == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(part(5.0f) == doctest::Approx(0.25f).epsilon(0.1));
    CHECK(part(12.0f) == 0.0f);
}

TEST_CASE("Lighting2D: tiles cast the same shadows as a box each (#529)") {
    const std::set<std::pair<int, int>> tiles = {{2, 2}, {3, 2}, {4, 2}, {4, 3},
                                                 {8, 7}, {9, 7}, {9, 6}, {12, 3}};
    const auto solid = [&](const glm::ivec2& t) { return tiles.count({t.x, t.y}) != 0; };
    const glm::vec2 origin(-10.0f, 5.0f);
    const glm::vec2 size(20.0f, 16.0f);
    Lighting2D merged;
    Lighting2D single;
    for (Lighting2D* l : {&merged, &single}) {
        l->ambient = {};
        l->depth = 0.0f;
        l->add(lamp(500.0f), {130.0f, 90.0f});
    }
    merged.addTiles({0, 0}, {20, 12}, size, solid, origin);
    for (const auto& [x, y] : tiles) {
        const glm::vec2 a = origin + glm::vec2(x, y) * size;
        const glm::vec2 b = a + size;
        const glm::vec2 points[4] = {a, {b.x, a.y}, b, {a.x, b.y}};
        single.addOccluder(points, 4);
    }
    merged.build(kView);
    single.build(kView);
    int dark = 0;
    int different = 0;
    for (float y = 2.5f; y < 180.0f; y += 5.0f)
        for (float x = 2.5f; x < 320.0f; x += 5.0f) {
            const float expected = brightness(single, {x, y});
            dark += expected == 0.0f ? 1 : 0;
            different += std::abs(brightness(merged, {x, y}) - expected) > 0.01f ? 1 : 0;
        }
    CHECK(dark > 200);
    CHECK(different <= 5); // Half a direction at the border of a shadow
}

TEST_CASE("Lighting2D: the cells of the view hold the lights that reach them (#529)") {
    Lighting2D lighting;
    Pcg32 rng(2);
    for (int i = 0; i < 100; ++i) {
        const float x = rng.nextFloat01() * 400.0f - 40.0f;
        const float y = rng.nextFloat01() * 260.0f - 40.0f;
        const float range = 5.0f + rng.nextFloat01() * 60.0f;
        lighting.add(lamp(range), {x, y});
    }
    const glm::vec2 corner(-30.0f, 10.0f);
    lighting.build({corner, corner + glm::vec2(320.0f, 180.0f)});
    CHECK(lighting.lights().size() > 60);
    CHECK(lighting.lights().size() < 100);
    const std::vector<std::uint32_t>& cells = lighting.cells();
    for (int i = 0; i < 2000; ++i) {
        const float u = rng.nextFloat01();
        const float v = rng.nextFloat01();
        const glm::vec2 point = corner + glm::vec2(u * 320.0f, v * 180.0f);
        const auto cell = static_cast<std::size_t>(int(v * Lighting2D::kCellsY) * Lighting2D::kCellsX +
                                                   int(u * Lighting2D::kCellsX));
        glm::vec3 sum = lighting.ambient;
        for (std::uint32_t k = 0; k < cells[cell * 2 + 1]; ++k) {
            const Lighting2D::GpuLight& light = lighting.lights()[cells[cells[cell * 2] + k]];
            sum += glm::vec3(light.color) *
                   localLightAttenuation(glm::length(point - glm::vec2(light.place)), light.place.z);
        }
        CHECK(sum.x == doctest::Approx(lighting.lightAt(point).x));
    }
}

TEST_CASE("Lighting2D: components, with parents, and the same with jobs (#529)") {
    Registry registry;
    const Entity torch = registry.create();
    Transform place;
    place.position = {100.0f, 90.0f, 3.0f};
    place.rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 0, 1)); // Down
    registry.add<Transform>(torch, place);
    Light2D light = lamp(200.0f);
    light.innerAngle = 30.0f;
    light.outerAngle = 60.0f;
    registry.add<Light2D>(torch, light);
    const Entity crate = registry.create();
    place.position = {100.0f, 130.0f, 0.0f};
    place.rotation = glm::quat(1, 0, 0, 0);
    place.scale = {2.0f, 1.0f, 1.0f};
    registry.add<Transform>(crate, place);
    registry.add<Occluder2D>(crate, Occluder2D::box({5.0f, 5.0f}));

    Lighting2D lighting;
    lighting.ambient = {};
    lighting.gather(registry);
    lighting.build(kView);
    CHECK(brightness(lighting, {100.0f, 110.0f}) > 0.5f);
    CHECK(brightness(lighting, {100.0f, 70.0f}) == 0.0f);  // Behind the spot
    CHECK(brightness(lighting, {108.0f, 150.0f}) == 0.0f); // Behind the crate, twice as wide
    CHECK(brightness(lighting, {125.0f, 140.0f}) > 0.1f);  // Beside it
    registry.get<Occluder2D>(crate).enabled = false;

    Lighting2D open;
    open.gather(registry);
    open.build(kView);
    CHECK(brightness(open, {108.0f, 150.0f}) > 0.1f);

    // Jobs change nothing
    JobSystem jobs(3);
    Lighting2D serial;
    for (int i = 0; i < 20; ++i) serial.add(lamp(100.0f), {float(i) * 16.0f, 60.0f + float(i)});
    const glm::vec2 roof[3] = {{0, 100}, {150, 80}, {320, 110}};
    serial.addOccluder(roof, 3, false);
    Lighting2D parallel = serial;
    serial.build(kView);
    parallel.build(kView, &jobs);
    CHECK(serial.shadows().size() == 20u * 1024u);
    CHECK(serial.shadows() == parallel.shadows());

    // In scenes
    Reflection reflection;
    registerCoreComponents(reflection);
    CHECK(reflection.find("Light2D") != nullptr);
    CHECK(reflection.find("Occluder2D") != nullptr);
}

TEST_CASE("Lighting2D: odd input is harmless (#529)") {
    Lighting2D lighting;
    Light2D light = lamp(0.0f);
    lighting.add(light, {});
    light.range = 50.0f;
    light.outerAngle = -5.0f;
    lighting.add(light, {10, 10});
    const glm::vec2 same[3] = {{10, 10}, {10, 10}, {10, 10}};
    lighting.addOccluder(same, 3);
    lighting.addOccluder(same, 1);
    lighting.addOccluder(nullptr, 4);
    lighting.addTiles({3, 3}, {0, 0}, {16, 16}, [](const glm::ivec2&) { return true; });
    lighting.addTiles({0, 0}, {3, 3}, {0, 16}, [](const glm::ivec2&) { return true; });
    lighting.shadowResolution = 1;
    lighting.build({{0, 0}, {0, 0}});
    lighting.build(kView);
    const glm::vec3 there = lighting.lightAt({10, 10});
    CHECK(std::isfinite(there.x));
    CHECK(lighting.lights().size() == 1);
    CHECK(Occluder2D::circle(3.0f, 1).points.size() == 3);
}
