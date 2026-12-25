#include <mge/graphics/Environment.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>
#include <mge/gpu/GpuTimer.h>

#include <shaders/env_brdf_lut_comp.h>
#include <shaders/env_equirect_comp.h>
#include <shaders/env_irradiance_comp.h>
#include <shaders/env_specular_comp.h>
#include <shaders/env_sky_comp.h>

#include <algorithm>
#include <cmath>
#include <cstring>

// Only the Radiance .hdr decoder, with static functions (Texture2D.cpp has its own copy for LDR formats)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_HDR
#define STBI_NO_STDIO
#include <stb/stb_image.h>

namespace mge {

    namespace {
        constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        constexpr std::uint32_t kGroupSize = 8;

        std::uint32_t log2Floor(std::uint32_t v) {
            std::uint32_t r = 0;
            while (v > 1) {
                v >>= 1;
                ++r;
            }
            return r;
        }

        std::uint32_t groups(std::uint32_t size) {
            return (size + kGroupSize - 1) / kGroupSize;
        }

        // env_sky.comp's Params block
        struct SkyParams {
            glm::vec4 zenith;
            glm::vec4 horizon;
            glm::vec4 ground;
            glm::vec4 sunDirection;
            glm::vec4 sunColor;
            glm::vec4 sunParams;
            glm::vec4 face;
        };

        struct SpecularParams {
            glm::vec4 face;
            glm::vec4 samples;
        };

        GpuComputePipeline makePipeline(GpuDevice& device, const ShaderCode& code, std::uint32_t samplers) {
            ComputePipelineDesc desc;
            desc.bytecode = code;
            desc.threadcountX = kGroupSize;
            desc.threadcountY = kGroupSize;
            desc.samplers = samplers;
            desc.readwriteStorageTextures = 1;
            desc.uniformBuffers = 1;
            return device.createComputePipeline(desc);
        }

        GpuTexture makeTexture(GpuDevice& device, SDL_GPUTextureType type, std::uint32_t size,
                               std::uint32_t mips, SDL_GPUTextureUsageFlags extraUsage = 0) {
            SDL_GPUTextureCreateInfo info{};
            info.type = type;
            info.format = kFormat;
            info.usage =
                SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE | extraUsage;
            info.width = info.height = size;
            info.layer_count_or_depth = type == SDL_GPU_TEXTURETYPE_CUBE ? 6 : 1;
            info.num_levels = mips;
            return device.createTexture(info);
        }

        // One compute pass writing mip `mip` of layer `layer` of `target`
        ComputePass beginWrite(CommandBuffer& cmd, const GpuTexture& target, std::uint32_t layer,
                               std::uint32_t mip) {
            StorageTextureBinding binding(target.get());
            binding.layer = layer;
            binding.mipLevel = mip;
            return cmd.beginComputePass(&binding, 1);
        }

        float maxDifference(const glm::vec3& a, const glm::vec3& b) {
            const glm::vec3 d = glm::abs(a - b);
            return std::max({d.x, d.y, d.z});
        }
    } // namespace

    float skyDifference(const SkySettings& a, const SkySettings& b) {
        float d = std::max(
            {maxDifference(a.zenithColor, b.zenithColor), maxDifference(a.horizonColor, b.horizonColor),
             maxDifference(a.groundColor, b.groundColor), maxDifference(a.sunColor, b.sunColor),
             std::abs(a.sunGlow - b.sunGlow) * 0.1f, std::abs(a.sunSize - b.sunSize)});
        const float lengths = glm::length(a.sunDirection) * glm::length(b.sunDirection);
        if (lengths > 0.0f) d = std::max(d, 1.0f - glm::dot(a.sunDirection, b.sunDirection) / lengths);
        return d;
    }

