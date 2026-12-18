#pragma once

#include <mge/procgen/Font.h>

#include <glm/glm.hpp>

#include <string>
#include <string_view>
#include <vector>

// Text measurement and wrapping for the UI (#207), headless
namespace mge::ui {

    enum class Align {
        Left,
        Center,
        Right
    };

    // Splits text into lines no wider than maxWidth (pixels at `scale`): breaks at spaces, keeps explicit
    // '\n', and splits words longer than a line. maxWidth <= 0 → only explicit line breaks.
    std::vector<std::string> wrapText(const Font& font, std::string_view text, float maxWidth,
                                      float scale = 1.0f);

    // Width of one line (no line breaks) in pixels at `scale`
    float lineWidth(const Font& font, std::string_view line, float scale = 1.0f);

    // Size of wrapped text: widest line × (lines × line height)
    glm::vec2 measureText(const Font& font, std::string_view text, float maxWidth, float scale = 1.0f);

    // Truncates a single line to fit within maxWidth (pixels at `scale`), appending "…" (or "..." if the font
    // lacks U+2026) when shortened. Returns empty when not even the ellipsis fits.
    std::string truncateText(const Font& font, std::string_view text, float maxWidth, float scale = 1.0f);

    // Rich text (#207, dialogue): {#rrggbb} or {#rrggbbaa} sets the colour, {b} bold, {/} ends the colour,
    // {/b} ends bold, {{ is a literal '{'. Unknown tags are kept as text.
    struct RichSpan {
        std::string text;
        glm::vec4 color{0.0f}; // Alpha 0 = default colour
        bool bold = false;
    };
    std::vector<RichSpan> parseRichText(std::string_view markup);

    // Laid-out pieces: positions relative to the text's top-left (y down)
    struct RichRun {
        glm::vec2 pos{0.0f};
        std::string text;
        glm::vec4 color{0.0f};
        bool bold = false;
    };
    // Word-wraps spans to maxWidth (<= 0: no wrapping); size receives the total size
    std::vector<RichRun> layoutRichText(const Font& font, const std::vector<RichSpan>& spans, float maxWidth,
                                        float scale, glm::vec2* size = nullptr);

} // namespace mge::ui
