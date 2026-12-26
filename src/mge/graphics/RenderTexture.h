#pragma once

#include <mge/graphics/Texture2D.h>

#include <cstdint>

namespace mge {

    class CommandBuffer;

    // A texture that is drawn into (#528): a minimap, a mirror, a screen in the game. texture() is one like
    // any other, for meshes, materials and 2D images, and its address stays the same. It is black until the
    // first finish(), and shows the last finished image while the next one is drawn: so a mirror may show
    // itself.
    //
    //     renderer.begin(cmd, view, clearColor); …; renderer.end();
    //     view.finish(cmd);
    //     renderer.begin(cmd, swapchain, …); renderer.draw(screenMesh, model, &view.texture());
    class RenderTexture {
    public:
        RenderTexture() = default;
        // mipmaps: for one that is seen from far away. Sample it with a TextureSampler that has them on.
        RenderTexture(GpuDevice& device, std::uint32_t width, std::uint32_t height, bool mipmaps = false);

        std::uint32_t width() const { return m_texture.width(); }
        std::uint32_t height() const { return m_texture.height(); }
        SDL_GPUTextureFormat format() const { return m_texture.format(); }
        const Texture2D& texture() const { return m_texture; }
        explicit operator bool() const { return m_target && m_depth && m_texture; }

        // MeshRenderer::begin does this: from here on it is in the format of the renderer that draws it (HDR
        // for a scene with post-processing). False = failed.
        bool setFormat(SDL_GPUTextureFormat format);
        // For passes of your own: what they draw into
        SDL_GPUTexture* target() const { return m_target.get(); }
        SDL_GPUTexture* depth() const { return m_depth.get(); }
        // After the passes: their image becomes the one of texture(). mirrored: with left and right swapped
        // (mirrorCamera).
        void finish(CommandBuffer& cmd, bool mirrored = false);

    private:
        GpuDevice* m_device = nullptr;
        GpuTexture m_target;
        GpuTexture m_depth;
        Texture2D m_texture;
    };

} // namespace mge
