#include <doctest/doctest.h>

#include <mge/procgen/ImageDiff.h>

using namespace mge;

TEST_CASE("Image diff: identical pixels produce a dim gray map") {
    const Image sample(2, 1, glm::vec4(1.0f));
    const ImageDiffResult result = diffImages(sample, sample);
    CHECK(result.sameSize);
    CHECK(result.passed);
    CHECK(result.differentPixels == 0);
    CHECK(result.differentFraction == 0.0f);
    CHECK(result.maxChannelDelta == 0);
    CHECK(result.meanAbsoluteError == 0.0);
    const glm::vec4 gray = result.diff.get(1, 0);
    CHECK(gray.r > 0.0f);
    CHECK(gray.r < 1.0f);
    CHECK(gray.r == gray.g);
    CHECK(gray.g == gray.b);
}

TEST_CASE("Image diff: changes count once per pixel and the map includes alpha changes") {
    const Image sample(2, 2, glm::vec4(1.0f));
    Image candidate = sample;
    candidate.set(1, 1, glm::vec4(1.0f, 1.0f, 1.0f, 0.0f));
    const ImageDiffResult result = diffImages(sample, candidate);
    CHECK_FALSE(result.passed);
    CHECK(result.differentPixels == 1);
    CHECK(result.differentFraction == doctest::Approx(0.25f));
    CHECK(result.maxChannelDelta == 255);
    CHECK(result.meanAbsoluteError == doctest::Approx(255.0 / 16));
    const glm::vec4 changed = result.diff.get(1, 1);
    CHECK(changed == glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
    CHECK(diffImages(sample, candidate, {2, 0.25f}).passed);
}

TEST_CASE("Image diff: per-channel tolerance is inclusive") {
    const Image sample(1, 1, glm::vec4(0.0f));
    const Image candidate(1, 1, glm::vec4(2.0f / 255.0f, 0.0f, 0.0f, 0.0f));
    const ImageDiffResult result = diffImages(sample, candidate);
    CHECK(result.passed);
    CHECK(result.differentPixels == 0);
    CHECK(result.maxChannelDelta == 2);
    CHECK_FALSE(diffImages(sample, candidate, {1, 0.0f}).passed);
}

TEST_CASE("Image diff: size mismatch fails and two empty images compare equal") {
    const ImageDiffResult result = diffImages(Image(2, 1), Image(1, 2));
    CHECK_FALSE(result.sameSize);
    CHECK_FALSE(result.passed);
    CHECK(result.diff.empty());
    CHECK(diffImages(Image(), Image()).passed);
}
