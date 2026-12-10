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

} // namespace mge::ui
