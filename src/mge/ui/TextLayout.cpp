#include <mge/ui/TextLayout.h>

#include <algorithm>

namespace mge::ui {

    float lineWidth(const Font& font, std::string_view line, float scale) {
        float width = 0.0f;
        std::size_t i = 0;
        while (i < line.size()) width += font.glyph(nextCodepoint(line, i)).advance;
        return width * scale;
    }

    namespace {
        // Appends `word` to lines, splitting it when it alone is wider than maxWidth
        void addLongWord(const Font& font, std::string_view word, float maxWidth, float scale,
                         std::vector<std::string>& lines) {
            std::string current;
            float width = 0.0f;
            std::size_t i = 0;
            while (i < word.size()) {
                const std::size_t start = i;
                const float advance = font.glyph(nextCodepoint(word, i)).advance * scale;
                if (!current.empty() && width + advance > maxWidth) {
                    lines.push_back(current);
                    current.clear();
                    width = 0.0f;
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

} // namespace mge::ui
