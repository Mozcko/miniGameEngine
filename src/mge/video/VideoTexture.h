#pragma once

#include <mge/graphics/Texture2D.h>
#include <mge/video/VideoPlayer.h>

#include <cstdint>

namespace mge {

    // The picture of a VideoPlayer on the GPU (#532), for whatever draws a texture: the UI, a sprite or the
    // screen of a television in the scene. Release it before the device, in onShutdown. Needs mge_graphics.
    class VideoTexture {
    public:
        // Uploads it if it has changed: each frame, after video.update() and outside of render passes. false:
        // there is none yet
        bool update(GpuDevice& device, const VideoPlayer& video) {
            if (video.pixels().empty()) return static_cast<bool>(m_texture);
            if (m_texture && m_revision == video.revision()) return true;
            const std::uint32_t width = std::uint32_t(video.info().width);
            const std::uint32_t height = std::uint32_t(video.info().height);
            if (!m_texture || m_texture.width() != width || m_texture.height() != height)
                m_texture = Texture2D::fromPixels(device, width, height, video.pixels().data());
            else
                m_texture.updateRegion(device, 0, 0, width, height, video.pixels().data());
            m_revision = video.revision();
            return static_cast<bool>(m_texture);
        }

        const Texture2D& texture() const { return m_texture; } // Invalid until there is a picture
        explicit operator bool() const { return static_cast<bool>(m_texture); }

    private:
        Texture2D m_texture;
        std::uint64_t m_revision = 0;
    };

} // namespace mge
