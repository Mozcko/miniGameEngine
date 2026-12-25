// NOLINTBEGIN(readability-identifier-naming)
// C API rendering setup (#381): asset packs and asynchronous texture loads, post-processing, point/spot
// lights, sun shadows and the sky / day-night cycle.
#include <mge/c/mge_c_internal.h>

#include <mge/core/Assets.h>
#include <mge/core/Jobs.h>
#include <mge/core/math/ShadowCascades.h>
#include <mge/graphics/GpuModel.h>
#include <mge/graphics/RenderQueue.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

    mge::Entity toEngineEntity(mge_entity e) {
        if (e == MGE_NULL_ENTITY || (e & 0xFFFFFFFFu) == 0xFFFFFFFFu) return mge::kNullEntity;
        return mge::Entity{static_cast<std::uint32_t>(e & 0xFFFFFFFFu), static_cast<std::uint32_t>(e >> 32)};
    }

    // Copies a caller's struct over `out` (pre-filled with defaults): older, smaller structs keep the
    // defaults of the fields they don't have
    template <typename T> bool readStruct(const T* in, T& out, const char* name) {
        if (!in) return true;
        if (in->struct_size < sizeof(size_t)) {
            mge::c_impl::setLastError(std::string("Invalid ") + name + ".struct_size: set it to sizeof(" +
                                      name + ")");
            return false;
        }
        std::memcpy(&out, in, std::min(in->struct_size, sizeof(T)));
        out.struct_size = sizeof(T);
        return true;
    }

    glm::vec3 vec3Of(const float v[3]) {
        return glm::vec3(v[0], v[1], v[2]);
    }
    void store(const glm::vec3& v, float out[3]) {
        out[0] = v.x;
        out[1] = v.y;
        out[2] = v.z;
    }

    // Tracks a texture's GPU lifetime: inert after GpuModule shuts down
    void track(mge_app* app, mge_texture* tex) {
        tex->trackerId = app->gpu->device().tracker().registerResource("Texture2D", [tex]() {
            tex->texture = mge::Texture2D{};
            tex->alive = false;
            tex->app = nullptr;
        });
    }

    void finishPending(mge_app& app, mge_app::PendingTexture& pending) {
        std::optional<mge::DecodedImage> image = pending.image.get();
        mge_texture* tex = pending.texture;
        if (image && app.gpu)
            tex->texture = mge::Texture2D::fromDecoded(app.gpu->device(), *image, mge::TextureOptions{});
        tex->alive = static_cast<bool>(tex->texture);
        tex->state = tex->alive ? MGE_ASSET_READY : MGE_ASSET_FAILED;
        if (tex->alive) track(&app, tex);
        ++app.assetProgress.completed;
        if (!tex->alive) ++app.assetProgress.failed;
    }

    void updateFraction(mge_asset_progress& p) {
        p.fraction = p.requested == 0 ? 1.0f : float(p.completed) / float(p.requested);
    }

    // Uploads the finished decodes (main thread), in request order
    void pumpTextures(mge_app& app, bool wait) {
        auto& pending = app.pendingTextures;
        std::size_t done = 0;
        for (; done < pending.size(); ++done) {
            if (!wait && pending[done].image.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                break;
            finishPending(app, pending[done]);
        }
        pending.erase(pending.begin(), pending.begin() + std::ptrdiff_t(done));
        updateFraction(app.assetProgress);
    }

    // fovY, aspect and near plane of a perspective projection (perspectiveRH_ZO)
    bool perspectiveOf(const glm::mat4& proj, float& fovY, float& aspect, float& nearPlane) {
        if (proj[2][3] > -0.5f || proj[1][1] <= 0.0f || proj[0][0] <= 0.0f || proj[2][2] == 0.0f)
            return false;
        fovY = 2.0f * std::atan(1.0f / proj[1][1]);
        aspect = proj[1][1] / proj[0][0];
        nearPlane = proj[3][2] / proj[2][2];
        return nearPlane > 0.0f;
    }

    mge::PostSettings toPost(const mge_post_settings& s) {
        mge::PostSettings p;
        p.bloom = s.bloom;
        p.bloomThreshold = s.bloom_threshold;
        p.bloomIntensity = s.bloom_intensity;
        p.tonemap = s.tonemap == MGE_TONEMAP_ACES  ? mge::Tonemap::Aces
                    : s.tonemap == MGE_TONEMAP_AGX ? mge::Tonemap::AgX
                                                   : mge::Tonemap::None;
        p.exposure = s.exposure;
        p.antialiasing = s.antialiasing == MGE_AA_FXAA   ? mge::Antialiasing::Fxaa
                         : s.antialiasing == MGE_AA_SMAA ? mge::Antialiasing::Smaa
                                                         : mge::Antialiasing::None;
        p.vignette = std::clamp(s.vignette, 0.0f, 1.0f);
        p.colorGrading = s.saturation != 1.0f || s.contrast != 1.0f;
        p.grade.saturation = s.saturation;
        p.grade.contrast = s.contrast;
        p.renderScale = std::clamp(s.render_scale, 0.05f, 1.0f);
        return p;
    }

} // namespace

