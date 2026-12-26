#pragma once

#include <mge/core/Particles.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/Batch2D.h>
#include <mge/graphics/Texture2D.h>
#include <mge/graphics/VolumetricFog.h>

#include <glm/glm.hpp>

#include <vector>

// Drawing particles (#213). 2D: one Batch2D quad per particle (x/y of the particle position, y down, in the
// batch's logical pixels after `pixelsPerUnit` and `offset`). 3D: ParticleRenderer draws camera-facing
// billboards inside a MeshRenderer pass, with alpha or additive blending.
namespace mge {

    class MeshRenderer;

    struct ParticleDraw2DOptions {
        const Texture2D* texture = nullptr; // nullptr: plain coloured squares (no rotation)
        glm::ivec2 sheetGrid{1, 1}; // Sprite-sheet columns × rows (frames row by row from the top-left)
        float pixelsPerUnit = 1.0f;
        glm::vec2 offset{0.0f}; // Added after scaling (camera / screen placement)
        bool nearest = false;
    };

    // Appends the living particles (oldest first is not guaranteed). Additive emitters are drawn with alpha
    // blending here (Batch2D has one blend mode); bright colours with low alpha look close.
    void drawParticles2D(Batch2D& batch, const ParticleEmitter& emitter,
                         const ParticleDraw2DOptions& options = {});

    struct ParticleBillboardOptions {
        const Texture2D* texture = nullptr; // nullptr: soft round dots (built-in texture)
        glm::ivec2 sheetGrid{1, 1};
        bool sortBackToFront = true; // Alpha emitters only (additive order doesn't matter)
    };

    // The soft round dot of particles without a texture: white, transparent towards the edge
    Texture2D makeParticleDot(GpuDevice& device);
    // What particle.frag takes: the texture of the particles, and the fog between them and the camera (#527)
    void bindParticleTextures(CommandBuffer& cmd, SDL_GPURenderPass* pass,
                              const SDL_GPUTextureSamplerBinding& texture, const VolumetricFog& fog,
                              ParticleBlend blend);

    // 3D particles: add() every emitter after the opaque geometry, then flush() inside the MeshRenderer pass
    // (one vertex upload per frame; one draw per run of emitters sharing blend mode and texture). Particles
    // are depth-tested against the scene but don't write depth.
    class ParticleRenderer {
    public:
        ParticleRenderer(GpuDevice& device, SDL_GPUTextureFormat colorFormat);
        bool valid() const { return m_alpha && m_additive && m_sampler && m_dot; }

        // cameraPosition: for sorting; cameraRight/Up: the billboard axes (e.g. inverse(view) columns 0 and
        // 1)
        void add(const ParticleEmitter& emitter, const glm::vec3& cameraPosition,
                 const glm::vec3& cameraRight, const glm::vec3& cameraUp,
                 const ParticleBillboardOptions& options = {});
        void flush(MeshRenderer& renderer);
        void clear();

        std::size_t quadCount() const { return m_vertices.size() / 6; }
        std::uint32_t drawCalls() const { return m_drawCalls; } // In the last flush
        const std::vector<GpuVertex>& vertices() const { return m_vertices; }

    private:
        struct Batch {
            ParticleBlend blend;
            const Texture2D* texture;
            std::uint32_t first;
            std::uint32_t count;
        };
        GpuDevice& m_device;
        GpuGraphicsPipeline m_alpha;
        GpuGraphicsPipeline m_additive;
        GpuSampler m_sampler;
        Texture2D m_dot; // Soft radial dot for untextured particles
        GpuBuffer m_buffer;
        std::uint32_t m_capacity = 0;
        std::vector<GpuVertex> m_vertices;
        std::vector<Batch> m_batches;
        std::vector<std::pair<float, std::uint32_t>> m_order; // Scratch for sorting
        std::uint32_t m_drawCalls = 0;
    };

} // namespace mge
