#pragma once

#include <mge/core/View.h>
#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>

#include <cstdint>

namespace mge {

    // The image that a scene has so far and its depth buffer, where shaders can read them while it goes on
    // (#526): for refraction and screen-space reflections. MeshRenderer has these.
    class SceneCopy {
    public:
        explicit SceneCopy(GpuDevice& device) : m_device(&device) {}

        // The part `rect` of a color and a depth target, outside of any pass; the rest stays as it was. Both
        // targets can be sampled. False = failed (logged once)
        bool update(CommandBuffer& cmd, SDL_GPUTexture* color, SDL_GPUTexture* depth, std::uint32_t width,
                    std::uint32_t height, const PixelRect& rect);

        // RGBA16F with mips, for reflections of rough surfaces; the depth is R32F. They only grow: the image
        // is in their first pixels
        const GpuTexture& color() const { return m_color; }
        const GpuTexture& depth() const { return m_depth; }
        SDL_GPUSampler* sampler() const { return m_sampler.get(); }
        std::uint32_t width() const { return m_width; }
        std::uint32_t height() const { return m_height; }
        std::uint32_t mips() const { return m_mips; }

    private:
        bool prepare(std::uint32_t width, std::uint32_t height);

        GpuDevice* m_device;
        GpuComputePipeline m_pipeline;
        GpuTexture m_color;
        GpuTexture m_depth;
        GpuSampler m_sampler;
        std::uint32_t m_width = 0;
        std::uint32_t m_height = 0;
        std::uint32_t m_mips = 1;
        bool m_failed = false;
    };

} // namespace mge
