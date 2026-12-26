#pragma once

#include <mge/core/View.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/ShadowMap.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace mge {

    class PostProcess;
    class RenderTexture;
    class SkyRenderer;
    struct SkySettings;

    // One camera of a frame, and where its image goes (#528)
    struct SceneView {
        CameraMatrices camera;            // viewCamera, mirrorCamera… for size()
        RenderTexture* texture = nullptr; // Null: the image that the frame draws, usually the window's
        ViewRect rect;                    // The part of it
        bool mirrored = false;            // For a mirrorCamera
        bool sky = true;
        bool shadows = true;
        std::uint32_t layers = 0xffffffffu; // Up to the game: what this view shows

        // In pixels, if the frame draws an image of that size
        glm::uvec2 size(const glm::uvec2& frame) const;
    };

    // What the views of a frame have in common
    struct SceneFrame {
        CommandBuffer* cmd = nullptr;
        // For the views without a texture: the swapchain, or PostProcess::beginScene. Null: only the others
        SDL_GPUTexture* target = nullptr;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        glm::vec4 clearColor{0.0f, 0.0f, 0.0f, 1.0f};
        Lighting lighting;
        std::vector<LocalLight> localLights;
        SkyRenderer* skyRenderer = nullptr; // Without both of them, no sky
        const SkySettings* sky = nullptr;
        // If the target is from its beginScene(): gets the depth and, for TAA and motion blur (#523), the
        // camera and the motions of the view that covers the target. Without one (split screen), nothing that
        // needs these is applied.
        PostProcess* post = nullptr;
    };

    // Draws the same scene from several cameras (#528): split screen, minimaps, mirrors, security cameras.
    // The game says how to draw the scene once, and it is called for each view:
    //
    //     std::vector<SceneView> views = {{…}, {…}};
    //     m_views.render(m_renderer, frame, views,
    //         [&](MeshRenderer& renderer, const SceneView& view) { … renderer.draw(…); },
    //         [&](ShadowPass& pass, const SceneView& view) { … pass.draw(…); });
    //
    // First those with a texture, in their order, which the later ones can already use; then the others,
    // together in one pass over the frame's target, each in its part. That pass is there also without views.
    // The shadows are drawn with the renderer's GpuScene, too.
    class SceneViews {
    public:
        explicit SceneViews(GpuDevice& device) : m_device(device) {}

        // Off by default. Views that are drawn together need a shadow map each: with four players and 2048²
        // that is about 330 MB, so take a smaller resolution then.
        ShadowSettings shadows;

        // Models, instances and joints are uploaded before. No castShadows: no shadows. False = nothing drawn
        bool render(MeshRenderer& renderer, const SceneFrame& frame, const std::vector<SceneView>& views,
                    const std::function<void(MeshRenderer&, const SceneView&)>& draw,
                    const std::function<void(ShadowPass&, const SceneView&)>& castShadows = {});

        // Of all views of the last render(), without the shadows
        const RenderStats& stats() const { return m_stats; }

    private:
        using Views = std::vector<const SceneView*>;
        // The views of one pass. camera: to draw with instead of their own
        bool renderPass(MeshRenderer& renderer, const SceneFrame& frame, const Views& views,
                        const std::function<void(MeshRenderer&, const SceneView&)>& draw,
                        const std::function<void(ShadowPass&, const SceneView&)>& castShadows,
                        const CameraMatrices* camera = nullptr);

        GpuDevice& m_device;
        std::vector<std::unique_ptr<ShadowMap>> m_shadowMaps; // One for each view of a pass
        RenderStats m_stats;
    };

} // namespace mge
