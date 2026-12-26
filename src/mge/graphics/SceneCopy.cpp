#include <mge/graphics/SceneCopy.h>

#include <mge/core/Log.h>

#include <shaders/scene_copy_comp.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <utility>

namespace mge {

    namespace {
        constexpr std::uint32_t kGroupSize = 8;
        constexpr std::uint32_t kMaxMips = 7;
    } // namespace

    bool SceneCopy::prepare(std::uint32_t width, std::uint32_t height) {
        if (!m_pipeline) {
            ComputePipelineDesc desc;
            desc.bytecode = shaders::kSceneCopyComp;
            desc.threadcountX = desc.threadcountY = kGroupSize;
            desc.samplers = 2;
            desc.readwriteStorageTextures = 2;
            desc.uniformBuffers = 1;
            m_pipeline = m_device->createComputePipeline(desc);
            SDL_GPUSamplerCreateInfo sampler{};
            sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
            sampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
            sampler.address_mode_u = sampler.address_mode_v = sampler.address_mode_w =
                SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            sampler.max_lod = float(kMaxMips);
            m_sampler = m_device->createSampler(sampler);
        }
        if (m_pipeline && m_sampler && width <= m_width && height <= m_height) return true;
        const std::uint32_t w = std::max(width, m_width), h = std::max(height, m_height);
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        // COLOR_TARGET: SDL generates the mips with blits
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE |
                     SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        info.width = w;
        info.height = h;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        while (info.num_levels < kMaxMips && (std::max(w, h) >> info.num_levels) > 0) info.num_levels++;
        m_mips = info.num_levels;
        m_color = m_device->createTexture(info);
        info.format = SDL_GPU_TEXTUREFORMAT_R32_FLOAT;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
        info.num_levels = 1;
        m_depth = m_device->createTexture(info);
        m_width = w;
        m_height = h;
        return m_pipeline && m_sampler && m_color && m_depth;
    }

    bool SceneCopy::update(CommandBuffer& cmd, SDL_GPUTexture* color, SDL_GPUTexture* depth,
                           std::uint32_t width, std::uint32_t height, const PixelRect& rect) {
        if (m_failed || !cmd || !color || !depth || width == 0 || height == 0) return false;
        if (!prepare(width, height)) {
            MGE_LOG_ERROR("Graphics", "The GPU can't copy the scene: no refraction and screen reflections");
            m_failed = true;
            return false;
        }
        if (rect.width == 0 || rect.height == 0) return false;
        const StorageTextureBinding targets[2] = {StorageTextureBinding(m_color),
                                                  StorageTextureBinding(m_depth)};
        {
            ComputePass pass = cmd.beginComputePass(targets, 2);
            pass.bindPipeline(m_pipeline);
            const SDL_GPUTextureSamplerBinding sources[2] = {{color, m_sampler.get()},
                                                             {depth, m_sampler.get()}};
            pass.bindSamplers(0, sources, 2);
            pass.pushUniform(0, glm::uvec4(rect.x, rect.y, rect.width, rect.height));
            pass.dispatch((rect.width + kGroupSize - 1) / kGroupSize,
                          (rect.height + kGroupSize - 1) / kGroupSize);
        }
        if (m_mips > 1) SDL_GenerateMipmapsForGPUTexture(cmd.get(), m_color.get());
        return true;
    }

} // namespace mge
