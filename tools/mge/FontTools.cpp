#include "FontTools.h"

#include <mge/procgen/FontAtlas.h>
#include <mge/procgen/Image.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <utility>

#include <msdfgen.h>

#include <core/ShapeDistanceFinder.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <stb_truetype.h>

namespace mge::cli {

    namespace {
        // One glyph while the atlas is made
        struct Shape {
            char32_t codepoint = 0;
            msdfgen::Shape outline; // Pixels, y up from the baseline
            Glyph glyph;
        };

        void printHelp() {
            std::cout << "Usage: mge font <font.ttf|font.otf> [options]\n\n"
                         "Makes a font that is sharp at any size: <name>.json and <name>.png, for\n"
                         "loadFontAtlas(\"fonts/<name>.json\"). ASCII is always in it.\n\n"
                         "Options:\n"
                         "  -o, --output <file.json>  Default: next to the font\n"
                         "  --chars <set>[,<set>]     latin1, latin-ext, greek, cyrillic, vietnamese, "
                         "punctuation,\n"
                         "                            none (default: latin1,punctuation)\n"
                         "  --text <file>             Every character of a UTF-8 file, such as the game's\n"
                         "                            translations (repeatable)\n"
                         "  --size <pixels>           Of an em in the atlas (default: 40)\n"
                         "  --range <pixels>          How far the distances reach (default: 6): outlines and "
                         "shadows\n"
                         "                            can be range / 2 - 1 wide, in pixels of the atlas\n";
        }

        void addRange(char32_t first, char32_t last, std::vector<char32_t>& characters) {
            for (char32_t c = first; c <= last; ++c) characters.push_back(c);
        }

        msdfgen::Shape readOutline(const stbtt_fontinfo& info, int glyph, double scale) {
            msdfgen::Shape shape;
            stbtt_vertex* vertices = nullptr;
            const int count = stbtt_GetGlyphShape(&info, glyph, &vertices);
            msdfgen::Contour* contour = nullptr;
            msdfgen::Point2 from;
            for (int i = 0; i < count; ++i) {
                const stbtt_vertex& v = vertices[i];
                const msdfgen::Point2 to(v.x * scale, v.y * scale);
                const msdfgen::Point2 control(v.cx * scale, v.cy * scale);
                const msdfgen::Point2 control2(v.cx1 * scale, v.cy1 * scale);
                if (v.type == STBTT_vmove) {
                    contour = &shape.addContour();
                } else if (contour) {
                    if (v.type == STBTT_vline) {
                        if (to != from) contour->addEdge(msdfgen::EdgeHolder(from, to));
                    } else if (v.type == STBTT_vcurve) {
                        contour->addEdge(msdfgen::EdgeHolder(from, control, to));
                    } else if (v.type == STBTT_vcubic) {
                        contour->addEdge(msdfgen::EdgeHolder(from, control, control2, to));
                    }
                }
                from = to;
            }
            stbtt_FreeShape(&info, vertices);
            shape.contours.erase(std::remove_if(shape.contours.begin(), shape.contours.end(),
                                                [](const msdfgen::Contour& c) { return c.edges.empty(); }),
                                 shape.contours.end());
            shape.normalize();
            return shape;
        }

        // TrueType and PostScript outlines turn in opposite directions
        void fixDirection(msdfgen::Shape& shape, const msdfgen::Shape::Bounds& box) {
            const msdfgen::Point2 outside(box.l - (box.r - box.l) - 1.0, box.b - (box.t - box.b) - 1.0);
            if (msdfgen::SimpleTrueShapeDistanceFinder::oneShotDistance(shape, outside) > 0.0)
                for (msdfgen::Contour& contour : shape.contours) contour.reverse();
        }

        // Rows of glyphs, the tallest first. The height they need
        int place(std::vector<Shape*>& shapes, int width) {
            int x = 0, y = 0, row = 0;
            for (Shape* shape : shapes) {
                const glm::ivec2 size = shape->glyph.size + 1; // One free pixel in between
                if (x + size.x > width) {
                    x = 0;
                    y += row;
                    row = 0;
                }
                shape->glyph.atlasPos = {x, y};
                x += size.x;
                row = std::max(row, size.y);
            }
            return y + row;
        }

