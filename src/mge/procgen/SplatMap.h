#pragma once

#include <mge/procgen/Heightfield.h>

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <vector>

namespace mge {

    // Where a material grows by itself: SplatMap::apply
    struct SplatRule {
        int layer = 0;
        float minHeight = -std::numeric_limits<float>::infinity(); // In the world
        float maxHeight = std::numeric_limits<float>::infinity();
        float heightBlend = 4.0f; // It fades in over this height, around the two limits
        float minSlope = 0.0f;    // Degrees: 0 is flat
        float maxSlope = 90.0f;
        float slopeBlend = 6.0f;
        float strength = 1.0f;
        float noise = 0.0f; // 0 to 1: patches where it doesn't grow, or less
        float noiseSize = 24.0f;
        std::uint32_t seed = 0;
    };

    // Which of the eight materials of a terrain is where (#525): for each texel, eight weights that sum up to
    // 255. Terrain in mge_graphics blends them.
    class SplatMap {
    public:
        static constexpr int kLayers = 8;
        using Weights = std::array<std::uint8_t, kLayers>;

        SplatMap() = default;
        // Texels `spacing` apart, whose first one is at `origin` (x, z). Everything is layer 0
        explicit SplatMap(const glm::ivec2& size, float spacing = 1.0f,
                          const glm::vec2& origin = glm::vec2(0.0f));
        // Over a heightfield, a texel for each sample, or for every second, third, …
        static SplatMap over(const Heightfield& field, int samplesPerTexel = 1);

        bool empty() const { return m_weights.empty(); }
        glm::ivec2 size() const { return m_size; }
        float spacing() const { return m_spacing; }
        const glm::vec2& origin() const { return m_origin; }
        void setOrigin(const glm::vec2& origin) { m_origin = origin; }    // After Heightfield::setOrigin
        const std::vector<Weights>& weights() const { return m_weights; } // Row after row

        const Weights& at(int x, int y) const { return m_weights[index(x, y)]; }
        void set(int x, int y, const Weights& weights); // Makes them sum up to 255
        Weights sample(float x, float z) const;         // The nearest texel of a place in the world
        // The layer with the most weight there, e.g. for the sound of steps
        int strongest(float x, float z) const;

        void fill(int layer);
        // A round brush in the world: the layer takes the place of the others, most in the middle
        void paint(const glm::vec2& center, float radius, int layer, float strength = 1.0f);
        // Each rule covers what is there with its layer, one after the other. Within `rect` texels only, if
        // it isn't empty
        void apply(const Heightfield& field, const std::vector<SplatRule>& rules, JobSystem* jobs = nullptr,
                   const GridRect& rect = {});

        const GridChanges& changes() const { return m_changes; }

    private:
        std::size_t index(int x, int y) const {
            return std::size_t(y) * std::size_t(m_size.x) + std::size_t(x);
        }

        glm::ivec2 m_size{0};
        float m_spacing = 1.0f;
        glm::vec2 m_origin{0.0f};
        std::vector<Weights> m_weights;
        GridChanges m_changes;
    };

} // namespace mge
