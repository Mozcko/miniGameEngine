#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

// Headless math that turns raw analog stick and trigger values into good input (#230). Raw sticks never rest
// exactly at (0, 0), and a per-axis deadzone makes diagonals feel "square"; use the radial version for
// sticks.
namespace mge {

    // Values inside `inner` → 0; between `inner` and `outer` rescaled to 0..1 keeping the sign; beyond
    // `outer` → ±1. Continuous at both edges.
    inline float applyDeadzone(float value, float inner, float outer = 1.0f) {
        const float magnitude = std::abs(value);
        if (magnitude <= inner) return 0.0f;
        if (outer <= inner) return value > 0.0f ? 1.0f : -1.0f;
        const float scaled = std::min((magnitude - inner) / (outer - inner), 1.0f);
        return value > 0.0f ? scaled : -scaled;
    }

    // The same on the stick's length, keeping its direction (so (0.7, 0.7) stays at 45°)
    inline glm::vec2 applyRadialDeadzone(const glm::vec2& stick, float inner, float outer = 1.0f) {
        const float length = glm::length(stick);
        if (length <= inner || length <= 0.0f) return glm::vec2(0.0f);
        const float scaled = (outer <= inner) ? 1.0f : std::min((length - inner) / (outer - inner), 1.0f);
        return stick * (scaled / length);
    }

    // Shapes a -1..1 value for fine control with small stick movements; keeps the sign
    enum class ResponseCurve : std::uint8_t {
        Linear,
        Quadratic,
        Cubic
    };

    inline float applyCurve(float value, ResponseCurve curve) {
        const float magnitude = std::min(std::abs(value), 1.0f);
        float shaped = magnitude;
        switch (curve) {
        case ResponseCurve::Linear: break;
        case ResponseCurve::Quadratic: shaped = magnitude * magnitude; break;
        case ResponseCurve::Cubic: shaped = magnitude * magnitude * magnitude; break;
        }
        return value < 0.0f ? -shaped : shaped;
    }

    // Curve on a stick's length, keeping its direction
    inline glm::vec2 applyCurve(const glm::vec2& stick, ResponseCurve curve) {
        const float length = glm::length(stick);
        if (length <= 0.0f) return glm::vec2(0.0f);
        return stick * (applyCurve(std::min(length, 1.0f), curve) / length);
    }

    // Turns an analog trigger (0..1) into a button without flicker: pressed above `pressAt`, released only
    // below `releaseAt` (releaseAt < pressAt).
    struct TriggerButton {
        float pressAt = 0.6f;
        float releaseAt = 0.4f;
        bool pressed = false;

        // Feeds this frame's value; returns the new pressed state
        bool update(float value) {
            if (pressed) {
                if (value < releaseAt) pressed = false;
            } else if (value > pressAt) {
                pressed = true;
            }
            return pressed;
        }
    };

} // namespace mge
