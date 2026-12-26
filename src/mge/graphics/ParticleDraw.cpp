#include <mge/graphics/ParticleDraw.h>

#include <mge/core/Log.h>
#include <mge/graphics/MeshRenderer.h>

#include <shaders/particle_frag.h>
#include <shaders/particle_vert.h>

#include <algorithm>
#include <cmath>

namespace mge {

    void drawParticles2D(Batch2D& batch, const ParticleEmitter& emitter,
                         const ParticleDraw2DOptions& options) {
        const glm::ivec2 grid = glm::max(options.sheetGrid, glm::ivec2(1));
        const glm::vec2 cell(1.0f / float(grid.x), 1.0f / float(grid.y));
        const Particle* particles = emitter.particles();
        for (std::size_t i = 0; i < emitter.aliveCount(); ++i) {
            const Particle& p = particles[i];
            const glm::vec3 world = emitter.worldPosition(p);
            const glm::vec2 center = glm::vec2(world.x, world.y) * options.pixelsPerUnit + options.offset;
            const float size = emitter.sizeOf(p) * options.pixelsPerUnit;
            const glm::vec4 color = emitter.colorOf(p);
            if (size <= 0.0f || color.a <= 0.0f) continue;
            if (!options.texture) {
                batch.rect(center - glm::vec2(size * 0.5f), glm::vec2(size), color);
                continue;
            }
            const int frame = emitter.frameOf(p) % (grid.x * grid.y);
            const glm::ivec2 cellIndex(frame % grid.x, frame / grid.x);
            SpriteDraw draw;
            draw.position = center;
            draw.size = glm::vec2(size);
            draw.rotation = p.rotation;
            // Texture2D convention: v up, so row 0 (top of the image) is the highest v range
            draw.uvMin = glm::vec2(float(cellIndex.x) * cell.x, 1.0f - float(cellIndex.y + 1) * cell.y);
            draw.uvMax = draw.uvMin + cell;
            draw.tint = color;
            draw.nearest = options.nearest;
            batch.sprite(options.texture, draw);
        }
    }

    // 32×32 soft dot: alpha = (1 − r²)², white
    Texture2D makeParticleDot(GpuDevice& device) {
        constexpr int kSize = 32;
        std::vector<std::uint8_t> rgba(kSize * kSize * 4);
        for (int y = 0; y < kSize; ++y)
            for (int x = 0; x < kSize; ++x) {
                const float dx = (float(x) + 0.5f) / kSize * 2.0f - 1.0f;
                const float dy = (float(y) + 0.5f) / kSize * 2.0f - 1.0f;
                const float f = std::clamp(1.0f - (dx * dx + dy * dy), 0.0f, 1.0f);
                std::uint8_t* p = &rgba[std::size_t(y * kSize + x) * 4];
                p[0] = p[1] = p[2] = 255;
                p[3] = std::uint8_t(std::lround(f * f * 255.0f));
            }
        return Texture2D::fromPixels(device, kSize, kSize, rgba.data());
    }

    void bindParticleTextures(CommandBuffer& cmd, SDL_GPURenderPass* pass,
                              const SDL_GPUTextureSamplerBinding& texture, const VolumetricFog& fog,
                              ParticleBlend blend) {
        struct {
            VolumetricFog::Uniform fog;
            glm::vec4 options;
        } const uniform{fog.uniform(), glm::vec4(blend == ParticleBlend::Additive ? 0.0f : 1.0f, 0, 0, 0)};
        SDL_PushGPUFragmentUniformData(cmd.get(), 0, &uniform, sizeof(uniform));
        const SDL_GPUTextureSamplerBinding bindings[2] = {texture, fog.texture()};
        SDL_BindGPUFragmentSamplers(pass, 0, bindings, 2);
    }

    ParticleRenderer::ParticleRenderer(GpuDevice& device, SDL_GPUTextureFormat colorFormat)
        : m_device(device) {
        ShaderResources vertexResources;
        vertexResources.uniformBuffers = 1;
        ShaderResources fragmentResources;
        fragmentResources.samplers = 2; // The second one: volumetric fog (#527)
        fragmentResources.uniformBuffers = 1;
        const GpuShader vertex = device.createShader(shaders::kParticleVert, vertexResources);
        const GpuShader fragment = device.createShader(shaders::kParticleFrag, fragmentResources);
        GraphicsPipelineDesc desc;
        desc.vertexShader = &vertex;
        desc.fragmentShader = &fragment;
        desc.colorFormat = colorFormat;
        desc.depthFormat = device.depthFormat();
        desc.depthWrite = false;
        desc.depthClip = true;
        desc.cullMode = SDL_GPU_CULLMODE_NONE;
        desc.blend = BlendMode::Alpha;
        m_alpha = device.createGraphicsPipeline(desc);
        desc.blend = BlendMode::Additive;
        m_additive = device.createGraphicsPipeline(desc);
        SDL_GPUSamplerCreateInfo sampler{};
        sampler.min_filter = SDL_GPU_FILTER_LINEAR;
        sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
        sampler.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_sampler = device.createSampler(sampler);
        m_dot = makeParticleDot(device);
        if (!valid()) MGE_LOG_ERROR("Graphics", "Failed to create ParticleRenderer");
    }

