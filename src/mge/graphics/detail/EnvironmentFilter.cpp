#include <mge/graphics/detail/EnvironmentFilter.h>

#include <shaders/env_irradiance_comp.h>
#include <shaders/env_specular_comp.h>

#include <glm/glm.hpp>

#include <algorithm>

namespace mge::detail {

    namespace {
        struct SpecularParams {
            glm::vec4 face;
            glm::vec4 samples;
        };
    } // namespace

    std::uint32_t EnvironmentFilter::log2Floor(std::uint32_t v) {
        std::uint32_t r = 0;
        while (v > 1) {
            v >>= 1;
            ++r;
        }
        return r;
    }

    GpuComputePipeline EnvironmentFilter::makePipeline(GpuDevice& device, const ShaderCode& code,
                                                       std::uint32_t samplers) {
        ComputePipelineDesc desc;
        desc.bytecode = code;
        desc.threadcountX = kGroupSize;
        desc.threadcountY = kGroupSize;
        desc.samplers = samplers;
        desc.readwriteStorageTextures = 1;
        desc.uniformBuffers = 1;
        return device.createComputePipeline(desc);
    }

    ComputePass EnvironmentFilter::beginWrite(CommandBuffer& cmd, const GpuTexture& target,
                                              std::uint32_t layer, std::uint32_t mip) {
        StorageTextureBinding binding(target.get());
        binding.layer = layer;
        binding.mipLevel = mip;
        return cmd.beginComputePass(&binding, 1);
    }

    EnvironmentFilter::EnvironmentFilter(GpuDevice& device)
        : m_irradiance(makePipeline(device, shaders::kEnvIrradianceComp, 1)),
          m_specular(makePipeline(device, shaders::kEnvSpecularComp, 1)) {}

    void EnvironmentFilter::irradiance(CommandBuffer& cmd, const Source& source, const GpuTexture& target,
                                       std::uint32_t firstLayer, std::uint32_t mip,
                                       std::uint32_t size) const {
        // Sum over a mip of at most 8 × 8 texels per face: exact for that mip, and cheap
        const std::uint32_t mips = log2Floor(source.size) + 1;
        const std::uint32_t sourceMip = mips > 4 ? mips - 4 : 0;
        const std::uint32_t sourceSize = std::max(source.size >> sourceMip, 1u);
        const SDL_GPUTextureSamplerBinding binding{source.cube->get(), source.sampler};
        for (std::uint32_t face = 0; face < 6; ++face) {
            ComputePass pass = beginWrite(cmd, target, firstLayer + face, mip);
            pass.bindPipeline(m_irradiance);
            pass.bindSamplers(0, &binding, 1);
            pass.pushUniform(0, glm::vec4(float(face), float(size), float(sourceSize), float(sourceMip)));
            pass.dispatch(groups(size), groups(size));
        }
    }

    void EnvironmentFilter::specular(CommandBuffer& cmd, const Source& source, const GpuTexture& target,
                                     std::uint32_t firstLayer, std::uint32_t mip, std::uint32_t size,
                                     float roughness, std::uint32_t samples) const {
        const SDL_GPUTextureSamplerBinding binding{source.cube->get(), source.sampler};
        for (std::uint32_t face = 0; face < 6; ++face) {
            ComputePass pass = beginWrite(cmd, target, firstLayer + face, mip);
            pass.bindPipeline(m_specular);
            pass.bindSamplers(0, &binding, 1);
            const SpecularParams params{glm::vec4(float(face), float(size), roughness, float(source.size)),
                                        glm::vec4(float(samples), float(log2Floor(source.size)), 0.0f, 0.0f)};
            pass.pushUniform(0, params);
            pass.dispatch(groups(size), groups(size));
        }
    }

} // namespace mge::detail
