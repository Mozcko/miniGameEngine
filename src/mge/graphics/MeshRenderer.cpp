#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/MotionVectors.h>

#include <mge/core/Log.h>
#include <mge/graphics/RenderTexture.h>
#include <mge/graphics/Terrain.h>
#include <mge/graphics/Environment.h>

#include <shaders/debug_lines_frag.h>
#include <shaders/debug_lines_vert.h>
#include <shaders/mesh_cutout_frag.h>
#include <shaders/mesh_frag.h>
#include <shaders/mesh_instanced_vert.h>
#include <shaders/mesh_scene_cutout_frag.h>
#include <shaders/mesh_scene_frag.h>
#include <shaders/mesh_scene_vert.h>
#include <shaders/mesh_skinned_instanced_vert.h>
#include <shaders/mesh_skinned_vert.h>
#include <shaders/mesh_morph_vert.h>
#include <shaders/mesh_skinned_morph_vert.h>
#include <shaders/mesh_vert.h>

#include <algorithm>
#include <utility>
#include <optional>
#include <array>
namespace mge {

    json::Value renderStatsJson(const RenderStats& stats) {
        static constexpr const char* kPassNames[] = {"opaque", "cutout", "transparent"};
        static_assert(sizeof(kPassNames) / sizeof(kPassNames[0]) == kMeshPassCount);
        json::Value::Object out;
        out["drawCalls"] = double(stats.totalDrawCalls());
        out["triangles"] = double(stats.totalTriangles());
        out["instances"] = double(stats.instances);
        out["gpuObjects"] = double(stats.gpuObjects);
        out["localLights"] = double(stats.localLights);
        out["localLightUploads"] = double(stats.localLightUploads);
        out["decals"] = double(stats.decals);
        json::Value::Object passes;
        for (std::size_t p = 0; p < kMeshPassCount; ++p) {
            json::Value::Object pass;
            pass["drawCalls"] = double(stats.drawCalls[p]);
            pass["triangles"] = double(stats.triangles[p]);
            passes[kPassNames[p]] = std::move(pass);
        }
        out["passes"] = std::move(passes);
        return out;
    }

    namespace {
        struct Transforms {
            glm::mat4 viewProjection;
            glm::mat4 model;
            glm::vec4 material; // x: detail scale, y: strength
            glm::vec4 flash;    // MeshMaterial::flash
        };

        // mesh_skinned.vert's Transforms block
        struct SkinnedTransforms {
            glm::mat4 viewProjection;
            glm::mat4 model;
            glm::vec4 material;
            glm::uvec4 skin; // x: first joint, y: joint count
            glm::vec4 flash;
        };

        // mesh_morph.vert / mesh_skinned_morph.vert: the morph part of their Transforms blocks (#368)
        struct MorphUniform {
            glm::uvec4 morph{0u}; // x: active targets, y: vertex count
            std::array<glm::uvec4, 2> targets{};
            std::array<glm::vec4, 2> weights{};
        };
        MorphUniform toUniform(const MorphDraw& draw) {
            MorphUniform u;
            u.morph = glm::uvec4(draw.count, draw.targets ? draw.targets->vertexCount : 0u, 0u, 0u);
            for (std::uint32_t i = 0; i < draw.count && i < std::uint32_t(kMaxMorphTargetsPerDraw); ++i) {
                u.targets[i / 4][int(i % 4)] = draw.indices[i];
                u.weights[i / 4][int(i % 4)] = draw.weights[i];
            }
            return u;
        }
        struct MorphTransforms {
            glm::mat4 viewProjection;
            glm::mat4 model;
            glm::vec4 material;
            glm::vec4 flash;
            MorphUniform morph;
        };
        struct SkinnedMorphTransforms {
            glm::mat4 viewProjection;
            glm::mat4 model;
            glm::vec4 material;
            glm::uvec4 skin;
            glm::vec4 flash;
            MorphUniform morph;
        };

        // Matches the Lighting block in mesh.frag (all vec4: no std140 alignment surprises)
        struct LightingUniform {
            glm::vec4 toSun;
            glm::vec4 sunColor;
            glm::vec4 skyAmbient;
            glm::vec4 groundAmbient;
            glm::vec4 fogColor;
            glm::vec4 fogParams;
            glm::vec4 cameraPosition;
            glm::vec4 environment{0.0f}; // MGE_ENVIRONMENT: intensity (0 = off), last specular mip
        };

        // mesh_instanced.vert's Transforms block
        struct InstancedTransforms {
            glm::mat4 viewProjection;
            glm::vec4 material;
            glm::uvec4 range; // x: first instance
            glm::vec4 flash;
        };

        // mesh_skinned_instanced.vert's Transforms block
        struct SkinnedInstancedTransforms {
            glm::mat4 viewProjection;
            glm::vec4 material;
            glm::uvec4 range; // x: first instance
            glm::uvec4 skin;  // x: first joint of instance 0, y: joints per instance
            glm::vec4 flash;
        };

        // Matches the Shadows block in lighting.glsl (MGE_SHADOWS)
        struct ShadowUniform {
            std::array<glm::mat4, kMaxShadowCascades> viewProjection{};
            glm::vec4 splits{0.0f};
            glm::vec4 texel{0.0f};
            glm::vec4 params{0.0f}; // count, depth bias, normal offset (texels), max distance
            glm::vec4 camera{0.0f}; // forward, 1 / resolution
            // Local-light atlas (#365): per slot, then layer (< 0: none), depth bias, normal offset
            std::array<glm::mat4, kMaxShadowTiles> slotViewProjection{};
            std::array<glm::vec4, kMaxShadowTiles> slotRect{};
            glm::vec4 localParams{-1.0f, 0.0f, 0.0f, 0.0f};
        };

