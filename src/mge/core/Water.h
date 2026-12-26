#pragma once

#include <glm/glm.hpp>

#include <array>

// The surface of water (#526), headless: the same waves that MeshRenderer::drawWater draws, for what floats
// on them, and for a camera or a character that dives.
namespace mge {

    // Waves that travel over x and z: a few sines of different lengths, around the direction of the wind
    struct WaterWaves {
        float height = 0.15f;            // From the calm level to the highest crest, in metres. 0: calm
        float length = 9.0f;             // Of the longest one, from crest to crest
        float speed = 1.0f;              // Times that of real waves of these lengths
        glm::vec2 direction{1.0f, 0.4f}; // Where they go to, in x and z
        float spread = 1.0f;             // 0: all of them the same way; 1: up to 60° to the sides

        // One of the sines: amplitude * sin(dot(wave, xz) + phase)
        struct Component {
            glm::vec2 wave{0.0f};
            float phase = 0.0f;
            float amplitude = 0.0f;
        };
        static constexpr int kComponents = 6;
        std::array<Component, kComponents> components(double time) const;

        bool operator==(const WaterWaves& o) const {
            return height == o.height && length == o.length && speed == o.speed && direction == o.direction &&
                   spread == o.spread;
        }
        bool operator!=(const WaterWaves& o) const { return !(*this == o); }
    };

    // Above the calm level at a place (world x and z), at a time in seconds
    float waterHeight(const WaterWaves& waves, const glm::vec2& xz, double time);
    // Up from the surface there, of length 1
    glm::vec3 waterNormal(const WaterWaves& waves, const glm::vec2& xz, double time);

} // namespace mge
