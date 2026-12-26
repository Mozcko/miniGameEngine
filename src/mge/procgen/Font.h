#pragma once

#include <mge/procgen/Image.h>

#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

namespace mge {

    // A single character inside a font atlas. All values are in font pixels (scale 1)
    struct Glyph {
        glm::ivec2 atlasPos{0}; // Top-left corner in the atlas (row 0 at top, like Image)
        glm::ivec2 size{0};     // 0 = nothing to draw (space)
        glm::vec2 offset{0.0f}; // From pen position (top-left of the line) to the glyph
        float advance = 0.0f;   // How far the pen advances
    };

    // Behind the letters (#533), in the pixels of the text and not of the font. For any font; those with
    // distances (loadFontAtlas) have round and even outlines and soft shadows
    struct TextEffects {
        float outline = 0.0f; // Width
        glm::vec4 outlineColor{0.0f, 0.0f, 0.0f, 1.0f};
        glm::vec2 shadow{0.0f}; // Where it falls
        float shadowSoftness = 0.0f;
        glm::vec4 shadowColor{0.0f, 0.0f, 0.0f, 0.6f};

        bool hasOutline() const { return outline > 0.0f && outlineColor.a > 0.0f; }
        // With softness and no offset it is a glow
        bool hasShadow() const {
            return (shadow != glm::vec2(0.0f) || shadowSoftness > 0.0f) && shadowColor.a > 0.0f;
        }
    };

    // Two characters that are closer together, or further apart, than others
    struct KerningPair {
        char32_t left = 0;
        char32_t right = 0;
        float advance = 0.0f; // Font pixels, added to that of the left one
    };

    // Font ready for text rendering (#41): an RGBA atlas (white + alpha) and metrics for each
    // ASCII character 32..126. Headless: built on the CPU, uploaded to the GPU by the 2D renderer.
    //   Font::builtin()        → embedded 8x8 font (no files, crisp at integer scales)
    //   loadTtfFont(...)       → TTF via stb_truetype (mge_graphics, optional), for one size
    //   loadFontAtlas(...)     → made by `mge font`, sharp at any size (FontAtlas.h, #533)
    // Text is decoded as UTF-8; characters not in the font are drawn as '?'.
    class Font {
    public:
        static constexpr char32_t kFirstChar = 32;
        static constexpr char32_t kLastChar = 126;
        static constexpr std::size_t kGlyphCount = kLastChar - kFirstChar + 1;

        Font() = default;
        // glyphs: one per character from kFirstChar to kLastChar. pixelFont: sample unfiltered.
        // extra: glyphs beyond ASCII (#221: accents, Cyrillic, …), any order
        Font(Image atlas, std::vector<Glyph> glyphs, float lineHeight, bool pixelFont,
             std::vector<std::pair<char32_t, Glyph>> extra = {});

        // Embedded 8x8 font: 16x6 glyph atlas (128x48 px), 10 px line height
        static Font builtin();

        bool valid() const { return !m_atlas.empty() && m_glyphs.size() == kGlyphCount; }
        const Image& atlas() const { return m_atlas; }
        bool isPixelFont() const { return m_pixelFont; }
        float lineHeight() const { return m_lineHeight; }
        // Of the text at scale 1, in pixels: for text of 18, draw it at the scale 18 / size()
        float size() const { return m_size; }
        void setSize(float size) { m_size = size; }
        // From the top of the line down to where the letters stand
        float ascent() const { return m_ascent; }
        void setAscent(float ascent) { m_ascent = ascent; }

        // Above 0 the atlas has distances to the edges of the glyphs instead of how much they cover (#533):
        // 0.5 at the edge, 0 and 1 this many font pixels apart. The median of r, g and b keeps the corners
        // sharp, alpha is the distance itself
        float distanceRange() const { return m_distanceRange; }
        void setDistanceRange(float range) { m_distanceRange = range; }

        void setKerning(std::vector<KerningPair> pairs);
        // What is added between the two; 0 for most
        float kerning(char32_t left, char32_t right) const;
        const std::vector<KerningPair>& kerningPairs() const { return m_kerning; }

        // Glyph for a character; falls back to '?' if missing
        const Glyph& glyph(char32_t codepoint) const;
        bool hasGlyph(char32_t codepoint) const;
        std::size_t extraGlyphCount() const { return m_extra.size(); }
        const std::vector<std::pair<char32_t, Glyph>>& extraGlyphs() const { return m_extra; }
        // Text size in pixels (widest line × line count) at the given scale
        glm::vec2 measure(std::string_view text, float scale = 1.0f) const;

    private:
        Image m_atlas;
        std::vector<Glyph> m_glyphs;
        std::vector<std::pair<char32_t, Glyph>> m_extra; // Sorted by codepoint
        std::vector<KerningPair> m_kerning;              // Sorted
        float m_lineHeight = 0.0f;
        float m_size = 1.0f;
        float m_ascent = 0.0f;
        float m_distanceRange = 0.0f;
        bool m_pixelFont = false;
    };

    // Reads one UTF-8 character from text starting at index and advances index. Invalid sequences → U+FFFD
    char32_t nextCodepoint(std::string_view text, std::size_t& index);

    // Glyph bits for the 8x8 font (8 rows top-to-bottom, bit 0 = leftmost pixel); nullptr outside
    // ASCII 32..126
    const unsigned char* builtinFontGlyphBits(char32_t codepoint);
}