        void draw(const Shape& shape, float range, Image& atlas) {
            const Glyph& glyph = shape.glyph;
            msdfgen::Bitmap<float, 4> bitmap(glyph.size.x, glyph.size.y);
            // Of the lower left corner of the picture of the glyph, from the baseline
            const msdfgen::Vector2 corner(double(glyph.offset.x),
                                          double(-glyph.offset.y - float(glyph.size.y)));
            const msdfgen::SDFTransformation transformation(
                msdfgen::Projection(msdfgen::Vector2(1.0, 1.0), msdfgen::Vector2(-corner.x, -corner.y)),
                msdfgen::DistanceMapping(msdfgen::Range(double(range))));
            msdfgen::generateMTSDF(bitmap, shape.outline, transformation);
            for (int y = 0; y < glyph.size.y; ++y)
                for (int x = 0; x < glyph.size.x; ++x) {
                    const float* c = bitmap(x, glyph.size.y - 1 - y);
                    atlas.set(glyph.atlasPos.x + x, glyph.atlasPos.y + y, {c[0], c[1], c[2], c[3]});
                }
        }

        // Of the feature "kern" of the table GPOS, which stb_truetype reads only in part: without extensions
        // (lookups of type 9), and fonts with much kerning use them
        class PairAdjustments {
        public:
            PairAdjustments(const std::vector<std::uint8_t>& font, std::size_t table) : m_data(font) {
                const std::size_t features = table + u16(table + 6);
                std::vector<int> lookups;
                for (int i = 0; i < u16(features); ++i) {
                    const std::size_t record = features + 2 + std::size_t(i) * 6;
                    if (u32(record) != 0x6B65726Eu) continue; // "kern"
                    const std::size_t feature = features + u16(record + 4);
                    for (int j = 0; j < u16(feature + 2); ++j)
                        lookups.push_back(u16(feature + 4 + std::size_t(j) * 2));
                }
                std::sort(lookups.begin(), lookups.end());
                lookups.erase(std::unique(lookups.begin(), lookups.end()), lookups.end());
                const std::size_t list = table + u16(table + 8);
                for (const int index : lookups) {
                    const std::size_t lookup = list + u16(list + 2 + std::size_t(index) * 2);
                    std::vector<std::size_t> subtables;
                    for (int i = 0; i < u16(lookup + 4); ++i) {
                        std::size_t subtable = lookup + u16(lookup + 6 + std::size_t(i) * 2);
                        int type = u16(lookup);
                        if (type == 9) {
                            type = u16(subtable + 2);
                            subtable += u32(subtable + 4);
                        }
                        if (type == 2) subtables.push_back(subtable);
                    }
                    if (!subtables.empty()) m_lookups.push_back(std::move(subtables));
                }
            }

            bool empty() const { return m_lookups.empty(); }

            int advance(int left, int right) const {
                int sum = 0;
                for (const std::vector<std::size_t>& subtables : m_lookups)
                    for (const std::size_t subtable : subtables)
                        if (const std::optional<int> value = pair(subtable, left, right)) {
                            sum += *value; // The first subtable that knows the pair decides
                            break;
                        }
                return sum;
            }

