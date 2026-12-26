#include <mge/procgen/FontAtlas.h>

#include <mge/core/Assets.h>
#include <mge/core/Json.h>
#include <mge/core/Log.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace mge {

    namespace {
        std::optional<Font> fail(std::string* error, const char* message) {
            if (error) *error = message;
            return std::nullopt;
        }

        // Without the true distance in alpha, the median is the next best
        void medianToAlpha(Image& atlas) {
            for (int y = 0; y < int(atlas.height()); ++y)
                for (int x = 0; x < int(atlas.width()); ++x) {
                    glm::vec4 c = atlas.get(x, y);
                    c.a = std::max(std::min(c.r, c.g), std::min(std::max(c.r, c.g), c.b));
                    atlas.set(x, y, c);
                }
        }

        // No more digits than what matters
        double rounded(float value) {
            return std::round(double(value) * 1e5) / 1e5;
        }

        json::Value bounds(float left, float bottom, float right, float top) {
            return json::Value::Object{{"left", rounded(left)},
                                       {"bottom", rounded(bottom)},
                                       {"right", rounded(right)},
                                       {"top", rounded(top)}};
        }
    } // namespace

    std::optional<Font> parseFontAtlas(std::string_view text, Image atlas, std::string* error) {
        const json::ParseResult parsed = json::parse(text);
        if (!parsed) {
            if (error) *error = parsed.error;
            return std::nullopt;
        }
        const json::Value& root = *parsed.value;
        const json::Value& info = root["atlas"];
        const std::string type = info.string("type");
        if (type != "msdf" && type != "mtsdf" && type != "sdf")
            return fail(error, "atlas.type has to be msdf, mtsdf or sdf");
        const float size = float(info.number("size"));
        const float range = float(info.number("distanceRange"));
        if (!(size > 0.0f) || !(range > 0.0f))
            return fail(error, "atlas.size and atlas.distanceRange have to be above 0");
        if (info.integer("width") != int(atlas.width()) || info.integer("height") != int(atlas.height()))
            return fail(error, "The picture doesn't have the size that atlas.width and atlas.height tell");
        const bool bottomUp = info.string("yOrigin", "bottom") != "top";

        const json::Value& metrics = root["metrics"];
        const float ascender = float(metrics.number("ascender", 1.0)) * (bottomUp ? 1.0f : -1.0f);
        const float lineHeight = float(metrics.number("lineHeight", 1.2)) * size;
        const float baseline = std::round(ascender * size);

        std::vector<Glyph> glyphs(Font::kGlyphCount);
        std::vector<bool> found(Font::kGlyphCount, false);
        std::vector<std::pair<char32_t, Glyph>> extra;
        for (const json::Value& entry : root["glyphs"].asArray()) {
            if (!entry["unicode"].isNumber()) continue;
            Glyph glyph;
            glyph.advance = float(entry.number("advance")) * size;
            const json::Value& plane = entry["planeBounds"];
            const json::Value& place = entry["atlasBounds"];
            if (plane.isObject() && place.isObject()) {
                const float left = float(place.number("left"));
                const float right = float(place.number("right"));
                // From the top of the picture
                const float top = bottomUp ? float(atlas.height()) - float(place.number("top"))
                                           : float(place.number("top"));
                const float bottom = bottomUp ? float(atlas.height()) - float(place.number("bottom"))
                                              : float(place.number("bottom"));
                // Bounds may be in the middle of pixels: whole ones around them, moved by as much
                const glm::vec2 from = glm::floor(glm::vec2(left, top));
                const glm::vec2 to = glm::ceil(glm::vec2(right, bottom));
                if (from.x < 0.0f || from.y < 0.0f || to.x > float(atlas.width()) ||
                    to.y > float(atlas.height()) || to.x <= from.x || to.y <= from.y)
                    return fail(error, "A glyph is outside of the picture");
                glyph.atlasPos = glm::ivec2(from);
                glyph.size = glm::ivec2(to - from);
                const float planeTop = float(plane.number("top")) * size * (bottomUp ? 1.0f : -1.0f);
                glyph.offset = glm::vec2(float(plane.number("left")) * size, baseline - planeTop) + from -
                               glm::vec2(left, top);
            }
            const auto codepoint = static_cast<char32_t>(entry.integer("unicode"));
            if (codepoint >= Font::kFirstChar && codepoint <= Font::kLastChar) {
                glyphs[codepoint - Font::kFirstChar] = glyph;
                found[codepoint - Font::kFirstChar] = true;
            } else {
                extra.emplace_back(codepoint, glyph);
            }
        }
        if (!found[U'?' - Font::kFirstChar])
            return fail(error, "The font needs a '?', which stands for the characters that it doesn't have");
        for (std::size_t i = 0; i < glyphs.size(); ++i)
            if (!found[i]) glyphs[i] = glyphs[U'?' - Font::kFirstChar];

        std::vector<KerningPair> kerning;
        for (const json::Value& pair : root["kerning"].asArray())
            kerning.push_back({static_cast<char32_t>(pair.integer("unicode1")),
                               static_cast<char32_t>(pair.integer("unicode2")),
                               float(pair.number("advance")) * size});

        if (type == "msdf") medianToAlpha(atlas);
        Font font(std::move(atlas), std::move(glyphs), lineHeight, /*pixelFont=*/false, std::move(extra));
        font.setSize(size);
        font.setAscent(baseline);
        font.setDistanceRange(range);
        font.setKerning(std::move(kerning));
        return font;
    }

    std::string writeFontAtlas(const Font& font) {
        const float size = font.size();
        const float height = float(font.atlas().height());
        json::Value::Array glyphs;
        const auto add = [&](char32_t codepoint, const Glyph& glyph) {
            json::Value::Object entry{{"unicode", int(codepoint)},
                                      {"advance", rounded(glyph.advance / size)}};
            if (glyph.size.x > 0 && glyph.size.y > 0) {
                const glm::vec2 from(glyph.atlasPos);
                const glm::vec2 to(glyph.atlasPos + glyph.size);
                const glm::vec2 end = glyph.offset + glm::vec2(glyph.size);
                entry.emplace("atlasBounds", bounds(from.x, height - to.y, to.x, height - from.y));
                entry.emplace("planeBounds",
                              bounds(glyph.offset.x / size, font.ascent() / size - end.y / size, end.x / size,
                                     font.ascent() / size - glyph.offset.y / size));
            }
            glyphs.emplace_back(std::move(entry));
        };
        for (char32_t c = Font::kFirstChar; c <= Font::kLastChar; ++c) add(c, font.glyph(c));
        for (const auto& [codepoint, glyph] : font.extraGlyphs()) add(codepoint, glyph);
        json::Value::Array kerning;
        for (const KerningPair& pair : font.kerningPairs())
            kerning.emplace_back(json::Value::Object{{"unicode1", int(pair.left)},
                                                     {"unicode2", int(pair.right)},
                                                     {"advance", rounded(pair.advance / size)}});
        const json::Value root = json::Value::Object{
            {"atlas", json::Value::Object{{"type", "mtsdf"},
                                          {"distanceRange", rounded(font.distanceRange())},
                                          {"size", rounded(size)},
                                          {"width", int(font.atlas().width())},
                                          {"height", int(font.atlas().height())},
                                          {"yOrigin", "bottom"}}},
            {"metrics",
             json::Value::Object{{"emSize", 1},
                                 {"lineHeight", rounded(font.lineHeight() / size)},
                                 {"ascender", rounded(font.ascent() / size)},
                                 {"descender", rounded((font.ascent() - font.lineHeight()) / size)}}},
            {"glyphs", std::move(glyphs)},
            {"kerning", std::move(kerning)}};
        return json::write(root);
    }

    Font loadFontAtlas(const std::filesystem::path& path) {
        std::filesystem::path picture = path;
        picture.replace_extension(".png");
        const std::optional<std::vector<std::uint8_t>> text = readAssetFile(path);
        const std::optional<std::vector<std::uint8_t>> png = readAssetFile(picture);
        if (!text || !png) {
            MGE_LOG_ERROR("Font", "Failed to open ", (text ? picture : path).generic_string());
            return {};
        }
        std::string error;
        std::optional<Image> atlas = decodePng(png->data(), png->size(), &error);
        std::optional<Font> font;
        if (atlas)
            font = parseFontAtlas({reinterpret_cast<const char*>(text->data()), text->size()},
                                  std::move(*atlas), &error);
        if (!font) {
            MGE_LOG_ERROR("Font", path.generic_string(), ": ", error);
            return {};
        }
        return std::move(*font);
    }

} // namespace mge
