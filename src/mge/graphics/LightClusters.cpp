#include <mge/graphics/LightClusters.h>

#include <mge/core/Log.h>
#include <mge/graphics/ShadowMap.h>

#include <shaders/light_clusters_comp.h>

#include <algorithm>
#include <cmath>

namespace mge {

    struct LightClusters::Light {
        glm::vec4 positionRange;
        glm::vec4 color;
        glm::vec4 direction;
        glm::vec4 shadow;
        glm::vec4 viewPosition;
        glm::vec4 viewDirection;
    };

    namespace {
        constexpr std::uint32_t kInitialLights = 64;
        constexpr std::uint32_t kMaxLights = 65536; // The lists hold 16 bits per light
        constexpr std::uint32_t kClusterBytes = 64 * sizeof(std::uint32_t); // MGE_LIGHT_CLUSTER_WORDS
        static_assert(kMaxLightsPerCluster * 2 + 4 <= kClusterBytes);

        // Matches Params in light_clusters.comp
        struct Params {
            glm::mat4 unproject;
            glm::vec4 depths;
            glm::uvec4 count;
        };
    } // namespace

    LightClusters::LightClusters(GpuDevice& device) : m_device(device) {
        ComputePipelineDesc desc;
        desc.bytecode = shaders::kLightClustersComp;
        desc.threadcountX = kLightGridSize.x;
        desc.threadcountY = kLightGridSize.y;
        desc.readonlyStorageBuffers = 1;
        desc.readwriteStorageBuffers = 1;
        desc.uniformBuffers = 1;
        m_pipeline = device.createComputePipeline(desc);
        m_clusters = device.createBuffer(SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE |
                                             SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ,
                                         kLightClusterCount * kClusterBytes);
        reserve(kInitialLights);
    }

    bool LightClusters::reserve(std::uint32_t count) {
        if (count <= m_capacity) return true;
        std::uint32_t capacity = std::max(m_capacity, kInitialLights);
        while (capacity < count) capacity *= 2;
        const auto bytes = static_cast<std::uint32_t>(capacity * sizeof(Light));
        GpuBuffer lights = m_device.createBuffer(
            SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, bytes);
        GpuTransferBuffer staging = m_device.createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes);
        if (!lights || !staging) return false; // Logged by the device
        m_lights = std::move(lights);
        m_staging = std::move(staging);
        m_capacity = capacity;
        return true;
    }

    void LightClusters::build(CommandBuffer& frame, const std::vector<LocalLight>& lights,
                              const glm::mat4& viewProjection, const ShadowMap* shadows, bool allIndices) {
        m_visible.clear();
        m_grid = LightGrid();
        if (lights.empty() || !valid()) return;
        const LightGrid grid(viewProjection, lights);
        const std::size_t end = allIndices ? std::min<std::size_t>(lights.size(), kMaxLights) : lights.size();
        for (std::size_t i = 0; i < end && m_visible.size() < kMaxLights; i++) {
            if (grid.visible(lights[i])) m_visible.push_back(static_cast<std::uint32_t>(i));
        }
        if (m_visible.empty()) return;
        const std::uint32_t count = lightCount();
        void* mapped =
            reserve(count) ? SDL_MapGPUTransferBuffer(m_device.get(), m_staging.get(), true) : nullptr;
        CommandBuffer cmd = mapped ? m_device.acquireCommandBuffer() : CommandBuffer();
        if (mapped) {
            Light* out = static_cast<Light*>(mapped);
            std::uint32_t place = 0;
            for (const std::uint32_t index : m_visible) {
                const LocalLight& l = lights[index];
                const ShadowedLight* shadowed = shadows ? shadows->findShadowed(l) : nullptr;
                Light light;
                light.positionRange = glm::vec4(l.position, l.range);
                light.color = glm::vec4(l.color, l.cosInner);
                light.direction = glm::vec4(l.direction, l.cosOuter);
                light.shadow = shadowed
                                   ? glm::vec4(float(shadowed->firstSlot), float(shadowed->tileCount), 0, 0)
                                   : glm::vec4(-1.0f, 0.0f, 0.0f, 0.0f);
                light.shadow.z = float(allIndices ? index : place++);
                light.viewPosition = glm::vec4(grid.toView(l.position), 0.0f);
                light.viewDirection = glm::vec4(grid.directionToView(l.direction),
                                                std::sqrt(std::max(1.0f - l.cosOuter * l.cosOuter, 0.0f)));
                *out++ = light;
            }
            SDL_UnmapGPUTransferBuffer(m_device.get(), m_staging.get());
        }
        if (!cmd) {
            MGE_LOG_ERROR("Graphics", "No memory for ", count, " local lights: they are left out");
            m_visible.clear();
            return;
        }
        {
            CopyPass copy = cmd.beginCopyPass();
            const SDL_GPUTransferBufferLocation source{m_staging.get(), 0};
            const SDL_GPUBufferRegion destination{m_lights.get(), 0,
                                                  static_cast<std::uint32_t>(count * sizeof(Light))};
            SDL_UploadToGPUBuffer(copy.get(), &source, &destination, true);
        }
        {
            Params params;
            params.unproject = glm::mat4(grid.unproject());
            params.depths = glm::vec4(grid.startDepth(), grid.nearDepth(), grid.farDepth(),
                                      grid.perspective() ? 1.0f : 0.0f);
            params.count = glm::uvec4(count, 0u, 0u, 0u);
            ComputePass pass = cmd.beginComputePass(m_clusters, true);
            pass.bindPipeline(m_pipeline);
            pass.bindStorageBuffers(0, m_lights);
            pass.pushUniform(0, params);
            pass.dispatch(1, 1, kLightGridSize.z);
        }
        frame.submitBefore(cmd, "light clusters");
        m_grid = grid;
    }

    LightClusters::Uniform LightClusters::uniform() const {
        Uniform u;
        if (m_visible.empty()) return u;
        u.clip = m_grid.clip();
        u.depth = m_grid.depthPlane();
        u.slices = glm::vec4(m_grid.startDepth(), m_grid.farDepth(), m_grid.slices());
        u.options.x = m_grid.perspective() ? 1.0f : 0.0f;
        return u;
    }

} // namespace mge
