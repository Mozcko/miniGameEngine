#include <mge/ui/TextLayout.h>

#include <algorithm>
#include <cmath>

namespace mge::ui {

    float lineWidth(const Font& font, std::string_view line, float scale) {
        float width = 0.0f;
        std::size_t i = 0;
        char32_t last = 0;
        while (i < line.size()) {
            const char32_t c = nextCodepoint(line, i);
            width += font.kerning(last, c) + font.glyph(c).advance;
            last = c;
        }
        return width * scale;
    }

    namespace {
        // Appends `word` to lines, splitting it when it alone is wider than maxWidth
        void addLongWord(const Font& font, std::string_view word, float maxWidth, float scale,
                         std::vector<std::string>& lines) {
            std::string current;
            float width = 0.0f;
            std::size_t i = 0;
            char32_t last = 0;
            while (i < word.size()) {
                const std::size_t start = i;
                const char32_t c = nextCodepoint(word, i);
                float advance = (font.kerning(last, c) + font.glyph(c).advance) * scale;
                last = c;
                if (!current.empty() && width + advance > maxWidth) {
                    lines.push_back(current);
                    current.clear();
                    width = 0.0f;
                    advance = font.glyph(c).advance * scale;
                }
                current.append(word.substr(start, i - start));
                width += advance;
            }
            if (!current.empty()) lines.push_back(current);
        }
    } // namespace

    std::vector<std::string> wrapText(const Font& font, std::string_view text, float maxWidth, float scale) {
        std::vector<std::string> lines;
        std::size_t paragraphStart = 0;
        while (paragraphStart <= text.size()) {
            const std::size_t newline = text.find('\n', paragraphStart);
            const std::string_view paragraph =
                text.substr(paragraphStart, newline == std::string_view::npos ? std::string_view::npos
                                                                              : newline - paragraphStart);
            if (maxWidth <= 0.0f) {
                lines.emplace_back(paragraph);
            } else {
                std::string line;
                std::size_t pos = 0;
                const std::size_t before = lines.size();
                while (pos <= paragraph.size()) {
                    std::size_t space = paragraph.find(' ', pos);
                    if (space == std::string_view::npos) space = paragraph.size();
                    const std::string_view word = paragraph.substr(pos, space - pos);
                    pos = space + 1;
                    if (word.empty() && pos <= paragraph.size()) continue; // Repeated spaces
                    const std::string candidate =
                        line.empty() ? std::string(word) : line + " " + std::string(word);
                    if (lineWidth(font, candidate, scale) <= maxWidth) {
                        line = candidate;
                    } else {
                        if (!line.empty()) lines.push_back(line);
                        line.clear();
                        if (lineWidth(font, word, scale) > maxWidth) {
                            addLongWord(font, word, maxWidth, scale, lines);
                            // The last piece starts the next line
                            line = lines.back();
                            lines.pop_back();
                        } else {
                            line = std::string(word);
                        }
                    }
                    if (space == paragraph.size()) break;
                }
                if (!line.empty() || lines.size() == before)
                    lines.push_back(line); // Empty paragraph = blank line
            }
            if (newline == std::string_view::npos) break;
            paragraphStart = newline + 1;
        }
        return lines;
    }

    glm::vec2 measureText(const Font& font, std::string_view text, float maxWidth, float scale) {
        const std::vector<std::string> lines = wrapText(font, text, maxWidth, scale);
        float width = 0.0f;
        for (const std::string& line : lines) width = std::max(width, lineWidth(font, line, scale));
        return {width, static_cast<float>(lines.size()) * font.lineHeight() * scale};
    }

    std::string truncateText(const Font& font, std::string_view text, float maxWidth, float scale) {
        if (maxWidth <= 0.0f) return {};
        if (lineWidth(font, text, scale) <= maxWidth) return std::string(text);
        const std::string_view ellipsis = font.hasGlyph(U'\u2026') ? "\xE2\x80\xA6" : "...";
        const float ellipsisW = lineWidth(font, ellipsis, scale);
        if (ellipsisW > maxWidth) return {};
        const float budget = maxWidth - ellipsisW;
        float width = 0.0f;
        std::size_t fitEnd = 0;
        std::size_t i = 0;
        char32_t last = 0;
        while (i < text.size()) {
            const char32_t c = nextCodepoint(text, i);
            const float advance = (font.kerning(last, c) + font.glyph(c).advance) * scale;
            last = c;
            if (width + advance > budget) break;
            width += advance;
            fitEnd = i;
        }
        while (fitEnd > 0 && text[fitEnd - 1] == ' ') --fitEnd;
        std::string result(text.substr(0, fitEnd));
        result.append(ellipsis);
        return result;
    }

