#pragma once

#include <mge/core/2d/Lighting2D.h>
#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/Batch2D.h>
#include <mge/graphics/Texture2D.h>

#include <cstdint>
#include <string_view>

namespace mge {

    // A font with its atlas already on the GPU. Move-only; release it before the device
    struct GpuFont {
        Font font;
        Texture2D texture;

        static GpuFont create(GpuDevice& device, Font font);
        bool valid() const { return font.valid() && static_cast<bool>(texture); }
    };

    // Immediate-mode 2D renderer in pixels (#42): UI, text, overlays. One vertex buffer per frame and one
    // draw call per batch command (texture or scissor change). Per-frame usage, after the 3D scene:
    //   ui.begin(frame.width, frame.height, scale);    // scale: physical pixels per logical pixel (DPI)
    //   ui.rect(...); ui.text({10, 10}, "FPS: 60", color); ...
    //   ui.flush(*frame.cmd, frame.swapchain);         // draws on top (does not clear the image)
    // Coordinates in logical pixels: origin at top-left, y pointing down; size() = logical size.
    class Renderer2D : public Batch2D {
    public:
        Renderer2D(GpuDevice& device, SDL_GPUTextureFormat colorFormat);

        bool valid() const { return m_pipeline && m_nearest && m_linear && m_white && m_builtin.valid(); }

        // Starts a frame: clears the batch. width/height in physical pixels; scale > 0
        void begin(std::uint32_t width, std::uint32_t height, float scale = 1.0f);
        glm::vec2 size() const { return m_logicalSize; }
        float scale() const { return m_scale; }

        // Light for everything of this frame that is not setLit(false) (#529), after begin(). Builds
        // `lighting` for what the camera sees. What is drawn has to go through the same camera
        // (worldToScreen).
        void setLighting(Lighting2D& lighting, const Camera2D& camera, JobSystem* jobs = nullptr);

        // Text with the embedded 8x8 font (integer scale = crisp pixels) or another font
        using Batch2D::text;
        glm::vec2 text(const glm::vec2& pos, std::string_view str, const glm::vec4& color,
                       float scale = 1.0f, const TextEffects& effects = {}) {
            return text(m_builtin, pos, str, color, scale, effects);
        }
        glm::vec2 text(const GpuFont& font, const glm::vec2& pos, std::string_view str,
                       const glm::vec4& color, float scale = 1.0f, const TextEffects& effects = {}) {
            return Batch2D::text(font.font, &font.texture, pos, str, color, scale, effects);
        }
        const GpuFont& builtinFont() const { return m_builtin; }

        // Sorts the layers (sortLayers), uploads the batch and draws it onto target (loads existing
        // contents). Must call begin() again afterwards
        void flush(CommandBuffer& cmd, SDL_GPUTexture* target);

        // From the last flush
        std::uint32_t drawCalls() const { return m_drawCalls; }
        std::uint32_t vertexCount() const { return m_vertexCount; }

    private:
        // Matches ui_lit.vert and lighting2d.glsl
        struct LitView {
            glm::vec4 axes{1.0f, 0.0f, 0.0f, 1.0f}; // Logical pixels → world
            glm::vec4 origin{0.0f};
        };
        struct LitUniform {
            glm::vec4 view{0.0f};    // Its corner in the world, 1 / size
            glm::vec4 ambient{0.0f}; // w: columns of the shadows
            glm::ivec4 cells{1, 1, 0, 0};
        };
        bool uploadStorage(GpuBuffer& buffer, std::uint32_t& capacity, const void* data, std::size_t size);

        GpuDevice& m_device;
        GpuGraphicsPipeline m_pipeline;
        GpuSampler m_nearest;
        GpuSampler m_linear;
        Texture2D m_white;
        GpuFont m_builtin;
        GpuBuffer m_buffer;
        std::uint32_t m_capacity = 0; // Vertices
        std::uint32_t m_width = 0;
        std::uint32_t m_height = 0;
        float m_scale = 1.0f;
        glm::vec2 m_logicalSize{0.0f};
        std::uint32_t m_drawCalls = 0;
        std::uint32_t m_vertexCount = 0;

        // Lights: made at the first setLighting
        GpuGraphicsPipeline m_litPipeline;
        SDL_GPUTextureFormat m_format;
        bool m_litFailed = false;
        bool m_hasLighting = false; // In this frame
        LitView m_litView;
        LitUniform m_litUniform;
        GpuBuffer m_lights;
        GpuBuffer m_cells;
        GpuBuffer m_shadows;
        std::uint32_t m_lightsCapacity = 0; // Bytes
        std::uint32_t m_cellsCapacity = 0;
        std::uint32_t m_shadowsCapacity = 0;
    };
}