        LightingUniform toUniform(const Lighting& l, const glm::vec3& cameraPosition) {
            return {glm::vec4(-glm::normalize(l.sunDirection), 0.0f),
                    glm::vec4(l.sunColor, 0.0f),
                    glm::vec4(l.skyAmbient, 0.0f),
                    glm::vec4(l.groundAmbient, 0.0f),
                    glm::vec4(l.fogColor, 0.0f),
                    glm::vec4(l.fogStart, l.fogEnd, l.fog ? 1.0f : 0.0f, 0.0f),
                    glm::vec4(cameraPosition, 1.0f),
                    glm::vec4(0.0f)};
        }
    }

    MeshRenderer::MeshRenderer(GpuDevice& device, SDL_GPUTextureFormat colorFormat)
        : m_device(device), m_colorFormat(colorFormat), m_clusters(device), m_noDecals(device),
          m_decalClusters(device) {
        ShaderResources vertexResources;
        vertexResources.uniformBuffers = 1; // Transforms
        ShaderResources fragmentResources;
        // albedo, shadow map, metallic-roughness, normal, occlusion, emissive, irradiance, specular, BRDF
        // LUT, two of the decals
        fragmentResources.samplers = 11;
        fragmentResources.storageBuffers = 4; // Local lights and their clusters (#520), decals and theirs
        fragmentResources.uniformBuffers = 4; // Lighting (+ environment), LocalLights, Shadows, Material
        m_vertexShaders[std::size_t(MeshKind::Static)] =
            device.createShader(shaders::kMeshVert, vertexResources);
        m_fragment = device.createShader(shaders::kMeshFrag, fragmentResources);
        m_cutoutFragment = device.createShader(shaders::kMeshCutoutFrag, fragmentResources);

        // Skinned (#201): the joint palette; instanced (#214): per-instance data from a storage buffer
        ShaderResources skinnedResources;
        skinnedResources.storageBuffers = 1; // JointPalette
        skinnedResources.uniformBuffers = 1; // SkinnedTransforms
        m_vertexShaders[std::size_t(MeshKind::Skinned)] =
            device.createShader(shaders::kMeshSkinnedVert, skinnedResources);
        ShaderResources instancedResources;
        instancedResources.storageBuffers = 1; // InstanceBuffer
        instancedResources.uniformBuffers = 1; // InstancedTransforms
        m_vertexShaders[std::size_t(MeshKind::Instanced)] =
            device.createShader(shaders::kMeshInstancedVert, instancedResources);
        ShaderResources skinnedInstancedResources;
        skinnedInstancedResources.storageBuffers = 2; // JointPalette, InstanceBuffer
        skinnedInstancedResources.uniformBuffers = 1;
        m_vertexShaders[std::size_t(MeshKind::SkinnedInstanced)] =
            device.createShader(shaders::kMeshSkinnedInstancedVert, skinnedInstancedResources);
        // Morph targets (#368): the deltas (+ the joint palette)
        ShaderResources morphResources;
        morphResources.storageBuffers = 1;
        morphResources.uniformBuffers = 1;
        m_vertexShaders[std::size_t(MeshKind::Morphed)] =
            device.createShader(shaders::kMeshMorphVert, morphResources);
        ShaderResources skinnedMorphResources;
        skinnedMorphResources.storageBuffers = 2; // JointPalette, morph deltas
        skinnedMorphResources.uniformBuffers = 1;
        m_vertexShaders[std::size_t(MeshKind::SkinnedMorphed)] =
            device.createShader(shaders::kMeshSkinnedMorphVert, skinnedMorphResources);

        // GpuScene (#521): objects and materials, which the fragment shader gets from the vertex shader
        ShaderResources sceneResources;
        sceneResources.storageBuffers = 2;
        sceneResources.uniformBuffers = 1;
        m_vertexShaders[std::size_t(MeshKind::Scene)] =
            device.createShader(shaders::kMeshSceneVert, sceneResources);
        ShaderResources sceneFragmentResources = fragmentResources;
        sceneFragmentResources.uniformBuffers = 3; // Without Material
        m_sceneFragment = device.createShader(shaders::kMeshSceneFrag, sceneFragmentResources);
        m_sceneCutoutFragment = device.createShader(shaders::kMeshSceneCutoutFrag, sceneFragmentResources);

        for (std::size_t kind = 0; kind < kEagerMeshKinds; ++kind)
            for (std::size_t pass = 0; pass < kMeshPassCount; ++pass)
                m_pipelines[(kind * kMeshPassCount + pass) * 2] =
                    createPipeline(MeshKind(kind), MeshPass(pass), false);

        // Debug lines: line list, no culling, depth-tested without depth writes
        ShaderResources lineVertexResources;
        lineVertexResources.uniformBuffers = 1;
        const GpuShader lineVertex = device.createShader(shaders::kDebugLinesVert, lineVertexResources);
        const GpuShader lineFragment = device.createShader(shaders::kDebugLinesFrag);
        GraphicsPipelineDesc lines;
        lines.vertexShader = &lineVertex;
        lines.fragmentShader = &lineFragment;
        lines.colorFormat = colorFormat;
        lines.depthFormat = device.depthFormat();
        lines.depthWrite = false;
        lines.primitive = SDL_GPU_PRIMITIVETYPE_LINELIST;
        lines.cullMode = SDL_GPU_CULLMODE_NONE;
        lines.blend = BlendMode::Alpha;
        lines.depthClip = true;
        m_lines = device.createGraphicsPipeline(lines);

        // Crisp pixels (pixel-art style textures) without repeating outside [0, 1], matching the GL renderer
        SDL_GPUSamplerCreateInfo sampler{};
        sampler.min_filter = SDL_GPU_FILTER_NEAREST;
        sampler.mag_filter = SDL_GPU_FILTER_NEAREST;
        sampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        sampler.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_sampler = device.createSampler(sampler);
        // PBR maps (#363): filtered and tiled, like glTF's default sampler
        SDL_GPUSamplerCreateInfo linear{};
        linear.min_filter = SDL_GPU_FILTER_LINEAR;
        linear.mag_filter = SDL_GPU_FILTER_LINEAR;
        linear.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
        linear.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        linear.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        linear.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        linear.max_lod = 1000.0f; // KTX2 maps carry mip chains (#385)
        m_materialSampler = device.createSampler(linear);
        m_white = Texture2D::white(device);
        // Shadow sampling (#211): a comparison sampler and a 1×1 stand-in when no shadow map is set
        SDL_GPUSamplerCreateInfo compare{};
        compare.min_filter = SDL_GPU_FILTER_LINEAR;
        compare.mag_filter = SDL_GPU_FILTER_LINEAR;
        compare.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        compare.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        compare.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        compare.enable_compare = true;
        compare.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
        m_shadowSampler = device.createSampler(compare);
        for (SDL_GPUTextureFormat f : {SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTUREFORMAT_D16_UNORM}) {
            if (!SDL_GPUTextureSupportsFormat(device.get(), f, SDL_GPU_TEXTURETYPE_2D_ARRAY,
                                              SDL_GPU_TEXTUREUSAGE_SAMPLER |
                                                  SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET))
                continue;
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
            info.format = f;
            info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
            info.width = info.height = 1;
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            m_noShadows = device.createTexture(info);
            break;
        }
        if (m_noShadows) { // Defined contents (cleared to "far")
            CommandBuffer init = device.acquireCommandBuffer();
            SDL_GPUDepthStencilTargetInfo depth{};
            depth.texture = m_noShadows.get();
            depth.clear_depth = 1.0f;
            depth.load_op = SDL_GPU_LOADOP_CLEAR;
            depth.store_op = SDL_GPU_STOREOP_STORE;
            depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
            depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
            if (SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(init.get(), nullptr, 0, &depth))
                SDL_EndGPURenderPass(pass);
            init.submit();
        }
        { // Image-based lighting stand-in (#364): a black 1×1 cubemap, never read (intensity 0)
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_CUBE;
            info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
            info.width = info.height = 1;
            info.layer_count_or_depth = 6;
            info.num_levels = 1;
            m_noEnvironment = device.createTexture(info);
            const std::uint8_t black[4] = {0, 0, 0, 255};
            for (std::uint32_t face = 0; face < 6 && m_noEnvironment; ++face)
                device.uploadTextureLayer(m_noEnvironment, 1, 1, black, 4, face);
        }
        if (!valid()) MGE_LOG_ERROR("Graphics", "Failed to create MeshRenderer");
    }

