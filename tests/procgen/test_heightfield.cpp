#include <doctest/doctest.h>

#include <mge/core/Jobs.h>
#include <mge/core/Random.h>
#include <mge/procgen/Heightfield.h>
#include <mge/procgen/Image.h>
#include <mge/procgen/Noise.h>
#include <mge/procgen/SplatMap.h>

#include <algorithm>
#include <cmath>
#include <numeric>

using namespace mge;

namespace {
    Heightfield hills(const glm::ivec2& size, float spacing = 1.0f,
                      const glm::vec3& origin = glm::vec3(0.0f)) {
        Heightfield field(size, spacing, origin);
        const Noise noise(5);
        field.generate([&](float x, float z) {
            return 12.0f * noise.fbm(NoiseType::Simplex, x * 0.02f, z * 0.02f, {4, 1.0f});
        });
        return field;
    }

    void checkRanges(const Heightfield& field) {
        Pcg32 rng(3);
        for (int i = 0; i < 200; ++i) {
            const glm::ivec2 a(rng.range(0, field.cells().x - 1), rng.range(0, field.cells().y - 1));
            const glm::ivec2 b(rng.range(0, field.cells().x - 1), rng.range(0, field.cells().y - 1));
            const GridRect rect{glm::min(a, b), glm::max(a, b) + 1};
            const Heightfield::Range range = field.range(rect);
            float low = field.at(rect.min.x, rect.min.y), high = low;
            for (int z = rect.min.y; z <= rect.max.y; ++z)
                for (int x = rect.min.x; x <= rect.max.x; ++x) {
                    low = std::min(low, field.at(x, z));
                    high = std::max(high, field.at(x, z));
                }
            REQUIRE(range.min <= low);
            REQUIRE(range.max >= high);
        }
    }
} // namespace

TEST_CASE("Heightfield: heights between the samples, normals and bounds (#525)") {
    Heightfield field({5, 4}, 2.0f, {10.0f, 100.0f, -20.0f});
    CHECK(field.cells() == glm::ivec2(4, 3));
    CHECK(field.extent() == glm::vec2(8.0f, 6.0f));
    field.generate([](float x, float z) { return (x - 10.0f) * 0.5f - (z + 20.0f) * 0.25f; }); // A plane
    CHECK(field.height(11.0f, -17.0f) == doctest::Approx(100.0f + 0.5f - 0.75f));
    CHECK(field.height(17.9f, -14.1f) == doctest::Approx(100.0f + 3.95f - 1.475f));
    CHECK(field.height(-50.0f, -20.0f) == doctest::Approx(100.0f)); // As at the border
    const glm::vec3 normal = field.normal(13.3f, -16.2f);
    const glm::vec3 expected = glm::normalize(glm::vec3(-0.5f, 1.0f, 0.25f));
    CHECK(glm::length(normal - expected) < 1e-5f);
    CHECK(field.contains(10.0f, -14.0f));
    CHECK_FALSE(field.contains(9.9f, -14.0f));
    const Aabb box = field.bounds();
    CHECK(box.min.y == doctest::Approx(100.0f - 1.5f));
    CHECK(box.max == glm::vec3(18.0f, 104.0f, -14.0f));

    // On the two triangles of a cell, which meet from (x + 1, z) to (x, z + 1)
    Heightfield bump({2, 2});
    bump.set(1, 1, 1.0f);
    CHECK(bump.height(0.25f, 0.5f) == 0.0f);
    CHECK(bump.height(0.75f, 0.75f) == doctest::Approx(0.5f));
    glm::vec3 a, b, c;
    bump.corners(1, a, b, c);
    CHECK(a == glm::vec3(1, 0, 0));
    CHECK(b == glm::vec3(0, 0, 1));
    CHECK(c == glm::vec3(1, 1, 1));
    CHECK(glm::cross(b - a, c - a).y > 0.0f);

    const Heightfield none;
    CHECK(none.empty());
    CHECK(none.height(1, 2) == 0.0f);
    CHECK_FALSE(none.raycast(Ray({0, 5, 0}, {0, -1, 0}), 10.0f));
}

TEST_CASE("Heightfield: from a picture, and the same with any number of threads (#525)") {
    Image image(4, 3, glm::vec4(0, 0, 0, 1));
    image.set(3, 0, glm::vec4(1.0f));
    const Heightfield field = Heightfield::fromImage(image, -5.0f, 15.0f, 2.0f);
    CHECK(field.size() == glm::ivec2(4, 3));
    CHECK(field.at(3, 0) == doctest::Approx(15.0f)); // The top row is at -Z
    CHECK(field.at(0, 2) == doctest::Approx(-5.0f));
    CHECK(Heightfield::fromImage(Image(), 0.0f, 1.0f).empty());

    JobSystem jobs(3);
    const Noise noise(9);
    const auto rows = [&](const float* x, float z, float* out, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) out[i] = noise.simplex(x[i] * 0.1f, z * 0.1f);
    };
    Heightfield one({130, 70}), many({130, 70});
    one.generateRows(rows);
    many.generateRows(rows, &jobs);
    CHECK(one.heights() == many.heights());
    checkRanges(one);
    std::vector<float> wrong(3);
    CHECK_FALSE(one.assign(wrong));
    CHECK(one.assign(std::vector<float>(130 * 70, 2.0f)));
    CHECK(one.range({{0, 0}, {129, 69}}).min == 2.0f);
}

