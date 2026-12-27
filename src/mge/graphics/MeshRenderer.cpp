#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/detail/MeshFragment.h>
#include <mge/graphics/MotionVectors.h>

#include <mge/core/Log.h>
#include <mge/graphics/ReflectionProbes.h>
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
#include <shaders/water_frag.h>
#include <shaders/water_vert.h>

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

        constexpr std::size_t kMaxProbesInView = 16; // MGE_MAX_PROBES
        struct ProbeUniform {
            std::array<glm::vec4, 3> toBox{};
            glm::vec4 halfSize{0.0f};
            glm::vec4 position{0.0f};
            glm::vec4 options{0.0f};
        };

        // water.glsl
        struct WaterUniform {
            glm::mat4 viewProjection;
            glm::mat4 model;
            std::array<glm::vec4, WaterWaves::kComponents> waves;
            glm::vec4 color;
            glm::vec4 absorption;
            glm::vec4 foam;
            glm::vec4 ripples;
            glm::vec4 wind;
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
            // MGE_REFLECTIONS
            glm::mat4 sceneToClip{1.0f};
            glm::mat4 sceneFromClip{1.0f};
            glm::vec4 sceneToUv{0.0f};
            glm::vec4 sceneUvLimits{0.0f};
            glm::vec4 sceneTrace{0.0f};
            glm::vec4 sceneTrace2{0.0f};
            glm::vec4 probeParams{0.0f};
            std::array<ProbeUniform, kMaxProbesInView> probes{};
            VolumetricFog::Uniform fog; // MGE_FOG_VOLUME_BINDING
        };
        static_assert(sizeof(LightingUniform) <= 4096); // Of one push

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

        void fillLighting(LightingUniform& out, const Lighting& l, const glm::vec3& cameraPosition) {
            out.toSun = glm::vec4(-glm::normalize(l.sunDirection), 0.0f);
            out.sunColor = glm::vec4(l.sunColor, 0.0f);
            out.skyAmbient = glm::vec4(l.skyAmbient, 0.0f);
            out.groundAmbient = glm::vec4(l.groundAmbient, 0.0f);
            out.fogColor = glm::vec4(l.fogColor, 0.0f);
            out.fogParams = glm::vec4(l.fogStart, l.fogEnd, l.fog ? 1.0f : 0.0f, 0.0f);
            out.cameraPosition = glm::vec4(cameraPosition, 1.0f);
        }

        // Of a shadow map that is on, or none
        ShadowUniform shadowUniform(const ShadowMap* map, const glm::mat4& viewProjection) {
            ShadowUniform data;
            if (!map) return data;
            const ShadowCascades& c = map->cascades();
            const ShadowSettings& s = map->settings();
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
            const glm::mat4 rows = glm::transpose(viewProjection);
            const bool perspective = glm::length(glm::vec3(rows[3])) > 1e-6f;
            const glm::vec3 forward = glm::normalize(glm::vec3(rows[perspective ? 3 : 2]));
            data.camera = glm::vec4(forward, 1.0f / float(std::max<std::uint32_t>(s.resolution, 1)));
            if (map->slotCount() > 0) {
                for (int i = 0; i < map->slotCount() && i < kMaxShadowTiles; ++i) {
                    data.slotViewProjection[std::size_t(i)] = map->slotViewProjection(i);
                    data.slotRect[std::size_t(i)] = map->slotRect(i);
                }
                data.localParams =
                    glm::vec4(float(kShadowAtlasLayer), s.spotDepthBias, s.spotNormalOffset, 0.0f);
            }
            return data;
        }

        void fillProbes(LightingUniform& out, const ReflectionProbes& probes, const glm::mat4& viewProjection,
                        const glm::vec3& cameraPosition) {
            using Baked = ReflectionProbes::Baked;
            std::array<const Baked*, kMaxProbesInView> shown{};
            std::size_t count = 0;
            const Frustum frustum = Frustum::fromViewProjection(viewProjection);
            const auto distance = [&](const Baked* b) {
                return glm::distance(b->placed.center, cameraPosition) - glm::length(b->placed.halfSize);
            };
            for (const Baked& baked : probes.baked()) {
                const float radius = glm::length(baked.placed.halfSize) + baked.placed.probe.blend;
                if (!frustum.intersects(Sphere{baked.placed.center, radius})) continue;
                if (count < shown.size()) {
                    shown[count++] = &baked;
                    continue;
                }
                // The farthest one leaves, and the others stay in their order
                std::size_t farthest = 0;
                for (std::size_t i = 1; i < count; i++) {
                    if (distance(shown[i]) > distance(shown[farthest])) farthest = i;
                }
                if (distance(&baked) >= distance(shown[farthest])) continue;
                std::move(shown.begin() + std::ptrdiff_t(farthest) + 1, shown.end(),
                          shown.begin() + std::ptrdiff_t(farthest));
                shown.back() = &baked;
            }
            out.probeParams =
                glm::vec4(float(count), float(probes.specularMips() - 1), float(probes.specularMips()), 0.0f);
            for (std::size_t i = 0; i < count; i++) {
                const PlacedReflectionProbe& placed = shown[i]->placed;
                const glm::mat4 rows = glm::transpose(placed.toBox);
                ProbeUniform& probe = out.probes[i];
                probe.toBox = {rows[0], rows[1], rows[2]};
                probe.halfSize = glm::vec4(placed.halfSize, std::max(placed.probe.blend, 1e-3f));
                probe.position = glm::vec4(placed.position, float(shown[i]->layer));
                probe.options =
                    glm::vec4(placed.probe.intensity, std::clamp(placed.probe.diffuse, 0.0f, 1.0f),
                              placed.probe.boxProjection ? 1.0f : 0.0f, 0.0f);
            }
        }
    }

    MeshRenderer::MeshRenderer(GpuDevice& device, SDL_GPUTextureFormat colorFormat)
        : m_device(device), m_colorFormat(colorFormat), m_clusters(device), m_noDecals(device),
          m_decalClusters(device), m_sceneCopy(device), m_lastFrame(device), m_fog(device) {
        ShaderResources vertexResources;
        vertexResources.uniformBuffers = 1; // Transforms
        const ShaderResources fragmentResources = detail::meshFragmentResources();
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
            info.type = SDL_GPU_TEXTURETYPE_CUBE_ARRAY; // The same for the reflection probes (#526)
            m_noProbes = device.createTexture(info);
            for (std::uint32_t face = 0; face < 6 && m_noProbes; ++face)
                device.uploadTextureLayer(m_noProbes, 1, 1, black, 4, face);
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
        m_wholeFrame = !m_keepColor;
        m_targetSize = m_viewportSize;
        return beginPass(cmd, target, m_depth.get(), clearColor);
    }

    bool MeshRenderer::begin(CommandBuffer& cmd, RenderTexture& target, const glm::vec4& clearColor) {
        if (!valid() || !target.setFormat(m_colorFormat)) return false;
        m_viewportSize = {target.width(), target.height()};
        m_viewport = {0, 0, target.width(), target.height()};
        m_wholeFrame = false;
        m_targetSize = m_viewportSize;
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
        m_target = target;
        m_passViews.clear();
        m_copied = false;
        m_fogDirty = true;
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
        m_stats = {};
        resetBoundPipeline(); // New command buffer: must re-upload lighting uniforms
        m_lightGridDirty = true;
        return static_cast<bool>(m_pass);
    }

    // --- Images of the scene (#526) ---

    void MeshRenderer::beginView() {
        m_copied = false;
        if (m_pass) m_passViews.push_back({m_viewport, m_viewProjection});
    }

    bool MeshRenderer::copyScene() {
        if (m_copied) return true;
        if (m_device.isWindowTarget(m_target) || !m_device.canSampleDepth()) return false;
        pausePass();
        {
            const GpuScope scope(*m_cmd, "scene copy");
            m_copied =
                m_sceneCopy.update(*m_cmd, m_target, m_passDepth, m_targetSize.x, m_targetSize.y, m_viewport);
        }
        return resumePass() && m_copied;
    }

    void MeshRenderer::pausePass() {
        m_pass.end();
        m_scope.reset();
    }

    bool MeshRenderer::resumePass() {
        ColorTarget color;
        color.texture = m_target;
        color.clear = false;
        DepthTarget depth;
        depth.texture = m_passDepth;
        depth.clear = false;
        depth.store = true;
        m_scope.emplace(*m_cmd, "scene", GpuScope::Kind::Whole);
        m_pass = m_cmd->beginRenderPass(color, &depth);
        resetBoundPipeline();
        if (m_pass) setViewport(m_viewport);
        return static_cast<bool>(m_pass);
    }

    const VolumetricFog& MeshRenderer::prepareVolumetricFog() {
        if (!m_fogDirty || !m_pass) return m_fog;
        m_fogDirty = false;
        m_lightingDirty = true;
        m_fog.clear();
        if (!m_fogSettings.enabled) return m_fog;
        buildClusters();
        LightingUniform lighting;
        fillLighting(lighting, m_lighting, m_cameraPosition);
        const LightClusters::Uniform localLights = localLighting();
        const ShadowUniform shadows = shadowUniform(shadowed() ? m_shadows : nullptr, m_viewProjection);
        VolumetricFog::Light light;
        light.shadowMap =
            shadowed() ? SDL_GPUTextureSamplerBinding{m_shadows->texture().get(), m_shadows->compareSampler()}
                       : SDL_GPUTextureSamplerBinding{m_noShadows.get(), m_shadowSampler.get()};
        light.localLights = m_clusters.lights();
        light.clusters = m_clusters.clusters().get();
        light.lighting = {&lighting, offsetof(LightingUniform, environment)};
        light.localLighting = {&localLights, sizeof(localLights)};
        light.shadows = {&shadows, sizeof(shadows)};
        pausePass();
        {
            const GpuScope scope(*m_cmd, "volumetric fog");
            m_fog.update(*m_cmd, m_fogSettings, m_fogTime, m_viewProjection, light);
        }
        resumePass();
        return m_fog;
    }

    const SceneCopy* MeshRenderer::shownScene(CopiedView& view) const {
        if (m_copied) {
            view = {m_viewport, m_viewProjection};
            return &m_sceneCopy;
        }
        if (!m_screenReflections.enabled || !m_wholeFrame || m_waterDrawn) return nullptr;
        const auto same = [&](const CopiedView& v) {
            return v.rect.x == m_viewport.x && v.rect.y == m_viewport.y && v.rect.width == m_viewport.width &&
                   v.rect.height == m_viewport.height;
        };
        const auto found = std::find_if(m_lastViews.begin(), m_lastViews.end(), same);
        if (found == m_lastViews.end()) return nullptr;
        view = *found;
        return &m_lastFrame;
    }

    namespace {
        void fillScene(LightingUniform& out, const SceneCopy& copy, const PixelRect& rect,
                       const glm::mat4& viewProjection, const ScreenReflectionSettings& settings) {
            const glm::vec2 size(copy.width(), copy.height());
            const glm::vec2 low = glm::vec2(rect.x, rect.y) / size;
            const glm::vec2 part = glm::vec2(rect.width, rect.height) / size;
            out.sceneToClip = viewProjection;
            out.sceneFromClip = glm::inverse(viewProjection);
            out.sceneToUv = glm::vec4(part.x * 0.5f, -part.y * 0.5f, low + part * 0.5f);
            out.sceneUvLimits = glm::vec4(low + 0.5f / size, low + part - 0.5f / size);
            const glm::mat4 rows = glm::transpose(viewProjection);
            const bool perspective = glm::length(glm::vec3(rows[3])) > 1e-6f;
            if (settings.enabled && perspective)
                out.sceneTrace = glm::vec4(settings.maxDistance, settings.thickness,
                                           float(std::clamp(settings.steps, 1, 256)),
                                           std::max(settings.maxRoughness, 1e-3f));
            out.sceneTrace2 = glm::vec4(std::clamp(settings.intensity, 0.0f, 1.0f), float(copy.mips() - 1),
                                        0.5f * float(rect.height) * glm::length(glm::vec3(rows[1])), 1.0f);
        }
    } // namespace

    const EnvironmentMap* MeshRenderer::environment() const {
        const EnvironmentMap* env = m_lighting.environment;
        return env && env->valid() && env->ready() && m_lighting.environmentIntensity > 0.0f ? env : nullptr;
    }

    bool MeshRenderer::valid() const {
        for (std::size_t i = 0; i < kEagerMeshKinds * kMeshPassCount * 2; i += 2) // The back-face culled ones
            if (!m_pipelines[i]) return false;
        return m_lines && m_sampler && m_materialSampler && m_white && m_noShadows && m_shadowSampler &&
               m_noEnvironment && m_noProbes && m_clusters.valid() && m_noDecals.valid() &&
               m_decalClusters.valid() && m_fog.valid();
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
        prepareVolumetricFog(); // First: it may reopen the pass
        if (!m_pass) return;
        if (pipeline != m_boundPipeline) {
            SDL_BindGPUGraphicsPipeline(m_pass.get(), pipeline);
            m_boundPipeline = pipeline;
        }
        if (m_lightingDirty) {
            LightingUniform lighting;
            fillLighting(lighting, m_lighting, m_cameraPosition);
            if (const EnvironmentMap* env = environment())
                lighting.environment = glm::vec4(m_lighting.environmentIntensity,
                                                 float(env->settings().specularMips - 1), 0.0f, 0.0f);
            if (m_probes && m_probes->valid())
                fillProbes(lighting, *m_probes, m_viewProjection, m_cameraPosition);
            CopiedView view;
            if (const SceneCopy* scene = shownScene(view)) {
                ScreenReflectionSettings settings = m_screenReflections;
                if (m_waterDrawn) settings.enabled = m_waterReflections;
                fillScene(lighting, *scene, view.rect, view.viewProjection, settings);
            }
            lighting.fog = m_fog.uniform();
            SDL_PushGPUFragmentUniformData(m_cmd->get(), 0, &lighting, sizeof(lighting));
            m_lightingDirty = false;
        }
        if (m_shadowsDirty) {
            const ShadowUniform shadows = shadowUniform(shadowed() ? m_shadows : nullptr, m_viewProjection);
            SDL_PushGPUFragmentUniformData(m_cmd->get(), 2, &shadows, sizeof(shadows));
            m_shadowsDirty = false;
        }
        buildClusters();
        if (m_localLightsDirty) {
            const LightClusters::Uniform lights = localLighting();
            SDL_PushGPUFragmentUniformData(m_cmd->get(), 1, &lights, sizeof(lights));
            m_localLightsDirty = false;
        }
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
        const bool shadows = shadowed();
        const EnvironmentMap* env = environment();
        const auto cube = [&](const GpuTexture& t) {
            return env ? SDL_GPUTextureSamplerBinding{t.get(), env->sampler()}
                       : SDL_GPUTextureSamplerBinding{m_noEnvironment.get(), m_materialSampler.get()};
        };
        const DecalSet& decals = m_decals && m_decals->valid() ? *m_decals : m_noDecals;
        const bool probes = m_probes && m_probes->valid();
        CopiedView view;
        const SceneCopy* const scene = shownScene(view);
        const SDL_GPUTextureSamplerBinding bindings[detail::kMeshFragmentSamplers] = {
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
            {decals.surfaceTexture(), decals.sampler()},
            {(probes ? m_probes->texture() : m_noProbes).get(),
             probes ? m_probes->sampler() : m_materialSampler.get()},
            {(scene ? scene->color() : m_white.gpu()).get(),
             scene ? scene->sampler() : m_materialSampler.get()},
            {(scene ? scene->depth() : m_white.gpu()).get(), m_sampler.get()},
            m_fog.texture()};
        SDL_BindGPUFragmentSamplers(m_pass.get(), 0, bindings, detail::kMeshFragmentSamplers);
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

    bool MeshRenderer::shadowed() const {
        return m_shadows && m_shadows->valid() && m_shadows->settings().enabled;
    }

    void MeshRenderer::buildClusters() {
        if (!m_lightGridDirty) return;
        m_clusters.build(*m_cmd, m_localLights, m_viewProjection, shadowed() ? m_shadows : nullptr);
        m_stats.localLights += m_clusters.lightCount();
        m_stats.localLightUploads += m_clusters.lightCount() > 0 ? 1 : 0;
        static const std::vector<LocalLight> kNone;
        const bool decals = m_decals && m_decals->valid();
        m_decalClusters.build(*m_cmd, decals ? m_decals->bounds() : kNone, m_viewProjection, nullptr, true);
        m_stats.decals += m_decalClusters.lightCount();
        m_lightGridDirty = false;
        m_localLightsDirty = true;
    }

    LightClusters::Uniform MeshRenderer::localLighting() const {
        LightClusters::Uniform data = m_clusters.uniform();
        if (m_decalClusters.lightCount() > 0) {
            const LightClusters::Uniform decals = m_decalClusters.uniform();
            data.clip = decals.clip; // The same if there are lights: both are of this camera
            data.depth = decals.depth;
            data.options = decals.options;
            data.decalSlices = decals.slices;
        }
        return data;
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
        if (m_pass && m_gpuScene && m_gpuScene->valid()) {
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

    bool MeshRenderer::drawWater(const GpuMesh& mesh, const glm::mat4& model, const WaterMaterial& water,
                                 double time) {
        if (!m_pass || mesh.empty()) return false;
        const bool image = copyScene();
        if (!m_pass) return false;
        GpuGraphicsPipeline& pipeline = image ? m_water : m_blendedWater;
        if (!pipeline) {
            ShaderResources vertexResources;
            vertexResources.uniformBuffers = 1;
            const GpuShader vertex = m_device.createShader(shaders::kWaterVert, vertexResources);
            const GpuShader fragment =
                m_device.createShader(shaders::kWaterFrag, detail::meshFragmentResources());
            GraphicsPipelineDesc desc;
            desc.vertexShader = &vertex;
            desc.fragmentShader = &fragment;
            desc.colorFormat = m_colorFormat;
            desc.depthFormat = m_device.depthFormat();
            desc.cullMode = SDL_GPU_CULLMODE_NONE; // Also from below
            desc.depthClip = true;
            if (!image) desc.blend = BlendMode::Alpha;
            if (vertex && fragment) pipeline = m_device.createGraphicsPipeline(desc);
            if (!pipeline) return false;
        }

        m_waterDrawn = true;
        m_waterReflections = water.screenReflections;
        m_lightingDirty = true; // With what its rays look into
        prepareLighting(pipeline.get());
        WaterUniform data;
        data.viewProjection = m_viewProjection;
        data.model = model;
        const auto waves = water.waves.components(time);
        for (std::size_t i = 0; i < waves.size(); i++)
            data.waves[i] = glm::vec4(waves[i].wave, waves[i].phase, waves[i].amplitude);
        data.color = glm::vec4(water.color, std::clamp(water.roughness, 0.0f, 1.0f));
        data.absorption = glm::vec4(glm::max(water.absorption, glm::vec3(0.0f)), water.refraction);
        data.foam = glm::vec4(water.foamColor, water.foam);
        data.ripples = glm::vec4(water.ripples, 1.0f / std::max(water.rippleSize, 0.01f), float(time),
                                 std::clamp(water.reflection, 0.0f, 1.0f));
        const float wind = glm::length(water.waves.direction);
        data.wind =
            glm::vec4(wind > 1e-6f ? water.waves.direction / wind : glm::vec2(1.0f, 0.0f), 0.0f, 0.0f);
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &data, sizeof(data));
        SDL_PushGPUFragmentUniformData(m_cmd->get(), 3, &data, sizeof(data));
        m_materialDirty = true;
        const SDL_GPUTextureSamplerBinding white{m_white.gpu().get(), m_materialSampler.get()};
        bindTextures({white, white, white, white, white});

        const SDL_GPUBufferBinding vertices{mesh.vertexBuffer(), 0};
        const SDL_GPUBufferBinding indices{mesh.indexBuffer(), 0};
        SDL_BindGPUVertexBuffers(m_pass.get(), 0, &vertices, 1);
        SDL_BindGPUIndexBuffer(m_pass.get(), &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass.get(), mesh.indexCount, 1, mesh.firstIndex, mesh.vertexOffset, 0);
        countDraw(MeshPass::Transparent, mesh.indexCount);
        m_waterDrawn = false;
        m_lightingDirty = true;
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
        const bool drawn = static_cast<bool>(m_pass);
        m_pass.end();
        m_scope.reset();
        if (drawn && m_wholeFrame) { // For the reflections of the next frame
            m_lastViews.clear();
            if (m_screenReflections.enabled && !m_device.isWindowTarget(m_target) &&
                m_device.canSampleDepth()) {
                const GpuScope scope(*m_cmd, "scene copy");
                if (m_lastFrame.update(*m_cmd, m_target, m_passDepth, m_targetSize.x, m_targetSize.y,
                                       {0, 0, m_targetSize.x, m_targetSize.y}))
                    m_lastViews = m_passViews;
            }
        }
        m_cmd = nullptr;
        m_boundPipeline = nullptr;
    }
}
