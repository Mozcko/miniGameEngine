// NOLINTBEGIN(readability-identifier-naming)
// C API views (#528): the end of a frame's 3D side, where the recorded scene is drawn from every camera: the
// one of mge_renderer_set_camera, or those of mge_renderer_add_view.
#include <mge/c/mge_c_internal.h>

#include <mge/core/View.h>
#include <mge/graphics/GpuModel.h>
#include <mge/graphics/RenderQueue.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>

namespace {

    glm::vec3 vec3Of(const float v[3]) {
        return glm::vec3(v[0], v[1], v[2]);
    }

    // The struct of the caller over the defaults: older, smaller ones keep those of the fields they lack
    bool readView(const mge_view* in, mge_view& out) {
        mge_view_default(&out);
        if (!in || in->struct_size < sizeof(size_t)) {
            mge::c_impl::setLastError("Invalid mge_view: call mge_view_default first");
            return false;
        }
        std::memcpy(&out, in, std::min(in->struct_size, sizeof(out)));
        out.struct_size = sizeof(out);
        return true;
    }

    glm::uvec2 windowSize(const mge_app& app) {
        const mge::GpuFrame* frame = app.gpu ? app.gpu->frame() : nullptr;
        return frame ? glm::uvec2(frame->width, frame->height) : app.app->viewport();
    }

    mge::SceneView sceneView(const mge_view& view) {
        mge::SceneView out;
        out.camera = mge::viewCamera(glm::make_mat4(view.view), glm::make_mat4(view.proj));
        out.texture = view.target && view.target->alive ? view.target->rendered.get() : nullptr;
        out.rect = {view.rect[0], view.rect[1], view.rect[2], view.rect[3]};
        out.mirrored = view.mirrored;
        out.sky = view.sky;
        out.shadows = view.shadows;
        out.layers = view.layers;
        return out;
    }

} // namespace

namespace mge::c_impl {

