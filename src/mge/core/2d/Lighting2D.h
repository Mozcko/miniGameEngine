#pragma once

#include <mge/core/Camera2D.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

// Light for 2D games (#529), headless: point and spot lights, the ambient light, and the shapes that cast
// shadows. Renderer2D::setLighting (mge_graphics) draws with it, and lightAt() tells the game how much light
// there is somewhere (is the player in the dark?). World units with y down, as in Camera2D: usually pixels.
namespace mge {

    class JobSystem;
    class Registry;

    // Component (with a Transform: position, and spots shine along its x axis)
    struct Light2D {
        glm::vec3 color{1.0f, 0.85f, 0.6f};
        float intensity = 1.0f;
        float range = 200.0f; // There it reaches 0: (1 − (d / range)²)²
        // Over the picture. Lower: the bumps of normal maps are seen more, and the light is narrower. 0: what
        // it shines on looks the same from all sides.
        float height = 60.0f;
        float innerAngle = 180.0f; // Spots: degrees from the direction with all the light…
        float outerAngle = 180.0f; // …and where it ends. 180: a point light
        float softness = 4.0f;     // Of the edges of its shadows, in world units
        bool castsShadow = true;
        bool enabled = true;
    };

    // Component (with a Transform): its light doesn't go through this shape
    struct Occluder2D {
        std::vector<glm::vec2> points; // Around the shape, or along a line
        bool closed = true;
        bool enabled = true;

        static Occluder2D box(const glm::vec2& halfSize);
        static Occluder2D circle(float radius, int sides = 16);
    };

    class Lighting2D {
    public:
        glm::vec3 ambient{0.15f}; // Everywhere, also in shadows
        // How deep light gets into the shapes that stop it, so that their edges are seen, in world units. It
        // doesn't get out at the other side of thin ones.
        float depth = 16.0f;
        int shadowResolution = 1024; // Directions around each light that casts shadows (64 to 4096)

        // Each frame: clear(), what is there now, and then build() or Renderer2D::setLighting()
        void clear();
        void add(const Light2D& light, const glm::vec2& position,
                 float direction = 0.0f); // Radians, clockwise
        void addOccluder(const glm::vec2* points, std::size_t count, bool closed = true);
        // The outline of the solid tiles from first to last (both included). Tile (0, 0) starts at origin.
        // Take some more than what the camera sees: a tile out of view can stop a light that is out of view.
        void addTiles(const glm::ivec2& first, const glm::ivec2& last, const glm::vec2& tileSize,
                      const std::function<bool(const glm::ivec2&)>& solid, const glm::vec2& origin = {});
        // Every enabled Light2D and Occluder2D with a Transform (WorldTransform when present)
        void gather(Registry& registry);

        // Finds out which lights reach which part of the view, and their shadows
        void build(const Rect2& view, JobSystem* jobs = nullptr);

        // After build(), in its view: the light on a surface that faces the camera, or with a normal (x
        // right, y down, z to the camera). Not clamped to 1.
        glm::vec3 lightAt(const glm::vec2& point, const glm::vec3& normal = {0.0f, 0.0f, 1.0f}) const;

        // What Renderer2D gives to mge/lighting2d.glsl
        struct GpuLight {
            glm::vec4 place;  // Position, range, height
            glm::vec4 color;  // × intensity; softness
            glm::vec4 cone;   // Direction, cosine of the inner and outer angle
            glm::vec4 shadow; // x: row in shadows(), or -1
        };
        static constexpr int kCellsX = 16;
        static constexpr int kCellsY = 9;
        const std::vector<GpuLight>& lights() const { return m_built; }
        // For each cell of the view, by rows: where its lights start in this list, and how many they are
        const std::vector<std::uint32_t>& cells() const { return m_cells; }
        // For each shadow and direction: where the light starts to get weaker, and where it ends
        const std::vector<glm::vec2>& shadows() const { return m_shadows; }
        const Rect2& view() const { return m_view; }
        int resolution() const { return m_resolution; } // Of the shadows, as built

    private:
        struct Segment {
            glm::vec2 a;
            glm::vec2 b;
        };
        void castShadows(const GpuLight& light, glm::vec2* row) const;
        float shadowAt(const GpuLight& light, const glm::vec2& offset, float distance) const;

        std::vector<GpuLight> m_added;
        std::vector<Segment> m_segments; // The shape is to their right, going from a to b (y down)
        std::vector<GpuLight> m_built;
        std::vector<std::uint32_t> m_cells;
        std::vector<glm::vec2> m_shadows;
        std::vector<glm::vec2> m_directions; // Of each column of the shadows
        std::vector<glm::vec2> m_outline;    // Scratch
        Rect2 m_view;
        int m_resolution = 0;
    };

} // namespace mge
