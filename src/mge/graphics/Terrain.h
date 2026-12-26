#pragma once

#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/RenderQueue.h>
#include <mge/graphics/Texture2D.h>
#include <mge/graphics/detail/MaterialLayers.h>
#include <mge/procgen/Heightfield.h>
#include <mge/procgen/SplatMap.h>
#include <mge/procgen/TerrainLod.h>

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace mge {

    // One of the materials of a Terrain. The textures are copied, so they may go away afterwards; none are
    // needed: then it is a plain colour.
    struct TerrainLayer {
        const Texture2D* albedo = nullptr;
        const Texture2D* normal = nullptr;            // Tangent space, like MeshMaterial::normalTexture
        const Texture2D* metallicRoughness = nullptr; // glTF: g: roughness, b: metallic; times those below
        glm::vec3 color{1.0f};                        // Times the texture
        float tileSize = 4.0f;                        // In the world, for one copy of the picture
        float roughness = 1.0f;                       // With Shading::Pbr
        float metallic = 0.0f;
        float normalScale = 1.0f;
        bool triplanar =
            false; // Also seen from the sides, for cliffs: from above, it would be stretched there
    };

    struct TerrainSettings {
        // Up to how many samples from the camera all of them are drawn; twice as far, every second one, and
        // so on. At least 96
        float detail = 128.0f;
        std::uint32_t textureSize = 512; // Every layer has a square of this size in each of two textures
        float maxAnisotropy = 8.0f;
        Shading shading = Shading::Lambert;
        bool receivesDecals = true;
        float variation = 0.0f; // Brighter and darker patches (0 to 1), so that one doesn't see it repeat
        float variationSize = 40.0f;
    };

    // Draws a Heightfield (#525), with less detail farther away and without cracks or jumps, in one draw call
    // for each 960 patches of 512 triangles. The materials are blended by a SplatMap.
    //
    //     Terrain terrain(device);
    //     terrain.setHeightfield(field);  // std::shared_ptr: MeshCollider::setHeightfield takes the same
    //     terrain.setSplatMap(splat);
    //     terrain.setLayer(0, {&grass});
    //     // Each frame:
    //     terrain.update();       // Before renderer.begin(): uploads what was edited since the last time
    //     renderer.draw(terrain); // And pass.draw(terrain, cameraPosition) for the shadows
    //
    // The camera that decides about the detail is the one of MeshRenderer::setCamera: give it the position.
    class Terrain {
    public:
        static constexpr int kLayers = SplatMap::kLayers;

        explicit Terrain(GpuDevice& device, const TerrainSettings& settings = {});
        bool valid() const { return m_layers.valid() && m_indices && m_nearest && m_linear; }

        void setHeightfield(std::shared_ptr<const Heightfield> field);
        const std::shared_ptr<const Heightfield>& heightfield() const { return m_field; }
        // Where each layer is; without one, everything is layer 0
        void setSplatMap(std::shared_ptr<const SplatMap> splat);
        const std::shared_ptr<const SplatMap>& splatMap() const { return m_splat; }
        // False if there is no such layer, or if the GPU can't (logged). Layers never set are white
        bool setLayer(int index, const TerrainLayer& layer);

        // textureSize and maxAnisotropy stay as they were in the constructor
        void setSettings(const TerrainSettings& settings);
        const TerrainSettings& settings() const { return m_settings; }

        // Brings the GPU up to date. False if there is nothing to draw, or if the GPU can't (logged once)
        bool update(JobSystem* jobs = nullptr);
        bool ready() const { return m_ready; }

        // --- For MeshRenderer and ShadowPass ---

        struct GroundUniform;
        void pushMaterial(CommandBuffer& cmd) const; // Fragment slot 3
        struct Textures {
            SDL_GPUTextureSamplerBinding color, surface, splat, normals;
        };
        Textures textures() const;
        // Draws what is in the frustum, with vertex slot 0 and the pipeline that is bound; returns the
        // number of patches
        std::uint32_t draw(CommandBuffer& cmd, SDL_GPURenderPass* pass, const glm::mat4& viewProjection,
                           const Frustum& frustum, const glm::vec3& camera, std::uint32_t& drawCalls) const;
        static GpuGraphicsPipeline createPipeline(GpuDevice& device, GraphicsPipelineDesc desc);
        static GpuShader createFragmentShader(GpuDevice& device);

    private:
        bool updateHeights(JobSystem* jobs);
        bool updateSplat();

        GpuDevice& m_device;
        TerrainSettings m_settings;
        detail::MaterialLayers m_layers;
        std::array<TerrainLayer, kLayers> m_look; // Their textures are not used any more
        std::array<bool, kLayers> m_bumps{};
        std::shared_ptr<const Heightfield> m_field;
        std::shared_ptr<const SplatMap> m_splat;
        GpuBuffer m_indices;
        GpuSampler m_nearest;
        GpuSampler m_linear;
        GpuTexture m_heights; // R32F
        GpuTexture m_normals; // RG16F
        GpuTexture m_weights; // 2 × RGBA8
        glm::ivec2 m_size{0};
        glm::ivec2 m_splatSize{0};
        std::uint64_t m_heightRevision = 0;
        std::uint64_t m_splatRevision = 0;
        bool m_newField = false;
        bool m_newSplat = true;
        bool m_ready = false;
        bool m_failed = false;
        std::vector<std::uint32_t> m_upload;
        mutable std::vector<TerrainLod::Patch> m_patches;
    };

} // namespace mge