    bool MeshRenderer::beginOverlay(CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                                    std::uint32_t height) {
        m_keepColor = true;
        const bool ok = begin(cmd, target, width, height, glm::vec4(0.0f));
        m_keepColor = false;
        return ok;
    }

    bool MeshRenderer::begin(CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                             std::uint32_t height, const glm::vec4& clearColor) {
        if (!valid() || !target || width == 0 || height == 0) return false;
        if (!m_depth || m_depthWidth != width || m_depthHeight != height) {
            m_depth = m_device.createDepthTarget(width, height, true); // Sampled: SSAO (#366)
            m_depthWidth = width;
            m_depthHeight = height;
        }
        m_viewportSize = {width, height};
        m_viewport = {0, 0, width, height};
        m_sceneDepth = {};
        return beginPass(cmd, target, m_depth.get(), clearColor);
    }

    bool MeshRenderer::begin(CommandBuffer& cmd, RenderTexture& target, const glm::vec4& clearColor) {
        if (!valid() || !target.setFormat(m_colorFormat)) return false;
        m_viewportSize = {target.width(), target.height()};
        return beginPass(cmd, target.target(), target.depth(), clearColor);
    }

    void MeshRenderer::setViewport(const PixelRect& rect) {
        if (!m_pass) return;
        const SDL_GPUViewport viewport{float(rect.x),      float(rect.y), float(rect.width),
                                       float(rect.height), 0.0f,          1.0f};
        const SDL_Rect scissor{int(rect.x), int(rect.y), int(rect.width), int(rect.height)};
        SDL_SetGPUViewport(m_pass.get(), &viewport);
        SDL_SetGPUScissor(m_pass.get(), &scissor);
        m_viewportSize = rect.size();
        m_viewport = rect;
    }

    void MeshRenderer::keepDepthCamera() {
        if (!m_pass || m_passDepth != m_depth.get() || m_sceneDepth) return;
        m_sceneDepth = {m_passDepth, m_viewport, m_viewProjection, m_cameraPosition};
    }

    bool MeshRenderer::beginPass(CommandBuffer& cmd, SDL_GPUTexture* target, SDL_GPUTexture* depthTexture,
                                 const glm::vec4& clearColor) {
        m_passDepth = depthTexture;
        ColorTarget color;
        color.texture = target;
        color.clearColor = clearColor;
        color.clear = !m_keepColor;
        DepthTarget depth;
        depth.texture = depthTexture;
        depth.store = true; // depthTexture()
        m_pass.end();
        m_scope.reset();
        m_scope.emplace(cmd, "scene", GpuScope::Kind::Whole);
        m_pass = cmd.beginRenderPass(color, &depth);
        m_cmd = &cmd;
        m_boundPipeline = nullptr;
        m_stats = {};
        m_lightingDirty = true; // New command buffer: must re-upload lighting uniforms
        m_localLightsDirty = true;
        m_lightGridDirty = true;
        m_shadowsDirty = true;
        m_materialDirty = true;
        return static_cast<bool>(m_pass);
    }

    const EnvironmentMap* MeshRenderer::environment() const {
        const EnvironmentMap* env = m_lighting.environment;
        return env && env->valid() && env->ready() && m_lighting.environmentIntensity > 0.0f ? env : nullptr;
    }

    bool MeshRenderer::valid() const {
        for (std::size_t i = 0; i < kEagerMeshKinds * kMeshPassCount * 2; i += 2) // The back-face culled ones
            if (!m_pipelines[i]) return false;
        return m_lines && m_sampler && m_materialSampler && m_white && m_noShadows && m_shadowSampler &&
               m_noEnvironment && m_clusters.valid() && m_noDecals.valid() && m_decalClusters.valid();
    }

