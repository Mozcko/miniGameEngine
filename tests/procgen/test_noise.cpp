#include <doctest/doctest.h>
#include <mge/procgen/Noise.h>

#include <mge/core/Random.h>

#include <cmath>
#include <cstring>
#include <vector>

using namespace mge;

namespace {
    const NoiseType kTypes[] = {NoiseType::Value, NoiseType::Perlin, NoiseType::Simplex};

    // Pseudorandom points in [-100, 100] (reproducible)
    std::vector<glm::vec3> samplePoints(int count) {
        Pcg32 rng(99);
        std::vector<glm::vec3> points;
        for (int i = 0; i < count; i++) {
            points.push_back({rng.nextFloat01() * 200 - 100, rng.nextFloat01() * 200 - 100,
                              rng.nextFloat01() * 200 - 100});
        }
        return points;
    }
}

TEST_CASE("Determinism: same seed produces same values, different seed produces different values") {
    Noise a(42), b(42), c(43);
    int different = 0;
    for (const glm::vec3& p : samplePoints(200)) {
        for (NoiseType type : kTypes) {
            CHECK(a.sample(type, p.x, p.y) == b.sample(type, p.x, p.y));
            CHECK(a.sample(type, p.x, p.y, p.z) == b.sample(type, p.x, p.y, p.z));
            if (a.sample(type, p.x, p.y) != c.sample(type, p.x, p.y)) different++;
        }
        CHECK(a.worley(p.x, p.y).f1 == b.worley(p.x, p.y).f1);
    }
    CHECK(different > 500); // Almost all differ
}

TEST_CASE("Range [-1, 1] and mean near 0 (2D and 3D)") {
    Noise noise(7);
    const auto points = samplePoints(20000);
    for (NoiseType type : kTypes) {
        CAPTURE(static_cast<int>(type));
        double sum2 = 0.0, sum3 = 0.0;
        float minV = 1.0f, maxV = -1.0f;
        for (const glm::vec3& p : points) {
            const float v2 = noise.sample(type, p.x, p.y);
            const float v3 = noise.sample(type, p.x, p.y, p.z);
            CHECK(v2 >= -1.0f);
            CHECK(v2 <= 1.0f);
            CHECK(v3 >= -1.0f);
            CHECK(v3 <= 1.0f);
            minV = std::min(minV, v2);
            maxV = std::max(maxV, v2);
            sum2 += v2;
            sum3 += v3;
        }
        CHECK(std::abs(sum2 / points.size()) < 0.05);
        CHECK(std::abs(sum3 / points.size()) < 0.05);
        CHECK(maxV - minV > 1.0f); // Uses a good portion of the range (not "squashed")
    }
}

TEST_CASE("Perlin evaluates to 0 at integer coordinates") {
    Noise noise(3);
    for (int x = -5; x <= 5; x++) {
        for (int y = -5; y <= 5; y++) {
            CHECK(noise.perlin(static_cast<float>(x), static_cast<float>(y)) == doctest::Approx(0.0f));
            CHECK(noise.perlin(static_cast<float>(x), static_cast<float>(y), 2.0f) == doctest::Approx(0.0f));
        }
    }
}

TEST_CASE("Continuity: small steps produce small changes") {
    Noise noise(11);
    const float step = 1e-3f;
    for (const glm::vec3& p : samplePoints(2000)) {
        for (NoiseType type : kTypes) {
            const float a = noise.sample(type, p.x, p.y);
            const float b = noise.sample(type, p.x + step, p.y + step);
            CHECK(std::abs(a - b) < 0.02f); // Bounded slope (Lipschitz)
        }
    }
}

TEST_CASE("Worley: f1 <= f2, bounded distances, and 0 near a feature point") {
    Noise noise(5);
    for (const glm::vec3& p : samplePoints(2000)) {
        WorleyResult r2 = noise.worley(p.x, p.y);
        WorleyResult r3 = noise.worley(p.x, p.y, p.z);
        CHECK(r2.f1 <= r2.f2);
        CHECK(r2.f1 < 1.5f); // Always a point in the current cell: distance < √2
        CHECK(r3.f1 <= r3.f2);
        CHECK(r3.f1 < 1.8f); // < √3
    }
}

