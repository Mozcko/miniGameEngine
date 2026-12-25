#pragma once

// Software occlusion culling (#367, headless): occluders are rasterized into a small CPU depth buffer, a
// max-depth pyramid (hierarchical Z) is built from it, and bounding boxes are tested against the pyramid.
// Chosen over a GPU Hi-Z of the previous frame because SDL GPU has no indirect draw count (GPU-side culling
// would still need a read-back, i.e. a stall or a frame of latency) and because it stays deterministic and
// testable without a GPU. Occluders should be conservative (inside the real geometry: walls, terrain,
// building boxes); anything may be tested.
//
//   OcclusionBuffer occlusion;                     // 256×128 by default
//   occlusion.begin(viewProjection);               // Z in [0, 1] (perspectiveRH_ZO)
//   occlusion.addOccluder(Aabb{…});                // or addOccluder(box, model), addTriangles(…)
//   occlusion.finish();                            // Builds the pyramid
//   if (occlusion.isVisible(worldBounds)) draw…

#include <mge/core/math/Geometry.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace mge {

    class JobSystem;

    struct OcclusionStats {
        std::uint32_t occluderTriangles = 0; // Triangles rasterized since begin()
        std::uint32_t tested = 0;            // isVisible calls since begin()
        std::uint32_t culled = 0;            // …that returned false
    };

    class OcclusionBuffer {
    public:
        explicit OcclusionBuffer(int width = 256, int height = 128);

        // Clears the buffer for a new view. Depth 1 = far (nothing drawn).
        void begin(const glm::mat4& viewProjection);
        // World-space triangles (any winding; both faces occlude)
        void addTriangles(const glm::vec3* positions, std::size_t vertexCount,
                          const glm::mat4& model = glm::mat4(1.0f));
        void addTriangles(const std::vector<glm::vec3>& positions, const std::uint32_t* indices,
                          std::size_t indexCount, const glm::mat4& model = glm::mat4(1.0f));
        // A solid box (12 triangles), optionally transformed
        void addOccluder(const Aabb& box, const glm::mat4& model = glm::mat4(1.0f));
        // Builds the max-depth pyramid; isVisible before finish() sees only what was already rasterized
        void finish();

        // False only when the whole box lies behind rasterized occluders. Boxes crossing the near plane or
        // outside the view are reported visible (frustum culling is a separate step).
        bool isVisible(const Aabb& worldBox) const;
        bool isVisible(const Aabb& localBox, const glm::mat4& model) const;
        bool isVisible(const Sphere& sphere) const;
        // Whether each one is in the frustum (null = any place) and visible in the buffer (null = no buffer):
        // visible[i] = 1 or 0. Those with a negative radius, for unknown bounds, always are. The threads of
        // `jobs` (null = this one) share out the work, with the same result (#497).
        static void findVisible(const Sphere* spheres, std::size_t count, const Frustum* frustum,
                                const OcclusionBuffer* occlusion, std::uint8_t* visible,
                                JobSystem* jobs = nullptr);

        int width() const { return m_width; }
        int height() const { return m_height; }
        // Depth at pixel (x, y) of level 0 (y down, like a framebuffer)
        float depthAt(int x, int y) const { return m_levels[0][std::size_t(y * m_width + x)]; }
        const OcclusionStats& stats() const { return m_stats; }

    private:
        bool hides(const Aabb& localBox, const glm::mat4& model) const; // Without counting it
        void rasterize(const glm::vec4& a, const glm::vec4& b, const glm::vec4& c);
        void rasterizeClipped(glm::vec4 a, glm::vec4 b, glm::vec4 c);

        int m_width;
        int m_height;
        glm::mat4 m_viewProjection{1.0f};
        std::vector<std::vector<float>>
            m_levels; // Level 0 = full resolution; each next level halves both sides
        std::vector<glm::ivec2> m_levelSizes;
        bool m_built = false;
        mutable OcclusionStats m_stats;
    };

} // namespace mge
