// Views for Python (#528): split screen, minimaps and mirrors, and the end of a frame's 3D side that draws
// the recorded scene from each of them, mirroring the C API's Views.cpp.
#include "App.h"
#include "RenderSetup.h"

#include <mge/core/View.h>

#include <algorithm>
#include <map>
#include <utility>

namespace mge::python {

    namespace nb = nanobind;

    mge::SceneView PyView::scene() const {
        mge::SceneView out;
        out.camera = mge::viewCamera(view, projection);
        out.texture = target ? target->rendered() : nullptr;
        out.rect = {rect.x, rect.y, rect.z, rect.w};
        out.mirrored = mirrored;
        out.sky = sky;
        out.shadows = shadows;
        out.layers = layers;
        return out;
    }

    namespace {
        glm::uvec2 windowSize(PyApplication& app) {
            const mge::GpuFrame* frame = app.gpu() ? app.gpu()->frame() : nullptr;
            return frame ? glm::uvec2(frame->width, frame->height) : app.viewport();
        }

        PyApplication& python(mge::Application& app) {
            return static_cast<PyApplication&>(app);
        }
    } // namespace

    void PyScenePass::addView(const PyView& view) {
        if (view.target && !view.target->rendered() && m_app->gpu())
            throw nb::value_error("Renderer.add_view: the target isn't from Texture2D.create_render");
        if (m_app->gpu() && m_app->gpu()->frame()) m_views.push_back(view);
    }

