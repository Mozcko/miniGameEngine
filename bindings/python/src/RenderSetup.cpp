// Rendering setup for Python (#383): the frame's 3D pass (lights, sun shadows, sky, post-processing), asset
// packs and asynchronous texture loads, mirroring the C API's RenderSetup.cpp.
#include "RenderSetup.h"
#include "App.h"

#include <mge/core/Assets.h>
#include <mge/core/Jobs.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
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
        m_terrains.clear();
        m_tints.clear();
        m_views.clear();
        m_sceneViews.reset();
        m_gpuScene.reset();
        m_decals.reset();
        m_probes.reset();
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
        mge::stepDecals(m_app->world().registry(), dt);
    }

    void PyScenePass::setDecalMaterial(const std::string& name, const PyDecalMaterial& material) {
        if (!m_app->gpu()) return; // Headless: nothing to draw
        mge::DecalMaterial m = material.values;
        const auto use = [&](const std::shared_ptr<PyTexture2D>& texture) -> const mge::Texture2D* {
            if (!texture) return nullptr;
            if (!texture->isAlive())
                throw nb::value_error("set_decal_material: a texture isn't loaded, or was destroyed");
            return &texture->texture();
        };
        m.albedo = use(material.albedo);
        m.normal = use(material.normal);
        m.metallicRoughness = use(material.metallicRoughness);
        if (!m_decals) m_decals = std::make_unique<mge::DecalSet>(m_app->gpu()->device());
        if (!m_decals->setMaterial(name, m))
            throw EngineError("The GPU can't create the decal material " + name);
    }

    void PyScenePass::setView(const glm::mat4& view) {
        m_view = view;
        m_customCamera = true;
    }

    void PyScenePass::setProjection(const glm::mat4& projection) {
        m_projection = projection;
        m_customCamera = true;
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
        m_draws.push_back({std::move(mesh), model, std::move(texture), tinted, drawLayers});
    }

    void PyScenePass::drawTerrain(PyTerrain& terrain) {
        if (m_app->gpu() && m_app->gpu()->frame() && terrain.drawn())
            m_terrains.push_back({terrain.shared(), drawLayers});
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
        addViewMethods(cls);
        addWaterMethods(cls);
        addFogMethods(cls);
        addLighting2DMethods(cls);
        addRigMethods(cls);
        const auto scene = [](PyRenderer& r) -> PyScenePass& { return r.app().scene(); };
        cls.def(
               "set_post",
               [scene](PyRenderer& r, const std::optional<mge::PostSettings>& settings) {
                   scene(r).setPost(settings);
               },
               nb::arg("settings").none(),
               "Post-processing (off until the first call). None turns every effect off again.")
            .def(
                "reset_history", [scene](PyRenderer& r) { scene(r).resetHistory(); },
                "For a cut to another camera or place, before the next frame is drawn: TAA forgets the "
                "frames "
                "before it and the jump isn't blurred as motion. A camera that turns more than 30 degrees at "
                "once does it by itself.")
            .def(
                "set_decal_material",
                [scene](PyRenderer& r, const std::string& name, const PyDecalMaterial& material) {
                    scene(r).setDecalMaterial(name, material);
                },
                nb::arg("name"), nb::arg("material"),
                "Adds a material for the Decal components that name it, or changes it.")
            .def(
                "draw_terrain", [scene](PyRenderer& r, PyTerrain& terrain) { scene(r).drawTerrain(terrain); },
                nb::arg("terrain"), "In on_render, like draw_mesh.")
            .def(
                "set_shadows",
                [scene](PyRenderer& r, const std::optional<mge::ShadowSettings>& settings) {
                    scene(r).setShadows(settings);
                },
                nb::arg("settings").none(),
                "Sun shadows, and those of lights with cast_shadow. None turns them off.")
            .def(
                "set_gpu_driven", [scene](PyRenderer& r, bool enabled) { scene(r).setGpuDriven(enabled); },
                nb::arg("enabled"),
                "Lets the GPU decide which meshes and models each camera sees, without those behind others, "
                "and draw them with few commands (off by default). Same image, for thousands of draws per "
                "frame, best with the same draws in the same order each frame.")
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
            .value("SMAA", mge::Antialiasing::Smaa)
            .value("TAA", mge::Antialiasing::Taa,
                   "Averages the last frames: also quiets what flickers. FXAA with several window views.");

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

        // --- Decals (#524) ---
        using Mat = PyDecalMaterial;
        nb::class_<Mat>(m, "DecalMaterial")
            .def(
                "__init__",
                [](Mat* self, std::shared_ptr<PyTexture2D> albedo, std::shared_ptr<PyTexture2D> normal,
                   std::shared_ptr<PyTexture2D> metallicRoughness, float roughness, float metallic,
                   float normalScale, float albedoStrength, float emissive) {
                    new (self) Mat{std::move(albedo), std::move(normal), std::move(metallicRoughness), {}};
                    self->values.roughness = roughness;
                    self->values.metallic = metallic;
                    self->values.normalScale = normalScale;
                    self->values.albedoStrength = albedoStrength;
                    self->values.emissive = emissive;
                },
                nb::arg("albedo") = nb::none(), nb::arg("normal") = nb::none(),
                nb::arg("metallic_roughness") = nb::none(), nb::arg("roughness") = 1.0f,
                nb::arg("metallic") = 0.0f, nb::arg("normal_scale") = 1.0f, nb::arg("albedo_strength") = 1.0f,
                nb::arg("emissive") = 0.0f,
                "What a Decal looks like, for Renderer.set_decal_material, which copies the textures. The "
                "alpha of albedo says where there is something; albedo_strength 0 changes only the normal "
                "and "
                "the roughness; emissive: how much of the colour shines by itself.");

        using D = mge::Decal;
        nb::class_<D>(m, "Decal")
            .def(
                "__init__",
                [](D* self, const std::string& material, const glm::vec3& size, const glm::vec4& color,
                   float maxAngle, int order, float lifetime, float fade, bool enabled) {
                    new (self) D{material, size, color, maxAngle, order, lifetime, fade, 0.0f, enabled};
                },
                nb::arg("material") = "", nb::arg("size") = D{}.size, nb::arg("color") = D{}.color,
                nb::arg("max_angle") = D{}.maxAngle, nb::arg("order") = 0, nb::arg("lifetime") = 0.0f,
                nb::arg("fade") = D{}.fade, nb::arg("enabled") = true,
                "Component: a picture projected onto the surfaces in a box around its entity's Transform, "
                "looking along its +Z. The order of those that overlap: `order`, then the newer on top.")
            .def_rw("material", &D::material)
            .def_rw("size", &D::size, "Width, height, and depth of what it covers.")
            .def_rw("color", &D::color, "Times that of the material; alpha is the opacity.")
            .def_rw("max_angle", &D::maxAngle,
                    "Surfaces turned away by more degrees than this don't get it. 180: all do.")
            .def_rw("order", &D::order)
            .def_rw("lifetime", &D::lifetime, "Seconds until the entity is destroyed; 0 = never.")
            .def_rw("fade", &D::fade, "Of the lifetime, how many seconds it takes to disappear.")
            .def_rw("age", &D::age, "Grows by itself in an app.")
            .def_rw("enabled", &D::enabled);

        m.def("decal_transform", &mge::decalTransform, nb::arg("point"), nb::arg("normal"),
              nb::arg("angle") = 0.0f,
              "The Transform of a Decal on a surface, such as where a ray hit: upright on a wall, and turned "
              "counter-clockwise by angle degrees.");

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
                   float contrast, float renderScale, float motionBlur) {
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
                    self->motionBlur = motionBlur;
                },
                nb::arg("bloom") = false, nb::arg("bloom_threshold") = Post{}.bloomThreshold,
                nb::arg("bloom_intensity") = Post{}.bloomIntensity, nb::arg("tonemap") = mge::Tonemap::None,
                nb::arg("exposure") = 1.0f, nb::arg("antialiasing") = mge::Antialiasing::None,
                nb::arg("vignette") = 0.0f, nb::arg("saturation") = 1.0f, nb::arg("contrast") = 1.0f,
                nb::arg("render_scale") = 1.0f, nb::arg("motion_blur") = 0.0f, "Every effect off by default.")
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
            .def_rw("motion_blur", &Post::motionBlur,
                    "0 = off, 0.5 = the shutter is open half of the frame, as in films.")
            .def_rw("ssao", &Post::ssao, "Ambient occlusion (perspective cameras).")
            .def_rw("ssao_radius", &Post::ssaoRadius)
            .def_rw("ssao_intensity", &Post::ssaoIntensity);
    }

} // namespace mge::python
