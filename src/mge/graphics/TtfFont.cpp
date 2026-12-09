#include <mge/graphics/TtfFont.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>

#include <cmath>
#include <fstream>
#include <iterator>
#include <set>

// stb_truetype with static functions (like stb_image in Texture2D.cpp)
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb/stb_truetype.h>

namespace mge {

    namespace {
        constexpr int kMaxAtlasSize = 2048;
    }

    Font loadTtfFont(const std::vector<std::uint8_t>& ttfBytes, float pixelHeight,
                     const std::vector<GlyphRange>& extraRanges) {
        if (ttfBytes.empty() || !(pixelHeight > 0.0f)) {
            MGE_LOG_ERROR("Font", "Empty TTF or invalid size (", pixelHeight, " px)");
            return {};
        }
        stbtt_fontinfo info;
        const int offset = stbtt_GetFontOffsetForIndex(ttfBytes.data(), 0);
        if (offset < 0 || !stbtt_InitFont(&info, ttfBytes.data(), offset)) {
            MGE_LOG_ERROR("Font", "File is not a valid TrueType font");
            return {};
        }
        int ascent = 0, descent = 0, lineGap = 0;
        stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
        const float scale = stbtt_ScaleForPixelHeight(&info, pixelHeight);

        // ASCII first (always), then the extra codepoints the font actually has
        std::vector<int> codepoints;
        for (char32_t c = Font::kFirstChar; c <= Font::kLastChar; ++c) codepoints.push_back(int(c));
        std::set<int> extra;
        for (const GlyphRange& r : extraRanges)
            for (char32_t c = r.first; c <= r.last && c - r.first < 0x10000; ++c)
                if ((c < Font::kFirstChar || c > Font::kLastChar) && stbtt_FindGlyphIndex(&info, int(c)) != 0)
                    extra.insert(int(c));
        codepoints.insert(codepoints.end(), extra.begin(), extra.end());

        // Grow the atlas until every glyph fits
        std::vector<stbtt_packedchar> packed(codepoints.size());
        std::vector<unsigned char> coverage;
        int size = 128;
        for (;; size *= 2) {
            if (size > kMaxAtlasSize) {
                MGE_LOG_ERROR("Font", codepoints.size(), " glyphs at ", pixelHeight, " px do not fit in a ",
                              kMaxAtlasSize, " px atlas");
                return {};
            }
            coverage.assign(std::size_t(size) * std::size_t(size), 0);
            stbtt_pack_context context;
            if (!stbtt_PackBegin(&context, coverage.data(), size, size, 0, 1, nullptr)) continue;
            stbtt_PackSetOversampling(&context, 1, 1);
            stbtt_pack_range range{};
            range.font_size = pixelHeight;
            range.array_of_unicode_codepoints = codepoints.data();
            range.num_chars = int(codepoints.size());
            range.chardata_for_range = packed.data();
            const int ok = stbtt_PackFontRanges(&context, ttfBytes.data(), 0, &range, 1);
            stbtt_PackEnd(&context);
            if (ok) break;
        }

        // White with coverage in alpha: the caller applies the color when drawing
        Image atlas{std::uint32_t(size), std::uint32_t(size)};
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++) {
                const unsigned char a = coverage[std::size_t(y) * std::size_t(size) + std::size_t(x)];
                if (a) atlas.set(x, y, glm::vec4(1.0f, 1.0f, 1.0f, float(a) / 255.0f));
            }

        const float baseline = std::round(float(ascent) * scale);
        auto toGlyph = [baseline](const stbtt_packedchar& b) {
            Glyph g;
            g.atlasPos = glm::ivec2(b.x0, b.y0);
            g.size = glm::ivec2(int(b.x1) - int(b.x0), int(b.y1) - int(b.y0));
            g.offset = glm::vec2(b.xoff, baseline + b.yoff); // yoff is relative to the baseline
            g.advance = b.xadvance;
            return g;
        };
        std::vector<Glyph> glyphs(Font::kGlyphCount);
        for (std::size_t i = 0; i < Font::kGlyphCount; i++) glyphs[i] = toGlyph(packed[i]);
        std::vector<std::pair<char32_t, Glyph>> extraGlyphs;
        for (std::size_t i = Font::kGlyphCount; i < codepoints.size(); i++)
            extraGlyphs.emplace_back(char32_t(codepoints[i]), toGlyph(packed[i]));
        const float lineHeight = std::ceil(float(ascent - descent + lineGap) * scale);
        return Font(std::move(atlas), std::move(glyphs), lineHeight, /*pixelFont=*/false,
                    std::move(extraGlyphs));
    }

    Font loadTtfFontFile(const std::filesystem::path& path, float pixelHeight,
                         const std::vector<GlyphRange>& extraRanges) {
        const std::filesystem::path full = path.is_absolute() ? path : assetPath(path.generic_string());
        std::ifstream file(full, std::ios::binary);
        if (!file) {
            MGE_LOG_ERROR("Font", "Failed to open ", full.string());
            return {};
        }
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)),
                                              std::istreambuf_iterator<char>());
        Font font = loadTtfFont(bytes, pixelHeight, extraRanges);
        if (font.valid()) MGE_LOG_INFO("Font", "Font ", full.filename().string(), " (", pixelHeight, " px)");
        return font;
    }
}
