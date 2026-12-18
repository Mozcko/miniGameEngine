#include <mge/graphics/ShadowMap.h>

#include <mge/core/Log.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

#include <shaders/mesh_instanced_vert.h>
#include <shaders/mesh_skinned_instanced_vert.h>
#include <shaders/mesh_skinned_vert.h>
#include <shaders/mesh_vert.h>
#include <shaders/shadow_cutout_frag.h>
#include <shaders/shadow_frag.h>

namespace mge {

    namespace {
        // Same uniform layouts as the mesh vertex shaders (viewProjection = the light's)
        struct Transforms {
            glm::mat4 viewProjection;
            glm::mat4 model;
            glm::vec4 material;
            glm::vec4 flash; // Unused by the shadow pass
        };
        struct SkinnedTransforms {
            glm::mat4 viewProjection;
            glm::mat4 model;
            glm::vec4 material;
            glm::uvec4 skin;
            glm::vec4 flash;
        };
        struct InstancedTransforms {
            glm::mat4 viewProjection;
            glm::vec4 material;
            glm::uvec4 range;
            glm::vec4 flash;
        };
        struct SkinnedInstancedTransforms {
            glm::mat4 viewProjection;
            glm::vec4 material;
            glm::uvec4 range;
            glm::uvec4 skin;
            glm::vec4 flash;
        };

        SDL_GPUTextureFormat pickShadowFormat(GpuDevice& device) {
            const SDL_GPUTextureUsageFlags usage =
                SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
            for (SDL_GPUTextureFormat f : {SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTUREFORMAT_D16_UNORM})
                if (SDL_GPUTextureSupportsFormat(device.get(), f, SDL_GPU_TEXTURETYPE_2D_ARRAY, usage))
                    return f;
            return SDL_GPU_TEXTUREFORMAT_INVALID;
        }
    } // namespace

    // --- ShadowPass ---

