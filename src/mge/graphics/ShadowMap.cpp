#include <mge/graphics/ShadowMap.h>
#include <mge/graphics/Terrain.h>

#include <mge/graphics/GpuScene.h>
#include <mge/core/Log.h>
#include <mge/gpu/GpuTimer.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

#include <shaders/mesh_instanced_vert.h>
#include <shaders/mesh_scene_vert.h>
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
        SDL_GPUBufferBinding vertices{mesh.vertexBuffer(), 0};
        SDL_GPUBufferBinding indices{mesh.indexBuffer(), 0};
        SDL_BindGPUVertexBuffers(m_pass, 0, &vertices, 1);
        SDL_BindGPUIndexBuffer(m_pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass, mesh.indexCount, 1, mesh.firstIndex, mesh.vertexOffset, 0);
        ++m_drawCalls;
    }

    void ShadowPass::drawSkinned(const GpuMesh& mesh, const GpuBuffer& skin, const JointPalette& palette,
                                 std::uint32_t firstJoint, std::uint32_t jointCount, const glm::mat4& model) {
        if (!m_pass || mesh.empty() || !skinBufferOf(mesh, skin) || !palette.valid() || jointCount == 0)
            return;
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
        const SDL_GPUBufferBinding vertices[2] = {{mesh.vertexBuffer(), 0}, {skinBufferOf(mesh, skin), 0}};
        SDL_GPUBufferBinding indices{mesh.indexBuffer(), 0};
        SDL_BindGPUVertexBuffers(m_pass, 0, vertices, 2);
        SDL_BindGPUIndexBuffer(m_pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass, mesh.indexCount, 1, mesh.firstIndex, mesh.vertexOffset, 0);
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
        SDL_GPUBufferBinding vertices{mesh.vertexBuffer(), 0};
        SDL_GPUBufferBinding indices{mesh.indexBuffer(), 0};
        SDL_BindGPUVertexBuffers(m_pass, 0, &vertices, 1);
        SDL_BindGPUIndexBuffer(m_pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass, mesh.indexCount, count, mesh.firstIndex, mesh.vertexOffset, 0);
        ++m_drawCalls;
    }

    void ShadowPass::drawSkinnedInstanced(const GpuMesh& mesh, const GpuBuffer& skin,
                                          const JointPalette& palette, std::uint32_t firstJoint,
                                          std::uint32_t jointCount, const InstanceBuffer& instances,
                                          std::uint32_t first, std::uint32_t count) {
        if (!m_pass || mesh.empty() || !skinBufferOf(mesh, skin) || !palette.valid() || jointCount == 0 ||
            count == 0 || !instances.valid())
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
        const SDL_GPUBufferBinding vertices[2] = {{mesh.vertexBuffer(), 0}, {skinBufferOf(mesh, skin), 0}};
        SDL_GPUBufferBinding indices{mesh.indexBuffer(), 0};
        SDL_BindGPUVertexBuffers(m_pass, 0, vertices, 2);
        SDL_BindGPUIndexBuffer(m_pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass, mesh.indexCount, count, mesh.firstIndex, mesh.vertexOffset, 0);
        ++m_drawCalls;
    }

    void ShadowPass::submit(const RenderQueue& queue) {
        bool onGpu = false;
        if (m_pass && m_owner->m_gpuScene && m_owner->m_gpuScene->valid()) {
            m_owner->m_gpuScene->setQueue(queue);
            onGpu = submit(*m_owner->m_gpuScene);
        }
        for (const DrawItem& item : queue.items()) {
            if (!item.mesh || item.pass == MeshPass::Transparent) continue;
            if (onGpu && GpuScene::accepts(item)) continue;
            if (item.mesh->boundsRadius > 0.0f && !m_frustum.intersects(worldBounds(*item.mesh, item.model)))
                continue;
            draw(*item.mesh, item.model, item.texture, item.pass == MeshPass::Cutout);
        }
    }

    bool ShadowPass::submit(GpuScene& scene) {
        if (!m_pass) return false;
        if (scene.size() == 0) return true;
        if (!scene.cull(*m_cmd, m_viewProjection)) return false;
        for (const GpuScene::Batch& batch : scene.batches()) {
            const bool cutout = batch.pass == MeshPass::Cutout;
            SDL_GPUGraphicsPipeline* pipeline =
                cutout ? m_owner->m_sceneCutout.get() : m_owner->m_scene.get();
            if (pipeline != m_bound) SDL_BindGPUGraphicsPipeline(m_pass, pipeline);
            m_bound = pipeline;
            if (cutout) {
                const Texture2D& albedo = batch.texture && *batch.texture ? *batch.texture : m_owner->m_white;
                const SDL_GPUTextureSamplerBinding binding{albedo.gpu().get(),
                                                           m_owner->m_albedoSampler.get()};
                SDL_BindGPUFragmentSamplers(m_pass, 0, &binding, 1);
            }
            SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &m_viewProjection, sizeof(m_viewProjection));
            scene.draw(m_pass, batch);
            ++m_drawCalls;
        }
        return true;
    }

    bool ShadowPass::draw(const Terrain& terrain, const glm::vec3& cameraPosition) {
        if (!m_pass || !terrain.ready()) return false;
        GpuGraphicsPipeline& pipeline = m_owner->m_terrain;
        if (!pipeline) {
            const GpuShader depthOnly =
                m_owner->m_device.createShader(shaders::kShadowFrag, ShaderResources{});
            if (!depthOnly) return false;
            GraphicsPipelineDesc desc = m_owner->pipelineDesc();
            desc.fragmentShader = &depthOnly;
            pipeline = Terrain::createPipeline(m_owner->m_device, desc);
            if (!pipeline) return false;
        }
        SDL_BindGPUGraphicsPipeline(m_pass, pipeline.get());
        m_bound = pipeline.get();
        terrain.draw(*m_cmd, m_pass, m_viewProjection, m_frustum, cameraPosition, m_drawCalls);
        return true;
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

        GraphicsPipelineDesc desc = pipelineDesc();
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
        const GpuShader sceneVertex = device.createShader(shaders::kMeshSceneVert, twoStorageResources);
        desc.vertexShader = &sceneVertex;
        desc.skinnedVertexInput = false;
        desc.instanceIndexInput = true;
        m_scene = device.createGraphicsPipeline(desc);
        desc.fragmentShader = &cutoutFragment;
        m_sceneCutout = device.createGraphicsPipeline(desc);
        if (!valid()) MGE_LOG_ERROR("Graphics", "Failed to create the shadow map");
    }

    GraphicsPipelineDesc ShadowMap::pipelineDesc() const {
        GraphicsPipelineDesc desc;
        desc.colorFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
        desc.depthFormat = m_format;
        desc.cullMode = SDL_GPU_CULLMODE_NONE; // Thin and open meshes cast too
        desc.depthBiasConstant = 1.0f;
        desc.depthBiasSlope = 1.5f;
        return desc;
    }

    bool ShadowMap::valid() const {
        return m_texture && m_compare && m_albedoSampler && m_white && m_opaque && m_cutout && m_skinned &&
               m_instanced && m_skinnedInstanced && m_scene && m_sceneCutout;
    }

    void ShadowMap::createTexture() {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
        info.format = m_format;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        info.width = std::max<std::uint32_t>(m_settings.resolution, 16);
        info.height = info.width;
        info.layer_count_or_depth = std::uint32_t(kMaxShadowCascades + 1); // Cascades + local-light atlas
        info.num_levels = 1;
        m_texture = m_device.createTexture(info);
    }

    void ShadowMap::setSettings(const ShadowSettings& settings) {
        const bool resize = settings.resolution != m_settings.resolution;
        m_settings = settings;
        if (resize && m_format != SDL_GPU_TEXTUREFORMAT_INVALID) createTexture();
    }

    namespace {
        glm::mat4 spotLightViewProjection(const LocalLight& spot) {
            // Perspective from the light, the cone's full angle (+ a little, for the PCF border) as the fov
            const glm::vec3 direction = glm::normalize(spot.direction);
            const glm::vec3 up = std::abs(direction.y) > 0.99f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
            const float fov =
                std::min(2.0f * std::acos(std::clamp(spot.cosOuter, -1.0f, 1.0f)) + 0.05f, 3.0f);
            const float nearPlane = std::max(spot.range * 0.005f, 0.02f);
            return glm::perspectiveRH_ZO(fov, 1.0f, nearPlane, spot.range) *
                   glm::lookAt(spot.position, spot.position + direction, up);
        }

        // Cube face f of a point light (+X, −X, +Y, −Y, +Z, −Z): a little over 90° so the shader's 3×3 PCF
        // around a point picked by the major axis stays inside the tile
        glm::mat4 pointFaceViewProjection(const LocalLight& point, int face, float tileTexels) {
            static const glm::vec3 kDirections[6] = {{1, 0, 0},  {-1, 0, 0}, {0, 1, 0},
                                                     {0, -1, 0}, {0, 0, 1},  {0, 0, -1}};
            static const glm::vec3 kUps[6] = {{0, 1, 0},  {0, 1, 0}, {0, 0, 1},
                                              {0, 0, -1}, {0, 1, 0}, {0, 1, 0}};
            const float pad = 2.5f; // Texels kept free on each side
            const float tanHalf = tileTexels / std::max(tileTexels - 2.0f * pad, 1.0f);
            const float nearPlane = std::max(point.range * 0.005f, 0.02f);
            return glm::perspectiveRH_ZO(2.0f * std::atan(tanHalf), 1.0f, nearPlane, point.range) *
                   glm::lookAt(point.position, point.position + kDirections[face], kUps[face]);
        }

        bool sameLight(const LocalLight& a, const LocalLight& b) {
            if (a.id != 0 || b.id != 0) return a.id == b.id;
            return a.position == b.position && a.direction == b.direction && a.range == b.range &&
                   a.cosOuter == b.cosOuter;
        }
    } // namespace

    void ShadowMap::render(CommandBuffer& cmd, const ShadowCascades& cascades,
                           const std::function<void(ShadowPass&)>& drawCasters, const LocalLight* spot) {
        std::vector<LocalLight> lights;
        if (spot && spot->range > 0.0f) {
            lights.push_back(*spot);
            lights.back().castsShadow = true;
        }
        render(cmd, cascades, drawCasters, lights, spot ? spot->position : glm::vec3(0.0f));
    }

    void ShadowMap::render(CommandBuffer& cmd, const ShadowCascades& cascades,
                           const std::function<void(ShadowPass&)>& drawCasters,
                           const std::vector<LocalLight>& lights, const glm::vec3& camera) {
        m_cascades = cascades;
        m_lastDrawCalls = 0;
        m_spot.reset();
        m_shadowed.clear();
        m_slotLight.clear();
        m_slotViewProjection.clear();
        m_slotRect.clear();
        if (!valid()) return;
        const GpuScope scope(cmd, "shadows", GpuScope::Kind::Whole);
        m_cascades.count = std::clamp(m_cascades.count, 0, kMaxShadowCascades);
        for (int c = 0; c < m_cascades.count; ++c)
            renderLayer(cmd, c, m_cascades.cascades[std::size_t(c)].viewProjection, c == 0, drawCasters);

        const int tilesPerSide = std::clamp(m_settings.atlasTiles, 1, 4);
        const float tileTexels =
            float(std::max<std::uint32_t>(m_settings.resolution, 16)) / float(tilesPerSide);
        m_atlas.allocate(lights, camera, m_settings.localLights, tilesPerSide * tilesPerSide);
        for (const ShadowAtlasEntry& entry : m_atlas.entries()) {
            const LocalLight& light = lights[entry.light];
            ShadowedLight shadowed{light, int(m_slotViewProjection.size()), entry.tileCount};
            for (int t = 0; t < entry.tileCount; ++t) {
                const int tile = entry.tiles[std::size_t(t)];
                m_slotLight.push_back(int(entry.light));
                m_slotViewProjection.push_back(light.isSpot()
                                                   ? spotLightViewProjection(light)
                                                   : pointFaceViewProjection(light, t, tileTexels));
                const float size = 1.0f / float(tilesPerSide);
                m_slotRect.emplace_back(float(tile % tilesPerSide) * size, float(tile / tilesPerSide) * size,
                                        size, size);
            }
            if (light.isSpot() && !m_spot) {
                m_spot = light;
                m_spotViewProjection = m_slotViewProjection[std::size_t(shadowed.firstSlot)];
            }
            m_shadowed.push_back(shadowed);
        }
        if (!m_slotViewProjection.empty()) renderAtlas(cmd, m_cascades.count == 0, drawCasters);
    }

    const ShadowedLight* ShadowMap::findShadowed(const LocalLight& light) const {
        for (const ShadowedLight& s : m_shadowed)
            if (sameLight(s.light, light)) return &s;
        return nullptr;
    }

    void ShadowMap::renderAtlas(CommandBuffer& cmd, bool cycle,
                                const std::function<void(ShadowPass&)>& drawCasters) {
        SDL_GPUDepthStencilTargetInfo depth{};
        depth.texture = m_texture.get();
        depth.clear_depth = 1.0f;
        depth.load_op = SDL_GPU_LOADOP_CLEAR;
        depth.store_op = SDL_GPU_STOREOP_STORE;
        depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        depth.cycle = cycle;
        depth.layer = std::uint8_t(kShadowAtlasLayer);
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd.get(), nullptr, 0, &depth);
        if (!pass) return;
        const float size = float(std::max<std::uint32_t>(m_settings.resolution, 16));
        for (std::size_t slot = 0; slot < m_slotViewProjection.size(); ++slot) {
            const glm::vec4& rect = m_slotRect[slot];
            const SDL_GPUViewport viewport{rect.x * size, rect.y * size, rect.z * size,
                                           rect.w * size, 0.0f,          1.0f};
            SDL_SetGPUViewport(pass, &viewport);
            const SDL_Rect scissor{int(std::lround(rect.x * size)), int(std::lround(rect.y * size)),
                                   int(std::lround(rect.z * size)), int(std::lround(rect.w * size))};
            SDL_SetGPUScissor(pass, &scissor);
            ShadowPass shadowPass;
            beginPass(shadowPass, cmd, pass, kShadowAtlasLayer, m_slotViewProjection[slot]);
            shadowPass.m_light = m_slotLight[slot];
            int face = 0;
            for (std::size_t s = slot; s > 0 && m_slotLight[s - 1] == m_slotLight[slot]; --s) ++face;
            shadowPass.m_face = face;
            if (drawCasters) drawCasters(shadowPass);
            m_lastDrawCalls += shadowPass.m_drawCalls;
        }
        SDL_EndGPURenderPass(pass);
    }

    void ShadowMap::beginPass(ShadowPass& shadowPass, CommandBuffer& cmd, SDL_GPURenderPass* pass, int layer,
                              const glm::mat4& viewProjection) {
        shadowPass.m_owner = this;
        shadowPass.m_cmd = &cmd;
        shadowPass.m_pass = pass;
        shadowPass.m_cascade = layer;
        shadowPass.m_viewProjection = viewProjection;
        shadowPass.m_frustum = Frustum::fromViewProjection(viewProjection);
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