TEST_CASE("Heightfield: brushes change what is under them, and copies learn what (#525)") {
    Heightfield field = hills({100, 80}, 0.5f, {-25.0f, 3.0f, -20.0f});
    const Heightfield before = field;
    std::uint64_t seen = field.changes().revision();
    CHECK(field.changes().since(seen, field.size()).empty());
    CHECK(field.changes().since(0, field.size()).size() == field.size());

    field.raise({0.0f, 5.0f}, 4.0f, 2.0f);
    CHECK(field.height(0.0f, 5.0f) == doctest::Approx(before.height(0.0f, 5.0f) + 2.0f));
    CHECK(field.height(4.1f, 5.0f) == before.height(4.1f, 5.0f));
    const GridRect changed = field.changes().since(seen, field.size());
    CHECK(changed.min == glm::ivec2(42, 42)); // (0 - 4 + 25) / 0.5, (5 - 4 + 20) / 0.5
    CHECK(changed.max == glm::ivec2(59, 59));
    for (int z = 0; z < 80; ++z)
        for (int x = 0; x < 100; ++x)
            if (x < changed.min.x || z < changed.min.y || x >= changed.max.x || z >= changed.max.y)
                REQUIRE(field.at(x, z) == before.at(x, z));

    field.flatten({-10.0f, -10.0f}, 6.0f, 20.0f);
    CHECK(field.height(-10.0f, -10.0f) == doctest::Approx(20.0f));
    CHECK(field.height(-8.0f, -10.0f) == doctest::Approx(20.0f)); // Up to half of the radius
    checkRanges(field);

    seen = field.changes().revision();
    const auto rough = [&](const Heightfield& f) {
        double sum = 0.0;
        for (int z = 1; z < 79; ++z)
            for (int x = 1; x < 99; ++x)
                sum += std::abs(f.at(x - 1, z) + f.at(x + 1, z) + f.at(x, z - 1) + f.at(x, z + 1) -
                                4.0f * f.at(x, z));
        return sum;
    };
    const double roughBefore = rough(field);
    field.smooth({0.0f, 5.0f}, 8.0f, 1.0f);
    CHECK(rough(field) < roughBefore);
    const double once = rough(field);
    field.smooth(3);
    CHECK(rough(field) < once * 0.8);
    checkRanges(field);
    CHECK(field.changes().since(seen, field.size()).size() == field.size());

    // Outside, and far away
    seen = field.changes().revision();
    field.raise({1e9f, 0.0f}, 5.0f, 1.0f);
    field.set(-1, 3, 5.0f);
    CHECK(field.changes().since(seen, field.size()).empty());
    // More edits than are remembered: all of it
    for (int i = 0; i < 100; ++i) field.set(5, 5, float(i));
    CHECK(field.changes().since(seen, field.size()).size() == field.size());
}

TEST_CASE("Heightfield: rays hit what a search through all triangles does (#525)") {
    const Heightfield field = hills({61, 45}, 1.5f, {-40.0f, 7.0f, -30.0f});
    Pcg32 rng(11);
    int hits = 0;
    for (int i = 0; i < 600; ++i) {
        const glm::vec3 from(rng.nextFloat01() * 160.0f - 80.0f, rng.nextFloat01() * 60.0f - 20.0f,
                             rng.nextFloat01() * 140.0f - 70.0f);
        glm::vec3 to(rng.nextFloat01() * 90.0f - 40.0f, rng.nextFloat01() * 20.0f,
                     rng.nextFloat01() * 66.0f - 30.0f);
        if (i % 10 == 0) to = {from.x, from.y - 5.0f, from.z}; // Straight down
        const Ray ray(from, to - from);
        const float reach = i % 7 == 0 ? 25.0f : 500.0f;
        std::optional<float> nearest;
        for (std::uint32_t t = 0; t < field.triangleCount(); ++t) {
            glm::vec3 a, b, c;
            field.corners(t, a, b, c);
            const auto d =
                intersectRayTriangle(ray, a + field.origin(), b + field.origin(), c + field.origin());
            if (d && *d >= 0.0f && *d <= reach && (!nearest || *d < *nearest)) nearest = d;
        }
        const auto hit = field.raycast(ray, reach);
        REQUIRE(hit.has_value() == nearest.has_value());
        if (!hit) continue;
        ++hits;
        REQUIRE(hit->distance == doctest::Approx(*nearest).epsilon(1e-4));
        REQUIRE(field.height(hit->point.x, hit->point.z) == doctest::Approx(hit->point.y).epsilon(1e-3));
        REQUIRE(glm::dot(hit->normal, ray.direction) <= 0.0f);
    }
    CHECK(hits > 200);
}

