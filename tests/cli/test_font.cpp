// mge font (#533)
#include <doctest/doctest.h>

#include "FontTools.h"

#include <mge/procgen/FontAtlas.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

using namespace mge;
using namespace mge::cli;

namespace {
    // A TrueType font with three glyphs, 1000 units per em: '?' (and what is missing) is nothing, 'A' a
    // square of 500 with a hole of 100, 'B' a triangle; and the pair AB in the table "kern"
    class TinyFont {
    public:
        std::vector<std::uint8_t> bytes;

        TinyFont() {
            table("cmap", [&](Out& o) {
                o.u16({0, 1, 3, 1, 0, 12});                                               // Windows, Unicode
                o.u16({4, 32, 0, 4, 4, 1, 0, 66, 0xFFFF, 0, 65, 0xFFFF, 65472, 1, 0, 0}); // 65 → 1, 66 → 2
            });
            table("glyf", [&](Out& o) { glyphs(o); });
            table("head", [&](Out& o) {
                o.u16({1, 0, 1, 0, 0, 0, 0x5F0F, 0x3CF5, 0, 1000, 0, 0, 0, 0,
                       0, 0, 0, 0, 0, 0, 500,    500,    0, 8,    2, 0, 0});
            });
            table("hhea",
                  [&](Out& o) { o.u16({1, 0, 800, 0xFF38, 100, 600, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3}); });
            table("hmtx", [&](Out& o) { o.u16({300, 0, 600, 0, 550, 0}); });
            table("kern", [&](Out& o) { o.u16({0, 1, 0, 20, 1, 1, 6, 0, 0, 1, 2, 0xFF9C}); });
            table("loca", [&](Out& o) { o.u16({0, 0, m_square, m_end}); });
            table("maxp", [&](Out& o) { o.u16({1, 0, 3, 8, 2, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0}); });

            Out header;
            header.u16({1, 0, std::uint16_t(m_tables.size()), 128, 3, 0});
            std::size_t offset = 12 + m_tables.size() * 16;
            for (const auto& [name, data] : m_tables) {
                for (const char c : name) header.data.push_back(std::uint8_t(c));
                header.u16({0, 0, 0, std::uint16_t(offset), 0, std::uint16_t(data.size())});
                offset += data.size();
            }
            bytes = header.data;
            for (const auto& [name, data] : m_tables) bytes.insert(bytes.end(), data.begin(), data.end());
        }

    private:
        struct Out {
            std::vector<std::uint8_t> data;
            void u16(const std::vector<int>& values) {
                for (const int value : values) {
                    data.push_back(std::uint8_t(value >> 8));
                    data.push_back(std::uint8_t(value));
                }
            }
        };
        std::vector<std::pair<std::string, std::vector<std::uint8_t>>> m_tables;
        int m_square = 0, m_end = 0; // Of the data of the glyphs, in pairs of bytes

        template <typename Fill> void table(const std::string& name, const Fill& fill) {
            Out out;
            fill(out);
            while (out.data.size() % 4 != 0) out.data.push_back(0);
            m_tables.emplace_back(name, std::move(out.data));
        }
        static void outline(Out& o, const std::vector<int>& ends,
                            const std::vector<std::pair<int, int>>& points) {
            o.u16({int(ends.size()), 0, 0, 500, 500});
            o.u16(ends);
            o.u16({0});
            for (std::size_t i = 0; i < points.size(); ++i) o.data.push_back(1); // On the line, 16 bits
            int last = 0;
            for (const auto& [x, y] : points) {
                o.u16({x - last});
                last = x;
            }
            last = 0;
            for (const auto& [x, y] : points) {
                o.u16({y - last});
                last = y;
            }
            while (o.data.size() % 2 != 0) o.data.push_back(0);
        }
        void glyphs(Out& o) {
            outline(o, {3, 7},
                    {{0, 0}, {0, 500}, {500, 500}, {500, 0}, {200, 200}, {300, 200}, {300, 300}, {200, 300}});
            m_square = int(o.data.size() / 2);
            outline(o, {2}, {{0, 0}, {250, 500}, {500, 0}});
            m_end = int(o.data.size() / 2);
        }
    };

