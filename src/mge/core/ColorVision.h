#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <string_view>

// Colour blindness (#535): what somebody with it sees, to check a game, and colours that they can tell apart,
// as an option for the player. GpuModule::setColorVision applies it to the whole image. Also contrastRatio,
// for text.
namespace mge {

    // Which cones are missing or weak
    enum class ColorDeficiency : std::uint8_t {
        None,
        Protan,  // Red
        Deutan,  // Green: the most common one
        Tritan,  // Blue: rare
        Achromat // No colours at all; very rare. Can be simulated, but not corrected
    };

    struct ColorVision {
        ColorDeficiency deficiency = ColorDeficiency::None;
        // true: the game as they see it. false: what they can't tell apart is moved to colours that they can
        bool simulate = false;
        float strength = 1.0f; // 0–1. Most people have a part of it, not all

        bool active() const { return deficiency != ColorDeficiency::None && strength > 0.0f; }
    };

    // To be applied to linear light. Greys stay the same
    glm::mat3 colorVisionMatrix(const ColorVision& vision);
    // To a colour as it is written into images (gamma 2.2); the same as the filter does
    glm::vec3 applyColorVision(const ColorVision& vision, const glm::vec3& color);

    // "protan", "deutan", "tritan" or "achromat" (or protanopia…); with "-correct" at the end it corrects.
    // That is MGE_COLOR_VISION. Nothing if it is none of them
    std::optional<ColorVision> parseColorVision(std::string_view name);

    // Of two colours as they are written into images, 1 to 21 (WCAG 2): text needs 4.5, or 3 if it is large,
    // and 7 with high contrast
    float contrastRatio(const glm::vec3& a, const glm::vec3& b);

} // namespace mge
