#include <mge/graphics/VolumetricFog.h>

#include <mge/core/Log.h>

#include <shaders/fog_integrate_comp.h>
#include <shaders/fog_scatter_comp.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        constexpr glm::uvec3 kMaxSize{512, 512, 256};
        constexpr std::uint32_t kMaxSamples = 16;
        constexpr std::uint32_t kScatterGroup = 4;
        constexpr std::uint32_t kIntegrateGroup = 8;

        // The Fog block of fog_scatter.comp and fog_integrate.comp
        struct FogUniform {
            glm::mat4 fromCell{1.0f};
            glm::vec4 colorDensity{0.0f};
            glm::vec4 scales{0.0f};
            glm::vec4 height{0.0f};
            glm::vec4 offset{0.0f};
            glm::uvec4 size{0u};
            glm::vec4 options{0.0f};
        };

        // From the camera: how the depth of a point is measured, and back from (NDC.xy × w, depth) to the world.
        // As in LightGrid. False: the matrix can't be inverted
        bool describeCamera(const glm::mat4& viewProjection, glm::vec4& depthPlane, FogUniform& out) {
            const glm::dmat4 rows = glm::transpose(glm::dmat4(viewProjection));
            const double slope = glm::length(glm::dvec3(rows[3]));
            const bool perspective = slope > 1e-6;
            const double scale = perspective ? slope : rows[3].w;
            if (!(std::abs(scale) > 0.0)) return false;
            const glm::dvec4 x = rows[0] / scale;
            const glm::dvec4 y = rows[1] / scale;
            const glm::dvec4 z = rows[2] / scale;
            const double depthScale = perspective ? 1.0 : glm::length(glm::dvec3(z));
            if (!(depthScale > 0.0)) return false;
            const glm::dvec4 depth = perspective ? rows[3] / scale : z / depthScale;
            const glm::dmat3 m =
                glm::transpose(glm::dmat3(glm::dvec3(x), glm::dvec3(y), glm::dvec3(depth)));
            const double determinant = glm::determinant(m);
            if (!(std::abs(determinant) > 1e-30) || !std::isfinite(determinant)) return false;
            const glm::dmat3 inverse = glm::inverse(m);
            glm::dmat4 fromCell(inverse);
            fromCell[3] = glm::dvec4(inverse * -glm::dvec3(x.w, y.w, depth.w), 1.0);
            out.fromCell = glm::mat4(fromCell);
            out.options.x = perspective ? 1.0f : 0.0f;
            depthPlane = glm::vec4(depth);
            return true;
        }

        std::uint32_t groups(std::uint32_t cells, std::uint32_t group) { return (cells + group - 1) / group; }

        GpuTexture createVolume(GpuDevice& device, const glm::uvec3& size, SDL_GPUTextureUsageFlags usage) {
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_3D;
            info.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
            info.usage = usage;
            info.width = size.x;
            info.height = size.y;
            info.layer_count_or_depth = size.z;
            info.num_levels = 1;
            return device.createTexture(info);
        }
    } // namespace

    VolumetricFog::VolumetricFog(GpuDevice& device) : m_device(&device) {
        SDL_GPUSamplerCreateInfo sampler{};
        sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
        sampler.address_mode_u = sampler.address_mode_v = sampler.address_mode_w =
            SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_sampler = device.createSampler(sampler);
        m_none = createVolume(device, {1, 1, 1}, SDL_GPU_TEXTUREUSAGE_SAMPLER);
        const std::uint16_t clear[4] = {0, 0, 0, 0x3c00}; // Never read: its uniform says that there is none
        if (m_none) device.uploadTexture(m_none, 1, 1, clear, sizeof(clear));
    }

    bool VolumetricFog::prepare(const glm::uvec3& size) {
        if (!m_scatter) {
            ComputePipelineDesc desc;
            desc.bytecode = shaders::kFogScatterComp;
            desc.threadcountX = desc.threadcountY = desc.threadcountZ = kScatterGroup;
            desc.samplers = 1;
            desc.readonlyStorageBuffers = 2;
            desc.readwriteStorageTextures = 1;
            desc.uniformBuffers = 4;
            m_scatter = m_device->createComputePipeline(desc);
        }
        if (!m_integrate) {
            ComputePipelineDesc desc;
            desc.bytecode = shaders::kFogIntegrateComp;
            desc.threadcountX = desc.threadcountY = kIntegrateGroup;
            desc.samplers = 1;
            desc.readwriteStorageTextures = 1;
            desc.uniformBuffers = 1;
            m_integrate = m_device->createComputePipeline(desc);
        }
        if (size != m_size || !m_scattering || !m_volume) {
            const SDL_GPUTextureUsageFlags usage =
                SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
            m_scattering = createVolume(*m_device, size, usage);
            m_volume = createVolume(*m_device, size, usage);
            m_size = size;
        }
        return m_scatter && m_integrate && m_scattering && m_volume;
    }

    bool VolumetricFog::update(CommandBuffer& cmd, const VolumetricFogSettings& settings, double time,
                               const glm::mat4& viewProjection, const Light& light) {
        m_uniform = {};
        if (!settings.enabled || !(settings.density > 0.0f) || !(settings.distance > 0.0f)) return true;
        FogUniform fog;
        glm::vec4 depthPlane;
        if (m_failed || !cmd || !valid() || !describeCamera(viewProjection, depthPlane, fog)) return false;
        const glm::uvec3 size = glm::clamp(settings.size, glm::uvec3(1), kMaxSize);
        if (!prepare(size)) {
            MGE_LOG_ERROR("Graphics", "The GPU can't make volumetric fog: there is none");
            m_failed = true;
            return false;
        }
        const float noiseScale = 1.0f / std::max(settings.noiseSize, 1e-3f);
        fog.colorDensity = glm::vec4(glm::max(settings.color, glm::vec3(0.0f)), settings.density);
        fog.scales = glm::vec4(std::clamp(settings.anisotropy, -0.95f, 0.95f), std::max(settings.sun, 0.0f),
                               std::max(settings.localLights, 0.0f), std::max(settings.ambient, 0.0f));
        fog.height = glm::vec4(settings.baseHeight, std::max(settings.heightFalloff, 0.0f),
                               std::clamp(settings.noise, 0.0f, 1.0f), noiseScale);
        fog.offset = glm::vec4(glm::vec3(glm::dvec3(settings.wind) * -time) * noiseScale, settings.distance);
        fog.size = glm::uvec4(size, std::clamp(settings.samples, 1u, kMaxSamples));
        {
            const StorageTextureBinding target(m_scattering);
            ComputePass pass = cmd.beginComputePass(&target, 1);
            pass.bindPipeline(m_scatter);
            pass.bindSamplers(0, &light.shadowMap, 1);
            pass.bindStorageBuffers(0, {light.localLights, light.clusters});
            pass.pushUniform(0, light.lighting.data, light.lighting.size);
            pass.pushUniform(1, light.localLighting.data, light.localLighting.size);
            pass.pushUniform(2, light.shadows.data, light.shadows.size);
            pass.pushUniform(3, fog);
            pass.dispatch(groups(size.x, kScatterGroup), groups(size.y, kScatterGroup),
                          groups(size.z, kScatterGroup));
        }
        {
            const StorageTextureBinding target(m_volume);
            ComputePass pass = cmd.beginComputePass(&target, 1);
            pass.bindPipeline(m_integrate);
            const SDL_GPUTextureSamplerBinding source{m_scattering.get(), m_sampler.get()};
            pass.bindSamplers(0, &source, 1);
            pass.pushUniform(0, fog);
            pass.dispatch(groups(size.x, kIntegrateGroup), groups(size.y, kIntegrateGroup));
        }
        m_uniform.clip = viewProjection;
        m_uniform.depth = depthPlane;
        m_uniform.slices = glm::vec4(float(size.z), 1.0f / settings.distance, 0.0f, 0.0f);
        return true;
    }

} // namespace mge
