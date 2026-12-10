#include <doctest/doctest.h>
#include <mge/procgen/Font.h>

#include <string>

using namespace mge;

TEST_CASE("Built-in font builds a 128x80 atlas: printable ASCII plus Latin-1 letters") {
    const Font font = Font::builtin();
    REQUIRE(font.valid());
    CHECK(font.isPixelFont());
    CHECK(font.atlas().width() == 128);
    CHECK(font.atlas().height() == 80); // 95 ASCII + 55 Latin-1 glyphs, 16 per row
    CHECK(font.extraGlyphCount() == 55);
    CHECK(font.lineHeight() == doctest::Approx(10.0f));
    CHECK(font.glyph(U'A').advance == doctest::Approx(8.0f));
    CHECK(font.glyph(U' ').size == glm::ivec2(0)); // Nothing to draw, but it still advances
    CHECK(font.glyph(U' ').advance == doctest::Approx(8.0f));
}

TEST_CASE("Atlas pixels match the table bits (row 0 at top, bit 0 on the left)") {
    const Font font = Font::builtin();
    for (char32_t c : {U'A', U'g', U'~', U'0', U'@'}) {
        CAPTURE(static_cast<int>(c));
        const Glyph& g = font.glyph(c);
        const unsigned char* bits = builtinFontGlyphBits(c);
        REQUIRE(bits != nullptr);
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++) {
                const bool on = (bits[y] >> x & 1u) != 0;
                const glm::vec4 px = font.atlas().get(g.atlasPos.x + x, g.atlasPos.y + y);
                CHECK(px.a == doctest::Approx(on ? 1.0f : 0.0f));
            }
    }
    // Upright 'A': the apex (top row) is narrow and the crossbar is lower down
    const unsigned char* a = builtinFontGlyphBits(U'A');
    CHECK(a[0] == 0x0C);
    CHECK(a[4] == 0x3F);
}

TEST_CASE("Characters missing from the font are drawn as '?'") {
    const Font font = Font::builtin();
    const Glyph& question = font.glyph(U'?');
    CHECK(font.glyph(U'\t').atlasPos == question.atlasPos);
    CHECK(font.glyph(U'ł').atlasPos == question.atlasPos); // Latin Extended: not in the built-in font
    CHECK(font.glyph(0x1F600).atlasPos == question.atlasPos);
    CHECK(builtinFontGlyphBits(U'ñ') == nullptr); // ASCII table only
}

TEST_CASE("Built-in font: Latin-1 letters are the base letter with an accent (#221)") {
    const Font font = Font::builtin();
    for (char32_t c :
         {U'á', U'é', U'í', U'ó', U'ú', U'ñ', U'ü', U'Á', U'Ñ', U'Ü', U'ç', U'Ç', U'¡', U'¿', U'à', U'â'}) {
        CAPTURE(static_cast<int>(c));
        CHECK(font.hasGlyph(c));
        CHECK(font.glyph(c).size == glm::ivec2(8));
        CHECK(font.glyph(c).atlasPos != font.glyph(U'?').atlasPos);
    }
    auto row = [&](char32_t c, int y) {
        unsigned bits = 0;
        const Glyph& g = font.glyph(c);
        for (int x = 0; x < 8; ++x)
            if (font.atlas().get(g.atlasPos.x + x, g.atlasPos.y + y).a > 0.5f) bits |= 1u << x;
        return bits;
    };
    // é: 'e' rows 2–7 unchanged, an accent above
    const unsigned char* e = builtinFontGlyphBits(U'e');
    for (int y = 2; y < 8; ++y) CHECK(row(U'é', y) == e[y]);
    CHECK(row(U'é', 0) != 0);
    // í has no dot, just the accent; ¡ is '!' upside down
    const unsigned char* bang = builtinFontGlyphBits(U'!');
    for (int y = 1; y < 8; ++y) CHECK(row(U'¡', y) == bang[7 - y]);
    // Capitals: accent, an empty row, then the letter
    CHECK(row(U'É', 0) != 0);
    CHECK(row(U'É', 1) == 0);
    CHECK(font.measure("¡Qué día!").x == 9 * 8.0f);
}

TEST_CASE("measure: width of longest line times scale, height by line count") {
    const Font font = Font::builtin();
    CHECK(font.measure("") == glm::vec2(0.0f));
    CHECK(font.measure("FPS: 60") == glm::vec2(7 * 8, 10));
    CHECK(font.measure("FPS: 60", 2.0f) == glm::vec2(7 * 16, 20));
    CHECK(font.measure("ab\nabcd\nc") == glm::vec2(4 * 8, 30));
    CHECK(font.measure("año") == glm::vec2(3 * 8, 10)); // UTF-8: 'ñ' is one character ('?'), not two
}

TEST_CASE("nextCodepoint decodes UTF-8 and replaces invalid sequences") {
    const std::string text = "a\xC3\xB1\xE2\x82\xAC\xF0\x9F\x98\x80\xFF";
    std::size_t i = 0;
    CHECK(nextCodepoint(text, i) == U'a');
    CHECK(nextCodepoint(text, i) == 0xF1);    // ñ
    CHECK(nextCodepoint(text, i) == 0x20AC);  // €
    CHECK(nextCodepoint(text, i) == 0x1F600); // 😀
    CHECK(nextCodepoint(text, i) == 0xFFFD);  // Invalid byte
    CHECK(i == text.size());

    const std::string cut = "\xE2\x82"; // Truncated sequence
    i = 0;
    CHECK(nextCodepoint(cut, i) == 0xFFFD);
}

TEST_CASE("Built-in font is deterministic") {
    CHECK(Font::builtin().atlas().pixels() == Font::builtin().atlas().pixels());
}

TEST_CASE("An empty font is invalid and does not crash") {
    const Font font;
    CHECK_FALSE(font.valid());
    CHECK(font.glyph(U'A').advance == doctest::Approx(0.0f));
    CHECK(font.measure("abc") == glm::vec2(0.0f));
}
