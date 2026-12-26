#pragma once

#include <mge/core/ReflectionProbe.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/SceneViews.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace mge {

    namespace detail {
        class EnvironmentFilter;
    }

    struct ReflectionProbeSettings {
        std::uint32_t size = 128;    // Of the faces of a picture, in pixels (a power of two, at least 16)
        std::uint32_t capacity = 16; // Probes that can have one. Each takes about a megabyte with 128
        std::uint32_t samples = 64;  // Per pixel of what rough surfaces reflect
        std::uint32_t perFrame = 1;  // Pictures that update() takes at most. 0: all at once
        float nearPlane = 0.05f;
        float farPlane = 500.0f;
    };

    // The pictures of the ReflectionProbe components (#526): each one shows the scene from there in all
    // directions, prepared for every roughness like an EnvironmentMap, and is kept until the probe moves or
    // is told to take another one. MeshRenderer then uses them for the reflections of PBR materials, terrain
    // and water, instead of its environment:
    //
    //     m_probes.update(renderer, frame, world.registry(), draw, castShadows); // As for SceneViews
    //     renderer.setReflectionProbes(&m_probes);
    //     m_views.render(renderer, frame, …);
    //
    // Objects that move look wrong in them: leave these out, by the SceneView::layers that a probe has.
    class ReflectionProbes {
    public:
        explicit ReflectionProbes(GpuDevice& device, const ReflectionProbeSettings& settings = {});
        ~ReflectionProbes();
        ReflectionProbes(const ReflectionProbes&) = delete;
        ReflectionProbes& operator=(const ReflectionProbes&) = delete;

        bool valid() const;
        // Finds the probes and takes the pictures that are missing, before the scene is drawn and outside of
        // any pass. Of the frame it uses the command buffer, the lighting, the lights and the sky. In the
        // pictures there are no reflections of other probes. True while some are still to be taken
        bool update(MeshRenderer& renderer, const SceneFrame& frame, Registry& registry,
                    const std::function<void(MeshRenderer&, const SceneView&)>& draw,
                    const std::function<void(ShadowPass&, const SceneView&)>& castShadows = {});
        // Takes all of them again, after the light or the scene changed; until then the old ones are used
        void invalidate();

        // Shadows in the pictures. Off by default
        ShadowSettings shadows;

        // Those that have a picture, the smallest first, and the layer it is in
        struct Baked {
            PlacedReflectionProbe placed;
            std::uint32_t layer = 0;
        };
        const std::vector<Baked>& baked() const { return m_baked; }
        // An array of cubemaps: mips as in EnvironmentMap::specular, then one with the irradiance
        const GpuTexture& texture() const { return m_maps; }
        SDL_GPUSampler* sampler() const { return m_sampler.get(); }
        std::uint32_t specularMips() const { return m_specularMips; }
        const ReflectionProbeSettings& settings() const { return m_settings; }
        std::uint64_t picturesTaken() const { return m_taken; }

    private:
        struct Slot {
            Entity entity = kNullEntity;
            glm::vec3 position{0.0f}; // Where its picture was taken, and with which settings
            std::uint32_t revision = 0;
            std::uint32_t layers = 0;
            bool ready = false;
            bool outdated = false;
            bool seen = false;
        };
        Slot* slotOf(const PlacedReflectionProbe& probe);
        bool take(MeshRenderer& renderer, const SceneFrame& frame, const PlacedReflectionProbe& probe,
                  std::uint32_t layer, const std::function<void(MeshRenderer&, const SceneView&)>& draw,
                  const std::function<void(ShadowPass&, const SceneView&)>& castShadows);

        GpuDevice& m_device;
        ReflectionProbeSettings m_settings;
        std::unique_ptr<detail::EnvironmentFilter> m_filter;
        GpuComputePipeline m_facePipeline;
        std::unique_ptr<RenderTexture> m_view; // What the camera draws, one face after the other
        GpuTexture m_cube;                     // The picture, with all mips
        GpuTexture m_maps;
        GpuSampler m_sampler;
        std::uint32_t m_specularMips = 1;
        SceneViews m_views;
        std::vector<Slot> m_slots; // One for each layer
        std::vector<PlacedReflectionProbe> m_placed;
        std::vector<Baked> m_baked;
        std::uint64_t m_taken = 0;
        bool m_full = false; // Logged
    };

} // namespace mge
