#include <doctest/doctest.h>
#include <mge/procgen/Deflate.h>
#include <mge/procgen/Image.h>
#include <mge/core/Random.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace mge;

namespace {
    // Fixtures written by Python's zlib (level 9, dynamic Huffman blocks) with every row filter in turn, the
    // image data split over two IDAT chunks
    const std::vector<std::uint8_t> kInterlacedRgb = {
        137, 80,  78,  71,  13,  10,  26,  10,  0,   0,   0,   13,  73,  72,  68,  82,  0,   0,   0,
        11,  0,   0,   0,   9,   8,   2,   0,   0,   1,   28,  1,   113, 236, 0,   0,   0,   107, 73,
        68,  65,  84,  120, 218, 125, 143, 173, 106, 67,  65,  16,  70,  207, 253, 129, 194, 136, 168,
        53,  3,   87,  212, 229, 18,  81,  154, 133, 66,  68,  160, 162, 16,  81,  8,   172, 136, 40,
        212, 149, 125, 128, 149, 81,  125, 130, 232, 213, 87,  68,  244, 1,   250, 0,   149, 107, 227,
        34,  99,  251, 14,  21,  221, 187, 161, 112, 85,  225, 131, 249, 96,  152, 115, 24,  128, 1,
        42,  82,  30,  95,  149, 131, 154, 116, 169, 241, 56,  31,  6,   127, 105, 122, 114, 231, 0,
        45,  126, 5,   97,  76,  159, 194, 62,  185, 148, 238, 91,  44,  61,  221, 140, 212, 189, 213,
        0,   0,   0,   108, 73,  68,  65,  84,  52,  16,  233, 227, 206, 197, 143, 125, 252, 25,  162,
        75,  241, 136, 129, 245, 31,  230, 51,  203, 140, 157, 77,  79,  106, 236, 12,  187, 192, 110,
        176, 111, 216, 247, 70,  124, 103, 244, 209, 232, 214, 232, 171, 209, 239, 118, 220, 179, 128,
        205, 213, 95,  161, 25,  121, 243, 79,  50,  145, 2,   237, 10,  119, 85,  208, 187, 66,  15,
        89,  128, 61,  52,  188, 32,  170, 162, 183, 162, 115, 209, 59,  209, 7,   209, 181, 232, 147,
        232, 179, 232, 73,  244, 60,  254, 6,   89,  220, 21,  247, 114, 146, 112, 45,  191, 86,  164,
        49,  136, 193, 192, 157, 221, 0,   0,   0,   0,   73,  69,  78,  68,  174, 66,  96,  130};
    const std::vector<std::uint8_t> kPalette4 = {
        137, 80, 78, 71,  13,  10,  26,  10, 0,   0,   0,   13,  73,  72, 68,  82,  0,   0,   0,  5,   0,
        0,   0,  2,  4,   3,   0,   0,   0,  98,  68,  11,  110, 0,   0,  0,   12,  80,  76,  84, 69,  10,
        20,  30, 40, 50,  60,  70,  80,  90, 200, 210, 220, 143, 225, 85, 158, 0,   0,   0,   2,  116, 82,
        78,  83, 0,  128, 155, 43,  78,  24, 0,   0,   0,   8,   73,  68, 65,  84,  120, 218, 99, 96,  84,
        102, 96, 20, 254, 14,  17,  173, 0,  0,   0,   8,   73,  68,  65, 84,  146, 123, 0,   0,  2,   55,
        1,   54, 48, 14,  245, 156, 0,   0,  0,   0,   73,  69,  78,  68, 174, 66,  96,  130};
    const std::vector<std::uint8_t> kGrey16 = {
        137, 80, 78,  71,  13,  10,  26,  10,  0,   0,   0, 13, 73, 72, 68, 82, 0,  0,  0,   3,   0,  0,   0,
        2,   16, 0,   0,   0,   0,   232, 143, 229, 133, 0, 0,  0,  11, 73, 68, 65, 84, 120, 218, 99, 96,  96,
        240, 83, 152, 227, 192, 200, 185, 124, 85,  55,  0, 0,  0,  11, 73, 68, 65, 84, 252, 194, 95, 193, 79,
        1,   0,  19,  29,  3,   20,  150, 231, 69,  162, 0, 0,  0,  0,  73, 69, 78, 68, 174, 66,  96, 130};
    const std::vector<std::uint8_t> kGreyAlpha = {
        137, 80, 78, 71,  13,  10, 26,  10,  0,   0,   0,   13,  73,  72,  68,  82,  0,   0,   0,  4,   0,
        0,   0,  4,  8,   4,   0,  0,   0,   3,   248, 86,  245, 0,   0,   0,   17,  73,  68,  65, 84,  120,
        218, 99, 96, 96,  176, 97, 168, 96,  216, 194, 192, 200, 16,  96,  195, 0,   255, 220, 39, 101, 0,
        0,   0,  17, 73,  68,  65, 84,  130, 76,  12,  1,   16,  200, 204, 176, 64,  78,  3,   4,  1,   89,
        222, 5,  37, 251, 181, 15, 21,  0,   0,   0,   0,   73,  69,  78,  68,  174, 66,  96,  130};

