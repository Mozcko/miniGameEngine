// mge texture compress / info (#385)
#include <doctest/doctest.h>

#include "TextureTools.h"

#include <mge/procgen/Ktx2.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>

using namespace mge;
using namespace mge::cli;

namespace {
    Image gradient(std::uint32_t w, std::uint32_t h) {
        Image image(w, h);
        for (std::uint32_t y = 0; y < h; ++y)
            for (std::uint32_t x = 0; x < w; ++x)
                image.set(int(x), int(y), glm::vec4(float(x) / float(w), float(y) / float(h), 0.5f, 1.0f));
        return image;
    }

    // Peak signal-to-noise ratio (dB) of RGBA8 data stored bottom-up against the top-down source
    double psnrFlipped(const Image& source, const std::vector<std::uint8_t>& bottomUp) {
        double sum = 0;
        const std::uint32_t w = source.width(), h = source.height();
        for (std::uint32_t y = 0; y < h; ++y)
            for (std::uint32_t x = 0; x < w * 4; ++x) {
                const double d =
                    double(source.pixels()[y * w * 4 + x]) - double(bottomUp[(h - 1 - y) * w * 4 + x]);
                sum += d * d;
            }
        const double mse = sum / double(w * h * 4);
        return mse == 0 ? 99.0 : 10.0 * std::log10(255.0 * 255.0 / mse);
    }

    // One folder per test case: CTest runs them in parallel
    std::filesystem::path tempDir(const char* name) {
        const std::filesystem::path dir = std::filesystem::temp_directory_path() / name;
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        return dir;
    }
}

TEST_CASE("texture: mip chain halves down to 1x1 and box-filters") {
    Image image(5, 2);
    image.set(0, 0, glm::vec4(1, 1, 1, 1));
    const std::vector<Image> chain = buildMipChain(image);
    REQUIRE(chain.size() == 3u);
    CHECK(chain[1].width() == 2u);
    CHECK(chain[1].height() == 1u);
    CHECK(chain[2].width() == 1u);
    CHECK(chain[1].pixels()[0] == 64); // (255 + 0 + 0 + 0 + 2) / 4
}

TEST_CASE("texture: every encoding writes a bottom-up KTX2 with all levels") {
    const Image image = gradient(37, 21);
    for (TextureEncoding encoding : {TextureEncoding::Bc7, TextureEncoding::Astc, TextureEncoding::Rgba}) {
        TextureCompressOptions options;
        options.encoding = encoding;
        options.fast = true;
        const std::optional<Ktx2Image> ktx2 = compressTexture(image, options);
        REQUIRE(ktx2);
        CHECK(ktx2->yUp);
        CHECK(ktx2->levels.size() == 6u); // 37x21 → 18x10 → 9x5 → 4x2 → 2x1 → 1x1
        CHECK(ktx2->levels.back().width == 1u);
        const std::vector<std::uint8_t> bytes = writeKtx2(*ktx2);
        const std::optional<Ktx2Image> parsed = parseKtx2(bytes.data(), bytes.size());
        REQUIRE(parsed);
        CHECK(parsed->levels[0].data == ktx2->levels[0].data);
    }
}

TEST_CASE("texture: encoded levels stay close to the source (PSNR)") {
    const Image image = gradient(32, 32);
    TextureCompressOptions options;
    options.mips = false;

    options.encoding = TextureEncoding::Rgba;
    CHECK(psnrFlipped(image, compressTexture(image, options)->levels[0].data) >= 99.0);

    options.encoding = TextureEncoding::Astc;
    const std::optional<Ktx2Image> astc = compressTexture(image, options);
    REQUIRE(astc);
    CHECK(astc->format == Ktx2Format::Astc4x4);
    const std::optional<std::vector<std::uint8_t>> decoded = decodeAstcLevel(*astc, 0);
    REQUIRE(decoded);
    CHECK(psnrFlipped(image, *decoded) > 40.0);

    options.encoding = TextureEncoding::Bc7;
    options.srgb = true;
    CHECK(compressTexture(image, options)->format == Ktx2Format::Bc7Srgb);
}

