#include <mge/graphics/PostProcess.h>

#include <mge/core/Log.h>
#include <mge/gpu/Pipeline.h>

#include <shaders/post_bloom_down_frag.h>
#include <shaders/post_bloom_up_frag.h>
#include <shaders/post_composite_frag.h>
#include <shaders/post_fxaa_frag.h>
#include <shaders/post_ssao_blur_frag.h>
#include <shaders/post_ssao_frag.h>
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
        : m_device(device), m_outputFormat(outputFormat) {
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
        m_fxaa = makePipeline(device, m_vertex, shaders::kPostFxaaFrag, 1, outputFormat, BlendMode::None);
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
        m_valid = m_bloomDown && m_bloomUp && m_composite && m_fxaa && m_ssao && m_ssaoBlur && m_linear &&
                  m_nearest && m_black;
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
    }

    void PostProcess::setDepth(SDL_GPUTexture* depth, const glm::mat4& projection) {
        m_depth = depth;
        m_projection = projection;
    }

    int PostProcess::addPass(const ShaderCode& fragment) {
        CustomPass pass;
        pass.pipeline = makePipeline(m_device, m_vertex, fragment, 1, m_outputFormat, BlendMode::None);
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
        for (GpuTexture& ping : m_ping)
            ping = m_device.createRenderTarget(outputWidth, outputHeight, m_outputFormat);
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

    void PostProcess::apply(CommandBuffer& cmd, SDL_GPUTexture* output, float time) {
        m_lastPasses = 0;
        if (!m_valid || !m_scene || !output) return;
        if (m_lutDirty) rebuildLut();
        const PostSettings& s = m_settings;

        // 1. Bloom: downsample chain (prefiltered first level), then additive tent upsamples back to level 0
        const bool bloom = s.bloom && s.bloomIntensity > 0.0f && !m_bloom.empty();
        if (bloom) {
            SDL_GPUTexture* source = m_scene.get();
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

        // Remaining passes: composite, FXAA, custom; the last one writes the output
        const bool ssao = s.ssao && m_depth && m_ao[0] && m_ao[1];
        if (ssao) {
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

        std::vector<int> customs;
        for (int i = 0; i < passCount(); ++i)
            if (m_custom[std::size_t(i)].enabled) customs.push_back(i);
        const int total = 1 + (s.fxaa ? 1 : 0) + static_cast<int>(customs.size());
        int index = 0;
        int ping = 0;
        auto nextTarget = [&]() -> SDL_GPUTexture* {
            ++index;
            return index == total ? output : m_ping[std::size_t(ping)].get();
        };
        auto advance = [&]() { ping ^= 1; };

        // 2. Composite
        SDL_GPUTexture* lut = (s.colorGrading && m_lutSize > 0) ? m_lut.get() : m_black.get();
        const SDL_GPUTextureSamplerBinding composite[4] = {
            {m_scene.get(), (s.renderScale < 1.0f ? m_nearest : m_linear).get()},
            {bloom ? m_bloom[0].get() : m_black.get(), m_linear.get()},
            {lut, m_linear.get()},
            {ssao ? m_ao[1].get() : m_black.get(), m_linear.get()}};
        const CompositeUniforms cu{
            glm::vec4(s.exposure, static_cast<float>(s.tonemap), bloom ? s.bloomIntensity : 0.0f,
                      (s.colorGrading && m_lutSize > 0) ? static_cast<float>(m_lutSize) : 0.0f),
            glm::vec4(s.vignette, s.vignetteRadius, s.vignetteSoftness, 0.0f),
            glm::vec4(static_cast<float>(s.quantizeLevels), s.dither ? 1.0f : 0.0f, 0.0f, 0.0f),
            glm::vec4(float(m_sceneWidth), float(m_sceneHeight), 0.0f, 0.0f),
            glm::vec4(ssao ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f)};
        SDL_GPUTexture* target = nextTarget();
        fullscreen(cmd, target, true, m_composite, composite, 4, &cu, sizeof(cu));
        SDL_GPUTexture* previous = target;
        advance();

        const glm::vec2 outputSize{static_cast<float>(m_outputWidth), static_cast<float>(m_outputHeight)};
        // 3. FXAA
        if (s.fxaa) {
            const SDL_GPUTextureSamplerBinding binding{previous, m_linear.get()};
            const FxaaUniforms u{glm::vec4(1.0f / outputSize, 0.0f, 0.0f)};
            target = nextTarget();
            fullscreen(cmd, target, true, m_fxaa, &binding, 1, &u, sizeof(u));
            previous = target;
            advance();
        }
        // 4. Game passes
        for (int i : customs) {
            const CustomPass& pass = m_custom[std::size_t(i)];
            const SDL_GPUTextureSamplerBinding binding{previous, m_linear.get()};
            const CustomUniforms u{glm::vec4(outputSize, 1.0f / outputSize),
                                   glm::vec4(time, 0.0f, 0.0f, 0.0f), pass.params};
            target = nextTarget();
            fullscreen(cmd, target, true, pass.pipeline, &binding, 1, &u, sizeof(u));
            previous = target;
            advance();
        }
    }

} // namespace mge
