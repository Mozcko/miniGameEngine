// Bit packing and quantization helpers for network snapshots (#353)
#include <doctest/doctest.h>
#include <mge/core/Random.h>
#include <mge/net/BitStream.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <cstdint>
#include <vector>

using namespace mge::net;

namespace {

    // A random unit quaternion from four uniform components, normalized.
    glm::quat randomUnitQuat(mge::Pcg32& rng) {
        glm::quat q;
        float lengthSquared = 0.0f;
        do {
            q = glm::quat(rng.nextFloat01() * 2.0f - 1.0f, rng.nextFloat01() * 2.0f - 1.0f,
                          rng.nextFloat01() * 2.0f - 1.0f, rng.nextFloat01() * 2.0f - 1.0f);
            lengthSquared = glm::dot(q, q);
        } while (lengthSquared < 1e-6f);
        return q / std::sqrt(lengthSquared);
    }

} // namespace

TEST_CASE("bitstream: bit widths 1-32 round-trip") {
    for (int bits = 1; bits <= 32; ++bits) {
        const std::uint32_t max = bits == 32 ? 0xFFFFFFFFu : (1u << bits) - 1u;
        const std::uint32_t values[] = {0u, 1u, max, max / 2u + 1u, 0xAAAAAAAAu & max};
        for (const std::uint32_t value : values) {
            BitWriter writer;
            writer.writeBits(value, bits);
            BitReader reader(writer.bytes());
            CHECK(reader.readBits(bits) == value);
            CHECK_FALSE(reader.error());
        }
    }
}

TEST_CASE("bitstream: mixed widths and bools pack without gaps") {
    BitWriter writer;
    writer.writeBits(0x1Fu, 5);
    writer.writeBool(true);
    writer.writeBool(false);
    writer.writeBits(0xABCDEu, 20);
    writer.writeFloat(1.5f);
    writer.writeBits(0x7u, 3);

    BitReader reader(writer.bytes());
    CHECK(reader.readBits(5) == 0x1Fu);
    CHECK(reader.readBool());
    CHECK_FALSE(reader.readBool());
    CHECK(reader.readBits(20) == 0xABCDEu);
    CHECK(reader.readFloat() == doctest::Approx(1.5f));
    CHECK(reader.readBits(3) == 0x7u);
    CHECK_FALSE(reader.error());
    CHECK(reader.bitsRemaining() == 2); // 62 bits written, padded to 8 bytes
}

TEST_CASE("bitstream: quantization error stays within half a step") {
    constexpr float kMin = -100.0f;
    constexpr float kMax = 100.0f;
    for (int bits = 1; bits <= 16; ++bits) {
        const float step = (kMax - kMin) / static_cast<float>((1u << bits) - 1u);
        BitWriter writer;
        writer.writeQuantized(-100.0f, kMin, kMax, bits);
        writer.writeQuantized(0.0f, kMin, kMax, bits);
        writer.writeQuantized(100.0f, kMin, kMax, bits);
        writer.writeQuantized(37.42f, kMin, kMax, bits);
        writer.writeQuantized(-250.0f, kMin, kMax, bits); // Clamped to the range
        writer.writeQuantized(250.0f, kMin, kMax, bits);  // Clamped to the range
        BitReader reader(writer.bytes());
        CHECK(std::fabs(reader.readQuantized(kMin, kMax, bits) - kMin) <= step / 2.0f);
        CHECK(std::fabs(reader.readQuantized(kMin, kMax, bits) - 0.0f) <= step / 2.0f);
        CHECK(std::fabs(reader.readQuantized(kMin, kMax, bits) - kMax) <= step / 2.0f);
        CHECK(std::fabs(reader.readQuantized(kMin, kMax, bits) - 37.42f) <= step / 2.0f);
        CHECK(reader.readQuantized(kMin, kMax, bits) == doctest::Approx(kMin).epsilon(1e-6));
        CHECK(reader.readQuantized(kMin, kMax, bits) == doctest::Approx(kMax).epsilon(1e-6));
        CHECK_FALSE(reader.error());
    }
}

TEST_CASE("bitstream: quaternion round-trip for 10000 random unit quaternions") {
    mge::Pcg32 rng(1234);
    float worstDotGap = 0.0f;
    for (int i = 0; i < 10000; ++i) {
        const glm::quat original = randomUnitQuat(rng);
        BitWriter writer;
        writer.writeQuat(original);
        CHECK(writer.bytes().size() == 4); // 2 + 3 x 10 = 32 bits
        BitReader reader(writer.bytes());
        const glm::quat decoded = reader.readQuat();
        CHECK_FALSE(reader.error());
        // A quaternion and its negation are the same rotation, so use |dot|.
        // (The largest component is rebuilt from the unit-length constraint, so its
        // error can exceed half a quantization step; the dot product is the check
        // the issue specifies.)
        worstDotGap = std::max(worstDotGap, 1.0f - std::fabs(glm::dot(decoded, original)));
    }
    CHECK(worstDotGap < 1e-5f);
}

TEST_CASE("bitstream: truncated buffer sets the error flag and returns 0") {
    BitWriter writer;
    writer.writeBits(0x12345u, 20);
    writer.writeFloat(2.5f);
    writer.writeBool(true);
    const std::vector<std::uint8_t> full = writer.bytes();

    // One byte short: the float is cut off and the bool is gone.
    const std::vector<std::uint8_t> truncated(full.begin(), full.end() - 1);
    BitReader reader(truncated);
    CHECK(reader.readBits(20) == 0x12345u);
    CHECK_FALSE(reader.error());
    CHECK(reader.readFloat() == 0.0f);
    CHECK(reader.error());
    CHECK_FALSE(reader.readBool());
    CHECK(reader.error());

    // An empty buffer fails on the first read.
    BitReader emptyReader(std::vector<std::uint8_t>{});
    CHECK(emptyReader.readBits(8) == 0);
    CHECK(emptyReader.error());
}
