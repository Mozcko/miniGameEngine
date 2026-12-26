#pragma once

#include <mge/core/ColorVision.h>
#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>

#include <SDL3/SDL_gpu.h>

namespace mge {

    // Copies a finished image through a ColorVision (#535). GpuModule::setColorVision does it for the window
    class ColorVisionFilter {
    public:
        ColorVisionFilter(GpuDevice& device, SDL_GPUTextureFormat targetFormat);
        bool valid() const { return m_pipeline && m_nearest; }

        // Both of the same size; source can be sampled (createRenderTarget)
        void apply(CommandBuffer& cmd, SDL_GPUTexture* source, SDL_GPUTexture* target,
                   const ColorVision& vision) const;

    private:
        GpuGraphicsPipeline m_pipeline;
        GpuSampler m_nearest;
    };

} // namespace mge
