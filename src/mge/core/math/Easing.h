#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// Standard easing curves for tweens, UI transitions and camera moves (#227).
// Every function maps t in [0, 1] to the eased value, with f(0) = 0 and f(1) = 1 (back and elastic curves
// overshoot in between). Formulas follow https://easings.net.
namespace mge::ease {

    namespace detail {
        constexpr float kPi = 3.14159265358979323846f;
        constexpr float kBackC1 = 1.70158f;
        constexpr float kBackC2 = kBackC1 * 1.525f;
        constexpr float kBackC3 = kBackC1 + 1.0f;
        constexpr float kElasticC4 = (2.0f * kPi) / 3.0f;
    }

    inline float linear(float t) {
        return t;
    }

    inline float inQuad(float t) {
        return t * t;
    }
    inline float outQuad(float t) {
        return 1.0f - (1.0f - t) * (1.0f - t);
    }
    inline float inOutQuad(float t) {
        return t < 0.5f ? 2.0f * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 2.0f) / 2.0f;
    }

    inline float inCubic(float t) {
        return t * t * t;
    }
    inline float outCubic(float t) {
        return 1.0f - std::pow(1.0f - t, 3.0f);
    }
    inline float inOutCubic(float t) {
        return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) / 2.0f;
    }

    inline float inSine(float t) {
        return 1.0f - std::cos((t * detail::kPi) / 2.0f);
    }
    inline float outSine(float t) {
        return std::sin((t * detail::kPi) / 2.0f);
    }
    inline float inOutSine(float t) {
        return -(std::cos(detail::kPi * t) - 1.0f) / 2.0f;
    }

    // The exponential curves are exact at the end points (the formula alone gives 2^-10 at 0)
    inline float inExpo(float t) {
        return t <= 0.0f ? 0.0f : std::pow(2.0f, 10.0f * t - 10.0f);
    }
    inline float outExpo(float t) {
        return t >= 1.0f ? 1.0f : 1.0f - std::pow(2.0f, -10.0f * t);
    }
    inline float inOutExpo(float t) {
        if (t <= 0.0f) return 0.0f;
        if (t >= 1.0f) return 1.0f;
        return t < 0.5f ? std::pow(2.0f, 20.0f * t - 10.0f) / 2.0f
                        : (2.0f - std::pow(2.0f, -20.0f * t + 10.0f)) / 2.0f;
    }

    inline float inBack(float t) {
        return detail::kBackC3 * t * t * t - detail::kBackC1 * t * t;
    }
    inline float outBack(float t) {
        const float u = t - 1.0f;
        return 1.0f + detail::kBackC3 * u * u * u + detail::kBackC1 * u * u;
    }
    inline float inOutBack(float t) {
        using namespace detail;
        return t < 0.5f
                   ? (std::pow(2.0f * t, 2.0f) * ((kBackC2 + 1.0f) * 2.0f * t - kBackC2)) / 2.0f
                   : (std::pow(2.0f * t - 2.0f, 2.0f) * ((kBackC2 + 1.0f) * (t * 2.0f - 2.0f) + kBackC2) +
                      2.0f) /
                         2.0f;
    }

    inline float inElastic(float t) {
        if (t <= 0.0f) return 0.0f;
        if (t >= 1.0f) return 1.0f;
        return -std::pow(2.0f, 10.0f * t - 10.0f) * std::sin((t * 10.0f - 10.75f) * detail::kElasticC4);
    }
    inline float outElastic(float t) {
        if (t <= 0.0f) return 0.0f;
        if (t >= 1.0f) return 1.0f;
        return std::pow(2.0f, -10.0f * t) * std::sin((t * 10.0f - 0.75f) * detail::kElasticC4) + 1.0f;
    }

    inline float outBounce(float t) {
        constexpr float kN1 = 7.5625f;
        constexpr float kD1 = 2.75f;
        if (t < 1.0f / kD1) return kN1 * t * t;
        if (t < 2.0f / kD1) {
            t -= 1.5f / kD1;
            return kN1 * t * t + 0.75f;
        }
        if (t < 2.5f / kD1) {
            t -= 2.25f / kD1;
            return kN1 * t * t + 0.9375f;
        }
        t -= 2.625f / kD1;
        return kN1 * t * t + 0.984375f;
    }
    inline float inBounce(float t) {
        return 1.0f - outBounce(1.0f - t);
    }
    inline float inOutBounce(float t) {
        return t < 0.5f ? (1.0f - outBounce(1.0f - 2.0f * t)) / 2.0f
                        : (1.0f + outBounce(2.0f * t - 1.0f)) / 2.0f;
    }

    // Lets data and UI pick a curve by value
    enum class Ease : std::uint8_t {
        Linear,
        InQuad,
        OutQuad,
        InOutQuad,
        InCubic,
        OutCubic,
        InOutCubic,
        InSine,
        OutSine,
        InOutSine,
        InExpo,
        OutExpo,
        InOutExpo,
        InBack,
        OutBack,
        InOutBack,
        InElastic,
        OutElastic,
        InBounce,
        OutBounce,
        InOutBounce,
        Count
    };

    // Applies the curve to t clamped to [0, 1]
    inline float apply(Ease ease, float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        switch (ease) {
        case Ease::Linear: return linear(t);
        case Ease::InQuad: return inQuad(t);
        case Ease::OutQuad: return outQuad(t);
        case Ease::InOutQuad: return inOutQuad(t);
        case Ease::InCubic: return inCubic(t);
        case Ease::OutCubic: return outCubic(t);
        case Ease::InOutCubic: return inOutCubic(t);
        case Ease::InSine: return inSine(t);
        case Ease::OutSine: return outSine(t);
        case Ease::InOutSine: return inOutSine(t);
        case Ease::InExpo: return inExpo(t);
        case Ease::OutExpo: return outExpo(t);
        case Ease::InOutExpo: return inOutExpo(t);
        case Ease::InBack: return inBack(t);
        case Ease::OutBack: return outBack(t);
        case Ease::InOutBack: return inOutBack(t);
        case Ease::InElastic: return inElastic(t);
        case Ease::OutElastic: return outElastic(t);
        case Ease::InBounce: return inBounce(t);
        case Ease::OutBounce: return outBounce(t);
        case Ease::InOutBounce: return inOutBounce(t);
        case Ease::Count: break;
        }
        return t;
    }

} // namespace mge::ease