TEST_CASE("SplatMap: weights always sum up to 255, and rules follow height and slope (#525)") {
    const auto total = [](const SplatMap::Weights& w) { return std::accumulate(w.begin(), w.end(), 0); };
    Heightfield field({65, 65}, 1.0f, {0.0f, 0.0f, 0.0f});
    // Flat at 0, a slope of 45 degrees, flat at 20
    field.generate([](float x, float) { return std::clamp(x - 20.0f, 0.0f, 20.0f); });
    SplatMap splat = SplatMap::over(field);
    CHECK(splat.size() == field.size());
    CHECK(splat.strongest(5.0f, 5.0f) == 0);

    SplatRule snow;
    snow.layer = 2;
    snow.minHeight = 15.0f;
    SplatRule rock;
    rock.layer = 1;
    rock.minSlope = 30.0f;
    JobSystem jobs(3);
    SplatMap parallel = splat;
    splat.apply(field, {snow, rock});
    parallel.apply(field, {snow, rock}, &jobs);
    CHECK(splat.weights() == parallel.weights());
    CHECK(splat.at(10, 30) == SplatMap::Weights{255});
    CHECK(splat.at(30, 30)[1] == 255);
    CHECK(splat.at(50, 30)[2] == 255);
    SplatRule patches;
    patches.layer = 5;
    patches.noise = 1.0f;
    patches.noiseSize = 6.0f;
    splat.apply(field, {patches}, nullptr, {{0, 0}, {20, 65}});
    int with = 0;
    for (int y = 0; y < 65; ++y)
        for (int x = 0; x < 65; ++x) {
            REQUIRE(total(splat.at(x, y)) == 255);
            if (splat.at(x, y)[5] > 0) {
                REQUIRE(x < 20);
                ++with;
            }
        }
    CHECK(with > 200);
    CHECK(with < 20 * 65);

    const std::uint64_t seen = splat.changes().revision();
    splat.paint({50.0f, 30.0f}, 5.0f, 3);
    CHECK(splat.at(50, 30)[3] == 255);
    CHECK(splat.strongest(52.4f, 30.2f) == 3);
    CHECK(splat.at(56, 30)[3] == 0);
    CHECK(splat.changes().since(seen, splat.size()).size() == glm::ivec2(11, 11));
    splat.set(0, 0, {10, 10, 0, 0, 0, 0, 0, 20});
    CHECK(total(splat.at(0, 0)) == 255);
    CHECK(splat.at(0, 0)[7] > 120);
    splat.set(0, 0, {});
    CHECK(splat.at(0, 0)[0] == 255);
    splat.paint({50.0f, 30.0f}, 5.0f, 8); // There is no layer 8
    CHECK(splat.at(50, 30)[3] == 255);
}

TEST_CASE("Heightfield: addNoise adds hills of the size and height asked for (#525)") {
    mge::Heightfield field(glm::ivec2(129), 1.0f, glm::vec3(-64.0f, 3.0f, 10.0f));
    field.set(5, 7, 100.0f);
    mge::HeightNoise hills;
    hills.seed = 3;
    hills.height = 8.0f;
    hills.size = 50.0f;
    hills.bend = 10.0f;
    mge::Heightfield alone(glm::ivec2(129), 1.0f, glm::vec3(-64.0f, 3.0f, 10.0f));
    alone.addNoise(hills);
    mge::JobSystem jobs(3);
    field.addNoise(hills, &jobs);
    CHECK(field.at(5, 7) == doctest::Approx(100.0f + alone.at(5, 7)));
    field.set(5, 7, alone.at(5, 7));
    CHECK(field.heights() == alone.heights()); // The same with jobs
    const auto [low, high] = std::minmax_element(alone.heights().begin(), alone.heights().end());
    CHECK(*low >= -8.0f);
    CHECK(*high <= 8.0f);
    CHECK(*high - *low > 4.0f);

    hills.ridged = true;
    mge::Heightfield ridges(glm::ivec2(129), 1.0f);
    ridges.addNoise(hills);
    const auto [valley, peak] = std::minmax_element(ridges.heights().begin(), ridges.heights().end());
    CHECK(*valley >= 0.0f);
    CHECK(*peak <= 8.0f);
    CHECK(*peak > 3.0f);
}
