// Colour blindness and contrast (#535)
#include <mge/core/ColorVision.h>

#include <doctest/doctest.h>

using namespace mge;

namespace {
    ColorVision vision(ColorDeficiency deficiency, bool simulate, float strength = 1.0f) {
        return {deficiency, simulate, strength};
    }
    float distance(const glm::vec3& a, const glm::vec3& b) {
        return glm::length(a - b);
    }
    constexpr ColorDeficiency kAll[] = {ColorDeficiency::Protan, ColorDeficiency::Deutan,
                                        ColorDeficiency::Tritan, ColorDeficiency::Achromat};
} // namespace

TEST_CASE("ColorVision: greys stay, and off changes nothing") {
    for (const ColorDeficiency deficiency : kAll)
        for (const bool simulate : {true, false})
            for (const float grey : {0.0f, 0.25f, 0.5f, 1.0f}) {
                const glm::vec3 seen = applyColorVision(vision(deficiency, simulate), glm::vec3(grey));
                CHECK(distance(seen, glm::vec3(grey)) < 0.002f);
            }
    const glm::vec3 color{0.8f, 0.3f, 0.1f};
    CHECK(applyColorVision({}, color) == color);
    CHECK(applyColorVision(vision(ColorDeficiency::Deutan, true, 0.0f), color) == color);
    CHECK_FALSE(ColorVision{}.active());
}

TEST_CASE("ColorVision: red and green are alike for a deutan, and correcting tells them apart") {
    // As bright as each other for them
    const glm::vec3 red{0.80f, 0.36f, 0.20f};
    const glm::vec3 green{0.45f, 0.60f, 0.20f};
    const ColorVision seen = vision(ColorDeficiency::Deutan, true);
    const ColorVision corrected = vision(ColorDeficiency::Deutan, false);
    const float before = distance(applyColorVision(seen, red), applyColorVision(seen, green));
    const float after = distance(applyColorVision(seen, applyColorVision(corrected, red)),
                                 applyColorVision(seen, applyColorVision(corrected, green)));
    CHECK(before < 0.25f * distance(red, green));
    CHECK(after > 2.0f * before);
    // Half as strong is between both
    const glm::vec3 half = applyColorVision(vision(ColorDeficiency::Deutan, true, 0.5f), red);
    CHECK(distance(half, red) < distance(applyColorVision(seen, red), red));
    CHECK(distance(half, red) > 0.01f);
}

TEST_CASE("ColorVision: without colours, and blue for a tritan") {
    const glm::vec3 grey = applyColorVision(vision(ColorDeficiency::Achromat, true), {0.9f, 0.2f, 0.4f});
    CHECK(distance(grey, glm::vec3(grey.x)) < 0.001f);
    const glm::vec3 blue{0.1f, 0.3f, 0.9f};
    CHECK(applyColorVision(vision(ColorDeficiency::Tritan, true), blue).b < 0.7f);
    CHECK(distance(applyColorVision(vision(ColorDeficiency::Protan, true), blue), blue) < 0.25f);
    CHECK(distance(applyColorVision(vision(ColorDeficiency::Achromat, false), blue), blue) <
          0.002f); // Can't be corrected
}

TEST_CASE("ColorVision: names") {
    REQUIRE(parseColorVision("deutan"));
    CHECK(parseColorVision("deutan")->deficiency == ColorDeficiency::Deutan);
    CHECK(parseColorVision("deutan")->simulate);
    REQUIRE(parseColorVision("tritanopia-correct"));
    CHECK(parseColorVision("tritanopia-correct")->deficiency == ColorDeficiency::Tritan);
    CHECK_FALSE(parseColorVision("tritanopia-correct")->simulate);
    CHECK_FALSE(parseColorVision("red"));
    CHECK_FALSE(parseColorVision(""));
    CHECK_FALSE(parseColorVision("-correct"));
}

TEST_CASE("contrastRatio: as in WCAG") {
    CHECK(contrastRatio(glm::vec3(1.0f), glm::vec3(0.0f)) == doctest::Approx(21.0f));
    CHECK(contrastRatio(glm::vec3(0.4f), glm::vec3(0.4f)) == doctest::Approx(1.0f));
    const glm::vec3 grey(119.0f / 255.0f); // #777 on white is known for falling just short of 4.5
    CHECK(contrastRatio(grey, glm::vec3(1.0f)) == doctest::Approx(4.48f).epsilon(0.002));
    CHECK(contrastRatio(glm::vec3(1.0f), grey) == contrastRatio(grey, glm::vec3(1.0f)));
}