        private:
            int u16(std::size_t at) const {
                return at + 2 <= m_data.size() ? m_data[at] << 8 | m_data[at + 1] : 0;
            }
            std::uint32_t u32(std::size_t at) const {
                return std::uint32_t(u16(at)) << 16 | std::uint32_t(u16(at + 2));
            }
            static int valueSize(int format) {
                int size = 0;
                for (int bits = format; bits != 0; bits &= bits - 1) size += 2;
                return size;
            }
            // Only how far the next letter is matters here
            int value(std::size_t at, int format) const {
                return (format & 4) ? int(std::int16_t(u16(at + std::size_t(valueSize(format & 3))))) : 0;
            }
            // Ranges {first, last, number} of the tables below: the one with the glyph, or the end
            std::optional<std::size_t> range(std::size_t ranges, int count, int glyph) const {
                int low = 0, high = count;
                while (low < high) {
                    const int middle = (low + high) / 2;
                    if (u16(ranges + std::size_t(middle) * 6 + 2) < glyph)
                        low = middle + 1;
                    else
                        high = middle;
                }
                const std::size_t at = ranges + std::size_t(low) * 6;
                if (low == count || u16(at) > glyph) return std::nullopt;
                return at;
            }
            std::optional<int> coverage(std::size_t table, int glyph) const {
                const int count = u16(table + 2);
                if (u16(table) == 1) {
                    for (int i = 0; i < count; ++i)
                        if (u16(table + 4 + std::size_t(i) * 2) == glyph) return i;
                    return std::nullopt;
                }
                const std::optional<std::size_t> at = range(table + 4, count, glyph);
                if (!at) return std::nullopt;
                return u16(*at + 4) + glyph - u16(*at);
            }
            int classOf(std::size_t table, int glyph) const {
                if (u16(table) == 1) {
                    const int index = glyph - u16(table + 2);
                    return index >= 0 && index < u16(table + 4) ? u16(table + 6 + std::size_t(index) * 2) : 0;
                }
                const std::optional<std::size_t> at = range(table + 4, u16(table + 2), glyph);
                return at ? u16(*at + 4) : 0;
            }
            std::optional<int> pair(std::size_t table, int left, int right) const {
                const std::optional<int> covered = coverage(table + std::size_t(u16(table + 2)), left);
                if (!covered) return std::nullopt;
                const int first = u16(table + 4);
                const int size = valueSize(first) + valueSize(u16(table + 6));
                if (u16(table) == 1) { // Pair by pair
                    const std::size_t set = table + std::size_t(u16(table + 10 + std::size_t(*covered) * 2));
                    for (int i = 0; i < u16(set); ++i) {
                        const std::size_t at = set + 2 + std::size_t(i) * std::size_t(size + 2);
                        if (u16(at) == right) return value(at + 2, first);
                    }
                    return std::nullopt;
                }
                const int row = classOf(table + std::size_t(u16(table + 8)), left);
                const int column = classOf(table + std::size_t(u16(table + 10)), right);
                const std::size_t index =
                    std::size_t(row) * std::size_t(u16(table + 14)) + std::size_t(column);
                return value(table + 16 + index * std::size_t(size), first);
            }

            const std::vector<std::uint8_t>& m_data;
            std::vector<std::vector<std::size_t>> m_lookups; // Subtables
        };

        std::optional<std::vector<std::uint8_t>> readBytes(const std::filesystem::path& path) {
            std::ifstream file(path, std::ios::binary);
            if (!file) return std::nullopt;
            return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(file), {});
        }

        bool readNumber(const char* text, float least, float most, float& value) {
            char* end = nullptr;
            value = std::strtof(text, &end);
            return end != text && *end == '\0' && value >= least && value <= most;
        }

