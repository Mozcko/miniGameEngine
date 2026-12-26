#pragma once

#include <mge/core/LocalLights.h>
#include <mge/core/ShadowAtlas.h>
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
#include <vector>

// Sun shadows (#211), the GPU part: a depth texture array with one layer per cascade, filled by a depth-only
// pass per cascade before the main pass. Per frame, before renderer.begin():
//
//     const ShadowCascades cascades =
//         computeShadowCascades(view, fovY, aspect, near, lighting.sunDirection, settings);
//     shadows.render(cmd, cascades, [&](ShadowPass& pass) { pass.draw(mesh, model); });
//     renderer.setShadows(&shadows); // MeshRenderer samples it
//
// Local lights (#365): pass the frame's light list (and the camera position) to render(); the shadow-casting
// ones (LocalLight::castsShadow) that matter most get tiles in an atlas layer after the cascades (a spot one
// tile, a point light six: a cube), and MeshRenderer shadows the same lights in its setLocalLights() list.
namespace mge {

    class GpuScene;
    class ShadowMap;
    class Terrain;

    // Texture layer of the local-light shadow atlas; the sun's cascades use the layers before it
    inline constexpr int kShadowAtlasLayer = kMaxShadowCascades;
    // #212's name for the layer local-light shadows go to (now the atlas)
    inline constexpr int kSpotShadowLayer = kShadowAtlasLayer;

    // A light that got shadow tiles in the last ShadowMap::render()
    struct ShadowedLight {
        LocalLight light;
        int firstSlot = 0; // Into ShadowMap::slotViewProjection/slotRect: tileCount consecutive slots
        int tileCount = 0; // 1 (spot) or 6 (point: +X, −X, +Y, −Y, +Z, −Z)
    };

    // The casters of one cascade (valid inside ShadowMap::render's callback)
    class ShadowPass {
    public:
        int cascade() const { return m_cascade; }  // Layer: a sun cascade, or kShadowAtlasLayer
        bool spot() const { return m_light >= 0; } // Drawing for a local light's shadow (#212 name)
        int light() const { return m_light; }      // Index into render()'s light list; −1 for the sun
        int face() const { return m_face; }        // Cube face of a point light (0–5), 0 for a spot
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
        // The objects of a scene that reach this cascade (#521). False if the GPU can't (logged)
        bool submit(GpuScene& scene);
        // A terrain (#525), as seen from the camera of the main pass: its levels of detail depend on it. False
        // if it isn't ready, or if the GPU can't (logged)
        bool draw(const Terrain& terrain, const glm::vec3& cameraPosition);
        std::uint32_t drawCalls() const { return m_drawCalls; }

    private:
        friend class ShadowMap;
        ShadowMap* m_owner = nullptr;
        CommandBuffer* m_cmd = nullptr;
        SDL_GPURenderPass* m_pass = nullptr;
        int m_cascade = 0;
        int m_light = -1;
        int m_face = 0;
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
        // As MeshRenderer::setGpuScene, for ShadowPass::submit(queue). Not owned; nullptr = off
        void setGpuScene(GpuScene* scene) { m_gpuScene = scene; }

        // Records one depth pass per cascade (drawCasters runs once per cascade), then the local-light atlas
        // (#365): up to settings().localLights lights of `lights` with castsShadow get tiles
        // (ShadowAtlasAllocator: by priority from `camera`, stable across frames) and drawCasters runs once
        // per tile with pass.spot() true. MeshRenderer shadows the lights of its setLocalLights() list equal
        // to them (same id, or same position, direction and range). Call before the main pass.
        void render(CommandBuffer& cmd, const ShadowCascades& cascades,
                    const std::function<void(ShadowPass&)>& drawCasters,
                    const std::vector<LocalLight>& lights, const glm::vec3& camera);
        // The sun only, or the sun and one shadowed spot light (#212; a point light is shadowed too)
        void render(CommandBuffer& cmd, const ShadowCascades& cascades,
                    const std::function<void(ShadowPass&)>& drawCasters, const LocalLight* spot = nullptr);

        // Of the last render()
        const std::vector<ShadowedLight>& shadowedLights() const { return m_shadowed; }
        // The shadowed light matching a light of the frame's list, or nullptr
        const ShadowedLight* findShadowed(const LocalLight& light) const;
        int slotCount() const { return int(m_slotViewProjection.size()); }
        const glm::mat4& slotViewProjection(int slot) const {
            return m_slotViewProjection[std::size_t(slot)];
        }
        // Atlas tile of a slot in texture coordinates: xy offset, zw size (row 0 at the top)
        const glm::vec4& slotRect(int slot) const { return m_slotRect[std::size_t(slot)]; }
        const ShadowAtlasAllocator& atlas() const { return m_atlas; }
        // #212 compatibility: the first shadowed spot light and its view-projection
        const std::optional<LocalLight>& spotLight() const { return m_spot; }
        const glm::mat4& spotViewProjection() const { return m_spotViewProjection; }

        const ShadowCascades& cascades() const { return m_cascades; } // Of the last render()
        const GpuTexture& texture() const { return m_texture; }
        SDL_GPUSampler* compareSampler() const { return m_compare.get(); }
        std::uint32_t lastDrawCalls() const { return m_lastDrawCalls; }

    private:
        friend class ShadowPass;
        void createTexture();
        GraphicsPipelineDesc pipelineDesc() const;
        void renderLayer(CommandBuffer& cmd, int layer, const glm::mat4& viewProjection, bool cycle,
                         const std::function<void(ShadowPass&)>& drawCasters);
        void renderAtlas(CommandBuffer& cmd, bool cycle, const std::function<void(ShadowPass&)>& drawCasters);
        void beginPass(ShadowPass& pass, CommandBuffer& cmd, SDL_GPURenderPass* gpuPass, int layer,
                       const glm::mat4& viewProjection);

        GpuDevice& m_device;
        ShadowSettings m_settings;
        SDL_GPUTextureFormat m_format = SDL_GPU_TEXTUREFORMAT_INVALID;
        GpuTexture m_texture;
        GpuSampler m_compare;
        GpuSampler m_albedoSampler;
        Texture2D m_white;
        GpuGraphicsPipeline m_opaque, m_cutout, m_skinned, m_instanced, m_skinnedInstanced, m_scene,
            m_sceneCutout;
        GpuGraphicsPipeline m_terrain; // On first use
        GpuScene* m_gpuScene = nullptr;
        ShadowCascades m_cascades;
        std::uint32_t m_lastDrawCalls = 0;
        std::optional<LocalLight> m_spot;
        glm::mat4 m_spotViewProjection{1.0f};
        ShadowAtlasAllocator m_atlas;
        std::vector<ShadowedLight> m_shadowed;
        std::vector<int> m_slotLight; // Index into render()'s light list, per slot
        std::vector<glm::mat4> m_slotViewProjection;
        std::vector<glm::vec4> m_slotRect;
    };

} // namespace mge
