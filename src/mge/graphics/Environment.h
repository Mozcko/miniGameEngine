#pragma once

#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/DayNight.h>

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace mge {

    namespace detail {
        class EnvironmentFilter;
    }

    struct EnvironmentSettings {
        std::uint32_t size = 64; // Face size of the environment and specular cubemaps (power of two)
        std::uint32_t irradianceSize = 16;  // Face size of the diffuse irradiance cubemap
        std::uint32_t specularMips = 5;     // Prefiltered mips: roughness 0 (mirror) .. 1 across them
        std::uint32_t specularSamples = 64; // GGX samples per specular texel (filtered importance sampling)
        std::uint32_t brdfLutSize = 64;
        std::uint32_t brdfLutSamples = 512;
        // update(): bake steps per call (6 sky faces, then irradiance, then one per specular mip)
        std::uint32_t stepsPerUpdate = 2;
        // update(): start a new bake once a sky colour channel or the sun direction (dot) moves by more than
        // this
        float changeThreshold = 0.02f;
        bool sunDisc = false; // Leave the sun disc out (lighting adds the sun as a direct light)
        bool stars = false;   // Stars are too small to light anything
    };

    // Image-based lighting (#364): the environment around a scene as cubemaps for MeshRenderer, generated on
    // the GPU by compute shaders. From the procedural sky (bake / update, budgeted for day/night) or from an
    // equirectangular HDR image (bakeEquirect / loadHdr; optional asset, ADR 0004). Holds:
    //   - environment(): radiance, `size` per face with a full mip chain (filtering source),
    //   - irradiance(): cosine-convolved environment for diffuse ambient (Lambert units: a uniform
    //     environment of 1 lights a white diffuse surface to 1),
    //   - specular(): GGX-prefiltered environment, roughness = mip / (specularMips − 1),
    //   - brdfLut(): split-sum scale/bias for (n·v, roughness), generated once (tested against
    //   integrateBrdf).
    // Use: `lighting.environment = &env;` then MeshRenderer::setLighting(lighting). GPU resources: destroy
    // before the device. Bake commands are recorded into the caller's command buffer, outside any pass.
    class EnvironmentMap {
    public:
        explicit EnvironmentMap(GpuDevice& device, const EnvironmentSettings& settings = {});
        ~EnvironmentMap();
        EnvironmentMap(EnvironmentMap&&) noexcept;
        EnvironmentMap& operator=(EnvironmentMap&&) noexcept;

        bool valid() const;
        // A bake has completed: the maps hold an environment (MeshRenderer ignores the map until then)
        bool ready() const { return m_ready; }
        // A bake is in progress (update() continues it)
        bool baking() const { return m_step < stepCount(); }

        // Bakes the procedural sky now (all steps)
        void bake(CommandBuffer& cmd, const SkySettings& sky);
        // Budgeted: starts a bake when the sky moved noticeably since the last one (or none was made), then
        // runs at most settings().stepsPerUpdate steps. Call once per frame; returns true while baking.
        bool update(CommandBuffer& cmd, const SkySettings& sky);
        // Equirectangular RGB float image (row 0 = up, u = 0.5 looks along +X), baked now (all steps)
        bool bakeEquirect(CommandBuffer& cmd, const float* rgb, std::uint32_t width, std::uint32_t height);
        // Radiance .hdr file through readAssetFile (asset root, packs), baked now. False (logged) on failure
        bool loadHdr(CommandBuffer& cmd, const std::filesystem::path& path);

        const EnvironmentSettings& settings() const { return m_settings; }
        const GpuTexture& environment() const { return m_environment; }
        const GpuTexture& irradiance() const { return m_irradiance; }
        const GpuTexture& specular() const { return m_specular; }
        const GpuTexture& brdfLut() const { return m_brdfLut; }
        // Trilinear, clamped: for the cubemaps and the LUT
        SDL_GPUSampler* sampler() const { return m_sampler.get(); }
        std::uint32_t environmentMips() const { return m_environmentMips; }

    private:
        enum class Source {
            Sky,
            Equirect
        };
        std::uint32_t stepCount() const { return 8 + m_settings.specularMips; }
        void start(Source source, const SkySettings& sky);
        void runStep(CommandBuffer& cmd);
        void bakeSkyFace(CommandBuffer& cmd, std::uint32_t face);
        void bakeEquirectFace(CommandBuffer& cmd, std::uint32_t face);
        void bakeIrradiance(CommandBuffer& cmd);
        void bakeSpecularMip(CommandBuffer& cmd, std::uint32_t mip);
        void bakeBrdfLut();

        GpuDevice* m_device;
        EnvironmentSettings m_settings;
        GpuComputePipeline m_skyPipeline;
        GpuComputePipeline m_equirectPipeline;
        std::unique_ptr<detail::EnvironmentFilter> m_filter;
        GpuComputePipeline m_brdfPipeline;
        GpuTexture m_environment;
        GpuTexture m_irradiance;
        GpuTexture m_specular;
        GpuTexture m_brdfLut;
        GpuTexture m_equirect; // Source of an equirect bake (kept until the GPU has used it)
        GpuSampler m_sampler;
        GpuSampler m_equirectSampler;
        std::uint32_t m_environmentMips = 1;

        Source m_source = Source::Sky;
        SkySettings m_sky;      // Being baked
        SkySettings m_bakedSky; // Last completed (update() compares against it)
        bool m_hasBakedSky = false;
        std::uint32_t m_step = ~0u; // Next step; >= stepCount(): idle
        bool m_ready = false;
    };

    // Largest difference between two skies: colour channels, and 1 − dot of the sun directions (#364)
    float skyDifference(const SkySettings& a, const SkySettings& b);

} // namespace mge
