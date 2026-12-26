#pragma once

#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>

#include <cstdint>

namespace mge::detail {

    // The compute shaders that make lighting out of a cubemap (#364): for EnvironmentMap and
    // ReflectionProbes. `source` has a full mip chain, and `size` pixels on the sides of its faces; the
    // targets are cubemaps, or arrays of them, in RGBA16F, whose faces begin at layer `firstLayer`.
    class EnvironmentFilter {
    public:
        struct Source {
            const GpuTexture* cube = nullptr;
            SDL_GPUSampler* sampler = nullptr; // Trilinear
            std::uint32_t size = 0;
        };

        explicit EnvironmentFilter(GpuDevice& device);
        bool valid() const { return m_irradiance && m_specular; }

        // Light on a surface that faces each direction; size: of the faces of mip `mip`
        void irradiance(CommandBuffer& cmd, const Source& source, const GpuTexture& target,
                        std::uint32_t firstLayer, std::uint32_t mip, std::uint32_t size) const;
        // What a surface of that roughness mirrors
        void specular(CommandBuffer& cmd, const Source& source, const GpuTexture& target,
                      std::uint32_t firstLayer, std::uint32_t mip, std::uint32_t size, float roughness,
                      std::uint32_t samples) const;

        static constexpr std::uint32_t kGroupSize = 8;
        static constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        static std::uint32_t groups(std::uint32_t size) { return (size + kGroupSize - 1) / kGroupSize; }
        static std::uint32_t log2Floor(std::uint32_t v);
        static GpuComputePipeline makePipeline(GpuDevice& device, const ShaderCode& code,
                                               std::uint32_t samplers);
        // One compute pass that writes a mip of a layer
        static ComputePass beginWrite(CommandBuffer& cmd, const GpuTexture& target, std::uint32_t layer,
                                      std::uint32_t mip);

    private:
        GpuComputePipeline m_irradiance;
        GpuComputePipeline m_specular;
    };

} // namespace mge::detail
