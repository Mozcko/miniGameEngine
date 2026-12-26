#pragma once

#include <mge/core/math/Geometry.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace mge {

    class Image;
    class JobSystem;

    // A part of a grid, from min up to but not including max
    struct GridRect {
        glm::ivec2 min{0};
        glm::ivec2 max{0};

        bool empty() const { return min.x >= max.x || min.y >= max.y; }
        glm::ivec2 size() const { return empty() ? glm::ivec2(0) : max - min; }
        void merge(const GridRect& other);
        GridRect clipped(const glm::ivec2& gridSize) const {
            return {glm::max(min, glm::ivec2(0)), glm::min(max, gridSize)};
        }
    };

    // What changed in a grid, for those who keep a copy of it (such as on the GPU): each remembers the
    // revision that it has and asks for the rest
    class GridChanges {
    public:
        std::uint64_t revision() const { return m_revision; }
        void add(const GridRect& rect);
        // A rectangle with all changes after `revision`; everything (of size) if that was too long ago
        GridRect since(std::uint64_t revision, const glm::ivec2& size) const;

    private:
        static constexpr std::size_t kRemembered = 64;
        std::vector<GridRect> m_recent; // A ring: revision r is at r % kRemembered
        std::uint64_t m_revision = 0;
    };

    struct HeightfieldHit {
        float distance = 0.0f;
        glm::vec3 point{0.0f};
        glm::vec3 normal{0.0f, 1.0f, 0.0f}; // Of the triangle, towards the origin of the ray
        std::uint32_t triangle = 0;         // As in Heightfield::corners
    };

    // Heightfield::addNoise
    struct HeightNoise {
        std::uint32_t seed = 0;
        float height = 20.0f;   // From -height to height; ridged from 0 to height
        float size = 200.0f;    // Of the largest hills
        int octaves = 5;        // Each one adds hills of half the size and half the height
        float bend = 0.0f;      // How far, in metres, everything is pushed around, for less regular shapes
        bool ridged = false;    // Sharp ranges of mountains
        float sharpness = 2.0f; // Ridged: 1 = a tent, more = steeper towards the top
    };

    // Terrain as a grid of heights (#525), headless: the samples are `spacing` apart in x and z, and `origin`
    // is where the first one is. Terrain (mge_graphics) draws it, and MeshCollider::fromHeightfield makes it
    // solid for characters, rigid bodies and vehicles. Both follow the edits.
    //
    // The samples of row z are at z * size().x. Every cell between four samples is two triangles, split from
    // (x + 1, z) to (x, z + 1).
    class Heightfield {
    public:
        Heightfield() = default;
        // At least 2 × 2 samples. A power of two plus one in both directions suits the levels of detail best
        explicit Heightfield(const glm::ivec2& samples, float spacing = 1.0f,
                             const glm::vec3& origin = glm::vec3(0.0f));
        // The brightness of the picture (red), its top row first (−Z): 0 is minHeight, 1 is maxHeight. With 8
        // bits there are only 256 heights: smooth() takes away the steps
        static Heightfield fromImage(const Image& image, float minHeight, float maxHeight,
                                     float spacing = 1.0f, const glm::vec3& origin = glm::vec3(0.0f));

        bool empty() const { return m_heights.empty(); }
        glm::ivec2 size() const { return m_size; } // Samples
        glm::ivec2 cells() const { return empty() ? glm::ivec2(0) : m_size - 1; }
        float spacing() const { return m_spacing; }
        const glm::vec3& origin() const { return m_origin; }
        void setOrigin(const glm::vec3& origin) { m_origin = origin; }
        glm::vec2 extent() const { return glm::vec2(cells()) * m_spacing; } // Along x and z
        Aabb bounds() const;

        // --- Heights, over origin().y ---
        const std::vector<float>& heights() const { return m_heights; }
        float at(int x, int z) const { return m_heights[index(x, z)]; }
        glm::vec3 position(int x, int z) const { // Of a sample, in the world
            return m_origin + glm::vec3(float(x) * m_spacing, at(x, z), float(z) * m_spacing);
        }
        void set(int x, int z, float height);
        // All of them, row after row. False (and nothing happens) if there are more or fewer
        bool assign(std::vector<float> heights);
        // height(x, z) for every sample, at its position in the world. Runs on the jobs, so it must not touch
        // anything that changes
        void generate(const std::function<float(float x, float z)>& height, JobSystem* jobs = nullptr);
        // The same a row at a time, for Noise::fbmBatch and the like: fills out[0, count)
        void
        generateRows(const std::function<void(const float* x, float z, float* out, std::size_t count)>& row,
                     JobSystem* jobs = nullptr);

        // Adds hills to the heights that there are, so several can be combined
        void addNoise(const HeightNoise& noise, JobSystem* jobs = nullptr);

        // --- Editing: a round brush in the world, strongest in the middle ---
        void raise(const glm::vec2& center, float radius, float amount); // Negative: digs
        void flatten(const glm::vec2& center, float radius, float height,
                     float strength = 1.0f); // In the world
        void smooth(const glm::vec2& center, float radius, float strength = 0.5f);
        void smooth(int passes = 1); // All of it
        // change(x, z, height) → the new height, for the samples in rect
        void edit(const GridRect& rect, const std::function<float(int x, int z, float height)>& change);
        // The samples under a circle in the world
        GridRect samplesAround(const glm::vec2& center, float radius) const;

        // --- Asking, in the world ---
        bool contains(float x, float z) const;
        float height(float x, float z) const;     // Of the triangle there; beyond the border as at the border
        glm::vec3 normal(float x, float z) const; // Smooth from triangle to triangle
        std::optional<HeightfieldHit> raycast(const Ray& ray, float maxDistance) const;

        // --- For renderers and collision ---
        struct Range {
            float min = 0.0f;
            float max = 0.0f;
        };
        // Heights in these cells, or a bit around them
        Range range(const GridRect& cells) const;
        // Triangle 2 * cell is (x, z), (x, z + 1), (x + 1, z), and 2 * cell + 1 the rest of the square.
        // Counter-clockwise from above, relative to origin()
        std::uint32_t triangleCount() const {
            return std::uint32_t(cells().x) * std::uint32_t(cells().y) * 2;
        }
        void corners(std::uint32_t triangle, glm::vec3& a, glm::vec3& b, glm::vec3& c) const;
        const GridChanges& changes() const { return m_changes; }

    private:
        static constexpr int kBlock = 8; // Cells along the side of the smallest blocks with a range

        std::size_t index(int x, int z) const {
            return std::size_t(z) * std::size_t(m_size.x) + std::size_t(x);
        }
        void changed(const GridRect& samples);

        struct Level {
            glm::ivec2 size{0};
            std::vector<Range> blocks; // Of kBlock << level cells
        };

        glm::ivec2 m_size{0};
        float m_spacing = 1.0f;
        glm::vec3 m_origin{0.0f};
        std::vector<float> m_heights;
        std::vector<Level> m_levels;
        GridChanges m_changes;
    };

} // namespace mge
