#include <mge/core/Water.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace mge {

    namespace {
        constexpr double kTwoPi = 6.283185307179586;
        constexpr double kGravity = 9.81;

        struct Shape {
            float length; // Times that of the longest
            float angle;  // From the wind, in degrees, at a spread of 1
            float phase;
        };
        // No two lengths have a small common multiple, so the pattern doesn't repeat in view
        constexpr Shape kShapes[WaterWaves::kComponents] = {{1.0f, 0.0f, 0.0f},    {0.71f, 27.0f, 1.7f},
                                                            {0.53f, -38.0f, 4.1f}, {0.37f, 14.0f, 2.6f},
                                                            {0.23f, -60.0f, 5.3f}, {0.17f, 48.0f, 0.9f}};
        float lengths() {
            float sum = 0.0f;
            for (const Shape& shape : kShapes) sum += shape.length;
            return sum;
        }
    } // namespace

    std::array<WaterWaves::Component, WaterWaves::kComponents> WaterWaves::components(double time) const {
        std::array<Component, kComponents> out;
        const float directionLength = glm::length(direction);
        const glm::vec2 wind = directionLength > 1e-6f ? direction / directionLength : glm::vec2(1.0f, 0.0f);
        // Each is as steep as the others: the amplitudes are proportional to the lengths, and add up to the
        // height
        static const float kSum = lengths();
        for (std::size_t i = 0; i < out.size(); i++) {
            const Shape& shape = kShapes[i];
            const float angle = glm::radians(shape.angle) * spread;
            const float c = std::cos(angle), s = std::sin(angle);
            const double k = kTwoPi / double(std::max(length, 0.01f) * shape.length);
            out[i].wave = glm::vec2(wind.x * c - wind.y * s, wind.x * s + wind.y * c) * float(k);
            // Deep water: long waves are faster. Within a turn, so that it stays exact after hours
            const double turned = std::fmod(std::sqrt(kGravity * k) * double(speed) * time, kTwoPi);
            out[i].phase = shape.phase - float(turned);
            out[i].amplitude = height * shape.length / kSum;
        }
        return out;
    }

    float waterHeight(const WaterWaves& waves, const glm::vec2& xz, double time) {
        float height = 0.0f;
        for (const WaterWaves::Component& c : waves.components(time))
            height += c.amplitude * std::sin(glm::dot(c.wave, xz) + c.phase);
        return height;
    }

    glm::vec3 waterNormal(const WaterWaves& waves, const glm::vec2& xz, double time) {
        glm::vec2 slope(0.0f);
        for (const WaterWaves::Component& c : waves.components(time))
            slope += c.wave * (c.amplitude * std::cos(glm::dot(c.wave, xz) + c.phase));
        return glm::normalize(glm::vec3(-slope.x, 1.0f, -slope.y));
    }

} // namespace mge
