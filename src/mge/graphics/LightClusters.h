#pragma once

#include <mge/core/LightGrid.h>
#include <mge/core/LocalLights.h>
#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace mge {

    class ShadowMap;

    // Lights per cluster: the first ones of the list, if more reach it
    constexpr std::uint32_t kMaxLightsPerCluster = 126;

    // The local lights of one camera on the GPU (#520): those it may see, and for each cluster of a LightGrid
    // the ones that may reach it, listed by a compute shader. MeshRenderer has one; its shaders read it
    // (mge/lighting.glsl with MGE_LOCAL_LIGHTS).
    class LightClusters {
    public:
        // Matches the LocalLights block in lighting.glsl
        struct Uniform {
            glm::mat4 clip{1.0f};
            glm::vec4 depth{0.0f};
            glm::vec4 slices{0.0f, -1.0f, 0.0f, 0.0f}; // Empty: nothing is lit
            glm::vec4 options{0.0f};
            glm::vec4 decalSlices{0.0f, -1.0f, 0.0f, 0.0f}; // Of a second one, with the decals (#524)
        };

        explicit LightClusters(GpuDevice& device);
        bool valid() const { return m_pipeline && m_lights && m_clusters; }

        // Submits its own work, which comes before that of `frame`, so a pass may be open there. Shadows as
        // in MeshRenderer::setShadows. With no light in view nothing is submitted. Can be called again for
        // the next camera of the same frame once the draws of the last one are recorded.
        // The clusters name the lights by their place among those in view, which is where lights() has them;
        // allIndices: by their place in `lights`, for data that all cameras share.
        void build(CommandBuffer& frame, const std::vector<LocalLight>& lights,
                   const glm::mat4& viewProjection, const ShadowMap* shadows, bool allIndices = false);

        std::uint32_t lightCount() const { return static_cast<std::uint32_t>(m_visible.size()); } // In view
        const LightGrid& grid() const { return m_grid; }
        Uniform uniform() const;
        SDL_GPUBuffer* lights() const { return m_lights.get(); }
        const GpuBuffer& clusters() const { return m_clusters; }

    private:
        struct Light; // ClusteredLight in light_clusters.glsl

        bool reserve(std::uint32_t count);

        GpuDevice& m_device;
        GpuComputePipeline m_pipeline;
        GpuBuffer m_lights;
        GpuTransferBuffer m_staging;
        GpuBuffer m_clusters;
        std::uint32_t m_capacity = 0;
        LightGrid m_grid;
        std::vector<std::uint32_t> m_visible; // Indices of the last build's lights
    };

} // namespace mge