    float median(const glm::vec4& c) {
        return std::max(std::min(c.r, c.g), std::min(std::max(c.r, c.g), c.b));
    }
}

TEST_CASE("Character sets have names (#533)") {
    std::vector<char32_t> characters;
    CHECK(addCharacterSet("latin1", characters));
    CHECK(characters.size() == 96);
    CHECK(addCharacterSet("cyrillic", characters));
    CHECK_FALSE(addCharacterSet("klingon", characters));
}

TEST_CASE("mge font measures the distance to the edges of the glyphs (#533)") {
    FontAtlasOptions options;
    options.size = 40.0f;
    options.range = 8.0f;
    std::string error;
    const std::optional<Font> font = makeFontAtlas(TinyFont().bytes, options, &error);
    REQUIRE_MESSAGE(font.has_value(), error);
    CHECK(font->size() == doctest::Approx(40.0f));
    CHECK(font->distanceRange() == doctest::Approx(8.0f));
    CHECK(font->lineHeight() == doctest::Approx(44.0f)); // 800 + 200 + 100 of 1000
    const Glyph& a = font->glyph(U'A');
    CHECK(a.advance == doctest::Approx(24.0f));
    CHECK(a.size == glm::ivec2(28)); // 20, and half of the range around it
    CHECK(a.offset == glm::vec2(-4.0f, 32.0f - 20.0f - 4.0f));
    CHECK(font->kerning(U'A', U'B') == doctest::Approx(-4.0f));
    CHECK(font->kerning(U'B', U'A') == doctest::Approx(0.0f));

    // Of the centers of pixels; from the left edge of the square in, where it is the nearest edge
    const auto at = [&](int x, int y) { return font->atlas().get(a.atlasPos.x + x, a.atlasPos.y + y); };
    for (int x = 0; x < 8; ++x) {
        CAPTURE(x);
        const float expected = 0.5f + (float(x) + 0.5f - 4.0f) / 8.0f;
        CHECK(median(at(x, 14)) == doctest::Approx(expected).epsilon(0.02));
        CHECK(at(x, 14).a == doctest::Approx(expected).epsilon(0.02));
    }
    CHECK(median(at(14, 14)) < 0.5f); // The hole
    // Outside of a corner the three together stay square, and the true distance is round
    CHECK(median(at(2, 2)) == doctest::Approx(0.5f - 1.5f / 8.0f).epsilon(0.03));
    CHECK(at(2, 2).a == doctest::Approx(0.5f - 1.5f * std::sqrt(2.0f) / 8.0f).epsilon(0.03));

    // The files
    const Font read = *parseFontAtlas(writeFontAtlas(*font), font->atlas(), &error);
    CHECK(read.glyph(U'A').atlasPos == a.atlasPos);
    CHECK(read.glyph(U'A').offset == a.offset);
}

TEST_CASE("mge font tells what is wrong (#533)") {
    std::string error;
    CHECK_FALSE(makeFontAtlas({}, {}, &error).has_value());
    CHECK_FALSE(makeFontAtlas(std::vector<std::uint8_t>(64, 0xAB), {}, &error).has_value());
    CHECK(error.find("not a TrueType") != std::string::npos);
    std::string missing = "/no/such/font.ttf";
    char* missingFont[] = {missing.data()};
    CHECK(cmdFont(1, missingFont) == 1);
    CHECK(cmdFont(0, nullptr) == 1);
}

TEST_CASE("mge font writes the .json and the .png that games load (#533)") {
    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "mge_font_test";
    std::filesystem::create_directories(directory);
    const std::filesystem::path source = directory / "tiny.ttf";
    const std::vector<std::uint8_t> bytes = TinyFont().bytes;
    std::ofstream(source, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    std::string input = source.string(), option = "--size", size = "24";
    char* arguments[] = {input.data(), option.data(), size.data()};
    REQUIRE(cmdFont(3, arguments) == 0);
    const Font font = loadFontAtlas(directory / "tiny.json");
    CHECK(font.valid());
    CHECK(font.size() == doctest::Approx(24.0f));
    CHECK(font.glyph(U'B').size.x > 0);
    std::filesystem::remove_all(directory);
}
