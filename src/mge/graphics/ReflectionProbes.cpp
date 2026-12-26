#include <mge/graphics/ReflectionProbes.h>

#include <mge/core/Log.h>
#include <mge/gpu/GpuTimer.h>
#include <mge/graphics/RenderTexture.h>
#include <mge/graphics/detail/EnvironmentFilter.h>

#include <shaders/probe_face_comp.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <utility>

namespace mge {

    using detail::EnvironmentFilter;

    namespace {
        constexpr std::uint32_t kIrradianceSize = 4;

        struct FaceParams {
            glm::mat4 toClip;
            glm::vec4 face;
        };

        // The cameras of the six faces, in their order
        struct Face {
            glm::vec3 forward;
            glm::vec3 up;
        };
        constexpr std::array<Face, 6> kFaces = {{{{1, 0, 0}, {0, 1, 0}},
                                                 {{-1, 0, 0}, {0, 1, 0}},
                                                 {{0, 1, 0}, {0, 0, 1}},
                                                 {{0, -1, 0}, {0, 0, 1}},
                                                 {{0, 0, 1}, {0, 1, 0}},
                                                 {{0, 0, -1}, {0, 1, 0}}}};
    } // namespace

    ReflectionProbes::ReflectionProbes(GpuDevice& device, const ReflectionProbeSettings& settings)
        : m_device(device), m_settings(settings), m_views(device) {
        m_settings.size = 1u << EnvironmentFilter::log2Floor(std::clamp(m_settings.size, 16u, 2048u));
        m_settings.capacity = std::clamp(m_settings.capacity, 1u, 256u);
        m_settings.samples = std::max(m_settings.samples, 1u);
        m_settings.nearPlane = std::max(m_settings.nearPlane, 1e-3f);
        m_settings.farPlane = std::max(m_settings.farPlane, m_settings.nearPlane * 2.0f);
        const std::uint32_t mips = EnvironmentFilter::log2Floor(m_settings.size) + 1;
        m_specularMips = mips - 3; // Down to faces of 8 x 8, and then those of the irradiance

        const auto cube = [&](SDL_GPUTextureType type, std::uint32_t layers, std::uint32_t levels,
                              SDL_GPUTextureUsageFlags usage) {
            usage |= SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
            if (!SDL_GPUTextureSupportsFormat(device.get(), EnvironmentFilter::kFormat, type, usage))
                return GpuTexture{};
            SDL_GPUTextureCreateInfo info{};
            info.type = type;
            info.format = EnvironmentFilter::kFormat;
            info.usage = usage;
            info.width = info.height = m_settings.size;
            info.layer_count_or_depth = layers;
            info.num_levels = levels;
            return device.createTexture(info);
        };
        // COLOR_TARGET: SDL generates the mips with blits
        m_cube = cube(SDL_GPU_TEXTURETYPE_CUBE, 6, mips, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
        m_maps = cube(SDL_GPU_TEXTURETYPE_CUBE_ARRAY, 6 * m_settings.capacity, m_specularMips + 1, 0);
        m_filter = std::make_unique<EnvironmentFilter>(device);
        m_facePipeline = EnvironmentFilter::makePipeline(device, shaders::kProbeFaceComp, 1);
        m_view = std::make_unique<RenderTexture>(device, m_settings.size, m_settings.size);
        SDL_GPUSamplerCreateInfo sampler{};
        sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
        sampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
        sampler.address_mode_u = sampler.address_mode_v = sampler.address_mode_w =
            SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.max_lod = 64.0f;
        m_sampler = device.createSampler(sampler);
        m_slots.resize(m_settings.capacity);
        if (!valid()) MGE_LOG_ERROR("Graphics", "Failed to create ReflectionProbes");
    }

    ReflectionProbes::~ReflectionProbes() = default;

    bool ReflectionProbes::valid() const {
        return m_cube && m_maps && m_filter->valid() && m_facePipeline && *m_view && m_sampler;
    }

    void ReflectionProbes::invalidate() {
        for (Slot& slot : m_slots) slot.outdated = true;
    }

    ReflectionProbes::Slot* ReflectionProbes::slotOf(const PlacedReflectionProbe& probe) {
        Slot* unused = nullptr;
        for (Slot& slot : m_slots) {
            if (slot.entity == probe.entity) return &slot;
            if (slot.entity == kNullEntity && !unused) unused = &slot;
        }
        if (unused) {
            *unused = {};
            unused->entity = probe.entity;
        }
        return unused;
    }

    bool ReflectionProbes::update(MeshRenderer& renderer, const SceneFrame& frame, Registry& registry,
                                  const std::function<void(MeshRenderer&, const SceneView&)>& draw,
                                  const std::function<void(ShadowPass&, const SceneView&)>& castShadows) {
        m_baked.clear();
        if (!valid() || !frame.cmd || !draw) return false;
        gatherReflectionProbes(registry, m_placed);
        for (Slot& slot : m_slots) slot.seen = false;
        for (const PlacedReflectionProbe& probe : m_placed) {
            for (Slot& slot : m_slots) slot.seen = slot.seen || slot.entity == probe.entity;
        }
        for (Slot& slot : m_slots) {
            if (!slot.seen) slot = {};
        }

        std::uint32_t taken = 0;
        bool missing = false;
        for (const PlacedReflectionProbe& probe : m_placed) {
            Slot* slot = slotOf(probe);
            if (!slot) {
                if (!m_full)
                    MGE_LOG_WARN("Graphics", "More than ", m_settings.capacity,
                                 " reflection probes: some have no picture (ReflectionProbeSettings)");
                m_full = true;
                continue;
            }
            const std::uint32_t layer = std::uint32_t(slot - m_slots.data());
            const bool current = slot->ready && !slot->outdated &&
                                 glm::distance(slot->position, probe.position) < 0.01f &&
                                 slot->revision == probe.probe.revision && slot->layers == probe.probe.layers;
            if (!current) {
                if (m_settings.perFrame > 0 && taken >= m_settings.perFrame) {
                    missing = true;
                } else if (take(renderer, frame, probe, layer, draw, castShadows)) {
                    taken++;
                    *slot = {
                        probe.entity, probe.position, probe.probe.revision, probe.probe.layers, true, false,
                        true};
                } else {
                    missing = true;
                }
            }
            if (slot->ready) m_baked.push_back({probe, layer});
        }
        return missing;
    }

    bool ReflectionProbes::take(MeshRenderer& renderer, const SceneFrame& frame,
                                const PlacedReflectionProbe& probe, std::uint32_t layer,
                                const std::function<void(MeshRenderer&, const SceneView&)>& draw,
                                const std::function<void(ShadowPass&, const SceneView&)>& castShadows) {
        CommandBuffer& cmd = *frame.cmd;
        SceneFrame sceneFrame = frame;
        sceneFrame.target = nullptr;
        sceneFrame.post = nullptr;
        m_views.shadows = shadows;
        const ReflectionProbes* const before = renderer.reflectionProbes();
        renderer.setReflectionProbes(nullptr);
        SceneView view;
        view.texture = m_view.get();
        view.layers = probe.probe.layers;
        view.camera.projection =
            glm::perspectiveRH_ZO(glm::radians(90.0f), 1.0f, m_settings.nearPlane, m_settings.farPlane);
        view.camera.position = probe.position;
        bool drawn = true;
        for (std::uint32_t face = 0; face < 6 && drawn; face++) {
            const Face& f = kFaces[face];
            view.camera.view = glm::lookAt(probe.position, probe.position + f.forward, f.up);
            view.camera = viewCamera(view.camera.view, view.camera.projection);
            drawn = m_views.render(renderer, sceneFrame, {view}, draw, castShadows);
            if (!drawn) break;
            const GpuScope scope(cmd, "reflection probe");
            ComputePass pass = EnvironmentFilter::beginWrite(cmd, m_cube, face, 0);
            pass.bindPipeline(m_facePipeline);
            const SDL_GPUTextureSamplerBinding source{m_view->target(), m_sampler.get()};
            pass.bindSamplers(0, &source, 1);
            const glm::mat4 turned = view.camera.projection * glm::mat4(glm::mat3(view.camera.view));
            pass.pushUniform(0,
                             FaceParams{turned, glm::vec4(float(face), float(m_settings.size), 0.0f, 0.0f)});
            const std::uint32_t groups = EnvironmentFilter::groups(m_settings.size);
            pass.dispatch(groups, groups);
        }
        renderer.setReflectionProbes(before);
        if (!drawn) return false;

        const GpuScope scope(cmd, "reflection probe");
        SDL_GenerateMipmapsForGPUTexture(cmd.get(), m_cube.get());
        const EnvironmentFilter::Source source{&m_cube, m_sampler.get(), m_settings.size};
        const std::uint32_t first = layer * 6;
        for (std::uint32_t mip = 0; mip < m_specularMips; mip++) {
            const float roughness = m_specularMips > 1 ? float(mip) / float(m_specularMips - 1) : 0.0f;
            m_filter->specular(cmd, source, m_maps, first, mip, m_settings.size >> mip, roughness,
                               m_settings.samples);
        }
        m_filter->irradiance(cmd, source, m_maps, first, m_specularMips, kIrradianceSize);
        m_taken++;
        return true;
    }

} // namespace mge