    std::vector<std::uint8_t> pattern(std::size_t size) {
        std::vector<std::uint8_t> data(size);
        for (std::size_t i = 0; i < size; i++)
            data[i] = static_cast<std::uint8_t>((i / 7) % 13 + (i % 251 == 0 ? 99 : 0));
        return data;
    }

    Image gradient(std::uint32_t w, std::uint32_t h) {
        Image image(w, h);
        for (std::uint32_t y = 0; y < h; y++)
            for (std::uint32_t x = 0; x < w; x++)
                image.set(int(x), int(y),
                          {float(x) / float(w), float(y) / float(h), float((x * y) % 7) / 7.0f, 1.0f});
        return image;
    }

    const std::uint8_t* pixel(const Image& image, std::uint32_t x, std::uint32_t y) {
        return image.data() + (std::size_t(y) * image.width() + x) * 4;
    }
}

TEST_CASE("deflate: compress/decompress round trip for empty, repetitive and random data") {
    Pcg32 rng(42);
    std::vector<std::uint8_t> random(70000);
    for (auto& b : random) b = static_cast<std::uint8_t>(rng.nextU32() & 0xFF);
    for (const std::vector<std::uint8_t>& data : {std::vector<std::uint8_t>{}, pattern(200000), random}) {
        const std::vector<std::uint8_t> packed = deflate::compress(data.data(), data.size());
        const auto unpacked = deflate::decompress(packed.data(), packed.size());
        REQUIRE(unpacked);
        CHECK(*unpacked == data);
        for (const bool compressed : {true, false}) {
            const std::vector<std::uint8_t> z = deflate::zlibCompress(data.data(), data.size(), compressed);
            const auto back = deflate::zlibDecompress(z.data(), z.size());
            REQUIRE(back);
            CHECK(*back == data);
        }
    }
    const std::vector<std::uint8_t> repetitive = pattern(200000);
    CHECK(deflate::compress(repetitive.data(), repetitive.size()).size() < repetitive.size() / 10);
}

TEST_CASE("deflate: corrupt streams and size limits are rejected") {
    const std::vector<std::uint8_t> data = pattern(5000);
    std::vector<std::uint8_t> z = deflate::zlibCompress(data.data(), data.size());
    CHECK_FALSE(deflate::zlibDecompress(z.data(), z.size(), 4999)); // Over the limit
    z[z.size() - 1] ^= 1;                                           // Adler-32
    CHECK_FALSE(deflate::zlibDecompress(z.data(), z.size()));
    z = deflate::zlibCompress(data.data(), data.size());
    CHECK_FALSE(deflate::zlibDecompress(z.data(), z.size() / 2)); // Truncated
    const std::uint8_t badHeader[] = {0x78, 0x02, 0, 0, 0, 0};
    CHECK_FALSE(deflate::zlibDecompress(badHeader, sizeof(badHeader)));
    const std::uint8_t reservedBlock[] = {0x07}; // Final block of type 3
    CHECK_FALSE(deflate::decompress(reservedBlock, 1));
}