        bool addCharacterSets(std::string_view names, std::vector<char32_t>& characters) {
            while (!names.empty()) {
                const std::size_t comma = names.find(',');
                const std::string_view name = names.substr(0, comma);
                if (name != "none" && !addCharacterSet(name, characters)) {
                    std::cerr << "Error: unknown characters '" << name
                              << "' (latin1, latin-ext, greek, cyrillic, vietnamese, punctuation, none).\n";
                    return false;
                }
                names = comma == std::string_view::npos ? std::string_view{} : names.substr(comma + 1);
            }
            return true;
        }
    } // namespace

    bool addCharacterSet(std::string_view name, std::vector<char32_t>& characters) {
        if (name == "latin1") {
            addRange(0xA0, 0xFF, characters);
        } else if (name == "latin-ext") {
            addRange(0x100, 0x17F, characters);
            addRange(0x218, 0x21B, characters);
        } else if (name == "greek") {
            addRange(0x370, 0x3FF, characters);
        } else if (name == "cyrillic") {
            addRange(0x400, 0x45F, characters);
            addRange(0x490, 0x491, characters);
        } else if (name == "vietnamese") {
            addRange(0x1A0, 0x1B0, characters);
            addRange(0x1EA0, 0x1EF9, characters);
        } else if (name == "punctuation") {
            // Dashes, quotes, bullet, ellipsis, euro, arrows
            for (const char32_t c : {0x2013, 0x2014, 0x2018, 0x2019, 0x201A, 0x201C, 0x201D, 0x201E, 0x2022,
                                     0x2026, 0x2039, 0x203A, 0x20AC, 0x2122, 0x2190, 0x2191, 0x2192, 0x2193})
                characters.push_back(c);
        } else {
            return false;
        }
        return true;
    }

    std::optional<Font> makeFontAtlas(const std::vector<std::uint8_t>& ttf, const FontAtlasOptions& options,
                                      std::string* error) {
        const auto fail = [error](const char* message) {
            if (error) *error = message;
            return std::nullopt;
        };
        stbtt_fontinfo info;
        // The table of a font begins with 12 bytes
        const int offset = ttf.size() < 12 ? -1 : stbtt_GetFontOffsetForIndex(ttf.data(), 0);
        if (offset < 0 || !stbtt_InitFont(&info, ttf.data(), offset))
            return fail("not a TrueType or OpenType font");

        const double scale = double(stbtt_ScaleForMappingEmToPixels(&info, options.size));
        int ascent = 0, descent = 0, gap = 0;
        stbtt_GetFontVMetrics(&info, &ascent, &descent, &gap);
        const float baseline = std::round(float(ascent * scale));

        std::vector<char32_t> characters = options.characters;
        addRange(Font::kFirstChar, Font::kLastChar, characters);
        std::sort(characters.begin(), characters.end());
        characters.erase(std::unique(characters.begin(), characters.end()), characters.end());

        std::vector<Shape> shapes;
        std::vector<int> indices;
        for (const char32_t c : characters) {
            const int index = stbtt_FindGlyphIndex(&info, int(c));
            const bool ascii = c >= Font::kFirstChar && c <= Font::kLastChar;
            if (index == 0 && !ascii) continue;
            Shape shape;
            shape.codepoint = c;
            shape.outline = readOutline(info, index, scale);
            int advance = 0;
            stbtt_GetGlyphHMetrics(&info, index, &advance, nullptr);
            shape.glyph.advance = float(advance * scale);
            if (!shape.outline.contours.empty()) {
                const msdfgen::Shape::Bounds box = shape.outline.getBounds();
                fixDirection(shape.outline, box);
                msdfgen::edgeColoringSimple(shape.outline, 3.0);
                const double border = double(options.range) * 0.5;
                const glm::ivec2 from(int(std::floor(box.l - border)), int(std::floor(box.b - border)));
                const glm::ivec2 to(int(std::ceil(box.r + border)), int(std::ceil(box.t + border)));
                shape.glyph.size = to - from;
                shape.glyph.offset = glm::vec2(from.x, -to.y); // From the baseline while drawing
            }
            shapes.push_back(std::move(shape));
            indices.push_back(index);
        }

        std::vector<Shape*> order;
        int area = 0;
        for (Shape& shape : shapes)
            if (shape.glyph.size.x > 0) {
                order.push_back(&shape);
                area += (shape.glyph.size.x + 1) * (shape.glyph.size.y + 1);
            }
        if (order.empty()) return fail("the font has no outlines");
        std::stable_sort(order.begin(), order.end(),
                         [](const Shape* a, const Shape* b) { return a->glyph.size.y > b->glyph.size.y; });
        // About a square
        int width = std::max(int(std::sqrt(float(area))) / 32 * 32, 32);
        for (const Shape* shape : order) width = std::max(width, (shape->glyph.size.x + 32) / 32 * 32);
        int height = place(order, width);
        while (height > width) {
            width += 32;
            height = place(order, width);
        }
        height = (height + 3) / 4 * 4;
        if (width > 8192) return fail("the atlas would be too big: use a smaller size or fewer characters");

        Image atlas(std::uint32_t(width), std::uint32_t(height), glm::vec4(0.0f));
        std::vector<Glyph> ascii;
        std::vector<std::pair<char32_t, Glyph>> extra;
        for (Shape& shape : shapes) {
            if (shape.glyph.size.x > 0) {
                draw(shape, options.range, atlas);
                shape.glyph.offset.y += baseline; // From the top of the line, as Font has it
            }
            if (shape.codepoint >= Font::kFirstChar && shape.codepoint <= Font::kLastChar)
                ascii.push_back(shape.glyph);
            else
                extra.emplace_back(shape.codepoint, shape.glyph);
        }

        std::vector<KerningPair> kerning;
        const PairAdjustments pairs(ttf, std::size_t(info.gpos));
        const bool hasPairs = info.gpos != 0 && !pairs.empty();
        for (std::size_t i = 0; i < shapes.size(); ++i)
            for (std::size_t j = 0; j < shapes.size(); ++j) {
                const int units = hasPairs ? pairs.advance(indices[i], indices[j])
                                           : stbtt_GetGlyphKernAdvance(&info, indices[i], indices[j]);
                const float advance = float(units * scale);
                // Less than this nobody sees
                if (std::abs(advance) >= options.size * 0.01f)
                    kerning.push_back({shapes[i].codepoint, shapes[j].codepoint, advance});
            }

        Font font(std::move(atlas), std::move(ascii), float((ascent - descent + gap) * scale),
                  /*pixelFont=*/false, std::move(extra));
        font.setSize(options.size);
        font.setAscent(baseline);
        font.setDistanceRange(options.range);
        font.setKerning(std::move(kerning));
        return font;
    }

    int cmdFont(int argc, char* argv[]) {
        std::filesystem::path input, output;
        FontAtlasOptions options;
        std::string_view sets = "latin1,punctuation";
        for (int i = 0; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                printHelp();
                return 0;
            }
            if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
                output = argv[++i];
            } else if (arg == "--chars" && i + 1 < argc) {
                sets = argv[++i];
            } else if (arg == "--text" && i + 1 < argc) {
                const std::optional<std::vector<std::uint8_t>> bytes = readBytes(argv[++i]);
                if (!bytes) {
                    std::cerr << "Error: can't read " << argv[i] << "\n";
                    return 1;
                }
                const std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
                for (std::size_t at = 0; at < text.size();)
                    options.characters.push_back(nextCodepoint(text, at));
            } else if (arg == "--size" && i + 1 < argc) {
                if (!readNumber(argv[++i], 8.0f, 256.0f, options.size)) {
                    std::cerr << "Error: --size takes 8 to 256 pixels.\n";
                    return 1;
                }
            } else if (arg == "--range" && i + 1 < argc) {
                if (!readNumber(argv[++i], 2.0f, 64.0f, options.range)) {
                    std::cerr << "Error: --range takes 2 to 64 pixels.\n";
                    return 1;
                }
            } else if (!arg.empty() && arg[0] == '-') {
                std::cerr << "Error: unknown option '" << arg << "'.\n";
                return 1;
            } else if (input.empty()) {
                input = std::filesystem::path(std::string(arg));
            } else {
                std::cerr << "Error: unexpected argument '" << arg << "'.\n";
                return 1;
            }
        }
        if (input.empty()) {
            printHelp();
            return 1;
        }
        if (!addCharacterSets(sets, options.characters)) return 1;
        if (output.empty()) output = std::filesystem::path(input).replace_extension(".json");
        const std::filesystem::path picture = std::filesystem::path(output).replace_extension(".png");

        const std::optional<std::vector<std::uint8_t>> ttf = readBytes(input);
        if (!ttf) {
            std::cerr << "Error: can't read " << input.string() << "\n";
            return 1;
        }
        std::string error;
        const std::optional<Font> font = makeFontAtlas(*ttf, options, &error);
        if (!font) {
            std::cerr << "Error: " << input.string() << ": " << error << "\n";
            return 1;
        }
        std::ofstream file(output, std::ios::binary);
        file << writeFontAtlas(*font);
        file.close();
        if (!file || !writePng(font->atlas(), picture, PngCompression::Deflate)) {
            std::cerr << "Error: can't write " << output.string() << " and " << picture.string() << "\n";
            return 1;
        }
        std::cout << output.string() << " and " << picture.string() << ": "
                  << font->extraGlyphCount() + std::size_t(Font::kGlyphCount) << " characters, "
                  << font->atlas().width() << "x" << font->atlas().height() << ", "
                  << font->kerningPairs().size() << " kerning pairs\n";
        return 0;
    }

} // namespace mge::cli