TEST_CASE("texture: mge texture compress and info on files") {
    const std::filesystem::path dir = tempDir("mge_texture_test_files");
    REQUIRE(writePng(gradient(20, 12), dir / "albedo.png"));
    const std::string in = (dir / "albedo.png").string();
    std::string out = (dir / "albedo_astc.ktx2").string();
    {
        char a0[] = "compress", a2[] = "--format", a3[] = "astc", a4[] = "--srgb", a5[] = "-o";
        char* argv[] = {a0, const_cast<char*>(in.c_str()), a2, a3, a4, a5, out.data()};
        CHECK(cmdTexture(7, argv) == 0);
    }
    std::vector<std::uint8_t> bytes;
    {
        std::ifstream file(out, std::ios::binary); // Closed before the folder is removed (Windows)
        bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
    const std::optional<Ktx2Image> parsed = parseKtx2(bytes.data(), bytes.size());
    REQUIRE(parsed);
    CHECK(parsed->format == Ktx2Format::Astc4x4Srgb);
    CHECK(parsed->levels.size() == 5u);
    {
        char a0[] = "compress", a2[] = "--no-mips";
        char* argv[] = {a0, const_cast<char*>(in.c_str()), a2};
        CHECK(cmdTexture(3, argv) == 0); // Default output: albedo.ktx2, BC7
        CHECK(std::filesystem::exists(dir / "albedo.ktx2"));
        std::string info = (dir / "albedo.ktx2").string();
        char b0[] = "info";
        char* infoArgv[] = {b0, info.data()};
        CHECK(cmdTexture(2, infoArgv) == 0);
    }
    {
        char a0[] = "compress", a2[] = "--format", a3[] = "etc2";
        char* argv[] = {a0, const_cast<char*>(in.c_str()), a2, a3};
        CHECK(cmdTexture(4, argv) == 1);
        char b0[] = "info";
        char* infoArgv[] = {b0, const_cast<char*>(in.c_str())}; // A PNG is not KTX2
        CHECK(cmdTexture(2, infoArgv) == 1);
    }
    std::filesystem::remove_all(dir);
}

TEST_CASE("texture: pack staging swaps selected PNGs for KTX2 under the same names") {
    const std::filesystem::path dir = tempDir("mge_texture_test_pack");
    const std::filesystem::path assets = dir / "assets";
    std::filesystem::create_directories(assets / "textures");
    std::filesystem::create_directories(assets / "ui");
    REQUIRE(writePng(gradient(8, 8), assets / "textures" / "wall.png"));
    REQUIRE(writePng(gradient(4, 4), assets / "ui" / "icon.png"));
    std::ofstream(assets / "notes.txt") << "hello";

    TextureCompressOptions options;
    options.fast = true;
    int compressed = 0;
    std::string error;
    REQUIRE_MESSAGE(
        stageCompressedTextures(assets, dir / "staging", options, {"textures/"}, &compressed, &error), error);
    CHECK(compressed == 1);
    auto bytesOf = [](const std::filesystem::path& p) {
        std::ifstream in(p, std::ios::binary);
        return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)),
                                         std::istreambuf_iterator<char>());
    };
    const std::vector<std::uint8_t> wall = bytesOf(dir / "staging" / "textures" / "wall.png");
    CHECK(isKtx2(wall.data(), wall.size()));
    const std::vector<std::uint8_t> icon = bytesOf(dir / "staging" / "ui" / "icon.png");
    CHECK_FALSE(isKtx2(icon.data(), icon.size())); // Outside the prefix: copied as is
    CHECK(icon == bytesOf(assets / "ui" / "icon.png"));
    CHECK(bytesOf(dir / "staging" / "notes.txt").size() == 5u);

    REQUIRE(stageCompressedTextures(assets, dir / "staging", options, {}, &compressed, &error));
    CHECK(compressed == 2);
    // The picture of a font (#533) has to stay a PNG
    std::ofstream(assets / "ui" / "icon.json") << R"({"atlas": {"distanceRange": 6}})";
    REQUIRE(stageCompressedTextures(assets, dir / "staging", options, {}, &compressed, &error));
    CHECK(compressed == 1);
    CHECK(bytesOf(dir / "staging" / "ui" / "icon.png") == icon);
    CHECK_FALSE(stageCompressedTextures(dir / "missing", dir / "staging", options, {}, &compressed, &error));
    std::filesystem::remove_all(dir);
}
