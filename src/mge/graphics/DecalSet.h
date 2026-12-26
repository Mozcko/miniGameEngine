#pragma once

#include <mge/core/Decals.h>
#include <mge/core/LocalLights.h>
#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/Texture2D.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mge {

    // What a Decal looks like. The textures are copied, so they may go away afterwards. With none: a box
    // full of the colour of the decal.
    struct DecalMaterial {
        const Texture2D* albedo = nullptr; // Its alpha says where there is something, for all of the below
        const Texture2D* normal = nullptr; // Tangent space, like MeshMaterial::normalTexture
        const Texture2D* metallicRoughness = nullptr; // glTF: g: roughness, b: metallic; times the next two
        float roughness = 1.0f;                       // For surfaces with Shading::Pbr
        float metallic = 0.0f;
        float normalScale = 1.0f;
        float albedoStrength = 1.0f; // 0: changes only the normal and the roughness, like a crack or water
        float emissive = 0.0f;       // How much of the colour shines by itself
    };

    struct DecalSettings {
        std::uint32_t textureSize = 256; // Every material has a square of this size in each of two textures
        float maxAnisotropy = 4.0f;      // Sharper on floors
    };

    // Decals (#524): pictures on whatever surfaces are inside their boxes, such as bullet holes, blood or
    // signs. They change the colour, normal and roughness of a surface before it is lit, so all lights and
    // shadows work on them as on the rest.
    //
    //     DecalSet decals(device);
    //     decals.setMaterial("bullet hole", {&albedo, &normal});
    //     placeDecal(registry, {"bullet hole", {0.1f, 0.1f, 0.1f}}, hit.point, hit.normal);
    //     // Each frame:
    //     decals.update(registry);  // Before renderer.begin()
    //     renderer.setDecals(&decals);
    //
    // MeshRenderer keeps a list of them for each part of the view, as with the lights: up to 126 there, and
    // 65536 altogether.
    class DecalSet {
    public:
        explicit DecalSet(GpuDevice& device, const DecalSettings& settings = {});
        bool valid() const { return m_color && m_surface && m_sampler && m_buffer; }

        // Adds a material, or changes the one with that name. False if the GPU can't (logged)
        bool setMaterial(const std::string& name, const DecalMaterial& material);
        bool hasMaterial(const std::string& name) const { return m_materials.count(name) != 0; }

        // Takes over the Decal components. Those with a material that there isn't are left out (logged once)
        void update(Registry& registry);
        // Without components: in the order in which they cover each other
        void update(const std::vector<PlacedDecal>& decals);

        std::size_t count() const { return m_bounds.size(); }

        // For MeshRenderer
        const std::vector<LocalLight>& bounds() const { return m_bounds; } // As lights that reach the box
        SDL_GPUTexture* colorTexture() const { return m_color.get(); }
        SDL_GPUTexture* surfaceTexture() const { return m_surface.get(); }
        SDL_GPUSampler* sampler() const { return m_sampler.get(); }
        SDL_GPUBuffer* buffer() const { return m_buffer.get(); }

    private:
        struct Material {
            std::uint32_t layer = 0;
            glm::vec4 surface{1.0f, 0.0f, 0.0f, 1.0f}; // Roughness, metallic, emissive, albedo strength
            float normalScale = 0.0f;
        };
        struct Data; // DecalData in decals.glsl

        bool reserveLayers(std::uint32_t count);
        bool reserve(std::size_t count);
        GpuTexture createArray(std::uint32_t size, std::uint32_t layers) const;
        bool createPipeline();

        GpuDevice& m_device;
        DecalSettings m_settings;
        GpuGraphicsPipeline m_pack; // Created with the first material
        GpuTexture m_color;         // Premultiplied by its alpha
        GpuTexture m_surface;       // Normal xy, roughness, metallic
        std::uint32_t m_layers = 0; // That fit
        Texture2D m_white;
        GpuSampler m_sampler;
        GpuBuffer m_buffer;
        GpuTransferBuffer m_staging;
        std::size_t m_capacity = 0;
        std::unordered_map<std::string, Material> m_materials;
        std::vector<PlacedDecal> m_placed;
        std::vector<LocalLight> m_bounds;
        std::vector<std::string> m_missing; // Already logged
    };

} // namespace mge