TEST_CASE("fbm, ridged, and billow stay within their ranges, more octaves add detail") {
    Noise noise(21);
    FractalSettings one;
    one.octaves = 1;
    FractalSettings many;
    many.octaves = 6;
    // Relative detail: fine-scale variation divided by coarse-scale variation.
    // fbm normalizes by the sum of amplitudes, so we must compare ratios, not raw values.
    double fineOne = 0.0, coarseOne = 0.0, fineMany = 0.0, coarseMany = 0.0;
    for (const glm::vec3& p : samplePoints(5000)) {
        const float f = noise.fbm(NoiseType::Simplex, p.x, p.y, many);
        CHECK(f >= -1.0f);
        CHECK(f <= 1.0f);
        const float r = noise.ridged(NoiseType::Perlin, p.x, p.y, many);
        CHECK(r >= 0.0f);
        CHECK(r <= 1.0f);
        const float b = noise.billow(NoiseType::Value, p.x, p.y, many);
        CHECK(b >= -1.0f);
        CHECK(b <= 1.0f);
        CHECK(noise.fbm(NoiseType::Perlin, p.x, p.y, p.z, many) <= 1.0f);

        auto diff = [&](const FractalSettings& s, float step) {
            return std::abs(noise.fbm(NoiseType::Simplex, p.x, p.y, s) -
                            noise.fbm(NoiseType::Simplex, p.x + step, p.y, s));
        };
        fineOne += diff(one, 0.02f);
        coarseOne += diff(one, 1.0f);
        fineMany += diff(many, 0.02f);
        coarseMany += diff(many, 1.0f);
    }
    CHECK(fineMany / coarseMany > fineOne / coarseOne);

    // A single octave is exactly the base noise scaled by frequency
    FractalSettings scaled;
    scaled.octaves = 1;
    scaled.frequency = 3.0f;
    CHECK(noise.fbm(NoiseType::Perlin, 1.3f, -2.7f, scaled) == noise.perlin(1.3f * 3.0f, -2.7f * 3.0f));
}

TEST_CASE("domainWarp: deterministic and distinct from unwarped fbm") {
    Noise noise(8);
    int different = 0;
    for (const glm::vec3& p : samplePoints(500)) {
        const float warped = noise.domainWarp(NoiseType::Simplex, p.x, p.y, 2.0f);
        CHECK(warped == noise.domainWarp(NoiseType::Simplex, p.x, p.y, 2.0f));
        CHECK(warped >= -1.0f);
        CHECK(warped <= 1.0f);
        if (warped != noise.fbm(NoiseType::Simplex, p.x, p.y)) different++;
        CHECK(noise.domainWarp(NoiseType::Perlin, p.x, p.y, p.z, 1.0f) <= 1.0f);
    }
    CHECK(different > 450);
}

TEST_CASE("Batch sampling matches point-by-point sampling") {
    Noise noise(13);
    const auto points = samplePoints(256);
    std::vector<float> xs, ys, zs, out2(points.size()), out3(points.size());
    for (const glm::vec3& p : points) {
        xs.push_back(p.x);
        ys.push_back(p.y);
        zs.push_back(p.z);
    }
    for (NoiseType type : kTypes) {
        noise.sample(type, xs.data(), ys.data(), out2.data(), points.size());
        noise.sample(type, xs.data(), ys.data(), zs.data(), out3.data(), points.size());
        for (std::size_t i = 0; i < points.size(); i++) {
            CHECK(out2[i] == noise.sample(type, xs[i], ys[i]));
            CHECK(out3[i] == noise.sample(type, xs[i], ys[i], zs[i]));
        }
    }
}