    void ParticleRenderer::clear() {
        m_vertices.clear();
        m_batches.clear();
    }

    void ParticleRenderer::add(const ParticleEmitter& emitter, const glm::vec3& cameraPosition,
                               const glm::vec3& cameraRight, const glm::vec3& cameraUp,
                               const ParticleBillboardOptions& options) {
        const std::size_t alive = emitter.aliveCount();
        if (alive == 0) return;
        const ParticleBlend blend = emitter.desc().blend;
        const Particle* particles = emitter.particles();
        m_order.clear();
        for (std::size_t i = 0; i < alive; ++i) {
            const float d = blend == ParticleBlend::Alpha && options.sortBackToFront
                                ? glm::distance(emitter.worldPosition(particles[i]), cameraPosition)
                                : 0.0f;
            m_order.emplace_back(-d, std::uint32_t(i));
        }
        if (blend == ParticleBlend::Alpha && options.sortBackToFront)
            std::stable_sort(m_order.begin(), m_order.end(),
                             [](const auto& a, const auto& b) { return a.first < b.first; }); // Far first

        const glm::ivec2 grid = glm::max(options.sheetGrid, glm::ivec2(1));
        const glm::vec2 cell(1.0f / float(grid.x), 1.0f / float(grid.y));
        const auto first = std::uint32_t(m_vertices.size());
        for (const auto& [unused, index] : m_order) {
            (void)unused;
            const Particle& p = particles[index];
            const glm::vec4 color = emitter.colorOf(p);
            const float half = emitter.sizeOf(p) * 0.5f;
            if (half <= 0.0f || color.a <= 0.0f) continue;
            const glm::vec3 center = emitter.worldPosition(p);
            const float c = std::cos(p.rotation), s = std::sin(p.rotation);
            const glm::vec3 right = (cameraRight * c + cameraUp * s) * half;
            const glm::vec3 up = (cameraUp * c - cameraRight * s) * half;
            const int frame = emitter.frameOf(p) % (grid.x * grid.y);
            const glm::vec2 uv0(float(frame % grid.x) * cell.x, 1.0f - float(frame / grid.x + 1) * cell.y);
            const glm::vec2 uv1 = uv0 + cell;
            const glm::vec3 normal(0.0f);
            const GpuVertex bl{center - right - up, normal, color, {uv0.x, uv0.y}};
            const GpuVertex br{center + right - up, normal, color, {uv1.x, uv0.y}};
            const GpuVertex tr{center + right + up, normal, color, {uv1.x, uv1.y}};
            const GpuVertex tl{center - right + up, normal, color, {uv0.x, uv1.y}};
            m_vertices.insert(m_vertices.end(), {bl, br, tr, bl, tr, tl});
        }
        const auto count = std::uint32_t(m_vertices.size()) - first;
        if (count == 0) return;
        const Texture2D* texture = options.texture && *options.texture ? options.texture : &m_dot;
        if (!m_batches.empty() && m_batches.back().blend == blend && m_batches.back().texture == texture)
            m_batches.back().count += count;
        else
            m_batches.push_back({blend, texture, first, count});
    }

    void ParticleRenderer::flush(MeshRenderer& renderer) {
        m_drawCalls = 0;
        const VolumetricFog& fog = renderer.prepareVolumetricFog();
        SDL_GPURenderPass* pass = renderer.currentPass();
        CommandBuffer* cmd = renderer.currentCommandBuffer();
        const auto count = std::uint32_t(m_vertices.size());
        if (!pass || !cmd || count == 0 || !valid()) {
            clear();
            return;
        }
        if (count > m_capacity) {
            m_capacity = std::max(count, m_capacity * 2);
            m_buffer = m_device.createBuffer(SDL_GPU_BUFFERUSAGE_VERTEX,
                                             m_capacity * std::uint32_t(sizeof(GpuVertex)));
        }
        if (!m_device.uploadToBuffer(m_buffer, m_vertices.data(), count * std::uint32_t(sizeof(GpuVertex)),
                                     true)) {
            clear();
            return;
        }
        const glm::mat4& viewProjection = renderer.viewProjection();
        SDL_GPUBufferBinding binding{m_buffer.get(), 0};
        for (const Batch& b : m_batches) {
            SDL_BindGPUGraphicsPipeline(pass, b.blend == ParticleBlend::Additive ? m_additive.get()
                                                                                 : m_alpha.get());
            SDL_PushGPUVertexUniformData(cmd->get(), 0, &viewProjection, sizeof(viewProjection));
            SDL_BindGPUVertexBuffers(pass, 0, &binding, 1);
            bindParticleTextures(*cmd, pass, {b.texture->gpu().get(), m_sampler.get()}, fog, b.blend);
            SDL_DrawGPUPrimitives(pass, b.count, 1, b.first, 0);
            ++m_drawCalls;
        }
        renderer.resetBoundPipeline(); // The next mesh re-binds its pipeline and uniforms
        clear();
    }

} // namespace mge
