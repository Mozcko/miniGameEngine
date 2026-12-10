#pragma once

#include <mge/core/LocalLights.h>
#include <mge/core/math/Geometry.h>
#include <mge/core/math/ShadowCascades.h>
#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/InstanceBuffer.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/RenderQueue.h>
#include <mge/graphics/Texture2D.h>

#include <functional>
#include <optional>

// Sun shadows (#211), the GPU part: a depth texture array with one layer per cascade, filled by a depth-only
// pass per cascade before the main pass. Per frame, before renderer.begin():
//
//     const ShadowCascades cascades =
//         computeShadowCascades(view, fovY, aspect, near, lighting.sunDirection, settings);
//     shadows.render(cmd, cascades, [&](ShadowPass& pass) { pass.draw(mesh, model); });
//     renderer.setShadows(&shadows); // MeshRenderer samples it
namespace mge {

    class ShadowMap;

    // The shadow map layer used by the shadowed spot light (#212); the sun keeps the layers before it
    inline constexpr int kSpotShadowLayer = kMaxShadowCascades - 1;

    // The casters of one cascade (valid inside ShadowMap::render's callback)
    class ShadowPass {
    public:
        int cascade() const { return m_cascade; } // Layer: a sun cascade, or kSpotShadowLayer
        bool spot() const { return m_cascade == kSpotShadowLayer; } // Drawing for the shadowed spot light
        // Culls casters that can't reach this cascade (e.g. instance lists)
        const Frustum& frustum() const { return m_frustum; }

        void draw(const GpuMesh& mesh, const glm::mat4& model, const Texture2D* cutoutTexture = nullptr,
                  bool cutout = false);
        void drawSkinned(const GpuMesh& mesh, const GpuBuffer& skin, const JointPalette& palette,
                         std::uint32_t firstJoint, std::uint32_t jointCount, const glm::mat4& model);
        void drawInstanced(const GpuMesh& mesh, const InstanceBuffer& instances, std::uint32_t first,
                           std::uint32_t count);
        // Skinned instancing (#214): instance i is posed by palette joints [firstJoint + i * jointCount, …)
        void drawSkinnedInstanced(const GpuMesh& mesh, const GpuBuffer& skin, const JointPalette& palette,
                                  std::uint32_t firstJoint, std::uint32_t jointCount,
                                  const InstanceBuffer& instances, std::uint32_t first, std::uint32_t count);
        // Opaque and cutout queue items (transparent ones don't cast)
        void submit(const RenderQueue& queue);
        std::uint32_t drawCalls() const { return m_drawCalls; }

    private:
        friend class ShadowMap;
        ShadowMap* m_owner = nullptr;
        CommandBuffer* m_cmd = nullptr;
        SDL_GPURenderPass* m_pass = nullptr;
        int m_cascade = 0;
        glm::mat4 m_viewProjection{1.0f};
        Frustum m_frustum;
        SDL_GPUGraphicsPipeline* m_bound = nullptr;
        std::uint32_t m_drawCalls = 0;
    };

    class ShadowMap {
    public:
        ShadowMap(GpuDevice& device, const ShadowSettings& settings);
        bool valid() const;

        // Changes resolution/cascade count (recreates the texture when needed)
        void setSettings(const ShadowSettings& settings);
        const ShadowSettings& settings() const { return m_settings; }

        // Records one depth pass per cascade; drawCasters runs once per cascade. Call before the main pass.
        // spot (#212, optional): one shadowed spot light (a flashlight, a lamp) rendered into the last layer
        // – drawCasters runs once more with pass.spot() true, and the sun is limited to kSpotShadowLayer
        // cascades. MeshRenderer shadows the light in its setLocalLights() list equal to it (same position,
        // direction and range). Point lights (no cone) are ignored here.
        void render(CommandBuffer& cmd, const ShadowCascades& cascades,
                    const std::function<void(ShadowPass&)>& drawCasters, const LocalLight* spot = nullptr);
        const std::optional<LocalLight>& spotLight() const { return m_spot; } // Of the last render()
        const glm::mat4& spotViewProjection() const { return m_spotViewProjection; }

        const ShadowCascades& cascades() const { return m_cascades; } // Of the last render()
        const GpuTexture& texture() const { return m_texture; }
        SDL_GPUSampler* compareSampler() const { return m_compare.get(); }
        std::uint32_t lastDrawCalls() const { return m_lastDrawCalls; }

    private:
        friend class ShadowPass;
        void createTexture();
        void renderLayer(CommandBuffer& cmd, int layer, const glm::mat4& viewProjection, bool cycle,
                         const std::function<void(ShadowPass&)>& drawCasters);

        GpuDevice& m_device;
        ShadowSettings m_settings;
        SDL_GPUTextureFormat m_format = SDL_GPU_TEXTUREFORMAT_INVALID;
        GpuTexture m_texture;
        GpuSampler m_compare;
        GpuSampler m_albedoSampler;
        Texture2D m_white;
        GpuGraphicsPipeline m_opaque, m_cutout, m_skinned, m_instanced, m_skinnedInstanced;
        ShadowCascades m_cascades;
        std::uint32_t m_lastDrawCalls = 0;
        std::optional<LocalLight> m_spot;
        glm::mat4 m_spotViewProjection{1.0f};
    };

} // namespace mge