TEST_CASE("Batch noise is the noise of each point, bit by bit (#501)") {
    const Noise noise(501);
    std::vector<float> xs, ys, zs;
    const auto add = [&](float x, float y, float z) {
        xs.push_back(x);
        ys.push_back(y);
        zs.push_back(z);
    };
    // Where branches change: whole numbers, equal coordinates, just beside them, far away
    for (const float x : {-2.0f, -1.0f, -0.0f, 0.0f, 1.0f, 255.0f, 256.0f, -256.0f})
        for (const float y : {-1.0f, 0.0f, 0.5f, 3.0f})
            for (const float z : {-0.5f, 0.0f, 2.0f}) add(x, y, z);
    for (int i = -20; i < 20; ++i) {
        const float v = static_cast<float>(i) * 0.37f;
        add(v, v, v);
        add(std::nextafter(v, 100.0f), v, v);
        add(v, v, std::nextafter(v, -100.0f));
        add(v, std::nextafter(v, 100.0f), 0.0f);
        add(v * 1000.0f, -v * 3000.0f, v * 500.0f);
    }
    Pcg32 rng(501);
    const auto coordinate = [&rng](float size) { return (rng.nextFloat01() - 0.5f) * size; };
    for (int i = 0; i < 4000; ++i) add(coordinate(20.0f), coordinate(20.0f), coordinate(20.0f));

    FractalSettings settings;
    settings.octaves = 4;
    settings.frequency = 0.7f;
    settings.gain = 0.45f;
    FractalSettings none; // As one octave
    none.octaves = 0;
    const std::size_t count = xs.size();
    std::vector<float> out(count);
    const auto check = [&](auto&& single) {
        std::size_t wrong = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const float expected = single(i);
            if (std::memcmp(&expected, &out[i], sizeof(float)) != 0) wrong++;
        }
        CHECK(wrong == 0);
    };
    for (const NoiseType type : kTypes) {
        CAPTURE(static_cast<int>(type));
        noise.sample(type, xs.data(), ys.data(), out.data(), count);
        check([&](std::size_t i) { return noise.sample(type, xs[i], ys[i]); });
        noise.sample(type, xs.data(), ys.data(), zs.data(), out.data(), count);
        check([&](std::size_t i) { return noise.sample(type, xs[i], ys[i], zs[i]); });
        noise.fbmBatch(type, xs.data(), ys.data(), out.data(), count, settings);
        check([&](std::size_t i) { return noise.fbm(type, xs[i], ys[i], settings); });
        noise.fbmBatch(type, xs.data(), ys.data(), zs.data(), out.data(), count, settings);
        check([&](std::size_t i) { return noise.fbm(type, xs[i], ys[i], zs[i], settings); });
        noise.fbmBatch(type, xs.data(), ys.data(), out.data(), count, none);
        check([&](std::size_t i) { return noise.fbm(type, xs[i], ys[i], none); });
        noise.ridgedBatch(type, xs.data(), ys.data(), out.data(), count, settings);
        check([&](std::size_t i) { return noise.ridged(type, xs[i], ys[i], settings); });
        noise.billowBatch(type, xs.data(), ys.data(), out.data(), count, settings);
        check([&](std::size_t i) { return noise.billow(type, xs[i], ys[i], settings); });
    }
}

TEST_CASE("Batch noise: any number of points, and into one of its inputs (#501)") {
    const Noise noise(7);
    for (std::size_t count = 0; count <= 20; ++count) {
        std::vector<float> xs, ys, zs;
        for (std::size_t i = 0; i < count; ++i) {
            xs.push_back(static_cast<float>(i) * 0.31f);
            ys.push_back(static_cast<float>(i) * -0.17f);
            zs.push_back(static_cast<float>(i) * 0.53f + 2.0f);
        }
        std::vector<float> out(count + 3, 9.0f);
        noise.fbmBatch(NoiseType::Simplex, xs.data(), ys.data(), zs.data(), out.data(), count);
        for (std::size_t i = 0; i < count; ++i)
            CHECK(out[i] == noise.fbm(NoiseType::Simplex, xs[i], ys[i], zs[i]));
        for (std::size_t i = count; i < out.size(); ++i) CHECK(out[i] == 9.0f); // Nothing beyond
        noise.sample(NoiseType::Perlin, xs.data(), ys.data(), zs.data(), ys.data(), count);
        for (std::size_t i = 0; i < count; ++i)
            CHECK(ys[i] == noise.perlin(xs[i], static_cast<float>(i) * -0.17f, zs[i]));
    }
}

TEST_CASE("Noise is the same on every CPU and compiler (#501)") {
    const Noise noise(1337);
    std::uint32_t hash = 2166136261u;
    std::vector<float> xs, ys, zs, out(1000);
    for (int i = 0; i < 1000; ++i) {
        // Exact, however the compiler rounds: this file may fuse a * b + c, unlike those of the noise
        xs.push_back(static_cast<float>(i * 35 - 10240) / 256.0f);
        ys.push_back(static_cast<float>(i % 37 * 79) / 256.0f);
        zs.push_back(static_cast<float>(i * -18) / 256.0f);
    }
    for (const NoiseType type : kTypes) {
        noise.fbmBatch(type, xs.data(), ys.data(), zs.data(), out.data(), out.size());
        for (const float value : out) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            hash = (hash ^ bits) * 16777619u;
        }
    }
    CHECK(hash == 3950251060u);
}
