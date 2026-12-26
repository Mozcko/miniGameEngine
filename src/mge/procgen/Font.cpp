#include <mge/procgen/Font.h>

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace mge {

    namespace {
        constexpr int kBuiltinCell = 8;
        constexpr int kBuiltinColumns = 16;
        constexpr float kBuiltinLineHeight = 10.0f; // 8 px + 2 px line spacing

        // Latin-1 letters of the built-in font (#221): the base letter plus an accent drawn above it
        // (lowercase letters use rows 2–6, so accents go in rows 0–1; capitals move down a row and take a
        // 1-row accent)
        enum class Accent : std::uint8_t {
            Acute,
            Grave,
            Circumflex,
            Diaeresis,
            Tilde,
            Cedilla,
            Ring
        };
        struct Composite {
            char32_t codepoint;
            char base;
            Accent accent;
        };
        constexpr Composite kComposites[] = {
            {0xC0, 'A', Accent::Grave},      {0xC1, 'A', Accent::Acute},      {0xC2, 'A', Accent::Circumflex},
            {0xC3, 'A', Accent::Tilde},      {0xC4, 'A', Accent::Diaeresis},  {0xC5, 'A', Accent::Ring},
            {0xC7, 'C', Accent::Cedilla},    {0xC8, 'E', Accent::Grave},      {0xC9, 'E', Accent::Acute},
            {0xCA, 'E', Accent::Circumflex}, {0xCB, 'E', Accent::Diaeresis},  {0xCC, 'I', Accent::Grave},
            {0xCD, 'I', Accent::Acute},      {0xCE, 'I', Accent::Circumflex}, {0xCF, 'I', Accent::Diaeresis},
            {0xD1, 'N', Accent::Tilde},      {0xD2, 'O', Accent::Grave},      {0xD3, 'O', Accent::Acute},
            {0xD4, 'O', Accent::Circumflex}, {0xD5, 'O', Accent::Tilde},      {0xD6, 'O', Accent::Diaeresis},
            {0xD9, 'U', Accent::Grave},      {0xDA, 'U', Accent::Acute},      {0xDB, 'U', Accent::Circumflex},
            {0xDC, 'U', Accent::Diaeresis},  {0xDD, 'Y', Accent::Acute},      {0xE0, 'a', Accent::Grave},
            {0xE1, 'a', Accent::Acute},      {0xE2, 'a', Accent::Circumflex}, {0xE3, 'a', Accent::Tilde},
            {0xE4, 'a', Accent::Diaeresis},  {0xE5, 'a', Accent::Ring},       {0xE7, 'c', Accent::Cedilla},
            {0xE8, 'e', Accent::Grave},      {0xE9, 'e', Accent::Acute},      {0xEA, 'e', Accent::Circumflex},
            {0xEB, 'e', Accent::Diaeresis},  {0xEC, 'i', Accent::Grave},      {0xED, 'i', Accent::Acute},
            {0xEE, 'i', Accent::Circumflex}, {0xEF, 'i', Accent::Diaeresis},  {0xF1, 'n', Accent::Tilde},
            {0xF2, 'o', Accent::Grave},      {0xF3, 'o', Accent::Acute},      {0xF4, 'o', Accent::Circumflex},
            {0xF5, 'o', Accent::Tilde},      {0xF6, 'o', Accent::Diaeresis},  {0xF9, 'u', Accent::Grave},
            {0xFA, 'u', Accent::Acute},      {0xFB, 'u', Accent::Circumflex}, {0xFC, 'u', Accent::Diaeresis},
            {0xFD, 'y', Accent::Acute},      {0xFF, 'y', Accent::Diaeresis},
        };

        // Accent bits (bit 0 = leftmost pixel): two rows above lowercase letters, one row above capitals
        void accentRows(Accent accent, unsigned char rows[2], unsigned char& capital) {
            switch (accent) {
            case Accent::Acute: rows[0] = 0x18, rows[1] = 0x0C, capital = 0x18; break;      // ...## / ..##
            case Accent::Grave: rows[0] = 0x06, rows[1] = 0x0C, capital = 0x06; break;      // .##.. / ..##
            case Accent::Circumflex: rows[0] = 0x0C, rows[1] = 0x12, capital = 0x1E; break; // ..## / .#..#
            case Accent::Diaeresis: rows[0] = 0x36, rows[1] = 0x00, capital = 0x36; break;  // .##.## / gap
            case Accent::Tilde: rows[0] = 0x2C, rows[1] = 0x1A, capital = 0x3E; break;      // ..##.# / .#.##
            case Accent::Ring: rows[0] = 0x0C, rows[1] = 0x0C, capital = 0x0C; break;
            case Accent::Cedilla: rows[0] = 0x00, rows[1] = 0x00, capital = 0x00; break;
            }
        }

        // Glyph bits of an extra character, or false if the built-in font doesn't have it
        bool extraGlyphBits(char32_t codepoint, unsigned char out[8]) {
            if (codepoint == 0xA1 || codepoint == 0xBF) { // ¡ ¿: '!' and '?' upside down
                const unsigned char* src = builtinFontGlyphBits(codepoint == 0xA1 ? U'!' : U'?');
                for (int y = 0; y < 8; ++y) {
                    const unsigned char row = y >= 1 ? src[7 - y] : 0; // Rows 0–6 flipped into 1–7
                    unsigned char flipped = row;
                    if (codepoint == 0xBF) { // Also mirrored (columns 0–5)
                        flipped = 0;
                        for (int x = 0; x < 6; ++x)
                            if (row >> x & 1u) flipped = static_cast<unsigned char>(flipped | 1u << (5 - x));
                    }
                    out[y] = flipped;
                }
                return true;
            }
            for (const Composite& c : kComposites) {
                if (c.codepoint != codepoint) continue;
                const unsigned char* base = builtinFontGlyphBits(char32_t(c.base));
                unsigned char rows[2] = {0, 0}; // GCC 16 can't see accentRows' switch is exhaustive
                unsigned char capitalRow = 0;
                accentRows(c.accent, rows, capitalRow);
                const bool capital = c.base >= 'A' && c.base <= 'Z';
                for (int y = 0; y < 8; ++y) out[y] = 0;
                if (capital && c.accent == Accent::Cedilla) {
                    for (int y = 0; y < 7; ++y) out[y] = base[y];
                } else if (capital) {
                    // Accent in row 0, a gap, then the letter squeezed into rows 2–7: drop one repeated row
                    // (or the middle one) of its 7 rows
                    int drop = 3;
                    for (int y = 1; y < 6; ++y)
                        if (base[y] == base[y + 1]) {
                            drop = y;
                            break;
                        }
                    int dst = 2;
                    for (int y = 0; y < 7; ++y)
                        if (y != drop) out[dst++] = base[y];
                    out[0] = capitalRow;
                } else {
                    for (int y = 2; y < 8; ++y) out[y] = base[y]; // Rows 0–1 cleared (no dot on i)
                    out[0] = rows[0];
                    out[1] = rows[1];
                }
                if (c.accent == Accent::Cedilla) out[7] = 0x0C; // ..##.... under the letter
                return true;
            }
            return false;
        }

        constexpr char32_t kExtraCodepoints[] = {0xA1, 0xBF};
    }

    Font::Font(Image atlas, std::vector<Glyph> glyphs, float lineHeight, bool pixelFont,
               std::vector<std::pair<char32_t, Glyph>> extra)
        : m_atlas(std::move(atlas)), m_glyphs(std::move(glyphs)), m_extra(std::move(extra)),
          m_lineHeight(lineHeight), m_size(lineHeight), m_ascent(lineHeight * 0.8f), m_pixelFont(pixelFont) {
        std::sort(m_extra.begin(), m_extra.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
    }

    bool Font::hasGlyph(char32_t codepoint) const {
        if (codepoint >= kFirstChar && codepoint <= kLastChar) return !m_glyphs.empty();
        const auto it = std::lower_bound(m_extra.begin(), m_extra.end(), codepoint,
                                         [](const auto& e, char32_t c) { return e.first < c; });
        return it != m_extra.end() && it->first == codepoint;
    }

    void Font::setKerning(std::vector<KerningPair> pairs) {
        m_kerning = std::move(pairs);
        std::sort(m_kerning.begin(), m_kerning.end(), [](const KerningPair& a, const KerningPair& b) {
            return a.left != b.left ? a.left < b.left : a.right < b.right;
        });
    }

    float Font::kerning(char32_t left, char32_t right) const {
        const auto it = std::lower_bound(
            m_kerning.begin(), m_kerning.end(), std::make_pair(left, right),
            [](const KerningPair& pair, const std::pair<char32_t, char32_t>& key) {
                return pair.left != key.first ? pair.left < key.first : pair.right < key.second;
            });
        return it != m_kerning.end() && it->left == left && it->right == right ? it->advance : 0.0f;
    }

    Font Font::builtin() {
        std::vector<char32_t> extras(std::begin(kExtraCodepoints), std::end(kExtraCodepoints));
        for (const Composite& c : kComposites) extras.push_back(c.codepoint);
        const std::size_t cells = kGlyphCount + extras.size();
        const int rows = int((cells + kBuiltinColumns - 1) / kBuiltinColumns);
        Image atlas(kBuiltinColumns * kBuiltinCell, std::uint32_t(rows * kBuiltinCell));
        std::vector<Glyph> glyphs(kGlyphCount);
        for (std::size_t i = 0; i < kGlyphCount; i++) {
            const glm::ivec2 cell(int(i) % kBuiltinColumns * kBuiltinCell,
                                  int(i) / kBuiltinColumns * kBuiltinCell);
            const unsigned char* bits = builtinFontGlyphBits(kFirstChar + char32_t(i));
            bool empty = true;
            for (int y = 0; y < kBuiltinCell; y++)
                for (int x = 0; x < kBuiltinCell; x++)
                    if (bits[y] >> x & 1u) {
                        atlas.set(cell.x + x, cell.y + y, glm::vec4(1.0f));
                        empty = false;
                    }
            Glyph& g = glyphs[i];
            g.atlasPos = cell;
            g.size = empty ? glm::ivec2(0) : glm::ivec2(kBuiltinCell);
            g.advance = float(kBuiltinCell);
        }
        std::vector<std::pair<char32_t, Glyph>> extraGlyphs;
        for (std::size_t e = 0; e < extras.size(); ++e) {
            const std::size_t i = kGlyphCount + e;
            const glm::ivec2 cell(int(i) % kBuiltinColumns * kBuiltinCell,
                                  int(i) / kBuiltinColumns * kBuiltinCell);
            unsigned char bits[8];
            if (!extraGlyphBits(extras[e], bits)) continue;
            for (int y = 0; y < kBuiltinCell; y++)
                for (int x = 0; x < kBuiltinCell; x++)
                    if (bits[y] >> x & 1u) atlas.set(cell.x + x, cell.y + y, glm::vec4(1.0f));
            Glyph g;
            g.atlasPos = cell;
            g.size = glm::ivec2(kBuiltinCell);
            g.advance = float(kBuiltinCell);
            extraGlyphs.emplace_back(extras[e], g);
        }
        Font font(std::move(atlas), std::move(glyphs), kBuiltinLineHeight, /*pixelFont=*/true,
                  std::move(extraGlyphs));
        font.setSize(float(kBuiltinCell));
        font.setAscent(7.0f);
        return font;
    }

    const Glyph& Font::glyph(char32_t codepoint) const {
        static const Glyph kNone;
        if (m_glyphs.empty()) return kNone;
        if (codepoint < kFirstChar || codepoint > kLastChar) {
            const auto it = std::lower_bound(m_extra.begin(), m_extra.end(), codepoint,
                                             [](const auto& e, char32_t c) { return e.first < c; });
            if (it != m_extra.end() && it->first == codepoint) return it->second;
            codepoint = U'?';
        }
        return m_glyphs[codepoint - kFirstChar];
    }

    glm::vec2 Font::measure(std::string_view text, float scale) const {
        if (text.empty()) return glm::vec2(0.0f);
        float widest = 0.0f;
        float line = 0.0f;
        int lines = 1;
        char32_t last = 0;
        for (std::size_t i = 0; i < text.size();) {
            const char32_t c = nextCodepoint(text, i);
            if (c == U'\n') {
                widest = std::max(widest, line);
                line = 0.0f;
                lines++;
                last = 0;
                continue;
            }
            line += kerning(last, c) + glyph(c).advance;
            last = c;
        }
        widest = std::max(widest, line);
        return glm::vec2(widest, float(lines) * m_lineHeight) * scale;
    }

    char32_t nextCodepoint(std::string_view text, std::size_t& index) {
        constexpr char32_t kReplacement = 0xFFFD;
        const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
        const unsigned char lead = byte(index++);
        if (lead < 0x80) return lead;
        int extra = 0;
        char32_t cp = 0;
        if ((lead & 0xE0) == 0xC0) {
            extra = 1;
            cp = lead & 0x1Fu;
        } else if ((lead & 0xF0) == 0xE0) {
            extra = 2;
            cp = lead & 0x0Fu;
        } else if ((lead & 0xF8) == 0xF0) {
            extra = 3;
            cp = lead & 0x07u;
        } else {
            return kReplacement; // Stray or invalid continuation byte
        }
        for (int k = 0; k < extra; k++) {
            if (index >= text.size() || (byte(index) & 0xC0) != 0x80) return kReplacement;
            cp = (cp << 6) | (byte(index++) & 0x3Fu);
        }
        return cp;
    }
}
