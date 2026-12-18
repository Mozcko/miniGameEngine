#pragma once

#include <mge/gpu/GpuDevice.h>
#include <mge/procgen/Image.h>

#include <SDL3/SDL_gpu.h>

#include <cstdint>

namespace mge {

    // Reads an RGBA8 or BGRA8 colour texture back into an Image (blocks until the GPU is done; for captures
    // and tests). Other formats give an empty image.
    Image downloadImage(GpuDevice& device, const GpuTexture& texture, std::uint32_t width,
                        std::uint32_t height, SDL_GPUTextureFormat format);

} // namespace mge