    void drawScene(mge_app& app) {
        const GpuFrame* frame = app.gpu ? app.gpu->frame() : nullptr;
        const bool anyDraw = !app.drawList.empty() || !app.terrains.empty() || !app.waters.empty() ||
                             !app.views.empty() || app.post;
        if (frame && app.meshRenderer && (anyDraw || anyModels(app) || anyEffects(app))) {
            std::vector<SceneView> views;
            for (const mge_view& view : app.views) views.push_back(sceneView(view));
            if (std::all_of(views.begin(), views.end(), [](const SceneView& v) { return v.texture; })) {
                SceneView window;
                window.camera = viewCamera(app.viewMatrix, app.projMatrix);
                window.shadows = app.customCamera;
                views.push_back(window);
            }

            const SkySettings sky = app.dayNight.sky();
            SceneFrame scene;
            scene.cmd = frame->cmd;
            scene.target = frame->swapchain;
            scene.width = frame->width;
            scene.height = frame->height;
            if (app.post) {
                scene.target = app.post->beginScene(frame->width, frame->height);
                scene.width = app.post->sceneWidth();
                scene.height = app.post->sceneHeight();
                scene.post = app.post.get();
            }
            scene.lighting = frameLighting(app);
            scene.clearColor = glm::vec4(app.skyEnabled ? sky.zenithColor : scene.lighting.fogColor, 1.0f);
            gatherLocalLights(app.world->registry(), scene.localLights);
            scene.skyRenderer = app.skyRenderer.get();
            scene.sky = app.skyEnabled ? &sky : nullptr;
            RenderQueue models;
            enqueueModels(app, models);
            if (!app.gpuDriven) {
                app.gpuScene.reset();
            } else if (!app.gpuScene) {
                app.gpuScene = std::make_unique<GpuScene>(app.gpu->device());
            }
            app.meshRenderer->setGpuScene(app.gpuScene.get());
            if (app.decals) app.decals->update(app.world->registry());
            app.meshRenderer->setDecals(app.decals.get());
            for (const mge_app::TerrainDraw& t : app.terrains) t.terrain->update(&app.app->jobs());
            // All draws that a view shows, for the GPU to choose: one queue for views with the same layers
            std::map<std::uint32_t, RenderQueue> queues;
            const auto queueOf = [&](std::uint32_t layers) -> RenderQueue& {
                const auto [found, inserted] = queues.try_emplace(layers);
                if (!inserted) return found->second;
                for (const mge_app::DrawItem& item : app.drawList) {
                    if (!(item.layers & layers) || !item.mesh || !item.mesh->alive) continue;
                    const Texture2D* texture =
                        item.texture && item.texture->alive ? &item.texture->gpu() : item.tint;
                    found->second.add({&item.mesh->gpu(), item.model, texture});
                }
                if (layers & 1u) enqueueModels(app, found->second);
                return found->second;
            };

            if (!app.sceneViews) app.sceneViews = std::make_unique<SceneViews>(app.gpu->device());
            app.sceneViews->shadows = app.shadowSettings;
            simulateEffects(app, *frame->cmd);
            const auto drawWaters = [&](MeshRenderer& renderer, const SceneView& view) {
                for (const mge_app::WaterDraw& w : app.waters)
                    if ((w.layers & view.layers) && w.mesh->alive)
                        renderer.drawWater(w.mesh->gpu(), w.model, w.water, w.time);
            };
            const auto draw = [&](MeshRenderer& renderer, const SceneView& view) {
                for (const mge_app::TerrainDraw& t : app.terrains)
                    if (t.layers & view.layers) renderer.draw(*t.terrain);
                if (app.gpuScene) {
                    RenderQueue& queue = queueOf(view.layers);
                    queue.sort(view.camera.position, -glm::vec3(glm::inverse(view.camera.view)[2]));
                    renderer.submit(queue);
                    if ((view.layers & 1u) && app.palette)
                        drawSkinnedModels(app.world->registry(), renderer, *app.palette);
                    drawWaters(renderer, view);
                    if (view.layers & 1u) drawEffects(app, renderer, view.camera);
                    return;
                }
                for (const mge_app::DrawItem& item : app.drawList) {
                    if (!(item.layers & view.layers) || !item.mesh || !item.mesh->alive) continue;
                    const Texture2D* texture =
                        item.texture && item.texture->alive ? &item.texture->gpu() : item.tint;
                    renderer.draw(item.mesh->gpu(), item.model, texture);
                }
                // Opaque ones, water over them, then blended particles
                if (view.layers & 1u) drawModels(app, renderer, models, view.camera);
                drawWaters(renderer, view);
                if (view.layers & 1u) drawEffects(app, renderer, view.camera);
            };
            const auto castShadows = [&](ShadowPass& pass, const SceneView& view) {
                for (const mge_app::TerrainDraw& t : app.terrains)
                    if (t.layers & view.layers) pass.draw(*t.terrain, view.camera.position);
                if (app.gpuScene) {
                    pass.submit(queueOf(view.layers));
                } else {
                    for (const mge_app::DrawItem& item : app.drawList)
                        if ((item.layers & view.layers) && item.mesh && item.mesh->alive)
                            pass.draw(item.mesh->gpu(), item.model);
                    if (view.layers & 1u) pass.submit(models);
                }
                if (!(view.layers & 1u)) return;
                if (app.palette) drawSkinnedModels(app.world->registry(), pass, *app.palette);
            };
            app.meshRenderer->setVolumetricFog(app.volumetricFog, app.app->time().elapsed());
            updateReflections(app, scene, draw, castShadows);
            const bool drawn = app.sceneViews->render(*app.meshRenderer, scene, views, draw, castShadows);
            if (drawn && app.post)
                app.post->apply(*frame->cmd, frame->swapchain, static_cast<float>(app.app->time().elapsed()));
        }
        app.drawList.clear();
        app.terrains.clear();
        app.waters.clear();
        app.views.clear();
        app.drawLayers = 1;
    }

} // namespace mge::c_impl

