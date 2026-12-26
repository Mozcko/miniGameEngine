#include <mge/core/ColorVision.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace mge {

    namespace {
        constexpr float kGamma = 2.2f;

        // glm::mat3 takes columns; these are written as rows
        glm::mat3 rows(const glm::vec3& r, const glm::vec3& g, const glm::vec3& b) {
            return glm::transpose(glm::mat3(r, g, b));
        }

        // Machado, Oliveira and Fernandes 2009, "A Physiologically-based Model for Simulation of Color Vision
        // Deficiency", at full severity
        glm::mat3 simulation(ColorDeficiency deficiency) {
            switch (deficiency) {
            case ColorDeficiency::None: break;
            case ColorDeficiency::Protan:
                return rows({0.152286f, 1.052583f, -0.204868f}, {0.114503f, 0.786281f, 0.099216f},
                            {-0.003882f, -0.048116f, 1.051998f});
            case ColorDeficiency::Deutan:
                return rows({0.367322f, 0.860646f, -0.227968f}, {0.280085f, 0.672501f, 0.047413f},
                            {-0.011820f, 0.042940f, 0.968881f});
            case ColorDeficiency::Tritan:
                return rows({1.255528f, -0.076749f, -0.178779f}, {-0.078411f, 0.930809f, 0.147602f},
                            {0.004733f, 0.691367f, 0.303900f});
            case ColorDeficiency::Achromat: {
                const glm::vec3 luminance{0.2126f, 0.7152f, 0.0722f};
                return rows(luminance, luminance, luminance);
            }
            }
            return glm::mat3(1.0f);
        }

        // Where the part that isn't seen goes (Fidaner et al. 2005): red and green to the other channels,
        // blue to red and green
        glm::mat3 shift(ColorDeficiency deficiency) {
            switch (deficiency) {
            case ColorDeficiency::Protan:
            case ColorDeficiency::Deutan:
                return rows({0.0f, 0.0f, 0.0f}, {0.7f, 1.0f, 0.0f}, {0.7f, 0.0f, 1.0f});
            case ColorDeficiency::Tritan:
                return rows({1.0f, 0.0f, 0.7f}, {0.0f, 1.0f, 0.7f}, {0.0f, 0.0f, 0.0f});
            case ColorDeficiency::None:
            case ColorDeficiency::Achromat: break;
            }
            return glm::mat3(0.0f);
        }
    } // namespace

    glm::mat3 colorVisionMatrix(const ColorVision& vision) {
        const glm::mat3 same(1.0f);
        const float strength = std::clamp(vision.strength, 0.0f, 1.0f);
        const glm::mat3 lost = (same - simulation(vision.deficiency)) * strength;
        return vision.simulate ? same - lost : same + shift(vision.deficiency) * lost;
    }

    glm::vec3 applyColorVision(const ColorVision& vision, const glm::vec3& color) {
        if (!vision.active()) return color;
        const glm::vec3 light = glm::pow(glm::max(color, glm::vec3(0.0f)), glm::vec3(kGamma));
        return glm::pow(glm::clamp(colorVisionMatrix(vision) * light, 0.0f, 1.0f), glm::vec3(1.0f / kGamma));
    }

    std::optional<ColorVision> parseColorVision(std::string_view name) {
        ColorVision vision;
        vision.simulate = true;
        constexpr std::string_view kCorrect = "-correct";
        if (name.size() > kCorrect.size() && name.substr(name.size() - kCorrect.size()) == kCorrect) {
            name.remove_suffix(kCorrect.size());
            vision.simulate = false;
        }
        constexpr std::array<std::pair<std::string_view, ColorDeficiency>, 8> kNames{
            {{"protan", ColorDeficiency::Protan},
             {"protanopia", ColorDeficiency::Protan},
             {"deutan", ColorDeficiency::Deutan},
             {"deuteranopia", ColorDeficiency::Deutan},
             {"tritan", ColorDeficiency::Tritan},
             {"tritanopia", ColorDeficiency::Tritan},
             {"achromat", ColorDeficiency::Achromat},
             {"achromatopsia", ColorDeficiency::Achromat}}};
        for (const auto& [known, deficiency] : kNames) {
            if (name != known) continue;
            vision.deficiency = deficiency;
            return vision;
        }
        return std::nullopt;
    }

    float contrastRatio(const glm::vec3& a, const glm::vec3& b) {
        const auto luminance = [](const glm::vec3& color) {
            glm::vec3 light;
            for (int i = 0; i < 3; ++i) {
                const float c = std::clamp(color[i], 0.0f, 1.0f);
                light[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
            }
            return glm::dot(light, glm::vec3(0.2126f, 0.7152f, 0.0722f));
        };
        const float la = luminance(a);
        const float lb = luminance(b);
        return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
    }

} // namespace mge
