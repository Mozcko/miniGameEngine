#include <doctest/doctest.h>

#include <mge/procgen/Ktx2.h>

#include <algorithm>
#include <cstring>

using namespace mge;

namespace {
    Ktx2Image makeImage(Ktx2Format format, std::uint32_t width, std::uint32_t height, std::uint32_t levels) {
        Ktx2Image image;
        image.format = format;
        image.width = width;
        image.height = height;
        image.yUp = true;
        for (std::uint32_t i = 0; i < levels; ++i) {
            Ktx2Level level;
            level.width = std::max(1u, width >> i);
            level.height = std::max(1u, height >> i);
            level.data.resize(ktx2LevelSize(format, level.width, level.height));
            for (std::size_t b = 0; b < level.data.size(); ++b)
                level.data[b] = static_cast<std::uint8_t>(b * 7 + i * 31);
            image.levels.push_back(std::move(level));
        }
        return image;
    }

    // Offset of the level index entry for `level` (header 48 bytes + 32-byte index)
    std::size_t levelEntry(std::uint32_t level) {
        return 80 + std::size_t(level) * 24;
    }
}

TEST_CASE("ktx2: level sizes count whole 4x4 blocks for compressed formats") {
    CHECK(ktx2LevelSize(Ktx2Format::Rgba8, 3, 5) == 3u * 5u * 4u);
    CHECK(ktx2LevelSize(Ktx2Format::Bc7, 4, 4) == 16u);
    CHECK(ktx2LevelSize(Ktx2Format::Bc7, 5, 1) == 2u * 16u);
    CHECK(ktx2LevelSize(Ktx2Format::Astc4x4Srgb, 1, 1) == 16u);
    CHECK(ktx2Compressed(Ktx2Format::Astc4x4));
    CHECK_FALSE(ktx2Compressed(Ktx2Format::Rgba8Srgb));
    CHECK(ktx2Srgb(Ktx2Format::Bc7Srgb));
    CHECK_FALSE(ktx2Supported(Ktx2Format::Undefined));
    CHECK(std::string(ktx2FormatName(Ktx2Format::Bc7)) == "bc7");
}

TEST_CASE("ktx2: write then parse round-trips every format, mip chain and orientation") {
    for (Ktx2Format format : {Ktx2Format::Rgba8, Ktx2Format::Rgba8Srgb, Ktx2Format::Bc7, Ktx2Format::Bc7Srgb,
                              Ktx2Format::Astc4x4, Ktx2Format::Astc4x4Srgb}) {
        for (bool yUp : {true, false}) {
            CAPTURE(ktx2FormatName(format));
            Ktx2Image image = makeImage(format, 13, 6, 4);
            image.yUp = yUp;
            const std::vector<std::uint8_t> bytes = writeKtx2(image);
            REQUIRE(isKtx2(bytes.data(), bytes.size()));
            std::string error;
            const std::optional<Ktx2Image> parsed = parseKtx2(bytes.data(), bytes.size(), &error);
            REQUIRE_MESSAGE(parsed, error);
            CHECK(parsed->format == format);
            CHECK(parsed->width == 13u);
            CHECK(parsed->height == 6u);
            CHECK(parsed->yUp == yUp);
            REQUIRE(parsed->levels.size() == 4u);
            for (std::size_t i = 0; i < 4; ++i) {
                CHECK(parsed->levels[i].width == image.levels[i].width);
                CHECK(parsed->levels[i].height == image.levels[i].height);
                CHECK(parsed->levels[i].data == image.levels[i].data);
            }
        }
    }
}

TEST_CASE("ktx2: level data is stored smallest first and aligned") {
    const Ktx2Image image = makeImage(Ktx2Format::Bc7, 16, 16, 3);
    const std::vector<std::uint8_t> bytes = writeKtx2(image);
    std::uint64_t offsets[3] = {};
    for (std::uint32_t i = 0; i < 3; ++i) std::memcpy(&offsets[i], &bytes[levelEntry(i)], 8);
    CHECK(offsets[2] < offsets[1]);
    CHECK(offsets[1] < offsets[0]);
    for (std::uint64_t offset : offsets) CHECK(offset % 16 == 0);
}

TEST_CASE("ktx2: invalid files are refused with a reason") {
    const std::vector<std::uint8_t> good = writeKtx2(makeImage(Ktx2Format::Bc7, 8, 8, 2));
    std::string error;

    SUBCASE("bad identifier") {
        std::vector<std::uint8_t> bytes = good;
        bytes[1] = 'X';
        CHECK_FALSE(isKtx2(bytes.data(), bytes.size()));
        CHECK_FALSE(parseKtx2(bytes.data(), bytes.size(), &error));
        CHECK_FALSE(error.empty());
    }
    SUBCASE("truncated") {
        for (std::size_t size : {std::size_t(0), std::size_t(11), std::size_t(60), good.size() - 1}) {
            CAPTURE(size);
            error.clear();
            CHECK_FALSE(parseKtx2(good.data(), size, &error));
            CHECK_FALSE(error.empty());
        }
    }
    SUBCASE("supercompressed") {
        std::vector<std::uint8_t> bytes = good;
        bytes[44] = 1; // supercompressionScheme = BasisLZ
        CHECK_FALSE(parseKtx2(bytes.data(), bytes.size(), &error));
        CHECK(error.find("supercompressed") != std::string::npos);
    }
    SUBCASE("unsupported format") {
        std::vector<std::uint8_t> bytes = good;
        bytes[12] = 100; // VK_FORMAT_R32G32B32A32_SFLOAT
        CHECK_FALSE(parseKtx2(bytes.data(), bytes.size(), &error));
        CHECK_FALSE(error.empty());
    }
    SUBCASE("wrong level size") {
        std::vector<std::uint8_t> bytes = good;
        const std::uint64_t length = 15;
        std::memcpy(&bytes[levelEntry(0) + 8], &length, 8);
        CHECK_FALSE(parseKtx2(bytes.data(), bytes.size(), &error));
        CHECK_FALSE(error.empty());
    }
}
