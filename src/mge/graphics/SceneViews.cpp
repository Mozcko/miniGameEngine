#include <mge/graphics/SceneViews.h>

#include <mge/graphics/PostProcess.h>
#include <mge/graphics/RenderTexture.h>
#include <mge/graphics/Sky.h>

#include <algorithm>
#include <cstddef>

namespace mge {

    namespace {
        void add(RenderStats& sum, const RenderStats& stats) {
            for (std::size_t i = 0; i < stats.drawCalls.size(); i++) {
                sum.drawCalls[i] += stats.drawCalls[i];
                sum.triangles[i] += stats.triangles[i];
            }
            sum.localLights += stats.localLights;
            sum.localLightUploads += stats.localLightUploads;
            sum.decals += stats.decals;
            sum.instances += stats.instances;
            sum.gpuObjects += stats.gpuObjects;
        }
    } // namespace

    namespace {
        bool covers(const ViewRect& rect) {
            return rect.x <= 0.0f && rect.y <= 0.0f && rect.x + rect.width >= 1.0f &&
                   rect.y + rect.height >= 1.0f;
        }
    } // namespace

    glm::uvec2 SceneView::size(const glm::uvec2& frame) const {
        return pixelRect(rect, texture ? glm::uvec2(texture->width(), texture->height()) : frame).size();
    }

    bool SceneViews::render(MeshRenderer& renderer, const SceneFrame& frame,
                            const std::vector<SceneView>& views,
                            const std::function<void(MeshRenderer&, const SceneView&)>& draw,
                            const std::function<void(ShadowPass&, const SceneView&)>& castShadows) {
        m_stats = {};
        if (!frame.cmd || !draw) return false;
        renderer.setLighting(frame.lighting);
        renderer.setLocalLights(frame.localLights);
        Views pass;
        for (std::size_t i = 0; i < views.size(); i++) {
            RenderTexture* texture = views[i].texture;
            if (!texture) continue;
            // One pass for all views in a row that share the texture
            pass.push_back(&views[i]);
            if (i + 1 < views.size() && views[i + 1].texture == texture) continue;
            if (renderPass(renderer, frame, pass, draw, castShadows))
                texture->finish(*frame.cmd, pass.front()->mirrored);
            pass.clear();
        }
        if (!frame.target) return !views.empty();
        for (const SceneView& view : views) {
            if (!view.texture) pass.push_back(&view);
        }
        const bool whole = pass.size() == 1 && covers(pass.front()->rect);
        CameraMatrices camera; // Moved a little by TAA. The shadows don't follow that
        if (frame.post && whole) {
            camera = frame.post->setCamera(pass.front()->camera);
            renderer.setMotion(frame.post->motion());
        }
        const bool drawn =
            renderPass(renderer, frame, pass, draw, castShadows, frame.post && whole ? &camera : nullptr);
        renderer.setMotion(nullptr);
        renderer.setShadows(nullptr);
        if (frame.post)
            frame.post->setDepth(whole && drawn ? renderer.depthTexture() : nullptr, camera.projection);
        return drawn;
    }

    bool SceneViews::renderPass(MeshRenderer& renderer, const SceneFrame& frame, const Views& views,
                                const std::function<void(MeshRenderer&, const SceneView&)>& draw,
                                const std::function<void(ShadowPass&, const SceneView&)>& castShadows,
                                const CameraMatrices* camera) {
        const bool anyShadows = shadows.enabled && castShadows;
        for (std::size_t i = 0; anyShadows && i < views.size(); i++) {
            const SceneView& view = *views[i];
            if (!view.shadows) continue;
            if (m_shadowMaps.size() <= i) m_shadowMaps.resize(i + 1);
            if (m_shadowMaps[i]) {
                m_shadowMaps[i]->setSettings(shadows);
            } else {
                m_shadowMaps[i] = std::make_unique<ShadowMap>(m_device, shadows);
            }
            if (!m_shadowMaps[i]->valid()) continue;
            m_shadowMaps[i]->setGpuScene(renderer.gpuScene());
            m_shadowMaps[i]->render(
                *frame.cmd, computeShadowCascades(view.camera, frame.lighting.sunDirection, shadows),
                [&](ShadowPass& pass) { castShadows(pass, view); }, frame.localLights, view.camera.position);
        }

        RenderTexture* texture = views.empty() ? nullptr : views.front()->texture;
        const glm::uvec2 size =
            texture ? glm::uvec2(texture->width(), texture->height()) : glm::uvec2(frame.width, frame.height);
        const bool begun =
            texture ? renderer.begin(*frame.cmd, *texture, frame.clearColor)
                    : renderer.begin(*frame.cmd, frame.target, frame.width, frame.height, frame.clearColor);
        if (!begun) return false;
        for (std::size_t i = 0; i < views.size(); i++) {
            SceneView view = *views[i];
            if (camera) view.camera = *camera;
            renderer.setViewport(pixelRect(view.rect, size));
            renderer.setCamera(view.camera.viewProjection, view.camera.position);
            const bool shadowed =
                anyShadows && view.shadows && i < m_shadowMaps.size() && m_shadowMaps[i]->valid();
            renderer.setShadows(shadowed ? m_shadowMaps[i].get() : nullptr);
            if (view.sky && frame.skyRenderer && frame.sky)
                frame.skyRenderer->draw(renderer, glm::inverse(view.camera.viewProjection),
                                        view.camera.position, *frame.sky);
            draw(renderer, view);
        }
        renderer.end();
        add(m_stats, renderer.stats());
        return true;
    }

} // namespace mge
