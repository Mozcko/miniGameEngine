#include <mge/graphics/PostProcess.h>

#include <mge/core/Inspect.h>
#include <mge/core/Log.h>
#include <mge/gpu/GpuTimer.h>
#include <mge/gpu/Pipeline.h>

#include <shaders/post_bloom_down_frag.h>
#include <shaders/post_bloom_up_frag.h>
#include <shaders/post_composite_frag.h>
#include <shaders/post_dof_frag.h>
#include <shaders/post_fxaa_frag.h>
#include <shaders/post_motion_blur_frag.h>
#include <shaders/post_motion_spread_frag.h>
#include <shaders/post_motion_tiles_frag.h>
#include <shaders/post_smaa_blend_frag.h>
#include <shaders/post_smaa_edges_frag.h>
#include <shaders/post_smaa_weights_frag.h>
#include <shaders/post_ssao_blur_frag.h>
#include <shaders/post_ssao_frag.h>
#include <shaders/post_taa_frag.h>
#include <shaders/post_vert.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        struct BloomDownUniforms {
            glm::vec4 texel;
            glm::vec4 params;
        };
        struct BloomUpUniforms {
            glm::vec4 texel;
        };
        struct CompositeUniforms {
            glm::vec4 tone;
            glm::vec4 vignette;
            glm::vec4 quantize;
            glm::vec4 scene;
            glm::vec4 ao;
        };
        struct SsaoUniforms {
            glm::mat4 projection;
            glm::mat4 inverseProjection;
            glm::vec4 params;
            glm::vec4 texel;
        };
        struct SsaoBlurUniforms {
            glm::mat4 inverseProjection;
            glm::vec4 texel;
        };
        constexpr SDL_GPUTextureFormat kAoFormat = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
        struct FxaaUniforms {
            glm::vec4 texel;
        };
        struct SmaaUniforms {
            glm::vec4 size;
            glm::vec4 params;
        };
        constexpr int kSmaaSearchSteps = 32;
        constexpr SDL_GPUTextureFormat kSmaaEdgesFormat = SDL_GPU_TEXTUREFORMAT_R8G8_UNORM;
        constexpr SDL_GPUTextureFormat kSmaaWeightsFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

        // ---- SMAA area texture (#369): a port of the orthogonal part of SMAA's AreaTex.py ----

        // Area under the segment p1→p2 over the pixel [x, x + 1]: (below zero, above zero)
        glm::vec2 segmentArea(glm::vec2 p1, glm::vec2 p2, float x) {
            const float x1 = std::max(x, p1.x), x2 = std::min(x + 1.0f, p2.x);
            if (x2 <= x1) return glm::vec2(0.0f);
            const auto yAt = [&](float t) { return p1.y + (p2.y - p1.y) * (t - p1.x) / (p2.x - p1.x); };
            const float y1 = yAt(x1), y2 = yAt(x2);
            glm::vec2 result(0.0f);
            const auto add = [&](float a) {
                if (a < 0.0f)
                    result.x += -a;
                else
                    result.y += a;
            };
            if ((y1 >= 0.0f) == (y2 >= 0.0f) || std::abs(y1) < 1e-6f || std::abs(y2) < 1e-6f) {
                add((y1 + y2) * 0.5f * (x2 - x1)); // Trapezoid
            } else {
                const float xc = x1 + (x2 - x1) * y1 / (y1 - y2); // Zero crossing: two triangles
                add(y1 * (xc - x1) * 0.5f);
                add(y2 * (x2 - xc) * 0.5f);
            }
            return result;
        }

        // Rounder ends for short U shapes (SMAA's smootharea, SMOOTH_MAX_DISTANCE 32)
        glm::vec2 smoothArea(float d, glm::vec2 a1, glm::vec2 a2) {
            const glm::vec2 b1 = glm::sqrt(a1 * 2.0f) * 0.5f, b2 = glm::sqrt(a2 * 2.0f) * 0.5f;
            const float p = std::clamp(d / 32.0f, 0.0f, 1.0f);
            return glm::mix(b1, a1, p) + glm::mix(b2, a2, p);
        }
        struct DofUniforms {
            glm::vec4 texel;
            glm::vec4 focus;
            glm::vec4 clip;
        };
        // Near and far planes of a Z-in-[0, 1] perspective projection (glm::perspectiveRH_ZO)
        glm::vec2 nearFar(const glm::mat4& p) {
            const float a = p[2][2], b = p[3][2];
            if (std::abs(a) < 1e-12f || std::abs(a + 1.0f) < 1e-12f) return glm::vec2(0.1f, 100.0f);
            return glm::vec2(b / a, b / (a + 1.0f));
        }
        struct TaaUniforms {
            glm::vec4 size;
            glm::vec4 params;
        };
        struct MotionTileUniforms {
            glm::vec4 size;
            glm::vec4 params;
        };
        struct MotionBlurUniforms {
            glm::mat4 inverseProjection;
            glm::vec4 size;
            glm::vec4 params;
        };
        constexpr std::uint32_t kMotionTile = 16; // As in post_motion_tiles.frag

        // Van der Corput: places that fill [0, 1) evenly from the first ones on
        float halton(std::uint32_t index, std::uint32_t base) {
            float result = 0.0f, fraction = 1.0f;
            for (; index > 0; index /= base) {
                fraction /= float(base);
                result += fraction * float(index % base);
            }
            return result;
        }
        struct CustomUniforms {
            glm::vec4 resolution;
            glm::vec4 time;
            std::array<glm::vec4, 4> params;
        };

        GpuSampler makeSampler(GpuDevice& device, SDL_GPUFilter filter) {
            SDL_GPUSamplerCreateInfo info{};
            info.min_filter = filter;
            info.mag_filter = filter;
            info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
            info.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            info.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            return device.createSampler(info);
        }

        GpuGraphicsPipeline makePipeline(GpuDevice& device, const GpuShader& vertex,
                                         const ShaderCode& fragment, std::uint32_t samplers,
                                         SDL_GPUTextureFormat format, BlendMode blend) {
            ShaderResources resources;
            resources.samplers = samplers;
            resources.uniformBuffers = 1;
            const GpuShader fs = device.createShader(fragment, resources);
            if (!fs) return {};
            GraphicsPipelineDesc desc;
            desc.vertexShader = &vertex;
            desc.fragmentShader = &fs;
            desc.colorFormat = format;
            desc.gpuVertexInput = false;
            desc.cullMode = SDL_GPU_CULLMODE_NONE;
            desc.blend = blend;
            return device.createGraphicsPipeline(desc);
        }

        float clamp01(float v) {
            return std::clamp(v, 0.0f, 1.0f);
        }
    } // namespace

    glm::vec2 smaaOrthoArea(int e1, int e2, float left, float right) {
        // Crossing edges at an end: 1 = on the far side (+y), 3 = on the near side (−y), 4 = both
        const float d = left + right + 1.0f;
        const float o1 = 0.5f, o2 = -0.5f; // Line ends half a pixel into the far / near side (offset 0)
        const glm::vec2 middle(d * 0.5f, 0.0f), zero(0.0f);
        const auto area = [&](glm::vec2 a, glm::vec2 b) { return segmentArea(a, b, left); };
        const auto code = [](int e1v, int e2v) { return e1v * 10 + e2v; };
        switch (code(e1, e2)) {
        // L shapes: only the half on the crossing side is revectorized
        case 30: return left <= right ? area({0.0f, o2}, middle) : zero;
        case 10: return left <= right ? area({0.0f, o1}, middle) : zero;
        case 3: return left >= right ? area(middle, {d, o2}) : zero;
        case 1: return left >= right ? area(middle, {d, o1}) : zero;
        // U shapes
        case 33: return smoothArea(d, area({0.0f, o2}, middle), area(middle, {d, o2}));
        case 11: return smoothArea(d, area({0.0f, o1}, middle), area(middle, {d, o1}));
        // Z shapes (an end with crossings on both sides takes the other end's direction)
        case 13:
        case 43:
        case 14: return area({0.0f, o1}, {d, o2});
        case 31:
        case 34:
        case 41: return area({0.0f, o2}, {d, o1});
        default: return zero; // No crossings, or both sides at an end with nothing (or both) at the other
        }
    }

    std::vector<std::uint8_t> buildSmaaAreaTexture() {
        std::vector<std::uint8_t> rg(std::size_t(kSmaaAreaSize) * std::size_t(kSmaaAreaSize) * 2, 0);
        for (const int e1 : {0, 1, 3, 4})
            for (const int e2 : {0, 1, 3, 4})
                for (int y = 0; y < 16; ++y)
                    for (int x = 0; x < 16; ++x) {
                        // Distances are stored quadratically: texel x covers left = x²
                        const glm::vec2 a = smaaOrthoArea(e1, e2, float(x * x), float(y * y));
                        const std::size_t i = (std::size_t(e2 * 16 + y) * std::size_t(kSmaaAreaSize) +
                                               std::size_t(e1 * 16 + x)) *
                                              2;
                        rg[i] = static_cast<std::uint8_t>(std::lround(clamp01(a.x) * 255.0f));
                        rg[i + 1] = static_cast<std::uint8_t>(std::lround(clamp01(a.y) * 255.0f));
                    }
        return rg;
    }

    glm::vec3 applyColorGrade(const ColorGrade& grade, const glm::vec3& color) {
        glm::vec3 c = color * grade.gain + grade.lift * (glm::vec3(1.0f) - color);
        c = glm::pow(glm::max(c, glm::vec3(0.0f)), glm::vec3(1.0f) / glm::max(grade.gamma, glm::vec3(1e-3f)));
        c *= glm::vec3(1.0f + 0.1f * grade.temperature, 1.0f - 0.1f * grade.tint,
                       1.0f - 0.1f * grade.temperature);
        c = (c - glm::vec3(0.5f)) * grade.contrast + glm::vec3(0.5f);
        const float luma = glm::dot(c, glm::vec3(0.2126f, 0.7152f, 0.0722f));
        c = glm::mix(glm::vec3(luma), c, grade.saturation);
        return glm::clamp(c, glm::vec3(0.0f), glm::vec3(1.0f));
    }

    std::vector<std::uint8_t> buildGradingLut(const ColorGrade& grade, int size) {
        size = std::clamp(size, 2, 64);
        const int width = size * size;
        std::vector<std::uint8_t> rgba(std::size_t(width) * std::size_t(size) * 4);
        const float scale = 1.0f / float(size - 1);
        for (int g = 0; g < size; ++g)
            for (int b = 0; b < size; ++b)
                for (int r = 0; r < size; ++r) {
                    const glm::vec3 c = applyColorGrade(grade, glm::vec3(r, g, b) * scale);
                    std::uint8_t* px =
                        &rgba[(std::size_t(g) * std::size_t(width) + std::size_t(r + b * size)) * 4];
                    for (int k = 0; k < 3; ++k)
                        px[k] = static_cast<std::uint8_t>(std::lround(clamp01(c[k]) * 255.0f));
                    px[3] = 255;
                }
        return rgba;
    }

    PostSettings PostSettings::modern() {
        PostSettings s;
        s.bloom = true;
        s.bloomThreshold = 0.75f;
        s.bloomIntensity = 0.5f;
        s.tonemap = Tonemap::Aces;
        s.colorGrading = true;
        s.grade.contrast = 1.08f;
        s.grade.saturation = 1.1f;
        s.vignette = 0.35f;
        s.fxaa = true;
        s.ssao = true; // Only with setDepth()
        return s;
    }

    PostSettings PostSettings::ps1() {
        PostSettings s;
        s.renderScale = 0.3f;
        s.quantizeLevels = 32; // 15-bit colour
        s.dither = true;
        return s;
    }

    PostProcess::PostProcess(GpuDevice& device, SDL_GPUTextureFormat outputFormat)
        : m_device(device), m_outputFormat(outputFormat), m_jittering(!envFlag("MGE_DETERMINISTIC")) {
        m_vertex = device.createShader(shaders::kPostVert, ShaderResources{});
        if (!m_vertex) return;
        m_bloomDown =
            makePipeline(device, m_vertex, shaders::kPostBloomDownFrag, 1, kSceneFormat, BlendMode::None);
        m_bloomUp =
            makePipeline(device, m_vertex, shaders::kPostBloomUpFrag, 1, kSceneFormat, BlendMode::Additive);
        m_composite =
            makePipeline(device, m_vertex, shaders::kPostCompositeFrag, 4, outputFormat, BlendMode::None);
        m_ssao = makePipeline(device, m_vertex, shaders::kPostSsaoFrag, 1, kAoFormat, BlendMode::None);
        m_ssaoBlur =
            makePipeline(device, m_vertex, shaders::kPostSsaoBlurFrag, 2, kAoFormat, BlendMode::None);
        m_taa = makePipeline(device, m_vertex, shaders::kPostTaaFrag, 5, kSceneFormat, BlendMode::None);
        m_motionTiles = makePipeline(device, m_vertex, shaders::kPostMotionTilesFrag, 1,
                                     MotionVectors::kFormat, BlendMode::None);
        m_motionSpread = makePipeline(device, m_vertex, shaders::kPostMotionSpreadFrag, 1,
                                      MotionVectors::kFormat, BlendMode::None);
        m_motionBlur =
            makePipeline(device, m_vertex, shaders::kPostMotionBlurFrag, 4, kSceneFormat, BlendMode::None);
        m_dof = makePipeline(device, m_vertex, shaders::kPostDofFrag, 2, kSceneFormat, BlendMode::None);
        m_fxaa = makePipeline(device, m_vertex, shaders::kPostFxaaFrag, 1, outputFormat, BlendMode::None);
        m_smaaEdges =
            makePipeline(device, m_vertex, shaders::kPostSmaaEdgesFrag, 1, kSmaaEdgesFormat, BlendMode::None);
        m_smaaWeights = makePipeline(device, m_vertex, shaders::kPostSmaaWeightsFrag, 2, kSmaaWeightsFormat,
                                     BlendMode::None);
        m_smaaBlend =
            makePipeline(device, m_vertex, shaders::kPostSmaaBlendFrag, 2, outputFormat, BlendMode::None);
        {
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.format = SDL_GPU_TEXTUREFORMAT_R8G8_UNORM;
            info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
            info.width = info.height = kSmaaAreaSize;
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            info.sample_count = SDL_GPU_SAMPLECOUNT_1;
            m_smaaArea = device.createTexture(info);
            const std::vector<std::uint8_t> area = buildSmaaAreaTexture();
            if (m_smaaArea &&
                !device.uploadTextureLayer(m_smaaArea, kSmaaAreaSize, kSmaaAreaSize, area.data(), 2))
                m_smaaArea = {};
        }
        m_linear = makeSampler(device, SDL_GPU_FILTER_LINEAR);
        m_nearest = makeSampler(device, SDL_GPU_FILTER_NEAREST);
        m_black = device.createRenderTarget(1, 1, kSceneFormat);
        if (m_black) {
            // Cleared once to black
            CommandBuffer cmd = device.acquireCommandBuffer();
            if (cmd) {
                ColorTarget target;
                target.texture = m_black.get();
                target.clearColor = glm::vec4(0.0f);
                cmd.beginRenderPass(target).end();
                cmd.submit();
            }
        }
        m_valid = m_bloomDown && m_bloomUp && m_composite && m_fxaa && m_ssao && m_ssaoBlur && m_dof &&
                  m_linear && m_nearest && m_black && m_smaaEdges && m_smaaWeights && m_smaaBlend &&
                  m_smaaArea && m_taa && m_motionTiles && m_motionSpread && m_motionBlur;
        if (!m_valid) MGE_LOG_ERROR("Graphics", "Failed to create PostProcess");
    }

    void PostProcess::setSettings(const PostSettings& settings) {
        const ColorGrade& a = settings.grade;
        const ColorGrade& b = m_settings.grade;
        const bool sameGrade = a.contrast == b.contrast && a.saturation == b.saturation &&
                               a.temperature == b.temperature && a.tint == b.tint && a.lift == b.lift &&
                               a.gamma == b.gamma && a.gain == b.gain;
        if (settings.colorGrading != m_settings.colorGrading || !sameGrade) m_lutDirty = true;
        m_settings = settings;
        m_settings.renderScale = std::clamp(m_settings.renderScale, 0.05f, 1.0f);
        m_settings.bloomLevels = std::clamp(m_settings.bloomLevels, 1, 8);
        m_settings.ssaoSamples = std::clamp(m_settings.ssaoSamples, 4, 32);
        m_settings.ssaoRadius = std::max(m_settings.ssaoRadius, 1e-4f);
        m_settings.maxBlurRadius = std::clamp(m_settings.maxBlurRadius, 1.0f, 32.0f);
        m_settings.focalRegion = std::max(m_settings.focalRegion, 0.0f);
        m_settings.taaBlend = std::clamp(m_settings.taaBlend, 0.01f, 1.0f);
        m_settings.motionBlur = std::clamp(m_settings.motionBlur, 0.0f, 1.0f);
        m_settings.motionBlurLongest = std::clamp(m_settings.motionBlurLongest, 0.0f, 0.5f);
        m_settings.motionBlurSamples = std::clamp(m_settings.motionBlurSamples, 4, 32);
        if (antialiasing() != Antialiasing::Taa) {
            m_history = {};
            m_historyFrames = 0;
        }
        if (!needsMotion()) m_motion.reset();
    }

    Antialiasing PostProcess::antialiasing() const {
        if (m_settings.antialiasing != Antialiasing::None) return m_settings.antialiasing;
        return m_settings.fxaa ? Antialiasing::Fxaa : Antialiasing::None;
    }

    bool PostProcess::needsMotion() const {
        return antialiasing() == Antialiasing::Taa || m_settings.motionBlur > 0.0f;
    }

    MotionVectors* PostProcess::motion() {
        if (!m_valid || !needsMotion()) return nullptr;
        if (!m_motion) m_motion = std::make_unique<MotionVectors>(m_device);
        return m_motion->valid() ? m_motion.get() : nullptr;
    }

    CameraMatrices PostProcess::setCamera(const CameraMatrices& camera) {
        if (!needsMotion()) return camera;
        if (m_motion) m_motion->discard(); // Not of this frame
        const glm::vec3 forward = -glm::normalize(glm::vec3(glm::inverse(camera.view)[2]));
        if (m_historyFrames > 0 && glm::dot(forward, m_previousForward) < 0.866f) resetHistory();
        m_previousForward = forward;
        m_camera = camera;
        m_cameraSet = true;
        m_jitter = glm::vec2(0.0f);
        if (m_jittering && antialiasing() == Antialiasing::Taa && m_sceneWidth > 0) {
            m_jitterIndex = m_jitterIndex % 8 + 1;
            // In [-1, 1] of the image: a pixel is 2 / size
            m_jitter = (glm::vec2(halton(m_jitterIndex, 2), halton(m_jitterIndex, 3)) - 0.5f) * 2.0f /
                       glm::vec2(m_sceneWidth, m_sceneHeight);
        }
        CameraMatrices drawn = camera;
        if (m_jitter != glm::vec2(0.0f)) {
            glm::mat4 aside(1.0f);
            aside[3] = glm::vec4(m_jitter, 0.0f, 1.0f);
            drawn.projection = aside * camera.projection;
            drawn.viewProjection = aside * camera.viewProjection;
            drawn.frustum = Frustum::fromViewProjection(drawn.viewProjection);
        }
        m_drawn = drawn.viewProjection;
        return drawn;
    }

    void PostProcess::setDepth(SDL_GPUTexture* depth, const glm::mat4& projection) {
        m_depth = depth;
        m_projection = projection;
    }

    int PostProcess::addPass(const ShaderCode& fragment, const PostPassOptions& options) {
        CustomPass pass;
        pass.options = options;
        const bool hdr = options.stage == PostStage::Hdr;
        pass.pipeline = makePipeline(m_device, m_vertex, fragment, options.depth ? 2 : 1,
                                     hdr ? kSceneFormat : m_outputFormat, BlendMode::None);
        if (!pass.pipeline) {
            MGE_LOG_ERROR("Graphics", "PostProcess: custom pass pipeline failed");
            return -1;
        }
        m_custom.push_back(std::move(pass));
        return static_cast<int>(m_custom.size()) - 1;
    }

    void PostProcess::setPassEnabled(int pass, bool enabled) {
        if (pass >= 0 && pass < passCount()) m_custom[std::size_t(pass)].enabled = enabled;
    }

    void PostProcess::setPassParams(int pass, const std::array<glm::vec4, 4>& params) {
        if (pass >= 0 && pass < passCount()) m_custom[std::size_t(pass)].params = params;
    }

    void PostProcess::createTargets(std::uint32_t outputWidth, std::uint32_t outputHeight) {
        m_outputWidth = outputWidth;
        m_outputHeight = outputHeight;
        m_targetsScale = m_settings.renderScale;
        m_targetsBloomLevels = m_settings.bloomLevels;
        m_sceneWidth =
            std::max(1u, static_cast<std::uint32_t>(std::lround(float(outputWidth) * m_targetsScale)));
        m_sceneHeight =
            std::max(1u, static_cast<std::uint32_t>(std::lround(float(outputHeight) * m_targetsScale)));
        m_scene = m_device.createRenderTarget(m_sceneWidth, m_sceneHeight, kSceneFormat);
        m_bloom.clear();
        m_bloomSizes.clear();
        glm::uvec2 size(m_sceneWidth, m_sceneHeight);
        for (int i = 0; i < m_targetsBloomLevels; ++i) {
            size = glm::max(size / 2u, glm::uvec2(1u));
            m_bloom.push_back(m_device.createRenderTarget(size.x, size.y, kSceneFormat));
            m_bloomSizes.push_back(size);
        }
        m_aoSize = glm::max(glm::uvec2(m_sceneWidth, m_sceneHeight) / 2u, glm::uvec2(1u));
        for (GpuTexture& ao : m_ao) ao = m_device.createRenderTarget(m_aoSize.x, m_aoSize.y, kAoFormat);
        for (GpuTexture& hdr : m_hdr)
            hdr = {}; // Recreated at the new size when DoF or an HDR pass needs them
        for (GpuTexture& ping : m_ping)
            ping = m_device.createRenderTarget(outputWidth, outputHeight, m_outputFormat);
        m_history = {};
        m_historyFrames = 0;
        m_tiles = {};
        m_smaaTargets[0] = m_device.createRenderTarget(outputWidth, outputHeight, kSmaaEdgesFormat);
        m_smaaTargets[1] = m_device.createRenderTarget(outputWidth, outputHeight, kSmaaWeightsFormat);
    }

    SDL_GPUTexture* PostProcess::beginScene(std::uint32_t outputWidth, std::uint32_t outputHeight) {
        if (!m_valid || outputWidth == 0 || outputHeight == 0) return nullptr;
        if (!m_scene || outputWidth != m_outputWidth || outputHeight != m_outputHeight ||
            m_targetsScale != m_settings.renderScale || m_targetsBloomLevels != m_settings.bloomLevels)
            createTargets(outputWidth, outputHeight);
        return m_scene.get();
    }

    void PostProcess::rebuildLut() {
        m_lutDirty = false;
        if (!m_settings.colorGrading) return;
        constexpr int kSize = 16;
        const std::vector<std::uint8_t> pixels = buildGradingLut(m_settings.grade, kSize);
        if (!m_lut) {
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
            info.width = kSize * kSize;
            info.height = kSize;
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            info.sample_count = SDL_GPU_SAMPLECOUNT_1;
            m_lut = m_device.createTexture(info);
        }
        if (m_lut && m_device.uploadToTexture(m_lut, 0, 0, kSize * kSize, kSize, pixels.data()))
            m_lutSize = kSize;
    }

    void PostProcess::fullscreen(CommandBuffer& cmd, SDL_GPUTexture* target, bool clear,
                                 const GpuGraphicsPipeline& pipeline,
                                 const SDL_GPUTextureSamplerBinding* samplers, std::uint32_t samplerCount,
                                 const void* uniforms, std::uint32_t uniformSize) {
        ColorTarget color;
        color.texture = target;
        color.clear = clear;
        color.clearColor = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        RenderPass pass = cmd.beginRenderPass(color);
        if (!pass) return;
        SDL_BindGPUGraphicsPipeline(pass.get(), pipeline.get());
        SDL_BindGPUFragmentSamplers(pass.get(), 0, samplers, samplerCount);
        SDL_PushGPUFragmentUniformData(cmd.get(), 0, uniforms, uniformSize);
        SDL_DrawGPUPrimitives(pass.get(), 3, 1, 0, 0);
        ++m_lastPasses;
    }

    SDL_GPUTexture* PostProcess::hdrTarget() {
        for (GpuTexture& hdr : m_hdr)
            if (!hdr) hdr = m_device.createRenderTarget(m_sceneWidth, m_sceneHeight, kSceneFormat);
        m_hdrNext ^= 1;
        return m_hdr[m_hdrNext].get();
    }

    SDL_GPUTexture* PostProcess::resolveHistory(CommandBuffer& cmd, bool occlusion) {
        for (GpuTexture& history : m_history)
            if (!history) history = m_device.createRenderTarget(m_sceneWidth, m_sceneHeight, kSceneFormat);
        if (!m_history[0] || !m_history[1]) return nullptr;
        const GpuScope scope(cmd, "post.antialiasing");
        std::swap(m_history[0], m_history[1]);
        const SDL_GPUTextureSamplerBinding bindings[5] = {
            {m_scene.get(), m_nearest.get()},
            {m_history[1].get(), m_linear.get()},
            {m_motion->texture().get(), m_nearest.get()},
            {m_depth, m_nearest.get()},
            {occlusion ? m_ao[1].get() : m_black.get(), m_linear.get()}};
        const glm::vec2 size(m_sceneWidth, m_sceneHeight);
        // A plain average at first, until there are enough of them
        const float share = std::max(m_settings.taaBlend, 1.0f / float(m_historyFrames + 1));
        const TaaUniforms u{glm::vec4(size, 1.0f / size),
                            glm::vec4(share, m_historyFrames > 0 ? 1.0f : 0.0f, occlusion ? 1.0f : 0.0f, 0)};
        fullscreen(cmd, m_history[0].get(), true, m_taa, bindings, 5, &u, sizeof(u));
        m_historyFrames = std::min(m_historyFrames + 1, 1000u);
        return m_history[0].get();
    }

    SDL_GPUTexture* PostProcess::blurMotion(CommandBuffer& cmd, SDL_GPUTexture* scene) {
        const glm::uvec2 scenePixels(m_sceneWidth, m_sceneHeight);
        if (!m_tiles[0]) {
            m_tileCount = (scenePixels + kMotionTile - 1u) / kMotionTile;
            for (GpuTexture& tiles : m_tiles)
                tiles = m_device.createRenderTarget(m_tileCount.x, m_tileCount.y, MotionVectors::kFormat);
        }
        SDL_GPUTexture* target = hdrTarget();
        if (!m_tiles[0] || !m_tiles[1] || !target) return scene;
        const GpuScope scope(cmd, "post.motion blur");
        const glm::vec2 size(scenePixels);
        const glm::vec4 params(m_settings.motionBlur, m_settings.motionBlurLongest * size.y,
                               float(m_settings.motionBlurSamples), 0.0f);
        const SDL_GPUTextureSamplerBinding motion{m_motion->texture().get(), m_nearest.get()};
        const MotionTileUniforms tiles{glm::vec4(size, 0.0f, 0.0f), params};
        fullscreen(cmd, m_tiles[0].get(), true, m_motionTiles, &motion, 1, &tiles, sizeof(tiles));
        const SDL_GPUTextureSamplerBinding longest{m_tiles[0].get(), m_nearest.get()};
        const glm::vec4 count(glm::vec2(m_tileCount), 0.0f, 0.0f);
        fullscreen(cmd, m_tiles[1].get(), true, m_motionSpread, &longest, 1, &count, sizeof(count));
        const SDL_GPUTextureSamplerBinding bindings[4] = {{scene, m_nearest.get()},
                                                          motion,
                                                          {m_tiles[1].get(), m_nearest.get()},
                                                          {m_depth, m_nearest.get()}};
        const MotionBlurUniforms u{glm::inverse(m_camera.projection), glm::vec4(size, 1.0f / size), params};
        fullscreen(cmd, target, true, m_motionBlur, bindings, 4, &u, sizeof(u));
        return target;
    }

    void PostProcess::apply(CommandBuffer& cmd, SDL_GPUTexture* output, float time) {
        m_lastPasses = 0;
        if (!m_valid || !m_scene || !output) return;
        if (m_lutDirty) rebuildLut();
        const PostSettings& s = m_settings;
        const GpuScope whole(cmd, "post");

        // 1. SSAO
        // SSAO and depth of field only know perspective cameras
        const bool perspective = m_projection[2][3] < -0.5f;
        const bool ssao = s.ssao && perspective && m_depth && m_ao[0] && m_ao[1];
        if (ssao) {
            const GpuScope scope(cmd, "post.ssao");
            const glm::mat4 inverse = glm::inverse(m_projection);
            const SDL_GPUTextureSamplerBinding depth{m_depth, m_nearest.get()};
            const SsaoUniforms u{m_projection, inverse,
                                 glm::vec4(s.ssaoRadius, s.ssaoIntensity, s.ssaoBias, float(s.ssaoSamples)),
                                 glm::vec4(1.0f / float(m_sceneWidth), 1.0f / float(m_sceneHeight),
                                           float(m_aoSize.x), float(m_aoSize.y))};
            fullscreen(cmd, m_ao[0].get(), true, m_ssao, &depth, 1, &u, sizeof(u));
            const SDL_GPUTextureSamplerBinding blur[2] = {{m_ao[0].get(), m_nearest.get()}, depth};
            const SsaoBlurUniforms b{inverse, glm::vec4(1.0f / glm::vec2(m_aoSize), s.ssaoSharpness, 0.0f)};
            fullscreen(cmd, m_ao[1].get(), true, m_ssaoBlur, blur, 2, &b, sizeof(b));
        }

        // 2. TAA (#523), on the scene with its occlusion, so that this is averaged too
        SDL_GPUTexture* hdrScene = m_scene.get();
        Antialiasing aa = antialiasing();
        bool occlusionLeft = ssao;
        bool blur = false;
        if (needsMotion()) {
            // Without a history the camera counts as resting, as there is nothing to compare it with
            const MotionVectors::Cameras cameras{
                m_drawn, m_jitter, m_moved ? m_previousViewProjection : m_camera.viewProjection};
            const bool ready =
                m_cameraSet && m_depth && motion() &&
                m_motion->render(cmd, m_depth, glm::uvec2(m_sceneWidth, m_sceneHeight), cameras);
            if (!ready && m_motion) m_motion->discard();
            if (ready && aa == Antialiasing::Taa) {
                if (SDL_GPUTexture* average = resolveHistory(cmd, ssao)) {
                    hdrScene = average;
                    aa = Antialiasing::None;
                    occlusionLeft = false;
                }
            }
            if (aa == Antialiasing::Taa) {
                aa = Antialiasing::Fxaa;
                m_historyFrames = 0;
            }
            blur = ready && s.motionBlur > 0.0f && s.motionBlurLongest > 0.0f;
            m_previousViewProjection = m_camera.viewProjection;
            m_moved = ready;
            m_cameraSet = false;
        }

        // 3. Bloom: downsample chain (prefiltered first level), then additive tent upsamples back to level 0
        const bool bloom = s.bloom && s.bloomIntensity > 0.0f && !m_bloom.empty();
        if (bloom) {
            const GpuScope scope(cmd, "post.bloom");
            SDL_GPUTexture* source = hdrScene;
            glm::uvec2 sourceSize(m_sceneWidth, m_sceneHeight);
            for (std::size_t i = 0; i < m_bloom.size(); ++i) {
                const SDL_GPUTextureSamplerBinding binding{source, m_linear.get()};
                const BloomDownUniforms u{
                    glm::vec4(1.0f / glm::vec2(sourceSize), 0.0f, 0.0f),
                    glm::vec4(s.bloomThreshold, s.bloomKnee, i == 0 ? 1.0f : 0.0f, 0.0f)};
                fullscreen(cmd, m_bloom[i].get(), true, m_bloomDown, &binding, 1, &u, sizeof(u));
                source = m_bloom[i].get();
                sourceSize = m_bloomSizes[i];
            }
            for (std::size_t i = m_bloom.size() - 1; i > 0; --i) {
                const SDL_GPUTextureSamplerBinding binding{m_bloom[i].get(), m_linear.get()};
                const BloomUpUniforms u{glm::vec4(1.0f / glm::vec2(m_bloomSizes[i]), s.bloomRadius, 0.0f)};
                fullscreen(cmd, m_bloom[i - 1].get(), false, m_bloomUp, &binding, 1, &u, sizeof(u));
            }
        }

        // 4. HDR stage (#408): depth of field, motion blur, then the game's HDR passes, ping-ponging
        // scene-size targets
        const glm::vec2 clipPlanes = nearFar(m_projection);
        {
            const bool dof = s.dof && perspective && m_depth;
            std::vector<int> hdrPasses;
            for (int i = 0; i < passCount(); ++i) {
                const CustomPass& pass = m_custom[std::size_t(i)];
                if (pass.enabled && pass.options.stage == PostStage::Hdr && (!pass.options.depth || m_depth))
                    hdrPasses.push_back(i);
            }
            const glm::vec2 sceneSize{float(m_sceneWidth), float(m_sceneHeight)};
            SDL_GPUTexture* into = dof ? hdrTarget() : nullptr;
            if (into) {
                const GpuScope scope(cmd, "post.dof");
                const SDL_GPUTextureSamplerBinding bindings[2] = {{hdrScene, m_nearest.get()},
                                                                  {m_depth, m_nearest.get()}};
                const DofUniforms u{
                    glm::vec4(1.0f / sceneSize, 0.0f, 0.0f),
                    glm::vec4(s.focalDistance, s.focalRegion, s.focalFalloff, s.maxBlurRadius),
                    glm::vec4(clipPlanes, 0.0f, 0.0f)};
                fullscreen(cmd, into, true, m_dof, bindings, 2, &u, sizeof(u));
                hdrScene = into;
            }
            if (blur) hdrScene = blurMotion(cmd, hdrScene);
            for (int i : hdrPasses) {
                into = hdrTarget();
                if (!into) break;
                const GpuScope scope(cmd, "post.game");
                const CustomPass& pass = m_custom[std::size_t(i)];
                const SDL_GPUTextureSamplerBinding bindings[2] = {{hdrScene, m_linear.get()},
                                                                  {m_depth, m_nearest.get()}};
                const CustomUniforms u{glm::vec4(sceneSize, 1.0f / sceneSize),
                                       glm::vec4(time, clipPlanes.x, clipPlanes.y, 0.0f), pass.params};
                fullscreen(cmd, into, true, pass.pipeline, bindings, pass.options.depth ? 2u : 1u, &u,
                           sizeof(u));
                hdrScene = into;
            }
        }

        std::vector<int> customs;
        for (int i = 0; i < passCount(); ++i) {
            const CustomPass& pass = m_custom[std::size_t(i)];
            if (pass.enabled && pass.options.stage == PostStage::Ldr && (!pass.options.depth || m_depth))
                customs.push_back(i);
        }
        const int total = 1 + (aa != Antialiasing::None ? 1 : 0) + static_cast<int>(customs.size());
        int index = 0;
        int ping = 0;
        auto nextTarget = [&]() -> SDL_GPUTexture* {
            ++index;
            return index == total ? output : m_ping[std::size_t(ping)].get();
        };
        auto advance = [&]() { ping ^= 1; };

        // 5. Composite; the last of the remaining passes writes the output
        SDL_GPUTexture* lut = (s.colorGrading && m_lutSize > 0) ? m_lut.get() : m_black.get();
        const SDL_GPUTextureSamplerBinding composite[4] = {
            {hdrScene, (s.renderScale < 1.0f ? m_nearest : m_linear).get()},
            {bloom ? m_bloom[0].get() : m_black.get(), m_linear.get()},
            {lut, m_linear.get()},
            {occlusionLeft ? m_ao[1].get() : m_black.get(), m_linear.get()}};
        const CompositeUniforms cu{
            glm::vec4(s.exposure, static_cast<float>(s.tonemap), bloom ? s.bloomIntensity : 0.0f,
                      (s.colorGrading && m_lutSize > 0) ? static_cast<float>(m_lutSize) : 0.0f),
            glm::vec4(s.vignette, s.vignetteRadius, s.vignetteSoftness, 0.0f),
            glm::vec4(static_cast<float>(s.quantizeLevels), s.dither ? 1.0f : 0.0f, 0.0f, 0.0f),
            glm::vec4(float(m_sceneWidth), float(m_sceneHeight), 0.0f, 0.0f),
            glm::vec4(occlusionLeft ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f)};
        SDL_GPUTexture* target = nextTarget();
        {
            const GpuScope scope(cmd, "post.composite");
            fullscreen(cmd, target, true, m_composite, composite, 4, &cu, sizeof(cu));
        }
        SDL_GPUTexture* previous = target;
        advance();

        const glm::vec2 outputSize{static_cast<float>(m_outputWidth), static_cast<float>(m_outputHeight)};
        // 6. Antialiasing: FXAA, or SMAA (edges and weights into their own targets, then the blend)
        if (aa == Antialiasing::Smaa) {
            const GpuScope scope(cmd, "post.antialiasing");
            const SmaaUniforms u{glm::vec4(outputSize, 1.0f / outputSize),
                                 glm::vec4(s.smaaThreshold, float(kSmaaSearchSteps), 0.0f, 0.0f)};
            const SDL_GPUTextureSamplerBinding color{previous, m_nearest.get()};
            fullscreen(cmd, m_smaaTargets[0].get(), true, m_smaaEdges, &color, 1, &u, sizeof(u));
            const SDL_GPUTextureSamplerBinding weights[2] = {{m_smaaTargets[0].get(), m_nearest.get()},
                                                             {m_smaaArea.get(), m_linear.get()}};
            fullscreen(cmd, m_smaaTargets[1].get(), true, m_smaaWeights, weights, 2, &u, sizeof(u));
            const SDL_GPUTextureSamplerBinding blend[2] = {{previous, m_linear.get()},
                                                           {m_smaaTargets[1].get(), m_nearest.get()}};
            target = nextTarget();
            fullscreen(cmd, target, true, m_smaaBlend, blend, 2, &u, sizeof(u));
            previous = target;
            advance();
        } else if (aa == Antialiasing::Fxaa) {
            const GpuScope scope(cmd, "post.antialiasing");
            const SDL_GPUTextureSamplerBinding binding{previous, m_linear.get()};
            const FxaaUniforms u{glm::vec4(1.0f / outputSize, 0.0f, 0.0f)};
            target = nextTarget();
            fullscreen(cmd, target, true, m_fxaa, &binding, 1, &u, sizeof(u));
            previous = target;
            advance();
        }
        // 7. Game passes
        for (int i : customs) {
            const GpuScope scope(cmd, "post.game");
            const CustomPass& pass = m_custom[std::size_t(i)];
            const SDL_GPUTextureSamplerBinding bindings[2] = {{previous, m_linear.get()},
                                                              {m_depth, m_nearest.get()}};
            const CustomUniforms u{glm::vec4(outputSize, 1.0f / outputSize),
                                   glm::vec4(time, clipPlanes.x, clipPlanes.y, 0.0f), pass.params};
            target = nextTarget();
            fullscreen(cmd, target, true, pass.pipeline, bindings, pass.options.depth ? 2u : 1u, &u,
                       sizeof(u));
            previous = target;
            advance();
        }
    }

} // namespace mge
