#pragma once

#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>

#include <glm/glm.hpp>

#include <cstdint>

namespace mge {

    // Fog with a body (#527): the sun, through its shadow map, and the local lights are seen in it as shafts
    // and halos. For MeshRenderer::setVolumetricFog; Lighting's own fog is a colour that grows with distance.
    struct VolumetricFogSettings {
        bool enabled = false;
        float density = 0.02f;          // Of the light that is lost in each metre (extinction)
        glm::vec3 color = {1, 1, 1};    // Of the light that it sends on; darker = smoke
        float anisotropy = 0.4f;        // Where to: 0 = everywhere, towards 1 = on ahead (a glow around the sun)
        float sun = 1.0f;               // How much of each light is seen in it
        float localLights = 1.0f;
        float ambient = 1.0f;
        float baseHeight = 0.0f;        // Up to there it is this dense
        float heightFalloff = 0.0f;     // Above, exp(-falloff × metres): 0 = the same everywhere
        float distance = 80.0f;         // Metres; what is farther away gets the fog up to there
        float noise = 0.0f;             // Banks of fog: 0 = even, 1 = with holes
        float noiseSize = 8.0f;         // Metres
        glm::vec3 wind = {0.5f, 0, 0};  // Metres per second
        glm::uvec3 size = {160, 90, 64}; // Cells across, up and into the picture (up to 512, 512 and 256)
        std::uint32_t samples = 2;      // In each cell, up to 16: more for thin shafts
    };

    // The fog that one camera sees, on the GPU: cells that hold the light and the extinction between them and the
    // camera (fog_scatter.comp, fog_integrate.comp), which the shaders of all materials read (mge/fog.glsl).
    // MeshRenderer has one.
    class VolumetricFog {
    public:
        // Matches the members in lighting.glsl and sky.frag
        struct Uniform {
            glm::mat4 clip{1.0f};
            glm::vec4 depth{0.0f};
            glm::vec4 slices{0.0f}; // No fog
        };
        // What lights it: the resources and uniforms of mge/lighting.glsl
        struct Light {
            struct Block {
                const void* data = nullptr;
                std::uint32_t size = 0;
            };
            SDL_GPUTextureSamplerBinding shadowMap{};
            SDL_GPUBuffer* localLights = nullptr;
            SDL_GPUBuffer* clusters = nullptr;
            Block lighting;
            Block localLighting;
            Block shadows;
        };

        explicit VolumetricFog(GpuDevice& device);
        bool valid() const { return m_none && m_sampler; }

        // Outside of any pass. False = failed (logged once): there is no fog
        bool update(CommandBuffer& cmd, const VolumetricFogSettings& settings, double time,
                    const glm::mat4& viewProjection, const Light& light);
        void clear() { m_uniform = {}; } // No fog from here on

        const Uniform& uniform() const { return m_uniform; }
        SDL_GPUTextureSamplerBinding texture() const {
            return {(m_uniform.slices.x > 0.0f ? m_volume : m_none).get(), m_sampler.get()};
        }

    private:
        bool prepare(const glm::uvec3& size);

        GpuDevice* m_device;
        GpuComputePipeline m_scatter;
        GpuComputePipeline m_integrate;
        GpuTexture m_scattering;
        GpuTexture m_volume;
        GpuTexture m_none; // One cell, bound while there is no fog
        GpuSampler m_sampler;
        glm::uvec3 m_size{0};
        Uniform m_uniform;
        bool m_failed = false;
    };

} // namespace mge
