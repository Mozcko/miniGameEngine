#include <mge/gpu/FrameCapture.h>

#include <mge/core/Log.h>

#include <vector>

namespace mge {

    Image downloadImage(GpuDevice& device, const GpuTexture& texture, std::uint32_t width,
                        std::uint32_t height, SDL_GPUTextureFormat format) {
        const bool bgra = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM ||
                          format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
        const bool rgba = format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM ||
                          format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB;
        if (!bgra && !rgba) {
            MGE_LOG_ERROR("Gpu", "downloadImage: unsupported texture format ", int(format));
            return {};
        }
        const std::vector<std::uint8_t> pixels = device.downloadTexture(texture, width, height);
        if (pixels.size() != std::size_t(width) * height * 4) return {};
        Image image(width, height);
        constexpr float kScale = 1.0f / 255.0f;
        for (std::uint32_t y = 0; y < height; ++y)
            for (std::uint32_t x = 0; x < width; ++x) {
                const std::uint8_t* p = &pixels[(std::size_t(y) * width + x) * 4];
                image.set(int(x), int(y),
                          {float(p[bgra ? 2 : 0]) * kScale, float(p[1]) * kScale,
                           float(p[bgra ? 0 : 2]) * kScale, float(p[3]) * kScale});
            }
        return image;
    }

} // namespace mge
