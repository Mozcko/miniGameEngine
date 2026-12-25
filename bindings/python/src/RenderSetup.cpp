// Rendering setup for Python (#383): the frame's 3D pass (lights, sun shadows, sky, post-processing), asset
// packs and asynchronous texture loads, mirroring the C API's RenderSetup.cpp.
#include "RenderSetup.h"
#include "App.h"

#include <mge/core/Assets.h>
#include <mge/core/Jobs.h>
#include <mge/core/math/ShadowCascades.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        // fovY, aspect and near plane of a perspective projection (perspectiveRH_ZO)
        bool perspectiveOf(const glm::mat4& proj, float& fovY, float& aspect, float& nearPlane) {
            if (proj[2][3] > -0.5f || proj[1][1] <= 0.0f || proj[0][0] <= 0.0f || proj[2][2] == 0.0f)
                return false;
            fovY = 2.0f * std::atan(1.0f / proj[1][1]);
            aspect = proj[1][1] / proj[0][0];
            nearPlane = proj[3][2] / proj[2][2];
            return nearPlane > 0.0f;
        }

        // Saturation and contrast are the only grading controls exposed: grading is on when they do something
        void setGrade(mge::PostSettings& s, float saturation, float contrast) {
            s.grade.saturation = saturation;
            s.grade.contrast = contrast;
            s.colorGrading = saturation != 1.0f || contrast != 1.0f;
        }
    } // namespace

    // --- PyScenePass ---

    void PyScenePass::init() {
        if (m_app->gpu()) createRenderers();
    }

    SDL_GPUTextureFormat PyScenePass::sceneFormat() const {
        return m_post ? mge::PostProcess::kSceneFormat : m_app->gpu()->swapchainFormat();
    }

    void PyScenePass::createRenderers() {
        mge::GpuDevice& device = m_app->gpu()->device();
        const SDL_GPUTextureFormat format = sceneFormat();
        m_meshRenderer = std::make_unique<mge::MeshRenderer>(device, format);
        m_skyRenderer = std::make_unique<mge::SkyRenderer>(device, format, device.depthFormat());
        m_app->particles().resetRenderer();
    }

    void PyScenePass::shutdown() {
        for (PendingTexture& pending : m_pending)
            if (const auto texture = pending.texture.lock()) texture->failLoad();
        m_pending.clear();
        m_draws.clear();
        m_tints.clear();
        m_shadowMap.reset();
        m_post.reset();
        m_skyRenderer.reset();
        m_meshRenderer.reset();
    }

    void PyScenePass::update(float dt) {
        if (!m_pending.empty()) pumpTextures(false);
        if (dayLengthSeconds > 0.0f) {
            m_dayNight.dayLengthSeconds = dayLengthSeconds;
            m_dayNight.advance(dt);
        }
    }

    void PyScenePass::setView(const glm::mat4& view) {
        m_view = view;
        m_customCamera = true;
    }

    void PyScenePass::setProjection(const glm::mat4& projection) {
        m_projection = projection;
        m_customCamera = true;
    }

    glm::vec3 PyScenePass::cameraPosition() const {
        return m_customCamera ? glm::vec3(glm::inverse(m_view)[3]) : glm::vec3(0.0f);
    }

    mge::Lighting PyScenePass::frameLighting() const {
        return autoLighting ? m_dayNight.lighting(m_lighting) : m_lighting;
    }

    void PyScenePass::setPost(const std::optional<mge::PostSettings>& settings) {
        if (!m_app->gpu()) return; // Headless: nothing to draw
        if (!m_post) {
            if (!settings) return;
            auto post =
                std::make_unique<mge::PostProcess>(m_app->gpu()->device(), m_app->gpu()->swapchainFormat());
            if (!post->valid()) throw EngineError("Post-processing pipelines failed to build");
            m_post = std::move(post);
            createRenderers();
        }
        mge::PostSettings s = settings.value_or(mge::PostSettings{});
        s.vignette = std::clamp(s.vignette, 0.0f, 1.0f);
        s.renderScale = std::clamp(s.renderScale, 0.05f, 1.0f);
        m_post->setSettings(s);
    }

    void PyScenePass::setShadows(const std::optional<mge::ShadowSettings>& settings) {
        if (settings) {
            m_shadowSettings = *settings;
            m_shadowSettings.resolution = std::clamp(m_shadowSettings.resolution, 256u, 8192u);
            m_shadowSettings.cascadeCount =
                std::clamp(m_shadowSettings.cascadeCount, 1, int(mge::kMaxShadowCascades));
            if (m_shadowSettings.maxDistance <= 0.0f) m_shadowSettings.maxDistance = 60.0f;
            m_shadowSettings.localLights = std::max(0, m_shadowSettings.localLights);
        } else {
            m_shadowSettings.enabled = false;
        }
        if (m_shadowMap) m_shadowMap->setSettings(m_shadowSettings);
    }

    // A cached 1×1 texture of the colour (RGB; the draw is opaque). White = no texture
    const mge::Texture2D* PyScenePass::tintTexture(const glm::vec4& color) {
        std::uint8_t rgba[4] = {255, 255, 255, 255};
        for (int i = 0; i < 3; ++i)
            rgba[i] = static_cast<std::uint8_t>(std::lround(std::clamp(color[i], 0.0f, 1.0f) * 255.0f));
        if (rgba[0] == 255 && rgba[1] == 255 && rgba[2] == 255) return nullptr;
        const std::uint32_t key = rgba[0] | (rgba[1] << 8) | (rgba[2] << 16);
        auto it = m_tints.find(key);
        if (it == m_tints.end())
            it = m_tints.emplace(key, mge::Texture2D::fromPixels(m_app->gpu()->device(), 1, 1, rgba)).first;
        return it->second ? &it->second : nullptr;
    }

    void PyScenePass::draw(std::shared_ptr<PyMesh> mesh, const glm::mat4& model,
                           std::shared_ptr<PyTexture2D> texture, const glm::vec4& tint) {
        if (!m_app->gpu() || !m_app->gpu()->frame()) return;
        if (texture && !texture->isAlive()) texture = nullptr; // Still loading, or its file failed to load
        const mge::Texture2D* tinted = texture ? nullptr : tintTexture(tint);
        m_draws.push_back({std::move(mesh), model, std::move(texture), tinted});
    }

    // Before the 3D pass opens: the frame's point/spot lights and the shadow map
    void PyScenePass::prepareLights(const mge::RenderQueue& models) {
        m_localLights.clear();
        mge::gatherLocalLights(m_app->world().registry(), m_localLights);
        m_meshRenderer->setLocalLights(m_localLights);
        m_meshRenderer->setShadows(nullptr);

        float fovY = 0.0f, aspect = 1.0f, nearPlane = 0.1f;
        if (!m_shadowSettings.enabled || !m_customCamera ||
            !perspectiveOf(m_projection, fovY, aspect, nearPlane))
            return;
        if (!m_shadowMap)
            m_shadowMap = std::make_unique<mge::ShadowMap>(m_app->gpu()->device(), m_shadowSettings);
        if (!m_shadowMap->valid()) return;
        const mge::ShadowCascades cascades = mge::computeShadowCascades(
            m_view, fovY, aspect, nearPlane, frameLighting().sunDirection, m_shadowSettings);
        m_shadowMap->render(
            *m_app->gpu()->frame()->cmd, cascades,
            [&](mge::ShadowPass& pass) {
                for (const DrawItem& item : m_draws)
                    if (item.mesh->isAlive()) pass.draw(item.mesh->gpuMesh(), item.model);
                pass.submit(models);
                m_app->models().castSkinned(pass);
            },
            m_localLights, cameraPosition());
        m_meshRenderer->setShadows(m_shadowMap.get());
    }

    bool PyScenePass::beginPass(const mge::RenderQueue& models) {
        const auto* frame = m_app->gpu()->frame();
        prepareLights(models);
        SDL_GPUTexture* target = frame->swapchain;
        std::uint32_t width = frame->width, height = frame->height;
        if (m_post) {
            target = m_post->beginScene(frame->width, frame->height);
            width = m_post->sceneWidth();
            height = m_post->sceneHeight();
            if (!target) return false;
        }
        const mge::Lighting lighting = frameLighting();
        const glm::vec4 clearColor(skyEnabled ? m_dayNight.sky().zenithColor : lighting.fogColor, 1.0f);
        if (!m_meshRenderer->begin(*frame->cmd, target, width, height, clearColor)) return false;
        const glm::mat4 viewProj = m_projection * m_view;
        m_meshRenderer->setCamera(viewProj, cameraPosition());
        m_meshRenderer->setLighting(lighting);
        if (skyEnabled)
            m_skyRenderer->draw(*m_meshRenderer, glm::inverse(viewProj), cameraPosition(), m_dayNight.sky());
        return true;
    }

    void PyScenePass::endFrame() {
        const auto* frame = m_app->gpu() ? m_app->gpu()->frame() : nullptr;
        mge::RenderQueue models;
        const bool anyModel = frame && m_app->models().any();
        if (anyModel) m_app->models().enqueue(models);
        const bool anyParticle = frame && m_app->particles().any();
        // Nothing drawn: the pass only opens when post-processing needs a scene
        if (frame && m_meshRenderer && (!m_draws.empty() || anyModel || anyParticle || m_post) &&
            beginPass(models)) {
            for (const DrawItem& item : m_draws) {
                if (!item.mesh->isAlive()) continue; // Destroyed after the draw call
                const bool textured = item.texture && item.texture->isAlive();
                m_meshRenderer->draw(item.mesh->gpuMesh(), item.model,
                                     textured ? &item.texture->texture() : item.tint, mge::MeshPass::Opaque,
                                     mge::MeshMaterial{});
            }
            if (anyModel) {
                models.sort(cameraPosition(), -glm::vec3(glm::inverse(m_view)[2]));
                m_meshRenderer->submit(models);
                m_app->models().drawSkinned(*m_meshRenderer);
            }
            // Blended, so after everything opaque
            if (anyParticle)
                m_app->particles().draw(*m_meshRenderer, m_view, cameraPosition(), sceneFormat());
            m_meshRenderer->end();
            if (m_post) {
                float fovY = 0.0f, aspect = 1.0f, nearPlane = 0.1f; // SSAO needs a perspective
                const bool perspective = perspectiveOf(m_projection, fovY, aspect, nearPlane);
                m_post->setDepth(perspective ? m_meshRenderer->depthTexture() : nullptr, m_projection);
                m_post->apply(*frame->cmd, frame->swapchain, static_cast<float>(m_app->time().elapsed()));
            }
        }
        m_draws.clear();
    }

    // --- Asynchronous textures ---

    std::shared_ptr<PyTexture2D> PyScenePass::loadAsync(const std::string& path) {
        auto texture = std::make_shared<PyTexture2D>();
        ++m_progress.requested;
        if (!m_app->gpu()) { // Nothing to upload to: fails at once
            texture->failLoad();
            ++m_progress.completed;
            ++m_progress.failed;
            return texture;
        }
        texture->startLoad();
        // decodeImageFile only reads (asset packs first) and decodes: safe on a worker
        m_pending.push_back({texture, m_app->jobs().submit([path]() { return mge::decodeImageFile(path); })});
        return texture;
    }

    // Uploads the finished decodes, in request order
    void PyScenePass::pumpTextures(bool wait) {
        std::size_t done = 0;
        for (; done < m_pending.size(); ++done) {
            PendingTexture& pending = m_pending[done];
            if (!wait && pending.image.wait_for(std::chrono::seconds(0)) != std::future_status::ready) break;
            const std::optional<mge::DecodedImage> image = pending.image.get();
            const std::shared_ptr<PyTexture2D> texture = pending.texture.lock();
            const bool ready = texture && texture->state() == AssetState::Loading &&
                               texture->finishLoad(*m_app, image ? &*image : nullptr);
            ++m_progress.completed;
            if (!ready) ++m_progress.failed;
        }
        m_pending.erase(m_pending.begin(), m_pending.begin() + std::ptrdiff_t(done));
    }

    void PyScenePass::finishLoads() {
        pumpTextures(true);
    }

    void PyScenePass::resetProgress() {
        m_progress = AssetProgress{};
        m_progress.requested = static_cast<std::uint32_t>(m_pending.size());
    }

    // --- Bindings ---

    void addRenderSetupMethods(nb::class_<PyRenderer>& cls) {
        const auto scene = [](PyRenderer& r) -> PyScenePass& { return r.app().scene(); };
        cls.def(
               "set_post",
               [scene](PyRenderer& r, const std::optional<mge::PostSettings>& settings) {
                   scene(r).setPost(settings);
               },
               nb::arg("settings").none(),
               "Post-processing (off until the first call). None turns every effect off again.")
            .def(
                "set_shadows",
                [scene](PyRenderer& r, const std::optional<mge::ShadowSettings>& settings) {
                    scene(r).setShadows(settings);
                },
                nb::arg("settings").none(),
                "Sun shadows, and those of lights with cast_shadow. None turns them off.")
            .def(
                "get_lighting",
                [scene](PyRenderer& r) {
                    const mge::Lighting l = scene(r).frameLighting();
                    const float intensity = std::max({l.sunColor.r, l.sunColor.g, l.sunColor.b});
                    PyLighting out;
                    out.sunDir = l.sunDirection;
                    out.sunColor = intensity > 0.0f ? l.sunColor / intensity : l.sunColor;
                    out.sunIntensity = intensity;
                    out.skyAmbient = l.skyAmbient;
                    out.groundAmbient = l.groundAmbient;
                    out.fogColor = l.fogColor;
                    out.fogDensity = l.fog && l.fogEnd > 0.0f ? 1.0f / l.fogEnd : 0.0f;
                    return out;
                },
                "A copy of the lighting used this frame: the one set, or the time of day's with "
                "auto_lighting.")
            .def_prop_rw(
                "sky_enabled", [scene](PyRenderer& r) { return scene(r).skyEnabled; },
                [scene](PyRenderer& r, bool enabled) { scene(r).skyEnabled = enabled; },
                "Draws the sky behind the 3D pass (on by default).")
            .def_prop_rw(
                "auto_lighting", [scene](PyRenderer& r) { return scene(r).autoLighting; },
                [scene](PyRenderer& r, bool enabled) { scene(r).autoLighting = enabled; },
                "Sun, ambient and fog follow the time of day instead of set_lighting().")
            .def_prop_rw(
                "time_of_day", [scene](PyRenderer& r) { return scene(r).dayNight().hour; },
                [](PyRenderer& r, float hour) { r.setTimeOfDay(hour); }, "Hour, 0 to 24.")
            .def_prop_rw(
                "day_length", [scene](PyRenderer& r) { return scene(r).dayLengthSeconds; },
                [scene](PyRenderer& r, float seconds) {
                    scene(r).dayLengthSeconds = std::max(0.0f, seconds);
                },
                "Seconds per 24 hours; 0 (the default) stops the clock.");
    }

    void addAssetMethods(nb::class_<mge::Application, PyApplication>& cls) {
        const auto scene = [](mge::Application& app) -> PyScenePass& {
            return static_cast<PyApplication&>(app).scene();
        };
        cls.def_prop_ro(
               "assets_progress", [scene](mge::Application& app) { return scene(app).progress(); },
               "Asynchronous loads since the last reset_assets_progress().")
            .def("reset_assets_progress", [scene](mge::Application& app) { scene(app).resetProgress(); })
            .def(
                "finish_assets", [scene](mge::Application& app) { scene(app).finishLoads(); },
                "Blocks until every pending load is uploaded.");
    }

    void initRenderSetup(nb::module_& m) {
        nb::enum_<AssetState>(m, "AssetState")
            .value("LOADING", AssetState::Loading)
            .value("READY", AssetState::Ready)
            .value("FAILED", AssetState::Failed);
        nb::enum_<mge::Tonemap>(m, "Tonemap")
            .value("NONE", mge::Tonemap::None)
            .value("ACES", mge::Tonemap::Aces)
            .value("AGX", mge::Tonemap::AgX);
        nb::enum_<mge::Antialiasing>(m, "Antialiasing")
            .value("NONE", mge::Antialiasing::None)
            .value("FXAA", mge::Antialiasing::Fxaa)
            .value("SMAA", mge::Antialiasing::Smaa);

        using Progress = PyScenePass::AssetProgress;
        nb::class_<Progress>(m, "AssetProgress")
            .def_ro("requested", &Progress::requested)
            .def_ro("completed", &Progress::completed, "Finished, ready or failed.")
            .def_ro("failed", &Progress::failed)
            .def_prop_ro("fraction", &Progress::fraction, "completed / requested (1 when nothing was).");

        m.def(
            "mount_asset_pack",
            [](const std::string& path) {
                if (path.empty() || !mge::mountAssetPack(path))
                    throw EngineError("Not an asset pack: " + path);
            },
            nb::arg("path"),
            "Mounts a pack written by `mge pack`: every loader reads it first, with the same relative "
            "paths.");
        m.def("unmount_asset_packs", &mge::unmountAssetPacks);
        m.def(
            "asset_exists", [](const std::string& path) { return !path.empty() && mge::assetExists(path); },
            nb::arg("path"), "In a mounted pack or under the asset root.");

        // --- Lights (components) ---
        using Point = mge::PointLight;
        nb::class_<Point>(m, "PointLight")
            .def(
                "__init__",
                [](Point* self, const glm::vec3& color, float intensity, float range, bool enabled,
                   bool castShadow) { new (self) Point{color, intensity, range, enabled, castShadow}; },
                nb::arg("color") = Point{}.color, nb::arg("intensity") = Point{}.intensity,
                nb::arg("range") = Point{}.range, nb::arg("enabled") = true, nb::arg("cast_shadow") = false,
                "Component: a light at its entity's Transform that fades to 0 at range.")
            .def_rw("color", &Point::color)
            .def_rw("intensity", &Point::intensity)
            .def_rw("range", &Point::range)
            .def_rw("enabled", &Point::enabled)
            .def_rw("cast_shadow", &Point::castsShadow);

        using Spot = mge::SpotLight;
        nb::class_<Spot>(m, "SpotLight")
            .def(
                "__init__",
                [](Spot* self, const glm::vec3& color, float intensity, float range, float innerAngle,
                   float outerAngle, bool enabled, bool castShadow) {
                    new (self) Spot{color, intensity, range, innerAngle, outerAngle, enabled, castShadow};
                },
                nb::arg("color") = Spot{}.color, nb::arg("intensity") = Spot{}.intensity,
                nb::arg("range") = Spot{}.range, nb::arg("inner_angle") = Spot{}.innerAngle,
                nb::arg("outer_angle") = Spot{}.outerAngle, nb::arg("enabled") = true,
                nb::arg("cast_shadow") = false,
                "Component: a cone along its entity's -Z; angles in degrees from the axis.")
            .def_rw("color", &Spot::color)
            .def_rw("intensity", &Spot::intensity)
            .def_rw("range", &Spot::range)
            .def_rw("inner_angle", &Spot::innerAngle)
            .def_rw("outer_angle", &Spot::outerAngle)
            .def_rw("enabled", &Spot::enabled)
            .def_rw("cast_shadow", &Spot::castsShadow);

        // --- Settings ---
        using Shadows = mge::ShadowSettings;
        nb::class_<Shadows>(m, "ShadowSettings")
            .def(
                "__init__",
                [](Shadows* self, bool enabled, std::uint32_t resolution, int cascadeCount, float maxDistance,
                   float depthBias, float normalOffset, int localLights) {
                    new (self) Shadows();
                    self->enabled = enabled;
                    self->resolution = resolution;
                    self->cascadeCount = cascadeCount;
                    self->maxDistance = maxDistance;
                    self->depthBias = depthBias;
                    self->normalOffset = normalOffset;
                    self->localLights = localLights;
                },
                nb::arg("enabled") = true, nb::arg("resolution") = Shadows{}.resolution,
                nb::arg("cascade_count") = Shadows{}.cascadeCount,
                nb::arg("max_distance") = Shadows{}.maxDistance, nb::arg("depth_bias") = Shadows{}.depthBias,
                nb::arg("normal_offset") = Shadows{}.normalOffset,
                nb::arg("local_lights") = Shadows{}.localLights)
            .def_rw("enabled", &Shadows::enabled)
            .def_rw("resolution", &Shadows::resolution, "Per cascade.")
            .def_rw("cascade_count", &Shadows::cascadeCount, "1 to 4.")
            .def_rw("max_distance", &Shadows::maxDistance, "Shadows fade out at this view distance.")
            .def_rw("depth_bias", &Shadows::depthBias)
            .def_rw("normal_offset", &Shadows::normalOffset, "In shadow texels.")
            .def_rw("local_lights", &Shadows::localLights,
                    "How many point/spot lights with cast_shadow get a shadow.");

        using Post = mge::PostSettings;
        nb::class_<Post>(m, "PostSettings")
            .def(
                "__init__",
                [](Post* self, bool bloom, float bloomThreshold, float bloomIntensity, mge::Tonemap tonemap,
                   float exposure, mge::Antialiasing antialiasing, float vignette, float saturation,
                   float contrast, float renderScale) {
                    new (self) Post();
                    self->bloom = bloom;
                    self->bloomThreshold = bloomThreshold;
                    self->bloomIntensity = bloomIntensity;
                    self->tonemap = tonemap;
                    self->exposure = exposure;
                    self->antialiasing = antialiasing;
                    self->vignette = vignette;
                    setGrade(*self, saturation, contrast);
                    self->renderScale = renderScale;
                },
                nb::arg("bloom") = false, nb::arg("bloom_threshold") = Post{}.bloomThreshold,
                nb::arg("bloom_intensity") = Post{}.bloomIntensity, nb::arg("tonemap") = mge::Tonemap::None,
                nb::arg("exposure") = 1.0f, nb::arg("antialiasing") = mge::Antialiasing::None,
                nb::arg("vignette") = 0.0f, nb::arg("saturation") = 1.0f, nb::arg("contrast") = 1.0f,
                nb::arg("render_scale") = 1.0f, "Every effect off by default.")
            .def_static(
                "modern",
                []() {
                    Post s = Post::modern();
                    s.fxaa = false; // The legacy switch: show it as `antialiasing`
                    s.antialiasing = mge::Antialiasing::Fxaa;
                    return s;
                },
                "SSAO, bloom, ACES, FXAA, a slight grade and a soft vignette.")
            .def_static("ps1", &Post::ps1, "Low resolution and 15-bit colour with dithering.")
            .def_rw("bloom", &Post::bloom)
            .def_rw("bloom_threshold", &Post::bloomThreshold, "Brightness where bloom starts.")
            .def_rw("bloom_intensity", &Post::bloomIntensity)
            .def_rw("tonemap", &Post::tonemap)
            .def_rw("exposure", &Post::exposure)
            .def_rw("antialiasing", &Post::antialiasing)
            .def_rw("vignette", &Post::vignette, "0 = off, 1 = black corners.")
            .def_prop_rw(
                "saturation", [](const Post& s) { return s.grade.saturation; },
                [](Post& s, float v) { setGrade(s, v, s.grade.contrast); }, "1 = unchanged.")
            .def_prop_rw(
                "contrast", [](const Post& s) { return s.grade.contrast; },
                [](Post& s, float v) { setGrade(s, s.grade.saturation, v); }, "1 = unchanged.")
            .def_rw("render_scale", &Post::renderScale, "Below 1 renders smaller and upscales (pixelated).")
            .def_rw("ssao", &Post::ssao, "Ambient occlusion (perspective cameras).")
            .def_rw("ssao_radius", &Post::ssaoRadius)
            .def_rw("ssao_intensity", &Post::ssaoIntensity);
    }

} // namespace mge::python
