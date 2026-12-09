#pragma once

#include <mge/procgen/Font.h>

#include <cstdint>
#include <filesystem>
#include <vector>

namespace mge {

    // Optional TTF fonts (#41), baked with stb_truetype into an atlas (no SDL_ttf). The default font
    // remains Font::builtin(), which requires no files.
    // pixelHeight: line height in pixels. On failure, an error is logged and the returned font is invalid.
    // Inclusive codepoint range baked in addition to ASCII (#221), e.g. kLatin1Supplement for "ñ, é, ü"
    struct GlyphRange {
        char32_t first = 0;
        char32_t last = 0;
    };
    inline constexpr GlyphRange kLatin1Supplement{0xA0, 0xFF};
    inline constexpr GlyphRange kLatinExtendedA{0x100, 0x17F};
    inline constexpr GlyphRange kCyrillic{0x400, 0x4FF};
    inline constexpr GlyphRange kGreek{0x370, 0x3FF};
    inline constexpr GlyphRange kGeneralPunctuation{0x2000, 0x206F}; // Dashes, curly quotes, ellipsis

    // Codepoints the font doesn't contain are skipped (they draw as '?').
    Font loadTtfFont(const std::vector<std::uint8_t>& ttfBytes, float pixelHeight,
                     const std::vector<GlyphRange>& extraRanges = {});
    // relative path -> resolved via mge::assetPath (assets/)
    Font loadTtfFontFile(const std::filesystem::path& path, float pixelHeight,
                         const std::vector<GlyphRange>& extraRanges = {});
}