    GpuGraphicsPipeline MeshRenderer::createPipeline(MeshKind kind, MeshPass pass, bool doubleSided) {
        GraphicsPipelineDesc desc;
        desc.vertexShader = &m_vertexShaders[std::size_t(kind)];
        // Cutout: discards alpha < 0.5 and writes depth. With back-face culling, like an opaque cube with
        // holes (crossed plants already provide both sides as separate quads)
        const bool scene = kind == MeshKind::Scene;
        desc.fragmentShader = pass == MeshPass::Cutout ? (scene ? &m_sceneCutoutFragment : &m_cutoutFragment)
                                                       : (scene ? &m_sceneFragment : &m_fragment);
        desc.instanceIndexInput = scene;
        desc.colorFormat = m_colorFormat;
        desc.depthFormat = m_device.depthFormat();
        desc.skinnedVertexInput = kind == MeshKind::Skinned || kind == MeshKind::SkinnedInstanced ||
                                  kind == MeshKind::SkinnedMorphed;
        desc.cullMode = doubleSided ? SDL_GPU_CULLMODE_NONE : SDL_GPU_CULLMODE_BACK;
        desc.depthClip = true;
        if (pass == MeshPass::Transparent) {
            desc.blend = BlendMode::Alpha;
            desc.depthWrite = false;
        }
        return m_device.createGraphicsPipeline(desc);
    }

    SDL_GPUGraphicsPipeline* MeshRenderer::pipelineFor(MeshKind kind, MeshPass pass, bool doubleSided) {
        GpuGraphicsPipeline& pipeline =
            m_pipelines[(std::size_t(kind) * kMeshPassCount + std::size_t(pass)) * 2 + (doubleSided ? 1 : 0)];
        if (!pipeline) { // Double-sided and morph pipelines are created on first use
            pipeline = createPipeline(kind, pass, doubleSided);
            if (!pipeline && doubleSided) return pipelineFor(kind, pass, false);
        }
        return pipeline.get();
    }

    namespace {
        // Matches the Material block in mesh_shading.glsl
        struct MaterialUniform {
            glm::vec4 pbr;      // metallic, roughness, normal scale, occlusion strength
            glm::vec4 emissive; // rgb, w: flags (1 PBR, 2 normal map, 4 occlusion map, 8 no decals)
        };
    }

    void MeshRenderer::prepareLighting(SDL_GPUGraphicsPipeline* pipeline) {
        if (pipeline != m_boundPipeline) {
            SDL_BindGPUGraphicsPipeline(m_pass.get(), pipeline);
            m_boundPipeline = pipeline;
        }
        if (m_lightingDirty) {
            LightingUniform lighting = toUniform(m_lighting, m_cameraPosition);
            if (const EnvironmentMap* env = environment())
                lighting.environment = glm::vec4(m_lighting.environmentIntensity,
                                                 float(env->settings().specularMips - 1), 0.0f, 0.0f);
            SDL_PushGPUFragmentUniformData(m_cmd->get(), 0, &lighting, sizeof(lighting));
            m_lightingDirty = false;
        }
        if (m_shadowsDirty) pushShadows();
        if (m_localLightsDirty || m_lightGridDirty) pushLocalLights();
    }

    void MeshRenderer::prepareDraw(SDL_GPUGraphicsPipeline* pipeline, const Texture2D* texture,
                                   const MeshMaterial& material) {
        prepareLighting(pipeline);
        const auto valid = [](const Texture2D* t) { return t && *t; };
        if (m_materialDirty || material != m_pushedMaterial) {
            int flags = 0;
            if (material.shading == Shading::Pbr) flags |= 1;
            if (valid(material.normalTexture)) flags |= 2;
            if (valid(material.occlusionTexture)) flags |= 4;
            if (!material.receivesDecals) flags |= 8;
            const MaterialUniform data{glm::vec4(material.metallic, material.roughness, material.normalScale,
                                                 material.occlusionStrength),
                                       glm::vec4(material.emissive, float(flags))};
            SDL_PushGPUFragmentUniformData(m_cmd->get(), 3, &data, sizeof(data));
            m_pushedMaterial = material;
            m_materialDirty = false;
        }
        SDL_GPUSampler* const mapSampler = samplerFor(material.mapSampler);
        const auto map = [&](const Texture2D* t) {
            return SDL_GPUTextureSamplerBinding{(valid(t) ? *t : m_white).gpu().get(), mapSampler};
        };
        const Texture2D& albedo = valid(texture) ? *texture : m_white;
        bindTextures({SDL_GPUTextureSamplerBinding{albedo.gpu().get(), samplerFor(material.sampler)},
                      map(material.metallicRoughnessTexture), map(material.normalTexture),
                      map(material.occlusionTexture), map(material.emissiveTexture)});
    }

    void MeshRenderer::bindTextures(const std::array<SDL_GPUTextureSamplerBinding, 5>& material) {
        const bool shadows = m_shadows && m_shadows->valid() && m_shadows->settings().enabled;
        const EnvironmentMap* env = environment();
        const auto cube = [&](const GpuTexture& t) {
            return env ? SDL_GPUTextureSamplerBinding{t.get(), env->sampler()}
                       : SDL_GPUTextureSamplerBinding{m_noEnvironment.get(), m_materialSampler.get()};
        };
        const DecalSet& decals = m_decals && m_decals->valid() ? *m_decals : m_noDecals;
        const SDL_GPUTextureSamplerBinding bindings[11] = {
            material[0],
            {shadows ? m_shadows->texture().get() : m_noShadows.get(),
             shadows ? m_shadows->compareSampler() : m_shadowSampler.get()},
            material[1],
            material[2],
            material[3],
            material[4],
            env ? cube(env->irradiance()) : cube(m_noEnvironment),
            env ? cube(env->specular()) : cube(m_noEnvironment),
            env ? SDL_GPUTextureSamplerBinding{env->brdfLut().get(), env->sampler()}
                : SDL_GPUTextureSamplerBinding{m_white.gpu().get(), m_materialSampler.get()},
            {decals.colorTexture(), decals.sampler()},
            {decals.surfaceTexture(), decals.sampler()}};
        SDL_BindGPUFragmentSamplers(m_pass.get(), 0, bindings, 11);
        SDL_GPUBuffer* const buffers[4] = {m_clusters.lights(), m_clusters.clusters().get(), decals.buffer(),
                                           m_decalClusters.clusters().get()};
        SDL_BindGPUFragmentStorageBuffers(m_pass.get(), 0, buffers, 4);
    }