    void PyScenePass::drawViews() {
        const mge::GpuFrame& frame = *m_app->gpu()->frame();
        std::vector<mge::SceneView> views;
        for (const PyView& view : m_views)
            if (!view.target || view.target->rendered()) views.push_back(view.scene());
        if (std::all_of(views.begin(), views.end(), [](const mge::SceneView& v) { return v.texture; })) {
            mge::SceneView window;
            window.camera = mge::viewCamera(m_view, m_projection);
            window.shadows = m_customCamera;
            views.push_back(window);
        }

        const mge::SkySettings sky = m_dayNight.sky();
        mge::SceneFrame scene;
        scene.cmd = frame.cmd;
        scene.target = frame.swapchain;
        scene.width = frame.width;
        scene.height = frame.height;
        if (m_post) {
            scene.target = m_post->beginScene(frame.width, frame.height);
            scene.width = m_post->sceneWidth();
            scene.height = m_post->sceneHeight();
            scene.post = m_post.get();
        }
        scene.lighting = frameLighting();
        scene.clearColor = glm::vec4(skyEnabled ? sky.zenithColor : scene.lighting.fogColor, 1.0f);
        mge::gatherLocalLights(m_app->world().registry(), scene.localLights);
        scene.skyRenderer = m_skyRenderer.get();
        scene.sky = skyEnabled ? &sky : nullptr;
        mge::RenderQueue models;
        const bool anyModel = m_app->models().any();
        if (anyModel) m_app->models().enqueue(models);

        if (!m_gpuDriven) {
            m_gpuScene.reset();
        } else if (!m_gpuScene) {
            m_gpuScene = std::make_unique<mge::GpuScene>(m_app->gpu()->device());
        }
        m_meshRenderer->setGpuScene(m_gpuScene.get());
        if (m_decals) m_decals->update(m_app->world().registry());
        m_meshRenderer->setDecals(m_decals.get());
        for (const TerrainItem& item : m_terrains) item.terrain->update(&m_app->jobs());
        // All draws that a view shows, for the GPU to choose: one queue for views with the same layers
        std::map<std::uint32_t, mge::RenderQueue> queues;
        const auto queueOf = [&](std::uint32_t layers) -> mge::RenderQueue& {
            const auto [found, inserted] = queues.try_emplace(layers);
            if (!inserted) return found->second;
            for (const DrawItem& item : m_draws) {
                if (!(item.layers & layers) || !item.mesh->isAlive()) continue;
                const bool textured = item.texture && item.texture->isAlive();
                found->second.add(
                    {&item.mesh->gpuMesh(), item.model, textured ? &item.texture->texture() : item.tint});
            }
            if ((layers & 1u) && anyModel) m_app->models().enqueue(found->second);
            return found->second;
        };

        if (!m_sceneViews) m_sceneViews = std::make_unique<mge::SceneViews>(m_app->gpu()->device());
        m_sceneViews->shadows = m_shadowSettings;
        m_app->particles().simulate(*frame.cmd, m_meshRenderer->sceneDepth(), sceneFormat());
        const auto drawWaters = [&](mge::MeshRenderer& renderer, const mge::SceneView& view) {
            for (const WaterItem& w : m_waters)
                if ((w.layers & view.layers) && w.mesh->isAlive())
                    renderer.drawWater(w.mesh->gpuMesh(), w.model, w.water, w.time);
        };
        const auto drawParticles = [&](mge::MeshRenderer& renderer, const mge::SceneView& view) {
            if ((view.layers & 1u) && m_app->particles().any())
                m_app->particles().draw(renderer, view.camera, sceneFormat());
        };
        const auto draw = [&](mge::MeshRenderer& renderer, const mge::SceneView& view) {
            for (const TerrainItem& item : m_terrains)
                if (item.layers & view.layers) renderer.draw(*item.terrain);
            if (m_gpuScene) {
                mge::RenderQueue& queue = queueOf(view.layers);
                queue.sort(view.camera.position, -glm::vec3(glm::inverse(view.camera.view)[2]));
                renderer.submit(queue);
                if ((view.layers & 1u) && anyModel) m_app->models().drawSkinned(renderer);
                drawWaters(renderer, view);
                drawParticles(renderer, view);
                return;
            }
            for (const DrawItem& item : m_draws) {
                // Not the ones destroyed after the draw call
                if (!(item.layers & view.layers) || !item.mesh->isAlive()) continue;
                const bool textured = item.texture && item.texture->isAlive();
                renderer.draw(item.mesh->gpuMesh(), item.model,
                              textured ? &item.texture->texture() : item.tint);
            }
            if ((view.layers & 1u) && anyModel) {
                models.sort(view.camera.position, -glm::vec3(glm::inverse(view.camera.view)[2]));
                renderer.submit(models);
                m_app->models().drawSkinned(renderer);
            }
            drawWaters(renderer, view); // Over everything opaque, and blended particles over it
            drawParticles(renderer, view);
        };
        const auto castShadows = [&](mge::ShadowPass& pass, const mge::SceneView& view) {
            for (const TerrainItem& item : m_terrains)
                if (item.layers & view.layers) pass.draw(*item.terrain, view.camera.position);
            if (m_gpuScene) {
                pass.submit(queueOf(view.layers));
            } else {
                for (const DrawItem& item : m_draws)
                    if ((item.layers & view.layers) && item.mesh->isAlive())
                        pass.draw(item.mesh->gpuMesh(), item.model);
                if (view.layers & 1u) pass.submit(models);
            }
            if (!(view.layers & 1u)) return;
            m_app->models().castSkinned(pass);
        };
        m_meshRenderer->setVolumetricFog(m_volumetricFog, m_app->time().elapsed());
        updateReflections(scene, draw, castShadows);
        const bool drawn = m_sceneViews->render(*m_meshRenderer, scene, views, draw, castShadows);
        if (!drawn || !m_post) return;
        m_post->apply(*frame.cmd, frame.swapchain, static_cast<float>(m_app->time().elapsed()));
    }

    void PyScenePass::endFrame() {
        // Nothing drawn: the pass only opens when post-processing or a view needs a scene
        if (m_app->gpu() && m_app->gpu()->frame() && m_meshRenderer &&
            (!m_draws.empty() || !m_terrains.empty() || !m_waters.empty() || !m_views.empty() || m_post ||
             m_app->models().any() || m_app->particles().any()))
            drawViews();
        m_draws.clear();
        m_terrains.clear();
        m_waters.clear();
        m_views.clear();
        drawLayers = 1;
    }

    // --- Bindings ---

    void addViewMethods(nb::class_<PyRenderer>& cls) {
        const auto scene = [](PyRenderer& r) -> PyScenePass& { return r.app().scene(); };
        cls.def(
               "add_view", [scene](PyRenderer& r, const PyView& view) { scene(r).addView(view); },
               nb::arg("view"),
               "In on_render, for this frame: what is drawn in it is drawn once for each view. Without any "
               "for the window, the camera of set_camera fills it as always. Views with a target are drawn "
               "first, in their order.")
            .def_prop_rw(
                "draw_layers", [scene](PyRenderer& r) { return scene(r).drawLayers; },
                [scene](PyRenderer& r, std::uint32_t layers) { scene(r).drawLayers = layers; },
                "Bits of the next draw_mesh calls of this frame, for View.layers: 1 at the start of each "
                "frame, like models and particles, which are always in 1.");
    }