    void ShadowPass::draw(const GpuMesh& mesh, const glm::mat4& model, const Texture2D* cutoutTexture,
                          bool cutout) {
        if (!m_pass || mesh.empty()) return;
        SDL_GPUGraphicsPipeline* pipeline = cutout ? m_owner->m_cutout.get() : m_owner->m_opaque.get();
        if (pipeline != m_bound) {
            SDL_BindGPUGraphicsPipeline(m_pass, pipeline);
            m_bound = pipeline;
        }
        if (cutout) {
            const Texture2D& albedo = cutoutTexture && *cutoutTexture ? *cutoutTexture : m_owner->m_white;
            SDL_GPUTextureSamplerBinding binding{albedo.gpu().get(), m_owner->m_albedoSampler.get()};
            SDL_BindGPUFragmentSamplers(m_pass, 0, &binding, 1);
        }
        const Transforms transforms{m_viewProjection, model, glm::vec4(0.0f), glm::vec4(0.0f)};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));
        SDL_GPUBufferBinding vertices{mesh.vertices.get(), 0};
        SDL_GPUBufferBinding indices{mesh.indices.get(), 0};
        SDL_BindGPUVertexBuffers(m_pass, 0, &vertices, 1);
        SDL_BindGPUIndexBuffer(m_pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass, mesh.indexCount, 1, 0, 0, 0);
        ++m_drawCalls;
    }

    void ShadowPass::drawSkinned(const GpuMesh& mesh, const GpuBuffer& skin, const JointPalette& palette,
                                 std::uint32_t firstJoint, std::uint32_t jointCount, const glm::mat4& model) {
        if (!m_pass || mesh.empty() || !skin || !palette.valid() || jointCount == 0) return;
        if (std::uint64_t(firstJoint) + jointCount > palette.capacity()) return;
        SDL_GPUGraphicsPipeline* pipeline = m_owner->m_skinned.get();
        if (pipeline != m_bound) {
            SDL_BindGPUGraphicsPipeline(m_pass, pipeline);
            m_bound = pipeline;
        }
        const SkinnedTransforms transforms{m_viewProjection, model, glm::vec4(0.0f),
                                           glm::uvec4(firstJoint, jointCount, 0u, 0u), glm::vec4(0.0f)};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));
        SDL_GPUBuffer* storage = palette.buffer().get();
        SDL_BindGPUVertexStorageBuffers(m_pass, 0, &storage, 1);
        const SDL_GPUBufferBinding vertices[2] = {{mesh.vertices.get(), 0}, {skin.get(), 0}};
        SDL_GPUBufferBinding indices{mesh.indices.get(), 0};
        SDL_BindGPUVertexBuffers(m_pass, 0, vertices, 2);
        SDL_BindGPUIndexBuffer(m_pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass, mesh.indexCount, 1, 0, 0, 0);
        ++m_drawCalls;
    }

    void ShadowPass::drawInstanced(const GpuMesh& mesh, const InstanceBuffer& instances, std::uint32_t first,
                                   std::uint32_t count) {
        if (!m_pass || mesh.empty() || count == 0 || !instances.valid()) return;
        if (std::uint64_t(first) + count > instances.size()) return;
        SDL_GPUGraphicsPipeline* pipeline = m_owner->m_instanced.get();
        if (pipeline != m_bound) {
            SDL_BindGPUGraphicsPipeline(m_pass, pipeline);
            m_bound = pipeline;
        }
        const InstancedTransforms transforms{m_viewProjection, glm::vec4(0.0f),
                                             glm::uvec4(first, count, 0u, 0u), glm::vec4(0.0f)};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));
        SDL_GPUBuffer* storage = instances.buffer().get();
        SDL_BindGPUVertexStorageBuffers(m_pass, 0, &storage, 1);
        SDL_GPUBufferBinding vertices{mesh.vertices.get(), 0};
        SDL_GPUBufferBinding indices{mesh.indices.get(), 0};
        SDL_BindGPUVertexBuffers(m_pass, 0, &vertices, 1);
        SDL_BindGPUIndexBuffer(m_pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass, mesh.indexCount, count, 0, 0, 0);
        ++m_drawCalls;
    }

    void ShadowPass::drawSkinnedInstanced(const GpuMesh& mesh, const GpuBuffer& skin,
                                          const JointPalette& palette, std::uint32_t firstJoint,
                                          std::uint32_t jointCount, const InstanceBuffer& instances,
                                          std::uint32_t first, std::uint32_t count) {
        if (!m_pass || mesh.empty() || !skin || !palette.valid() || jointCount == 0 || count == 0 ||
            !instances.valid())
            return;
        if (std::uint64_t(first) + count > instances.size() ||
            std::uint64_t(firstJoint) + std::uint64_t(jointCount) * count > palette.capacity())
            return;
        SDL_GPUGraphicsPipeline* pipeline = m_owner->m_skinnedInstanced.get();
        if (pipeline != m_bound) {
            SDL_BindGPUGraphicsPipeline(m_pass, pipeline);
            m_bound = pipeline;
        }
        const SkinnedInstancedTransforms transforms{
            m_viewProjection, glm::vec4(0.0f), glm::uvec4(first, count, 0u, 0u),
            glm::uvec4(firstJoint, jointCount, 0u, 0u), glm::vec4(0.0f)};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));
        SDL_GPUBuffer* storage[2] = {palette.buffer().get(), instances.buffer().get()};
        SDL_BindGPUVertexStorageBuffers(m_pass, 0, storage, 2);
        const SDL_GPUBufferBinding vertices[2] = {{mesh.vertices.get(), 0}, {skin.get(), 0}};
        SDL_GPUBufferBinding indices{mesh.indices.get(), 0};
        SDL_BindGPUVertexBuffers(m_pass, 0, vertices, 2);
        SDL_BindGPUIndexBuffer(m_pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass, mesh.indexCount, count, 0, 0, 0);
        ++m_drawCalls;
    }

    void ShadowPass::submit(const RenderQueue& queue) {
        for (const DrawItem& item : queue.items()) {
            if (!item.mesh || item.pass == MeshPass::Transparent) continue;
            if (item.mesh->boundsRadius > 0.0f && !m_frustum.intersects(worldBounds(*item.mesh, item.model)))
                continue;
            draw(*item.mesh, item.model, item.texture, item.pass == MeshPass::Cutout);
        }
    }

    // --- ShadowMap ---

    ShadowMap::ShadowMap(GpuDevice& device, const ShadowSettings& settings)
        : m_device(device), m_settings(settings) {
        m_format = pickShadowFormat(device);
        if (m_format == SDL_GPU_TEXTUREFORMAT_INVALID) {
            MGE_LOG_ERROR("Graphics", "No depth format usable for shadow maps");
            return;
        }
        createTexture();

        SDL_GPUSamplerCreateInfo compare{};
        compare.min_filter = SDL_GPU_FILTER_LINEAR;
        compare.mag_filter = SDL_GPU_FILTER_LINEAR;
        compare.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        compare.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        compare.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        compare.enable_compare = true;
        compare.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
        m_compare = device.createSampler(compare);
        SDL_GPUSamplerCreateInfo albedo{};
        albedo.min_filter = SDL_GPU_FILTER_NEAREST;
        albedo.mag_filter = SDL_GPU_FILTER_NEAREST;
        albedo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        albedo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        albedo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_albedoSampler = device.createSampler(albedo);
        m_white = Texture2D::white(device);

        ShaderResources vertexResources;
        vertexResources.uniformBuffers = 1;
        ShaderResources storageResources;
        storageResources.uniformBuffers = 1;
        storageResources.storageBuffers = 1;
        ShaderResources cutoutResources;
        cutoutResources.samplers = 1;
        const GpuShader meshVertex = device.createShader(shaders::kMeshVert, vertexResources);
        const GpuShader skinnedVertex = device.createShader(shaders::kMeshSkinnedVert, storageResources);
        const GpuShader instancedVertex = device.createShader(shaders::kMeshInstancedVert, storageResources);
        ShaderResources twoStorageResources = storageResources;
        twoStorageResources.storageBuffers = 2;
        const GpuShader skinnedInstancedVertex =
            device.createShader(shaders::kMeshSkinnedInstancedVert, twoStorageResources);
        const GpuShader depthOnly = device.createShader(shaders::kShadowFrag, ShaderResources{});
        const GpuShader cutoutFragment = device.createShader(shaders::kShadowCutoutFrag, cutoutResources);

        GraphicsPipelineDesc desc;
        desc.colorFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
        desc.depthFormat = m_format;
        desc.cullMode = SDL_GPU_CULLMODE_NONE; // Thin and open meshes cast too
        desc.depthBiasConstant = 1.0f;
        desc.depthBiasSlope = 1.5f;
        desc.vertexShader = &meshVertex;
        desc.fragmentShader = &depthOnly;
        m_opaque = device.createGraphicsPipeline(desc);
        desc.fragmentShader = &cutoutFragment;
        m_cutout = device.createGraphicsPipeline(desc);
        desc.fragmentShader = &depthOnly;
        desc.vertexShader = &instancedVertex;
        m_instanced = device.createGraphicsPipeline(desc);
        desc.vertexShader = &skinnedVertex;
        desc.skinnedVertexInput = true;
        m_skinned = device.createGraphicsPipeline(desc);
        desc.vertexShader = &skinnedInstancedVertex;
        m_skinnedInstanced = device.createGraphicsPipeline(desc);
        if (!valid()) MGE_LOG_ERROR("Graphics", "Failed to create the shadow map");
    }

    bool ShadowMap::valid() const {
        return m_texture && m_compare && m_albedoSampler && m_white && m_opaque && m_cutout && m_skinned &&
               m_instanced && m_skinnedInstanced;
    }

    void ShadowMap::createTexture() {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
        info.format = m_format;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        info.width = std::max<std::uint32_t>(m_settings.resolution, 16);
        info.height = info.width;
        info.layer_count_or_depth = std::uint32_t(kMaxShadowCascades);
        info.num_levels = 1;
        m_texture = m_device.createTexture(info);
    }

    void ShadowMap::setSettings(const ShadowSettings& settings) {
        const bool resize = settings.resolution != m_settings.resolution;
        m_settings = settings;
        if (resize && m_format != SDL_GPU_TEXTUREFORMAT_INVALID) createTexture();
    }

    void ShadowMap::render(CommandBuffer& cmd, const ShadowCascades& cascades,
                           const std::function<void(ShadowPass&)>& drawCasters, const LocalLight* spot) {
        m_cascades = cascades;
        m_lastDrawCalls = 0;
        m_spot.reset();
        if (!valid()) return;
        const bool hasSpot = spot && spot->cosOuter > -1.0f && spot->range > 0.0f;
        if (hasSpot) m_cascades.count = std::min(m_cascades.count, kSpotShadowLayer);
        m_cascades.count = std::min(m_cascades.count, kMaxShadowCascades);
        for (int c = 0; c < m_cascades.count; ++c)
            renderLayer(cmd, c, m_cascades.cascades[std::size_t(c)].viewProjection, c == 0, drawCasters);
        if (hasSpot) {
            // Perspective from the light, the cone's full angle (+ a little, for the PCF border) as the fov
            const glm::vec3 direction = glm::normalize(spot->direction);
            const glm::vec3 up = std::abs(direction.y) > 0.99f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
            const float fov =
                std::min(2.0f * std::acos(std::clamp(spot->cosOuter, -1.0f, 1.0f)) + 0.05f, 3.0f);
            const float nearPlane = std::max(spot->range * 0.005f, 0.02f);
            m_spotViewProjection = glm::perspectiveRH_ZO(fov, 1.0f, nearPlane, spot->range) *
                                   glm::lookAt(spot->position, spot->position + direction, up);
            m_spot = *spot;
            renderLayer(cmd, kSpotShadowLayer, m_spotViewProjection, m_cascades.count == 0, drawCasters);
        }
    }

    void ShadowMap::renderLayer(CommandBuffer& cmd, int layer, const glm::mat4& viewProjection, bool cycle,
                                const std::function<void(ShadowPass&)>& drawCasters) {
        SDL_GPUDepthStencilTargetInfo depth{};
        depth.texture = m_texture.get();
        depth.clear_depth = 1.0f;
        depth.load_op = SDL_GPU_LOADOP_CLEAR;
        depth.store_op = SDL_GPU_STOREOP_STORE;
        depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        depth.cycle = cycle; // A fresh texture for this frame; later layers keep the earlier ones
        depth.layer = std::uint8_t(layer);
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd.get(), nullptr, 0, &depth);
        if (!pass) return;
        ShadowPass shadowPass;
        shadowPass.m_owner = this;
        shadowPass.m_cmd = &cmd;
        shadowPass.m_pass = pass;
        shadowPass.m_cascade = layer;
        shadowPass.m_viewProjection = viewProjection;
        shadowPass.m_frustum = Frustum::fromViewProjection(viewProjection);
        if (drawCasters) drawCasters(shadowPass);
        m_lastDrawCalls += shadowPass.m_drawCalls;
        SDL_EndGPURenderPass(pass);
    }

} // namespace mge