    SDL_GPUSampler* MeshRenderer::samplerFor(const TextureSampler& sampler) {
        // The two built-in samplers keep their exact settings (goldens)
        static const std::uint32_t kDefault = TextureSampler{}.key();
        static const std::uint32_t kMaps = TextureSampler::linearRepeat().key();
        const std::uint32_t key = sampler.key();
        if (key == kDefault) return m_sampler.get();
        if (key == kMaps) return m_materialSampler.get();
        if (auto found = m_samplers.find(key); found != m_samplers.end()) return found->second.get();
        const auto filter = [](TextureFilter f) {
            return f == TextureFilter::Linear ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
        };
        const auto wrap = [](TextureWrap w) {
            switch (w) {
            case TextureWrap::Repeat: return SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
            case TextureWrap::MirroredRepeat: return SDL_GPU_SAMPLERADDRESSMODE_MIRRORED_REPEAT;
            case TextureWrap::ClampToEdge: break;
            }
            return SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        };
        SDL_GPUSamplerCreateInfo info{};
        info.mag_filter = filter(sampler.magFilter);
        info.min_filter = filter(sampler.minFilter);
        info.mipmap_mode = sampler.mipFilter == TextureFilter::Linear ? SDL_GPU_SAMPLERMIPMAPMODE_LINEAR
                                                                      : SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        info.address_mode_u = wrap(sampler.wrapU);
        info.address_mode_v = wrap(sampler.wrapV);
        info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        info.max_lod = sampler.mipmaps ? 1000.0f : 0.0f;
        const float anisotropy = std::clamp(sampler.maxAnisotropy, 1.0f, 16.0f);
        if (anisotropy > 1.0f) {
            info.enable_anisotropy = true;
            info.max_anisotropy = anisotropy;
        }
        GpuSampler created = m_device.createSampler(info);
        SDL_GPUSampler* raw = created.get();
        if (!created) return m_sampler.get(); // Logged by the device; fall back to the default
        m_samplers.emplace(key, std::move(created));
        return raw;
    }

    void MeshRenderer::pushLocalLights() {
        if (m_lightGridDirty) {
            const bool shadows = m_shadows && m_shadows->valid() && m_shadows->settings().enabled;
            m_clusters.build(*m_cmd, m_localLights, m_viewProjection, shadows ? m_shadows : nullptr);
            m_lightGridDirty = false;
            m_stats.localLights += m_clusters.lightCount();
            m_stats.localLightUploads += m_clusters.lightCount() > 0 ? 1 : 0;
            static const std::vector<LocalLight> kNone;
            const bool decals = m_decals && m_decals->valid();
            m_decalClusters.build(*m_cmd, decals ? m_decals->bounds() : kNone, m_viewProjection, nullptr,
                                  true);
            m_stats.decals += m_decalClusters.lightCount();
        }
        LightClusters::Uniform data = m_clusters.uniform();
        if (m_decalClusters.lightCount() > 0) {
            const LightClusters::Uniform decals = m_decalClusters.uniform();
            data.clip = decals.clip; // The same if there are lights: both are of this camera
            data.depth = decals.depth;
            data.options = decals.options;
            data.decalSlices = decals.slices;
        }
        SDL_PushGPUFragmentUniformData(m_cmd->get(), 1, &data, sizeof(data));
        m_localLightsDirty = false;
    }

    void MeshRenderer::pushShadows() {
        ShadowUniform data;
        if (m_shadows && m_shadows->valid() && m_shadows->settings().enabled) {
            const ShadowCascades& c = m_shadows->cascades();
            const ShadowSettings& s = m_shadows->settings();
            for (int i = 0; i < c.count && i < kMaxShadowCascades; ++i) {
                data.viewProjection[std::size_t(i)] = c.cascades[std::size_t(i)].viewProjection;
                data.splits[i] = c.cascades[std::size_t(i)].splitFar;
                data.texel[i] = c.cascades[std::size_t(i)].texelSize;
            }
            // The cascades of a mirror end farther away, as they begin at the glass (#528)
            const float end = c.count > 0 ? c.cascades[std::size_t(c.count - 1)].splitFar : 0.0f;
            data.params =
                glm::vec4(float(c.count), s.depthBias, s.normalOffset, std::max(s.maxDistance, end));
            // Where the view depth grows: that is clip w in a perspective, and z in an orthographic camera
            const glm::mat4 rows = glm::transpose(m_viewProjection);
            const bool perspective = glm::length(glm::vec3(rows[3])) > 1e-6f;
            const glm::vec3 forward = glm::normalize(glm::vec3(rows[perspective ? 3 : 2]));
            data.camera = glm::vec4(forward, 1.0f / float(std::max<std::uint32_t>(s.resolution, 1)));
            if (m_shadows->slotCount() > 0) {
                for (int i = 0; i < m_shadows->slotCount() && i < kMaxShadowTiles; ++i) {
                    data.slotViewProjection[std::size_t(i)] = m_shadows->slotViewProjection(i);
                    data.slotRect[std::size_t(i)] = m_shadows->slotRect(i);
                }
                data.localParams =
                    glm::vec4(float(kShadowAtlasLayer), s.spotDepthBias, s.spotNormalOffset, 0.0f);
            }
        }
        SDL_PushGPUFragmentUniformData(m_cmd->get(), 2, &data, sizeof(data));
        m_shadowsDirty = false;
    }

