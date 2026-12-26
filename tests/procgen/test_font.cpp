#include <doctest/doctest.h>
#include <mge/procgen/Font.h>
#include <mge/procgen/FontAtlas.h>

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

TEST_CASE("Kerning moves letters of a pair, also when measured (#533)") {
    Font font = Font::builtin();
    CHECK(font.size() == doctest::Approx(8.0f));
    CHECK(font.kerning(U'A', U'V') == doctest::Approx(0.0f));
    font.setKerning({{U'V', U'A', -2.0f}, {U'A', U'V', -1.0f}});
    CHECK(font.kerning(U'A', U'V') == doctest::Approx(-1.0f));
    CHECK(font.kerning(U'V', U'A') == doctest::Approx(-2.0f));
    CHECK(font.kerning(U'A', U'A') == doctest::Approx(0.0f));
    CHECK(font.measure("AVA", 2.0f).x == doctest::Approx((3 * 8 - 3) * 2.0f));
    CHECK(font.measure("A\nV").x == doctest::Approx(8.0f)); // Not across lines
}

namespace {
    // Two glyphs in 32x16 pixels, as msdf-atlas-gen writes them
    std::string twoGlyphs(const std::string& type, const std::string& origin, const std::string& planeA,
                          const std::string& atlasA) {
        const bool down = origin == "top";
        return R"({"atlas":{"type":")" + type +
               R"(","distanceRange":4,"size":10,"width":32,"height":16,"yOrigin":")" + origin +
               R"("},"metrics":{"emSize":1,"lineHeight":1.5,"ascender":)" + (down ? "-1" : "1") +
               R"(,"descender":0},"glyphs":[
            {"unicode":32,"advance":0.3},
            {"unicode":63,"advance":0.5,"planeBounds":{"left":0,"bottom":0,"right":0.4,"top":0.8},
             "atlasBounds":{"left":20,"bottom":)" +
               (down ? "12" : "4") + R"(,"right":24,"top":)" + (down ? "4" : "12") + R"(}},
            {"unicode":65,"advance":0.6,"planeBounds":)" +
               planeA + R"(,"atlasBounds":)" + atlasA + R"(},
            {"unicode":241,"advance":0.7}],
            "kerning":[{"unicode1":65,"unicode2":63,"advance":-0.1}]})";
    }
}

TEST_CASE("Atlases of distances: glyphs, metrics and kerning (#533)") {
    // Bounds in the middle of pixels, as msdf-atlas-gen has them: whole pixels, moved by as much
    const std::string json =
        twoGlyphs("mtsdf", "bottom", R"({"left":-0.05,"bottom":-0.1,"right":0.55,"top":0.8})",
                  R"({"left":2.5,"bottom":3.5,"right":8.5,"top":12.5})");
    std::string error;
    const std::optional<Font> font = parseFontAtlas(json, Image(32, 16), &error);
    REQUIRE_MESSAGE(font.has_value(), error);
    CHECK(font->distanceRange() == doctest::Approx(4.0f));
    CHECK(font->size() == doctest::Approx(10.0f));
    CHECK(font->lineHeight() == doctest::Approx(15.0f));
    CHECK_FALSE(font->isPixelFont());
    const Glyph& a = font->glyph(U'A');
    CHECK(a.advance == doctest::Approx(6.0f));
    CHECK(a.atlasPos == glm::ivec2(2, 3)); // From the top
    CHECK(a.size == glm::ivec2(7, 10));
    CHECK(a.offset.x == doctest::Approx(-1.0f)); // -0.5, and half a pixel more
    CHECK(a.offset.y == doctest::Approx(1.5f));
    CHECK(font->hasGlyph(U'\u00F1'));
    CHECK(font->glyph(U'Z').atlasPos == font->glyph(U'?').atlasPos); // Not in the file
    CHECK(font->measure("A?").x == doctest::Approx(6.0f - 1.0f + 5.0f));

    // The same, counted from the top
    const std::string down =
        twoGlyphs("mtsdf", "top", R"({"left":-0.05,"bottom":0.1,"right":0.55,"top":-0.8})",
                  R"({"left":2.5,"bottom":12.5,"right":8.5,"top":3.5})");
    const std::optional<Font> other = parseFontAtlas(down, Image(32, 16), &error);
    REQUIRE_MESSAGE(other.has_value(), error);
    CHECK(other->glyph(U'A').atlasPos == a.atlasPos);
    CHECK(other->glyph(U'A').size == a.size);
    CHECK(other->glyph(U'A').offset.y == doctest::Approx(a.offset.y));
}

TEST_CASE("Atlases of distances are the same after writing and reading them (#533)") {
    Font font = Font::builtin();
    font.setDistanceRange(3.0f);
    font.setKerning({{U'A', U'V', -1.0f}});
    std::string error;
    const std::optional<Font> read = parseFontAtlas(writeFontAtlas(font), font.atlas(), &error);
    REQUIRE_MESSAGE(read.has_value(), error);
    CHECK(read->lineHeight() == doctest::Approx(font.lineHeight()));
    CHECK(read->extraGlyphCount() == font.extraGlyphCount());
    CHECK(read->kerning(U'A', U'V') == doctest::Approx(-1.0f));
    for (const char32_t c : {U'A', U'g', U'?', U' ', U'\u00F1'}) {
        CHECK(read->glyph(c).atlasPos == font.glyph(c).atlasPos);
        CHECK(read->glyph(c).size == font.glyph(c).size);
        CHECK(read->glyph(c).offset.x == doctest::Approx(font.glyph(c).offset.x));
        CHECK(read->glyph(c).offset.y == doctest::Approx(font.glyph(c).offset.y));
        CHECK(read->glyph(c).advance == doctest::Approx(font.glyph(c).advance));
    }
}

TEST_CASE("Atlases without the true distance get the median in alpha (#533)") {
    Image picture(32, 16);
    picture.set(5, 5, {0.2f, 0.6f, 0.8f, 1.0f});
    const std::string box = R"({"left":0,"bottom":0,"right":0.4,"top":0.8})";
    const std::string place = R"({"left":2,"bottom":4,"right":6,"top":12})";
    std::string error;
    const std::optional<Font> font = parseFontAtlas(twoGlyphs("msdf", "bottom", box, place), picture, &error);
    REQUIRE_MESSAGE(font.has_value(), error);
    CHECK(font->atlas().get(5, 5).a == doctest::Approx(0.6f));

    // What is wrong is told
    CHECK_FALSE(parseFontAtlas("{", picture, &error).has_value());
    CHECK_FALSE(error.empty());
    CHECK_FALSE(parseFontAtlas(twoGlyphs("softmask", "bottom", box, place), picture, &error).has_value());
    CHECK(error.find("atlas.type") != std::string::npos);
    CHECK_FALSE(parseFontAtlas(twoGlyphs("msdf", "bottom", box, place), Image(16, 16), &error).has_value());
    CHECK(error.find("atlas.width") != std::string::npos);
    const std::string outside = R"({"left":2,"bottom":4,"right":60,"top":12})";
    CHECK_FALSE(parseFontAtlas(twoGlyphs("msdf", "bottom", box, outside), picture, &error).has_value());
    CHECK(error.find("outside") != std::string::npos);
}
