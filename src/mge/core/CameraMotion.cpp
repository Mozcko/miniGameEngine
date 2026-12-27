#include <mge/core/CameraMotion.h>

#include <mge/core/Random.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        // From -1 to 1 at each whole number, and smooth in between
        float wander(float at, std::uint32_t seed, int axis) {
            const float whole = std::floor(at);
            const auto value = [&](std::int32_t step) {
                return float(hash2i(step, axis, seed) >> 8) * (2.0f / 16777215.0f) - 1.0f;
            };
            const float t = at - whole;
            const float smooth = t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
            const auto step = static_cast<std::int32_t>(whole);
            const float from = value(step), to = value(step + 1);
            return from + (to - from) * smooth;
        }

        // Slow, with something quicker on top; it doesn't repeat itself
        float hand(float at, std::uint32_t seed, int axis) {
            return 0.7f * wander(at, seed, axis) + 0.3f * wander(at * 2.7f + 11.3f, seed, axis + 16);
        }
    } // namespace

    CameraNoise CameraNoise::handheld(float strength, std::uint32_t seed) {
        CameraNoise noise;
        noise.degrees = 0.8f * strength;
        noise.metres = 0.015f * strength;
        noise.seed = seed;
        return noise;
    }

    CameraSway cameraNoise(const CameraNoise& noise, float seconds) {
        CameraSway sway;
        if (noise.still() || !std::isfinite(seconds * noise.hertz)) return sway;
        // Two values for each time that it goes there and back. A float is exact enough for some hours
        const float at = std::clamp(seconds * noise.hertz * 2.0f, -1e8f, 1e8f);
        const auto value = [&](int axis) { return hand(at + float(axis) * 0.37f, noise.seed, axis); };
        sway.position = noise.metres * glm::vec3(value(0), value(1), 0.5f * value(2));
        const glm::vec3 turn = glm::radians(noise.degrees) * glm::vec3(value(3), value(4), 0.5f * value(5));
        sway.rotation = glm::quat(turn);
        return sway;
    }

    CameraSway cameraShake(float strength, float seconds, float duration, std::uint32_t seed) {
        if (strength <= 0.0f || seconds < 0.0f || seconds >= duration) return {};
        const float left = 1.0f - seconds / duration;
        CameraNoise noise;
        noise.degrees = 5.0f * strength * left * left;
        noise.metres = 0.12f * strength * left * left;
        noise.hertz = 9.0f;
        noise.seed = seed;
        return cameraNoise(noise, seconds);
    }

    CameraSway operator+(const CameraSway& a, const CameraSway& b) {
        return {a.position + a.rotation * b.position, a.rotation * b.rotation};
    }

} // namespace mge