namespace mge::c_impl {

    SDL_GPUTextureFormat sceneFormat(const mge_app& app) {
        if (app.post) return PostProcess::kSceneFormat;
        return app.gpu ? app.gpu->swapchainFormat() : SDL_GPU_TEXTUREFORMAT_INVALID;
    }

    Lighting frameLighting(const mge_app& app) {
        return app.autoLighting ? app.dayNight.lighting(app.currentLighting) : app.currentLighting;
    }

    void updateRenderSetup(mge_app& app, float dt) {
        if (!app.pendingTextures.empty()) pumpTextures(app, false);
        if (app.dayLengthSeconds > 0.0f) {
            app.dayNight.dayLengthSeconds = app.dayLengthSeconds;
            app.dayNight.advance(dt);
        }
    }

    void prepareScenePass(mge_app& app) {
        app.localLights.clear();
        gatherLocalLights(app.world->registry(), app.localLights);
        app.meshRenderer->setLocalLights(app.localLights);

        float fovY = 0.0f, aspect = 1.0f, nearPlane = 0.1f;
        const bool shadows = app.shadowSettings.enabled && app.customCamera &&
                             perspectiveOf(app.projMatrix, fovY, aspect, nearPlane);
        if (!shadows) {
            app.meshRenderer->setShadows(nullptr);
            return;
        }
        if (!app.shadowMap)
            app.shadowMap = std::make_unique<ShadowMap>(app.gpu->device(), app.shadowSettings);
        if (!app.shadowMap->valid()) {
            app.meshRenderer->setShadows(nullptr);
            return;
        }
        const ShadowCascades cascades = computeShadowCascades(
            app.viewMatrix, fovY, aspect, nearPlane, frameLighting(app).sunDirection, app.shadowSettings);
        RenderQueue models; // glTF instances cast shadows too
        enqueueModelEntities(app.world->registry(), models);
        app.shadowMap->render(
            *app.gpu->frame()->cmd, cascades,
            [&](ShadowPass& pass) {
                for (const mge_app::DrawItem& item : app.drawList)
                    if (item.mesh && item.mesh->alive) pass.draw(item.mesh->gpuMesh, item.model);
                pass.submit(models);
                if (app.palette) drawSkinnedModels(app.world->registry(), pass, *app.palette);
            },
            app.localLights, cameraPosition(app));
        app.meshRenderer->setShadows(app.shadowMap.get());
    }

    void endScenePass(mge_app& app) {
        if (!app.gpu || !app.meshRenderer) return;
        const auto* frame = app.gpu->frame();
        // Draws recorded without anything else opening the pass, or post-processing that needs a scene
        if (frame && !app.inRenderPass && (!app.drawList.empty() || app.post)) beginScenePass(app);
        app.drawList.clear();
        if (app.inRenderPass) {
            app.meshRenderer->end();
            app.inRenderPass = false;
            if (app.post && frame)
                app.post->apply(*frame->cmd, frame->swapchain, static_cast<float>(app.app->time().elapsed()));
        }
    }

    void shutdownRenderSetup(mge_app& app) {
        for (mge_app::PendingTexture& pending : app.pendingTextures) {
            pending.texture->app = nullptr;
            pending.texture->state = MGE_ASSET_FAILED;
        }
        app.pendingTextures.clear();
        app.drawList.clear();
        app.shadowMap.reset();
        app.post.reset();
    }

} // namespace mge::c_impl