extern "C" {

mge_texture* mge_render_texture_create(mge_app* app, int width, int height, bool mipmaps) {
    if (!app || width <= 0 || height <= 0) {
        mge::c_impl::setLastError("mge_render_texture_create: invalid argument");
        return nullptr;
    }
    if (!app->gpu) {
        mge::c_impl::setLastError("mge_render_texture_create: no GPU (headless app)");
        return nullptr;
    }
    auto rendered = std::make_unique<mge::RenderTexture>(app->gpu->device(), static_cast<uint32_t>(width),
                                                         static_cast<uint32_t>(height), mipmaps);
    if (!*rendered) {
        mge::c_impl::setLastError("mge_render_texture_create: the GPU can't create it");
        return nullptr;
    }
    auto* tex = new mge_texture();
    tex->app = app;
    tex->rendered = std::move(rendered);
    tex->alive = true;
    tex->trackerId = app->gpu->device().tracker().registerResource("RenderTexture", [tex]() {
        tex->rendered.reset();
        tex->alive = false;
        tex->app = nullptr;
    });
    return tex;
}

void mge_view_default(mge_view* view) {
    if (!view) return;
    std::memset(view, 0, sizeof(*view));
    view->struct_size = sizeof(*view);
    view->rect[2] = view->rect[3] = 1.0f;
    for (int i = 0; i < 16; i += 5) view->view[i] = view->proj[i] = 1.0f;
    view->layers = std::numeric_limits<uint32_t>::max();
    view->sky = true;
    view->shadows = true;
}

void mge_view_set_split(mge_view* view, int count, int index, bool rows) {
    if (!view) return;
    const mge::ViewRect rect =
        mge::splitScreen(count, index, rows ? mge::SplitLayout::Rows : mge::SplitLayout::Columns);
    view->rect[0] = rect.x;
    view->rect[1] = rect.y;
    view->rect[2] = rect.width;
    view->rect[3] = rect.height;
}

void mge_view_size(const mge_app* app, const mge_view* view, int32_t* out_width, int32_t* out_height) {
    glm::uvec2 size(0);
    mge_view v;
    if (app && readView(view, v)) size = sceneView(v).size(windowSize(*app));
    if (out_width) *out_width = static_cast<int32_t>(size.x);
    if (out_height) *out_height = static_cast<int32_t>(size.y);
}

mge_result mge_view_set_entity(mge_app* app, mge_view* view, mge_entity camera) {
    mge_view v;
    if (!app || !app->world || !readView(view, v)) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::Entity entity = mge::c_impl::toEngineEntity(camera);
    mge::Registry& registry = app->world->registry();
    const std::optional<mge::CameraMatrices> found =
        registry.valid(entity) ? mge::viewCamera(registry, entity, sceneView(v).size(windowSize(*app)))
                               : std::nullopt;
    if (!found) {
        mge::c_impl::setLastError("mge_view_set_entity: the entity has no camera and transform");
        return MGE_ERROR_NOT_FOUND;
    }
    std::memcpy(view->view, glm::value_ptr(found->view), sizeof(view->view));
    std::memcpy(view->proj, glm::value_ptr(found->projection), sizeof(view->proj));
    return MGE_OK;
}

bool mge_view_set_mirror(mge_view* view, const float eye[3], const float center[3], const float right[3],
                         const float up[3], float far_plane) {
    if (!view || !eye || !center || !right || !up) return false;
    const std::optional<mge::CameraMatrices> camera =
        mge::mirrorCamera(vec3Of(eye), {vec3Of(center), vec3Of(right), vec3Of(up)}, far_plane);
    if (!camera) return false;
    std::memcpy(view->view, glm::value_ptr(camera->view), sizeof(view->view));
    std::memcpy(view->proj, glm::value_ptr(camera->projection), sizeof(view->proj));
    view->mirrored = true;
    return true;
}

mge_result mge_renderer_add_view(mge_app* app, const mge_view* view) {
    mge_view v;
    if (!app || !readView(view, v)) return MGE_ERROR_INVALID_ARGUMENT;
    if (v.target && !v.target->rendered && app->gpu) {
        mge::c_impl::setLastError("mge_renderer_add_view: the target isn't from mge_render_texture_create");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    if (app->gpu && app->gpu->frame()) app->views.push_back(v);
    return MGE_OK;
}

void mge_renderer_set_draw_layers(mge_app* app, uint32_t layers) {
    if (app) app->drawLayers = layers;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
