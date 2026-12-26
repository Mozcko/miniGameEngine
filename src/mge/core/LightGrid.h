#pragma once

#include <mge/core/LocalLights.h>
#include <mge/core/math/Geometry.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

// Clustered lighting (#520), headless: what a camera sees, cut into 16 × 9 × 24 cells (clusters). Each one
// lists the local lights that may reach it, and a pixel only adds up the ones of its own cluster. This is
// the math of the cells; mge_graphics fills them in a compute shader (light_clusters.comp).
namespace mge {

    constexpr glm::uvec3 kLightGridSize{16u, 9u, 24u}; // Across, up and into the picture
    constexpr std::uint32_t kLightClusterCount = kLightGridSize.x * kLightGridSize.y * kLightGridSize.z;

    class LightGrid {
    public:
        // Sees nothing: every point is outside
        LightGrid() = default;
        // The grid reaches from the nearest to the farthest of these lights. Perspective, orthographic and
        // off-axis (mirror) cameras with Z in [0, 1]; a matrix that can't be inverted sees nothing.
        LightGrid(const glm::mat4& viewProjection, const std::vector<LocalLight>& lights);

        bool empty() const { return !(m_far > m_start); }
        // The light may reach something that the camera sees
        bool visible(const LocalLight& light) const;
        // Index of the cluster around a point that the camera sees (x + y * 16 + z * 16 * 9), or
        // kLightClusterCount: no light reaches it
        std::uint32_t clusterAt(const glm::vec3& world) const;

        // Clusters are boxes in the space of the camera: x right, y up, z into the picture, from origin()
        Aabb clusterBounds(const glm::uvec3& cluster) const;
        glm::vec3 toView(const glm::vec3& world) const { return m_axes * (world - m_origin); }
        glm::vec3 directionToView(const glm::vec3& direction) const { return m_axes * direction; }
        const glm::vec3& origin() const { return m_origin; }

        // For the shaders
        const glm::mat4& clip() const { return m_clip; }           // World to clip space
        const glm::vec4& depthPlane() const { return m_depth; }    // dot(it, (world, 1)) = depth
        const glm::mat3& unproject() const { return m_unproject; } // (NDC.xy × w, depth) to view space
        bool perspective() const { return m_perspective; }         // w is the depth; else 1
        float startDepth() const { return m_start; }
        float nearDepth() const { return m_near; } // The first slice ends at near × (far / near)^(1/24)
        float farDepth() const { return m_far; }
        // Slice of a depth = floor(f × x + y), f = log2(depth) in perspective, else the depth
        const glm::vec2& slices() const { return m_slices; }

    private:
        float sliceDepth(std::uint32_t slice) const; // Where it begins

        glm::mat4 m_clip{1.0f};
        glm::vec4 m_depth{0.0f, 0.0f, 0.0f, 0.0f};
        glm::mat3 m_axes{1.0f};
        glm::mat3 m_unproject{1.0f};
        glm::vec3 m_origin{0.0f};
        glm::vec2 m_slices{0.0f};
        Frustum m_frustum{};
        float m_start = 0.0f;
        float m_near = 0.0f; // What the slices are counted from: the start, but not too close to the camera
        float m_far = 0.0f;
        bool m_perspective = false;
    };

    // Whether a light may reach a box, both in the same space. Never says no to one that does
    bool lightReaches(const LocalLight& light, const Aabb& box);

} // namespace mge
