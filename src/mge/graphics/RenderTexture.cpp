#include <mge/graphics/RenderTexture.h>

#include <mge/core/Log.h>
#include <mge/gpu/CommandBuffer.h>

#include <algorithm>
#include <utility>

namespace mge {

    RenderTexture::RenderTexture(GpuDevice& device, std::uint32_t width, std::uint32_t height, bool mipmaps)
        : m_device(&device) {
        if (width == 0 || height == 0) return;
        m_depth = device.createDepthTarget(width, height, true);
        m_target = device.createRenderTarget(width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        m_texture = Texture2D::blank(device, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, mipmaps);
        if (!*this) MGE_LOG_ERROR("Graphics", "Failed to create a ", width, "x", height, " RenderTexture");
    }

    bool RenderTexture::setFormat(SDL_GPUTextureFormat format) {
        if (!*this) return false;
        if (format == this->format()) return true;
        GpuTexture target = m_device->createRenderTarget(width(), height(), format);
        Texture2D texture = Texture2D::blank(*m_device, width(), height(), format, m_texture.levels() > 1);
        if (!target || !texture) return false;
        m_target = std::move(target);
        m_texture = std::move(texture);
        return true;
    }

    void RenderTexture::finish(CommandBuffer& cmd, bool mirrored) {
        if (!*this || !cmd) return;
        // Texture2D has its first row at the bottom
        SDL_GPUBlitInfo blit{};
        blit.source.texture = m_target.get();
        blit.source.w = width();
        blit.source.h = height();
        blit.destination.texture = m_texture.gpu().get();
        blit.destination.w = width();
        blit.destination.h = height();
        blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
        blit.flip_mode = mirrored ? SDL_FLIP_HORIZONTAL_AND_VERTICAL : SDL_FLIP_VERTICAL;
        blit.filter = SDL_GPU_FILTER_NEAREST;
        SDL_BlitGPUTexture(cmd.get(), &blit);
        if (m_texture.levels() > 1) SDL_GenerateMipmapsForGPUTexture(cmd.get(), m_texture.gpu().get());
    }

} // namespace mge