    void initViews(nb::module_& m) {
        nb::class_<PyView>(m, "View",
                           "A camera of a frame, for Renderer.add_view: split screen, minimaps, mirrors.")
            .def(
                "__init__",
                [](PyView* self, std::shared_ptr<PyTexture2D> target, const glm::vec4& rect,
                   const glm::mat4& view, const glm::mat4& proj, std::uint32_t layers, bool sky,
                   bool shadows) {
                    new (self) PyView{std::move(target), rect, view, proj, layers, false, sky, shadows};
                },
                nb::arg("target").none() = nb::none(), nb::arg("rect") = PyView{}.rect,
                nb::arg("view") = glm::mat4(1.0f), nb::arg("proj") = glm::mat4(1.0f),
                nb::arg("layers") = PyView{}.layers, nb::arg("sky") = true, nb::arg("shadows") = true)
            .def_rw("target", &PyView::target, nb::arg("target").none(),
                    "From Texture2D.create_render; None = the window.")
            .def_rw("rect", &PyView::rect, "x, y, width, height, as fractions from the top left.")
            .def_rw("view", &PyView::view)
            .def_rw("proj", &PyView::projection)
            .def_rw("layers", &PyView::layers,
                    "Shows the draws that have one of these bits (Renderer.draw_layers).")
            .def_rw("mirrored", &PyView::mirrored, "Left and right swapped: set_mirror sets it.")
            .def_rw("sky", &PyView::sky)
            .def_rw("shadows", &PyView::shadows)
            .def(
                "set_split",
                [](PyView& v, int count, int index, bool rows) {
                    const mge::ViewRect rect = mge::splitScreen(
                        count, index, rows ? mge::SplitLayout::Rows : mge::SplitLayout::Columns);
                    v.rect = {rect.x, rect.y, rect.width, rect.height};
                },
                nb::arg("count"), nb::arg("index"), nb::arg("rows") = false,
                "The part of player index (from 0) of count: columns or, with rows, one above the other; "
                "from three on a grid.")
            .def(
                "size",
                [](const PyView& v, mge::Application& app) {
                    const glm::uvec2 size = v.scene().size(windowSize(python(app)));
                    return std::pair(size.x, size.y);
                },
                nb::arg("app"), "In pixels, for the aspect of the projection.")
            .def(
                "set_entity",
                [](PyView& v, mge::Application& app, PyEntity entity) {
                    mge::Registry& registry = app.world().registry();
                    const mge::Entity camera = entity.toEngine();
                    const std::optional<mge::CameraMatrices> found =
                        registry.valid(camera)
                            ? mge::viewCamera(registry, camera, v.scene().size(windowSize(python(app))))
                            : std::nullopt;
                    if (!found) throw nb::key_error("View.set_entity: no Camera and Transform");
                    v.view = found->view;
                    v.projection = found->projection;
                },
                nb::arg("app"), nb::arg("entity"),
                "The Camera of an entity, with the aspect of the view: set target and rect before.")
            .def(
                "set_mirror",
                [](PyView& v, const glm::vec3& eye, const glm::vec3& center, const glm::vec3& right,
                   const glm::vec3& up, float farPlane) {
                    const std::optional<mge::CameraMatrices> camera =
                        mge::mirrorCamera(eye, {center, right, up}, farPlane);
                    if (!camera) return false;
                    v.view = camera->view;
                    v.projection = camera->projection;
                    v.mirrored = true;
                    return true;
                },
                nb::arg("eye"), nb::arg("center"), nb::arg("right"), nb::arg("up"), nb::arg("far") = 100.0f,
                "What the eye sees in a flat mirror, given by its center and by half its width and half its "
                "height as vectors (right x up points to the front). Draw the texture on a flat box of that "
                "size: the faces of Mesh.create_cube show a texture upright. False, and nothing changed, if "
                "the eye is behind it.");
    }

} // namespace mge::python