    EnvironmentMap::EnvironmentMap(GpuDevice& device, const EnvironmentSettings& settings)
        : m_device(&device), m_settings(settings) {
        m_settings.size = std::max<std::uint32_t>(1u << log2Floor(std::max(m_settings.size, 4u)), 4u);
        m_settings.irradianceSize = std::max(m_settings.irradianceSize, 1u);
        m_environmentMips = log2Floor(m_settings.size) + 1;
        m_settings.specularMips = std::clamp(m_settings.specularMips, 1u, m_environmentMips);
        m_settings.specularSamples = std::max(m_settings.specularSamples, 1u);
        m_settings.brdfLutSize = std::max(m_settings.brdfLutSize, 1u);
        m_settings.brdfLutSamples = std::max(m_settings.brdfLutSamples, 1u);
        m_settings.stepsPerUpdate = std::max(m_settings.stepsPerUpdate, 1u);

        const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_SAMPLER |
                                               SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE |
                                               SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        if (!SDL_GPUTextureSupportsFormat(device.get(), kFormat, SDL_GPU_TEXTURETYPE_CUBE, usage)) {
            MGE_LOG_ERROR("Graphics",
                          "EnvironmentMap: RGBA16F cubemaps can't be compute-written on this GPU");
            return;
        }
        m_skyPipeline = makePipeline(device, shaders::kEnvSkyComp, 0);
        m_equirectPipeline = makePipeline(device, shaders::kEnvEquirectComp, 1);
        m_irradiancePipeline = makePipeline(device, shaders::kEnvIrradianceComp, 1);
        m_specularPipeline = makePipeline(device, shaders::kEnvSpecularComp, 1);
        m_brdfPipeline = makePipeline(device, shaders::kEnvBrdfLutComp, 0);

        // COLOR_TARGET: SDL generates the mip chain with blits
        m_environment = makeTexture(device, SDL_GPU_TEXTURETYPE_CUBE, m_settings.size, m_environmentMips,
                                    SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
        m_irradiance = makeTexture(device, SDL_GPU_TEXTURETYPE_CUBE, m_settings.irradianceSize, 1);
        m_specular = makeTexture(device, SDL_GPU_TEXTURETYPE_CUBE, m_settings.size, m_settings.specularMips);
        m_brdfLut = makeTexture(device, SDL_GPU_TEXTURETYPE_2D, m_settings.brdfLutSize, 1);

        SDL_GPUSamplerCreateInfo sampler{};
        sampler.min_filter = SDL_GPU_FILTER_LINEAR;
        sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
        sampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
        sampler.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.max_lod = 64.0f;
        m_sampler = device.createSampler(sampler);
        sampler.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT; // Longitude wraps around
        sampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        m_equirectSampler = device.createSampler(sampler);

        if (!valid()) {
            MGE_LOG_ERROR("Graphics", "Failed to create EnvironmentMap");
            return;
        }
        bakeBrdfLut();
    }

    bool EnvironmentMap::valid() const {
        return m_skyPipeline && m_equirectPipeline && m_irradiancePipeline && m_specularPipeline &&
               m_brdfPipeline && m_environment && m_irradiance && m_specular && m_brdfLut && m_sampler &&
               m_equirectSampler;
    }

    void EnvironmentMap::bakeBrdfLut() {
        CommandBuffer cmd = m_device->acquireCommandBuffer();
        if (!cmd) return;
        {
            ComputePass pass = beginWrite(cmd, m_brdfLut, 0, 0);
            pass.bindPipeline(m_brdfPipeline);
            pass.pushUniform(
                0, glm::vec4(float(m_settings.brdfLutSize), float(m_settings.brdfLutSamples), 0, 0));
            pass.dispatch(groups(m_settings.brdfLutSize), groups(m_settings.brdfLutSize));
        }
        cmd.submit();
    }

    void EnvironmentMap::start(Source source, const SkySettings& sky) {
        m_source = source;
        m_sky = sky;
        m_step = 0;
    }

    void EnvironmentMap::bake(CommandBuffer& cmd, const SkySettings& sky) {
        if (!valid() || !cmd) return;
        start(Source::Sky, sky);
        while (baking()) runStep(cmd);
    }

    bool EnvironmentMap::update(CommandBuffer& cmd, const SkySettings& sky) {
        if (!valid() || !cmd) return false;
        if (!baking() && (!m_hasBakedSky || skyDifference(sky, m_bakedSky) > m_settings.changeThreshold))
            start(Source::Sky, sky);
        for (std::uint32_t i = 0; i < m_settings.stepsPerUpdate && baking(); ++i) runStep(cmd);
        return baking();
    }

    bool EnvironmentMap::bakeEquirect(CommandBuffer& cmd, const float* rgb, std::uint32_t width,
                                      std::uint32_t height) {
        if (!valid() || !cmd || !rgb || width == 0 || height == 0) return false;
        std::vector<float> rgba(std::size_t(width) * height * 4);
        for (std::size_t i = 0; i < std::size_t(width) * height; ++i) {
            std::memcpy(&rgba[i * 4], &rgb[i * 3], 3 * sizeof(float));
            rgba[i * 4 + 3] = 1.0f;
        }
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        m_equirect = m_device->createTexture(info);
        if (!m_equirect || !m_device->uploadTextureLayer(m_equirect, width, height, rgba.data(), 16)) {
            MGE_LOG_ERROR("Graphics", "EnvironmentMap: failed to upload the equirectangular image");
            return false;
        }
        start(Source::Equirect, {});
        while (baking()) runStep(cmd);
        return true;
    }

    bool EnvironmentMap::loadHdr(CommandBuffer& cmd, const std::filesystem::path& path) {
        const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        if (!bytes) {
            MGE_LOG_ERROR("Graphics", "EnvironmentMap: can't read ", path.string());
            return false;
        }
        int width = 0, height = 0, channels = 0;
        float* pixels = stbi_loadf_from_memory(bytes->data(), static_cast<int>(bytes->size()), &width,
                                               &height, &channels, 3);
        if (!pixels) {
            MGE_LOG_ERROR("Graphics", "EnvironmentMap: ", path.string(), " is not a Radiance HDR image (",
                          stbi_failure_reason(), ")");
            return false;
        }
        const bool ok = bakeEquirect(cmd, pixels, std::uint32_t(width), std::uint32_t(height));
        stbi_image_free(pixels);
        return ok;
    }

    void EnvironmentMap::runStep(CommandBuffer& cmd) {
        const GpuScope scope(cmd, "environment");
        const std::uint32_t step = m_step++;
        if (step < 6) {
            if (m_source == Source::Sky)
                bakeSkyFace(cmd, step);
            else
                bakeEquirectFace(cmd, step);
        } else if (step == 6) {
            SDL_GenerateMipmapsForGPUTexture(cmd.get(), m_environment.get());
        } else if (step == 7) {
            bakeIrradiance(cmd);
        } else {
            bakeSpecularMip(cmd, step - 8);
        }
        if (!baking()) {
            m_ready = true;
            if (m_source == Source::Sky) {
                m_bakedSky = m_sky;
                m_hasBakedSky = true;
            } else {
                m_hasBakedSky = false;
            }
        }
    }

    void EnvironmentMap::bakeSkyFace(CommandBuffer& cmd, std::uint32_t face) {
        const SkySettings& s = m_sky;
        const SkyParams params{glm::vec4(s.zenithColor, 0.0f),
                               glm::vec4(s.horizonColor, 0.0f),
                               glm::vec4(s.groundColor, 0.0f),
                               glm::vec4(s.sunDirection, 0.0f),
                               glm::vec4(s.sunColor, 0.0f),
                               glm::vec4(s.sunSize, s.sunGlow, s.starsIntensity, float(s.starsSeed)),
                               glm::vec4(float(face), float(m_settings.size),
                                         m_settings.sunDisc ? 1.0f : 0.0f, m_settings.stars ? 1.0f : 0.0f)};
        ComputePass pass = beginWrite(cmd, m_environment, face, 0);
        pass.bindPipeline(m_skyPipeline);
        pass.pushUniform(0, params);
        pass.dispatch(groups(m_settings.size), groups(m_settings.size));
    }

    void EnvironmentMap::bakeEquirectFace(CommandBuffer& cmd, std::uint32_t face) {
        ComputePass pass = beginWrite(cmd, m_environment, face, 0);
        pass.bindPipeline(m_equirectPipeline);
        const SDL_GPUTextureSamplerBinding source{m_equirect.get(), m_equirectSampler.get()};
        pass.bindSamplers(0, &source, 1);
        pass.pushUniform(0, glm::vec4(float(face), float(m_settings.size), 0.0f, 0.0f));
        pass.dispatch(groups(m_settings.size), groups(m_settings.size));
    }

    void EnvironmentMap::bakeIrradiance(CommandBuffer& cmd) {
        // Sum over a mip of at most 8 × 8 texels per face: exact for that mip, and cheap
        const std::uint32_t sourceMip = m_environmentMips > 4 ? m_environmentMips - 4 : 0;
        const std::uint32_t sourceSize = std::max(m_settings.size >> sourceMip, 1u);
        const SDL_GPUTextureSamplerBinding source{m_environment.get(), m_sampler.get()};
        for (std::uint32_t face = 0; face < 6; ++face) {
            ComputePass pass = beginWrite(cmd, m_irradiance, face, 0);
            pass.bindPipeline(m_irradiancePipeline);
            pass.bindSamplers(0, &source, 1);
            pass.pushUniform(0, glm::vec4(float(face), float(m_settings.irradianceSize), float(sourceSize),
                                          float(sourceMip)));
            pass.dispatch(groups(m_settings.irradianceSize), groups(m_settings.irradianceSize));
        }
    }

    void EnvironmentMap::bakeSpecularMip(CommandBuffer& cmd, std::uint32_t mip) {
        const std::uint32_t size = std::max(m_settings.size >> mip, 1u);
        const float roughness =
            m_settings.specularMips > 1 ? float(mip) / float(m_settings.specularMips - 1) : 0.0f;
        const SDL_GPUTextureSamplerBinding source{m_environment.get(), m_sampler.get()};
        for (std::uint32_t face = 0; face < 6; ++face) {
            ComputePass pass = beginWrite(cmd, m_specular, face, mip);
            pass.bindPipeline(m_specularPipeline);
            pass.bindSamplers(0, &source, 1);
            const SpecularParams params{
                glm::vec4(float(face), float(size), roughness, float(m_settings.size)),
                glm::vec4(float(m_settings.specularSamples), float(m_environmentMips - 1), 0.0f, 0.0f)};
            pass.pushUniform(0, params);
            pass.dispatch(groups(size), groups(size));
        }
    }

} // namespace mge
