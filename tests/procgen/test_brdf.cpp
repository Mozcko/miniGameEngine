#include <doctest/doctest.h>
#include <mge/procgen/Brdf.h>

#include <cmath>

using namespace mge;

TEST_CASE("integrateBrdf: values stay in [0, 1]") {
    for (float nDotV : {0.0f, 0.05f, 0.3f, 0.7f, 1.0f}) {
        for (float roughness : {0.0f, 0.1f, 0.5f, 0.9f, 1.0f}) {
            const glm::vec2 v = integrateBrdf(nDotV, roughness, 256);
            CHECK(v.x >= 0.0f);
            CHECK(v.y >= 0.0f);
            CHECK(v.x + v.y <= 1.0f + 1e-4f);
        }
    }
}

TEST_CASE("integrateBrdf: a mirror seen head-on reflects everything (scale + bias = 1)") {
    const glm::vec2 v = integrateBrdf(1.0f, 0.0f);
    CHECK(v.x + v.y == doctest::Approx(1.0f).epsilon(1e-3));
    CHECK(v.y == doctest::Approx(0.0f).epsilon(1e-3)); // no Fresnel term head-on
}

TEST_CASE("integrateBrdf: matches an independent Monte Carlo reference") {
    // Reference values from an independent double-precision implementation of the same integral (uniform
    // random samples instead of Hammersley points, 400k samples per value)
    struct Reference {
        float nDotV, roughness, scale, bias;
    };
    for (const Reference& r : {Reference{0.5f, 0.5f, 0.7286f, 0.0185f}, Reference{1.0f, 1.0f, 0.3071f, 0.0f},
                               Reference{0.1f, 0.1f, 0.3831f, 0.5316f}, Reference{0.9f, 0.2f, 0.9932f, 0.0f},
                               Reference{0.25f, 0.75f, 0.5945f, 0.0206f}}) {
        CAPTURE(r.nDotV);
        CAPTURE(r.roughness);
        const glm::vec2 v = integrateBrdf(r.nDotV, r.roughness);
        CHECK(std::abs(v.x - r.scale) < 0.01f);
        CHECK(std::abs(v.y - r.bias) < 0.01f);
    }
}

TEST_CASE("brdfLut: deterministic, scale on R and bias on G") {
    const Image a = brdfLut(16, 128);
    const Image b = brdfLut(16, 128);
    REQUIRE(a.width() == 16);
    REQUIRE(a.height() == 16);
    CHECK(a.pixels() == b.pixels());
    const glm::vec2 expected = integrateBrdf(15.5f / 16.0f, 0.5f / 16.0f, 128);
    const glm::vec4 pixel = a.get(15, 0);
    CHECK(pixel.r == doctest::Approx(expected.x).epsilon(0.01));
    CHECK(pixel.g == doctest::Approx(expected.y).epsilon(0.01));
    CHECK(pixel.b == 0.0f);
    CHECK(pixel.a == 1.0f);
}