    namespace {
        int hexDigit(char c) {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        }
        bool parseColor(std::string_view hex, glm::vec4& out) {
            if (hex.size() != 6 && hex.size() != 8) return false;
            float channels[4] = {0, 0, 0, 1};
            for (std::size_t i = 0; i < hex.size() / 2; ++i) {
                const int hi = hexDigit(hex[2 * i]), lo = hexDigit(hex[2 * i + 1]);
                if (hi < 0 || lo < 0) return false;
                channels[i] = float(hi * 16 + lo) / 255.0f;
            }
            out = {channels[0], channels[1], channels[2], channels[3]};
            return true;
        }
    } // namespace

    std::vector<RichSpan> parseRichText(std::string_view markup) {
        std::vector<RichSpan> spans;
        RichSpan current;
        auto flush = [&] {
            if (!current.text.empty()) spans.push_back(current);
            current.text.clear();
        };
        for (std::size_t i = 0; i < markup.size(); ++i) {
            const char c = markup[i];
            if (c != '{') {
                current.text.push_back(c);
                continue;
            }
            if (i + 1 < markup.size() && markup[i + 1] == '{') {
                current.text.push_back('{');
                ++i;
                continue;
            }
            const std::size_t close = markup.find('}', i);
            if (close == std::string_view::npos) {
                current.text.append(markup.substr(i));
                break;
            }
            const std::string_view tag = markup.substr(i + 1, close - i - 1);
            glm::vec4 color{0.0f};
            if (tag == "/") {
                flush();
                current.color = glm::vec4(0.0f);
            } else if (tag == "b") {
                flush();
                current.bold = true;
            } else if (tag == "/b") {
                flush();
                current.bold = false;
            } else if (!tag.empty() && tag[0] == '#' && parseColor(tag.substr(1), color)) {
                flush();
                current.color = color;
            } else {
                current.text.append(markup.substr(i, close - i + 1)); // Not a tag: keep it
            }
            i = close;
        }
        flush();
        return spans;
    }

    std::vector<RichRun> layoutRichText(const Font& font, const std::vector<RichSpan>& spans, float maxWidth,
                                        float scale, glm::vec2* size) {
        std::vector<RichRun> runs;
        const float lineH = font.lineHeight() * scale;
        const float spaceW = font.glyph(U' ').advance * scale;
        float x = 0.0f, y = 0.0f, widest = 0.0f;
        int pendingSpaces = 0;
        bool lineStart = true;
        auto newLine = [&] {
            x = 0.0f;
            y += lineH;
            pendingSpaces = 0;
            lineStart = true;
        };
        for (const RichSpan& span : spans) {
            std::size_t pos = 0;
            while (pos < span.text.size()) {
                const char c = span.text[pos];
                if (c == '\n') {
                    newLine();
                    ++pos;
                    continue;
                }
                if (c == ' ') {
                    ++pendingSpaces;
                    ++pos;
                    continue;
                }
                std::size_t end = span.text.find_first_of(" \n", pos);
                if (end == std::string::npos) end = span.text.size();
                const std::string word = span.text.substr(pos, end - pos);
                pos = end;
                const float w = lineWidth(font, word, scale);
                const float gap = lineStart ? 0.0f : float(pendingSpaces) * spaceW;
                if (maxWidth > 0.0f && !lineStart && x + gap + w > maxWidth) {
                    newLine();
                } else {
                    x += gap;
                }
                // Same style right after the previous run on this line: extend it
                RichRun* last = runs.empty() ? nullptr : &runs.back();
                if (last && !lineStart && last->pos.y == y && last->color == span.color &&
                    last->bold == span.bold && pendingSpaces >= 0) {
                    const float lastEnd = last->pos.x + lineWidth(font, last->text, scale);
                    const int spaces = int(std::lround((x - lastEnd) / std::max(spaceW, 1e-3f)));
                    if (spaces >= 0 && std::abs(lastEnd + float(spaces) * spaceW - x) < 0.01f) {
                        last->text.append(std::size_t(spaces), ' ');
                        last->text += word;
                        x += w;
                        widest = std::max(widest, x);
                        pendingSpaces = 0;
                        lineStart = false;
                        continue;
                    }
                }
                runs.push_back({{x, y}, word, span.color, span.bold});
                x += w;
                widest = std::max(widest, x);
                pendingSpaces = 0;
                lineStart = false;
            }
        }
        if (size) *size = {widest, runs.empty() && y == 0.0f ? 0.0f : y + lineH};
        return runs;
    }

} // namespace mge::ui