    void MeshRenderer::countDraw(MeshPass pass, std::uint32_t indexCount) {
        const auto index = static_cast<std::size_t>(pass);
        m_stats.drawCalls[index]++;
        m_stats.triangles[index] += indexCount / 3;
    }

    namespace {
        // What MotionVectors needs of a draw
        DrawItem motionItem(const GpuMesh& mesh, const glm::mat4& model, const Texture2D* texture,
                            MeshPass pass, const MeshMaterial& material) {
            DrawItem item;
            item.mesh = &mesh;
            item.model = model;
            item.texture = texture;
            item.pass = pass;
            item.material = material;
            return item;
        }
        // For a draw that consists of others: it is noted once
        struct WithoutMotion {
            explicit WithoutMotion(MotionVectors*& current)
                : motion(std::exchange(current, nullptr)), m_current(current) {}
            ~WithoutMotion() { m_current = motion; }
            WithoutMotion(const WithoutMotion&) = delete;
            WithoutMotion& operator=(const WithoutMotion&) = delete;
            MotionVectors* const motion;

        private:
            MotionVectors*& m_current;
        };
    } // namespace

    void MeshRenderer::draw(const GpuMesh& mesh, const glm::mat4& model, const Texture2D* texture,
                            MeshPass pass, const MeshMaterial& material) {
        if (!m_pass || mesh.empty()) return;
        if (m_motion) m_motion->add(motionItem(mesh, model, texture, pass, material));
        prepareDraw(pipelineFor(MeshKind::Static, pass, material.doubleSided), texture, material);
        const Transforms transforms{m_viewProjection, model,
                                    glm::vec4(material.detailScale, material.detailStrength, 0.0f, 0.0f),
                                    material.flash};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));

        SDL_GPUBufferBinding vertices{mesh.vertexBuffer(), 0};
        SDL_GPUBufferBinding indices{mesh.indexBuffer(), 0};
        SDL_BindGPUVertexBuffers(m_pass.get(), 0, &vertices, 1);
        SDL_BindGPUIndexBuffer(m_pass.get(), &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass.get(), mesh.indexCount, 1, mesh.firstIndex, mesh.vertexOffset, 0);
        countDraw(pass, mesh.indexCount);
    }

    void MeshRenderer::drawSkinned(const GpuSkinnedMesh& mesh, const JointPalette& palette,
                                   std::uint32_t firstJoint, std::uint32_t jointCount, const glm::mat4& model,
                                   const Texture2D* texture, MeshPass pass, const MeshMaterial& material) {
        drawSkinned(mesh.mesh, mesh.skin, palette, firstJoint, jointCount, model, texture, pass, material);
    }

    void MeshRenderer::drawSkinned(const GpuMesh& mesh, const GpuBuffer& skin, const JointPalette& palette,
                                   std::uint32_t firstJoint, std::uint32_t jointCount, const glm::mat4& model,
                                   const Texture2D* texture, MeshPass pass, const MeshMaterial& material) {
        if (!m_pass || mesh.empty() || !skinBufferOf(mesh, skin) || !palette.valid() || jointCount == 0)
            return;
        if (std::uint64_t(firstJoint) + jointCount > palette.capacity()) {
            MGE_LOG_ERROR("Graphics", "drawSkinned: joints [", firstJoint, ", ", firstJoint + jointCount,
                          ") outside the palette (", palette.capacity(), ")");
            return;
        }
        if (m_motion)
            m_motion->addSkinned(mesh, skin, palette, firstJoint, jointCount, {},
                                 motionItem(mesh, model, texture, pass, material));
        prepareDraw(pipelineFor(MeshKind::Skinned, pass, material.doubleSided), texture, material);
        const SkinnedTransforms transforms{
            m_viewProjection, model, glm::vec4(material.detailScale, material.detailStrength, 0.0f, 0.0f),
            glm::uvec4(firstJoint, jointCount, 0u, 0u), material.flash};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));
        SDL_GPUBuffer* storage = palette.buffer().get();
        SDL_BindGPUVertexStorageBuffers(m_pass.get(), 0, &storage, 1);

        const SDL_GPUBufferBinding vertices[2] = {{mesh.vertexBuffer(), 0}, {skinBufferOf(mesh, skin), 0}};
        SDL_GPUBufferBinding indices{mesh.indexBuffer(), 0};
        SDL_BindGPUVertexBuffers(m_pass.get(), 0, vertices, 2);
        SDL_BindGPUIndexBuffer(m_pass.get(), &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass.get(), mesh.indexCount, 1, mesh.firstIndex, mesh.vertexOffset, 0);
        countDraw(pass, mesh.indexCount);
    }

    void MeshRenderer::drawMorphed(const GpuMesh& mesh, const MorphDraw& morph, const glm::mat4& model,
                                   const Texture2D* texture, MeshPass pass, const MeshMaterial& material) {
        if (!m_pass || mesh.empty()) return;
        // Noted here with its morph targets, also when none of them is active now
        const WithoutMotion quiet(m_motion);
        if (quiet.motion) {
            DrawItem item = motionItem(mesh, model, texture, pass, material);
            item.morph = morph;
            quiet.motion->add(item);
        }
        if (morph.count == 0 || !morph.targets || !morph.targets->valid()) {
            draw(mesh, model, texture, pass, material);
            return;
        }
        SDL_GPUGraphicsPipeline* pipeline = pipelineFor(MeshKind::Morphed, pass, material.doubleSided);
        if (!pipeline) return;
        prepareDraw(pipeline, texture, material);
        const MorphTransforms transforms{m_viewProjection, model,
                                         glm::vec4(material.detailScale, material.detailStrength, 0.0f, 0.0f),
                                         material.flash, toUniform(morph)};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));
        SDL_GPUBuffer* storage = morph.targets->deltas.get();
        SDL_BindGPUVertexStorageBuffers(m_pass.get(), 0, &storage, 1);
        SDL_GPUBufferBinding vertices{mesh.vertexBuffer(), 0};
        SDL_GPUBufferBinding indices{mesh.indexBuffer(), 0};
        SDL_BindGPUVertexBuffers(m_pass.get(), 0, &vertices, 1);
        SDL_BindGPUIndexBuffer(m_pass.get(), &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass.get(), mesh.indexCount, 1, mesh.firstIndex, mesh.vertexOffset, 0);
        countDraw(pass, mesh.indexCount);
    }

    void MeshRenderer::drawSkinnedMorphed(const GpuMesh& mesh, const GpuBuffer& skin,
                                          const JointPalette& palette, std::uint32_t firstJoint,
                                          std::uint32_t jointCount, const MorphDraw& morph,
                                          const glm::mat4& model, const Texture2D* texture, MeshPass pass,
                                          const MeshMaterial& material) {
        const WithoutMotion quiet(m_motion);
        if (quiet.motion && m_pass && !mesh.empty() && skinBufferOf(mesh, skin) && jointCount > 0)
            quiet.motion->addSkinned(mesh, skin, palette, firstJoint, jointCount, morph,
                                     motionItem(mesh, model, texture, pass, material));
        if (morph.count == 0 || !morph.targets || !morph.targets->valid()) {
            drawSkinned(mesh, skin, palette, firstJoint, jointCount, model, texture, pass, material);
            return;
        }
        if (!m_pass || mesh.empty() || !skinBufferOf(mesh, skin) || !palette.valid() || jointCount == 0)
            return;
        if (std::uint64_t(firstJoint) + jointCount > palette.capacity()) {
            MGE_LOG_ERROR("Graphics", "drawSkinnedMorphed: joints [", firstJoint, ", ",
                          firstJoint + jointCount, ") outside the palette (", palette.capacity(), ")");
            return;
        }
        SDL_GPUGraphicsPipeline* pipeline = pipelineFor(MeshKind::SkinnedMorphed, pass, material.doubleSided);
        if (!pipeline) return;
        prepareDraw(pipeline, texture, material);
        const SkinnedMorphTransforms transforms{
            m_viewProjection,
            model,
            glm::vec4(material.detailScale, material.detailStrength, 0.0f, 0.0f),
            glm::uvec4(firstJoint, jointCount, 0u, 0u),
            material.flash,
            toUniform(morph)};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));
        SDL_GPUBuffer* storage[2] = {palette.buffer().get(), morph.targets->deltas.get()};
        SDL_BindGPUVertexStorageBuffers(m_pass.get(), 0, storage, 2);
        const SDL_GPUBufferBinding vertices[2] = {{mesh.vertexBuffer(), 0}, {skinBufferOf(mesh, skin), 0}};
        SDL_GPUBufferBinding indices{mesh.indexBuffer(), 0};
        SDL_BindGPUVertexBuffers(m_pass.get(), 0, vertices, 2);
        SDL_BindGPUIndexBuffer(m_pass.get(), &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass.get(), mesh.indexCount, 1, mesh.firstIndex, mesh.vertexOffset, 0);
        countDraw(pass, mesh.indexCount);
    }

    void MeshRenderer::submit(const RenderQueue& queue) {
        bool onGpu = false;
        const WithoutMotion quiet(m_motion);
        if (quiet.motion && m_pass) quiet.motion->add(queue);
        if (m_pass && m_gpuScene) {
            m_gpuScene->setQueue(queue);
            onGpu = submit(*m_gpuScene);
        }
        for (const DrawItem& item : queue.items()) {
            if (onGpu && GpuScene::accepts(item)) continue;
            drawMorphed(*item.mesh, item.morph, item.model, item.texture, item.pass, item.material);
        }
    }

    bool MeshRenderer::submit(GpuScene& scene) {
        if (!m_pass || !pipelineFor(MeshKind::Scene, MeshPass::Opaque, false)) return false;
        if (scene.size() == 0) return true;
        if (!scene.cull(*m_cmd, m_viewProjection, m_viewportSize)) return false;
        if (m_motion) m_motion->add(scene);
        for (const GpuScene::Batch& batch : scene.batches()) {
            prepareDraw(pipelineFor(MeshKind::Scene, batch.pass, batch.material.doubleSided), batch.texture,
                        batch.material);
            SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &m_viewProjection, sizeof(m_viewProjection));
            scene.draw(m_pass.get(), batch);
            m_stats.drawCalls[std::size_t(batch.pass)]++;
        }
        m_stats.gpuObjects += scene.size();
        return true;
    }

    bool MeshRenderer::draw(const Terrain& terrain) {
        if (!m_pass || !terrain.ready()) return false;
        if (!m_terrain) {
            const GpuShader fragment = Terrain::createFragmentShader(m_device);
            if (!fragment) return false;
            GraphicsPipelineDesc desc;
            desc.fragmentShader = &fragment;
            desc.colorFormat = m_colorFormat;
            desc.depthFormat = m_device.depthFormat();
            desc.depthClip = true;
            m_terrain = Terrain::createPipeline(m_device, desc);
            if (!m_terrain) return false;
        }
        prepareLighting(m_terrain.get());
        terrain.pushMaterial(*m_cmd);
        m_materialDirty = true;
        const Terrain::Textures textures = terrain.textures();
        bindTextures({textures.color, textures.surface, textures.splat, textures.normals,
                      SDL_GPUTextureSamplerBinding{m_white.gpu().get(), m_materialSampler.get()}});
        const auto opaque = std::size_t(MeshPass::Opaque);
        const std::uint32_t patches = terrain.draw(*m_cmd, m_pass.get(), m_viewProjection,
                                                   Frustum::fromViewProjection(m_viewProjection),
                                                   m_cameraPosition, m_stats.drawCalls[opaque]);
        m_stats.triangles[opaque] +=
            std::uint64_t(patches) * TerrainLod::kPatchQuads * TerrainLod::kPatchQuads * 2;
        return true;
    }

    void MeshRenderer::drawInstanced(const GpuMesh& mesh, const InstanceBuffer& instances,
                                     std::uint32_t first, std::uint32_t count, const Texture2D* texture,
                                     MeshPass pass, const MeshMaterial& material) {
        if (!m_pass || mesh.empty() || count == 0 || !instances.valid()) return;
        if (std::uint64_t(first) + count > instances.capacity() ||
            std::uint64_t(first) + count > instances.size()) {
            MGE_LOG_ERROR("Graphics", "drawInstanced: instances [", first, ", ", first + count,
                          ") outside the buffer (", instances.size(), ")");
            return;
        }
        prepareDraw(pipelineFor(MeshKind::Instanced, pass, material.doubleSided), texture, material);
        const InstancedTransforms transforms{
            m_viewProjection, glm::vec4(material.detailScale, material.detailStrength, 0.0f, 0.0f),
            glm::uvec4(first, count, 0u, 0u), material.flash};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));
        SDL_GPUBuffer* storage = instances.buffer().get();
        SDL_BindGPUVertexStorageBuffers(m_pass.get(), 0, &storage, 1);
        SDL_GPUBufferBinding vertices{mesh.vertexBuffer(), 0};
        SDL_GPUBufferBinding indices{mesh.indexBuffer(), 0};
        SDL_BindGPUVertexBuffers(m_pass.get(), 0, &vertices, 1);
        SDL_BindGPUIndexBuffer(m_pass.get(), &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass.get(), mesh.indexCount, count, mesh.firstIndex, mesh.vertexOffset,
                                     0);
        countDraw(pass, mesh.indexCount * count);
        m_stats.instances += count;
    }

    void MeshRenderer::drawSkinnedInstanced(const GpuSkinnedMesh& mesh, const JointPalette& palette,
                                            std::uint32_t firstJoint, std::uint32_t jointCount,
                                            const InstanceBuffer& instances, std::uint32_t first,
                                            std::uint32_t count, const Texture2D* texture, MeshPass pass,
                                            const MeshMaterial& material) {
        drawSkinnedInstanced(mesh.mesh, mesh.skin, palette, firstJoint, jointCount, instances, first, count,
                             texture, pass, material);
    }

    void MeshRenderer::drawSkinnedInstanced(const GpuMesh& mesh, const GpuBuffer& skin,
                                            const JointPalette& palette, std::uint32_t firstJoint,
                                            std::uint32_t jointCount, const InstanceBuffer& instances,
                                            std::uint32_t first, std::uint32_t count,
                                            const Texture2D* texture, MeshPass pass,
                                            const MeshMaterial& material) {
        if (!m_pass || mesh.empty() || !skinBufferOf(mesh, skin) || !palette.valid() || jointCount == 0 ||
            count == 0 || !instances.valid())
            return;
        if (std::uint64_t(first) + count > instances.capacity() ||
            std::uint64_t(first) + count > instances.size()) {
            MGE_LOG_ERROR("Graphics", "drawSkinnedInstanced: instances [", first, ", ", first + count,
                          ") outside the buffer (", instances.size(), ")");
            return;
        }
        if (std::uint64_t(firstJoint) + std::uint64_t(jointCount) * count > palette.capacity()) {
            MGE_LOG_ERROR("Graphics", "drawSkinnedInstanced: joints [", firstJoint, ", ",
                          std::uint64_t(firstJoint) + std::uint64_t(jointCount) * count,
                          ") outside the palette (", palette.capacity(), ")");
            return;
        }
        prepareDraw(pipelineFor(MeshKind::SkinnedInstanced, pass, material.doubleSided), texture, material);
        const SkinnedInstancedTransforms transforms{
            m_viewProjection, glm::vec4(material.detailScale, material.detailStrength, 0.0f, 0.0f),
            glm::uvec4(first, count, 0u, 0u), glm::uvec4(firstJoint, jointCount, 0u, 0u), material.flash};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));
        SDL_GPUBuffer* storage[2] = {palette.buffer().get(), instances.buffer().get()};
        SDL_BindGPUVertexStorageBuffers(m_pass.get(), 0, storage, 2);
        const SDL_GPUBufferBinding vertices[2] = {{mesh.vertexBuffer(), 0}, {skinBufferOf(mesh, skin), 0}};
        SDL_GPUBufferBinding indices{mesh.indexBuffer(), 0};
        SDL_BindGPUVertexBuffers(m_pass.get(), 0, vertices, 2);
        SDL_BindGPUIndexBuffer(m_pass.get(), &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass.get(), mesh.indexCount, count, mesh.firstIndex, mesh.vertexOffset,
                                     0);
        countDraw(pass, mesh.indexCount * count);
        m_stats.instances += count;
    }

    void MeshRenderer::submit(const std::vector<InstanceBatch>& batches, const InstanceBuffer& instances) {
        for (const InstanceBatch& b : batches) {
            if (!b.mesh) continue;
            if (b.instanced)
                drawInstanced(*b.mesh, instances, b.first, b.count, b.texture, b.pass, b.material);
            else
                drawMorphed(*b.mesh, b.morph, b.model, b.texture, b.pass, b.material);
        }
    }

    void MeshRenderer::drawLines(const GpuBuffer& vertices, std::uint32_t vertexCount) {
        if (!m_pass || !vertices || vertexCount == 0) return;
        SDL_BindGPUGraphicsPipeline(m_pass.get(), m_lines.get());
        m_boundPipeline = m_lines.get();
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &m_viewProjection, sizeof(m_viewProjection));
        SDL_GPUBufferBinding binding{vertices.get(), 0};
        SDL_BindGPUVertexBuffers(m_pass.get(), 0, &binding, 1);
        SDL_DrawGPUPrimitives(m_pass.get(), vertexCount, 1, 0, 0);
        // The next mesh re-uploads its uniforms (this pipeline used vertex slot 0 with a different layout)
    }

    void MeshRenderer::end() {
        m_pass.end();
        m_scope.reset();
        m_cmd = nullptr;
        m_boundPipeline = nullptr;
    }
}
