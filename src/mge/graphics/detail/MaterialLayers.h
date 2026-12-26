#pragma once

#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/Texture2D.h>

#include <cstdint>

namespace mge::detail {

    // The textures of several materials in two texture arrays, so that a shader can pick any of them: colour,
    // and normal (xy), roughness and metallic together. For DecalSet (#524) and Terrain (#525).
    class MaterialLayers {
    public:
        MaterialLayers(GpuDevice& device, std::uint32_t textureSize, float maxAnisotropy, bool repeat);
        bool valid() const { return m_color && m_surface && m_sampler; }

        struct Textures { // Those that are nullptr count as white, or as flat
            const Texture2D* albedo = nullptr;
            const Texture2D* normal = nullptr;
            const Texture2D* metallicRoughness = nullptr;
            bool premultiply = false; // The colour by its alpha
        };
        // Copies them into a layer, scaled to the size of the arrays, which grow when needed
        bool set(std::uint32_t layer, const Textures& textures);

        SDL_GPUTexture* color() const { return m_color.get(); }
        SDL_GPUTexture* surface() const { return m_surface.get(); }
        SDL_GPUSampler* sampler() const { return m_sampler.get(); }

    private:
        bool reserve(std::uint32_t count);
        GpuTexture createArray(std::uint32_t size, std::uint32_t layers) const;
        bool createPipeline();

        GpuDevice& m_device;
        std::uint32_t m_size;
        GpuGraphicsPipeline m_pack; // Created with the first material
        GpuTexture m_color;
        GpuTexture m_surface;
        std::uint32_t m_layers = 0; // That fit
        Texture2D m_white;
        GpuSampler m_sampler;
    };

} // namespace mge::detail