extern "C" {

/* --- Assets --- */

mge_result mge_asset_pack_mount(const char* path) {
    if (!path || !*path) return MGE_ERROR_INVALID_ARGUMENT;
    if (!mge::mountAssetPack(path)) {
        mge::c_impl::setLastError(std::string("Not an asset pack: ") + path);
        return MGE_ERROR_NOT_FOUND;
    }
    return MGE_OK;
}

void mge_asset_packs_unmount_all(void) {
    mge::unmountAssetPacks();
}

bool mge_asset_exists(const char* path) {
    return path && *path && mge::assetExists(path);
}

mge_texture* mge_texture_load(mge_app* app, const char* path) {
    if (!app || !path || !*path) {
        mge::c_impl::setLastError("mge_texture_load: invalid argument");
        return nullptr;
    }
    if (!app->gpu) {
        mge::c_impl::setLastError("mge_texture_load: no GPU (headless app)");
        return nullptr;
    }
    mge::Texture2D texture = mge::Texture2D::fromFile(app->gpu->device(), path);
    if (!texture) {
        mge::c_impl::setLastError(std::string("Can't load texture ") + path);
        return nullptr;
    }
    auto* tex = new mge_texture();
    tex->app = app;
    tex->texture = std::move(texture);
    tex->alive = true;
    track(app, tex);
    return tex;
}

mge_texture* mge_texture_load_async(mge_app* app, const char* path) {
    if (!app || !path || !*path) {
        mge::c_impl::setLastError("mge_texture_load_async: invalid argument");
        return nullptr;
    }
    auto* tex = new mge_texture();
    tex->app = app;
    tex->state = MGE_ASSET_LOADING;
    ++app->assetProgress.requested;
    updateFraction(app->assetProgress);
    if (!app->gpu) { // Nothing to upload to: fails at once, as a load would
        tex->state = MGE_ASSET_FAILED;
        ++app->assetProgress.completed;
        ++app->assetProgress.failed;
        updateFraction(app->assetProgress);
        return tex;
    }
    // decodeImageFile only reads (asset packs first) and decodes: safe on a worker
    const std::string file = path;
    app->pendingTextures.push_back(
        {tex, app->app->jobs().submit([file]() { return mge::decodeImageFile(file); })});
    return tex;
}

mge_asset_state mge_texture_state(const mge_texture* texture) {
    return texture ? texture->state : MGE_ASSET_FAILED;
}

void mge_texture_size(const mge_texture* texture, int32_t* out_width, int32_t* out_height) {
    const bool ok = texture && texture->alive;
    if (out_width) *out_width = ok ? int32_t(texture->texture.width()) : 0;
    if (out_height) *out_height = ok ? int32_t(texture->texture.height()) : 0;
}

mge_asset_progress mge_assets_progress(const mge_app* app) {
    return app ? app->assetProgress : mge_asset_progress{0, 0, 0, 1.0f};
}

void mge_assets_reset_progress(mge_app* app) {
    if (!app) return;
    app->assetProgress = {0, 0, 0, 1.0f};
    app->assetProgress.requested = static_cast<uint32_t>(app->pendingTextures.size());
    updateFraction(app->assetProgress);
}

void mge_assets_finish_all(mge_app* app) {
    if (app && !app->pendingTextures.empty()) pumpTextures(*app, true);
}

/* --- Post-processing --- */

void mge_post_settings_default(mge_post_settings* settings) {
    if (!settings) return;
    std::memset(settings, 0, sizeof(*settings));
    settings->struct_size = sizeof(*settings);
    settings->bloom_threshold = 0.8f;
    settings->bloom_intensity = 0.6f;
    settings->exposure = 1.0f;
    settings->saturation = 1.0f;
    settings->contrast = 1.0f;
    settings->render_scale = 1.0f;
}

void mge_post_settings_modern(mge_post_settings* settings) {
    if (!settings) return;
    mge_post_settings_default(settings);
    settings->bloom = true;
    settings->tonemap = MGE_TONEMAP_ACES;
    settings->antialiasing = MGE_AA_FXAA;
    settings->vignette = 0.25f;
    settings->saturation = 1.05f;
    settings->contrast = 1.05f;
}

mge_result mge_renderer_set_post(mge_app* app, const mge_post_settings* settings) {
    if (!app) return MGE_ERROR_INVALID_ARGUMENT;
    mge_post_settings s;
    mge_post_settings_default(&s);
    if (!readStruct(settings, s, "mge_post_settings")) return MGE_ERROR_INVALID_ARGUMENT;
    if (!app->gpu) return MGE_OK; // Headless: nothing to draw
    if (app->inRenderPass) {
        mge::c_impl::setLastError("mge_renderer_set_post: call it outside on_render's 3D draws");
        return MGE_ERROR;
    }
    if (!app->post) {
        auto post = std::make_unique<mge::PostProcess>(app->gpu->device(), app->gpu->swapchainFormat());
        if (!post->valid()) {
            mge::c_impl::setLastError("Post-processing pipelines failed to build");
            return MGE_ERROR_GPU;
        }
        app->post = std::move(post);
        // The 3D pass now renders into the HDR scene target: renderers in its format
        const SDL_GPUTextureFormat format = mge::c_impl::sceneFormat(*app);
        app->meshRenderer = std::make_unique<mge::MeshRenderer>(app->gpu->device(), format);
        app->skyRenderer =
            std::make_unique<mge::SkyRenderer>(app->gpu->device(), format, app->gpu->device().depthFormat());
        app->particleRenderer.reset();
    }
    app->post->setSettings(toPost(s));
    return MGE_OK;
}

/* --- Point and spot lights --- */

void mge_point_light_default(mge_point_light* light) {
    if (!light) return;
    const mge::PointLight d;
    store(d.color, light->color);
    light->intensity = d.intensity;
    light->range = d.range;
    light->enabled = d.enabled;
    light->cast_shadow = d.castsShadow;
}

void mge_spot_light_default(mge_spot_light* light) {
    if (!light) return;
    const mge::SpotLight d;
    store(d.color, light->color);
    light->intensity = d.intensity;
    light->range = d.range;
    light->inner_angle = d.innerAngle;
    light->outer_angle = d.outerAngle;
    light->enabled = d.enabled;
    light->cast_shadow = d.castsShadow;
}

mge_result mge_point_light_set(mge_app* app, mge_entity entity, const mge_point_light* light) {
    if (!app || !app->world || !light) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::Entity e = toEngineEntity(entity);
    if (!app->world->registry().valid(e)) return MGE_ERROR_INVALID_HANDLE;
    mge::PointLight l;
    l.color = vec3Of(light->color);
    l.intensity = light->intensity;
    l.range = light->range;
    l.enabled = light->enabled;
    l.castsShadow = light->cast_shadow;
    app->world->registry().add<mge::PointLight>(e, l);
    return MGE_OK;
}

mge_result mge_point_light_get(mge_app* app, mge_entity entity, mge_point_light* out_light) {
    if (!app || !app->world || !out_light) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::PointLight* l = app->world->registry().tryGet<mge::PointLight>(toEngineEntity(entity));
    if (!l) return MGE_ERROR_NOT_FOUND;
    store(l->color, out_light->color);
    out_light->intensity = l->intensity;
    out_light->range = l->range;
    out_light->enabled = l->enabled;
    out_light->cast_shadow = l->castsShadow;
    return MGE_OK;
}

bool mge_point_light_has(mge_app* app, mge_entity entity) {
    return app && app->world && app->world->registry().has<mge::PointLight>(toEngineEntity(entity));
}

void mge_point_light_remove(mge_app* app, mge_entity entity) {
    if (app && app->world) app->world->registry().remove<mge::PointLight>(toEngineEntity(entity));
}

mge_result mge_spot_light_set(mge_app* app, mge_entity entity, const mge_spot_light* light) {
    if (!app || !app->world || !light) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::Entity e = toEngineEntity(entity);
    if (!app->world->registry().valid(e)) return MGE_ERROR_INVALID_HANDLE;
    mge::SpotLight l;
    l.color = vec3Of(light->color);
    l.intensity = light->intensity;
    l.range = light->range;
    l.innerAngle = light->inner_angle;
    l.outerAngle = light->outer_angle;
    l.enabled = light->enabled;
    l.castsShadow = light->cast_shadow;
    app->world->registry().add<mge::SpotLight>(e, l);
    return MGE_OK;
}

mge_result mge_spot_light_get(mge_app* app, mge_entity entity, mge_spot_light* out_light) {
    if (!app || !app->world || !out_light) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::SpotLight* l = app->world->registry().tryGet<mge::SpotLight>(toEngineEntity(entity));
    if (!l) return MGE_ERROR_NOT_FOUND;
    store(l->color, out_light->color);
    out_light->intensity = l->intensity;
    out_light->range = l->range;
    out_light->inner_angle = l->innerAngle;
    out_light->outer_angle = l->outerAngle;
    out_light->enabled = l->enabled;
    out_light->cast_shadow = l->castsShadow;
    return MGE_OK;
}

bool mge_spot_light_has(mge_app* app, mge_entity entity) {
    return app && app->world && app->world->registry().has<mge::SpotLight>(toEngineEntity(entity));
}

void mge_spot_light_remove(mge_app* app, mge_entity entity) {
    if (app && app->world) app->world->registry().remove<mge::SpotLight>(toEngineEntity(entity));
}

/* --- Shadows --- */

void mge_shadow_settings_default(mge_shadow_settings* settings) {
    if (!settings) return;
    const mge::ShadowSettings d;
    std::memset(settings, 0, sizeof(*settings));
    settings->struct_size = sizeof(*settings);
    settings->enabled = true;
    settings->resolution = d.resolution;
    settings->cascade_count = d.cascadeCount;
    settings->max_distance = d.maxDistance;
    settings->depth_bias = d.depthBias;
    settings->normal_offset = d.normalOffset;
    settings->local_lights = d.localLights;
}

mge_result mge_renderer_set_shadows(mge_app* app, const mge_shadow_settings* settings) {
    if (!app) return MGE_ERROR_INVALID_ARGUMENT;
    mge_shadow_settings s;
    mge_shadow_settings_default(&s);
    if (!settings)
        s.enabled = false; // NULL turns shadows off
    else if (!readStruct(settings, s, "mge_shadow_settings"))
        return MGE_ERROR_INVALID_ARGUMENT;
    mge::ShadowSettings& out = app->shadowSettings;
    out.enabled = s.enabled;
    out.resolution = std::clamp<uint32_t>(s.resolution, 256u, 8192u);
    out.cascadeCount = std::clamp(s.cascade_count, 1, int(mge::kMaxShadowCascades));
    out.maxDistance = s.max_distance > 0.0f ? s.max_distance : 60.0f;
    out.depthBias = s.depth_bias;
    out.normalOffset = s.normal_offset;
    out.localLights = std::max(0, s.local_lights);
    if (app->shadowMap) app->shadowMap->setSettings(out);
    return MGE_OK;
}

/* --- Sky and day/night --- */

void mge_sky_set_enabled(mge_app* app, bool enabled) {
    if (app) app->skyEnabled = enabled;
}

float mge_sky_get_time_of_day(const mge_app* app) {
    return app ? app->dayNight.hour : 0.0f;
}

void mge_sky_set_day_length(mge_app* app, float seconds) {
    if (app) app->dayLengthSeconds = std::max(0.0f, seconds);
}

void mge_sky_set_auto_lighting(mge_app* app, bool enabled) {
    if (app) app->autoLighting = enabled;
}

void mge_renderer_get_lighting(const mge_app* app, mge_lighting* out_lighting) {
    if (!app || !out_lighting) return;
    const mge::Lighting l = mge::c_impl::frameLighting(*app);
    const float intensity = std::max({l.sunColor.r, l.sunColor.g, l.sunColor.b});
    store(l.sunDirection, out_lighting->sun_dir);
    store(intensity > 0.0f ? l.sunColor / intensity : l.sunColor, out_lighting->sun_color);
    out_lighting->sun_intensity = intensity;
    store(l.skyAmbient, out_lighting->sky_ambient);
    store(l.groundAmbient, out_lighting->ground_ambient);
    store(l.fogColor, out_lighting->fog_color);
    out_lighting->fog_density = l.fog && l.fogEnd > 0.0f ? 1.0f / l.fogEnd : 0.0f;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