TEST_CASE("PNG: encode/decode round trip, stored and compressed") {
    const Image image = gradient(97, 61);
    const std::vector<std::uint8_t> stored = encodePng(image, PngCompression::Stored);
    const std::vector<std::uint8_t> packed = encodePng(image, PngCompression::Deflate);
    CHECK(packed.size() < stored.size() / 2);
    for (const auto* bytes : {&stored, &packed}) {
        std::string error;
        const std::optional<Image> back = decodePng(bytes->data(), bytes->size(), &error);
        REQUIRE_MESSAGE(back, error);
        CHECK(back->width() == 97);
        CHECK(back->height() == 61);
        CHECK(back->pixels() == image.pixels());
    }
    const auto path = std::filesystem::temp_directory_path() / "mge_test_png_roundtrip.png";
    REQUIRE(writePng(image, path, PngCompression::Deflate));
    const std::optional<Image> fromFile = readPng(path);
    REQUIRE(fromFile);
    CHECK(fromFile->pixels() == image.pixels());
    std::filesystem::remove(path);
    std::string error;
    CHECK_FALSE(readPng(path, &error));
    CHECK(error == "cannot open file");
}

TEST_CASE("PNG: decodes files from other encoders (interlaced, palette, 16-bit, grey + alpha)") {
    std::string error;
    const std::optional<Image> rgb = decodePng(kInterlacedRgb.data(), kInterlacedRgb.size(), &error);
    REQUIRE_MESSAGE(rgb, error);
    REQUIRE(rgb->width() == 11);
    REQUIRE(rgb->height() == 9);
    bool rgbMatches = true;
    for (std::uint32_t y = 0; y < 9; y++)
        for (std::uint32_t x = 0; x < 11; x++) {
            const std::uint8_t* p = pixel(*rgb, x, y);
            rgbMatches =
                rgbMatches && p[0] == x * 20 && p[1] == y * 25 && p[2] == ((x * y * 7) & 255) && p[3] == 255;
        }
    CHECK(rgbMatches);

    const std::optional<Image> palette = decodePng(kPalette4.data(), kPalette4.size(), &error);
    REQUIRE_MESSAGE(palette, error);
    const std::uint8_t colors[4][4] = {
        {10, 20, 30, 0}, {40, 50, 60, 128}, {70, 80, 90, 255}, {200, 210, 220, 255}};
    bool paletteMatches = true;
    for (std::uint32_t y = 0; y < 2; y++)
        for (std::uint32_t x = 0; x < 5; x++)
            paletteMatches = paletteMatches && std::equal(colors[(x + y * 5) % 4],
                                                          colors[(x + y * 5) % 4] + 4, pixel(*palette, x, y));
    CHECK(paletteMatches);

    const std::optional<Image> grey = decodePng(kGrey16.data(), kGrey16.size(), &error);
    REQUIRE_MESSAGE(grey, error);
    CHECK(pixel(*grey, 2, 1)[0] == ((2 * 20000 + 1000) >> 8));
    CHECK(pixel(*grey, 2, 1)[3] == 255);

    const std::optional<Image> greyAlpha = decodePng(kGreyAlpha.data(), kGreyAlpha.size(), &error);
    REQUIRE_MESSAGE(greyAlpha, error);
    CHECK(pixel(*greyAlpha, 3, 2)[1] == 180);
    CHECK(pixel(*greyAlpha, 3, 2)[3] == 160);
}

TEST_CASE("PNG: malformed files are rejected with a reason") {
    std::string error;
    const std::uint8_t text[] = {'h', 'e', 'l', 'l', 'o', '!', '!', '!', '!'};
    CHECK_FALSE(decodePng(text, sizeof(text), &error));
    CHECK(error == "not a PNG file");
    std::vector<std::uint8_t> png = encodePng(gradient(8, 8), PngCompression::Deflate);
    png[20] ^= 0xFF; // Inside IHDR: CRC mismatch
    CHECK_FALSE(decodePng(png.data(), png.size(), &error));
    CHECK(error == "chunk CRC mismatch");
    png = encodePng(gradient(8, 8));
    png.resize(40);
    CHECK_FALSE(decodePng(png.data(), png.size(), &error));
}
