#pragma once

#include "Common.h"
#include "Render.h"
#include "Terrain.h"

#include <mge/core/LocalLights.h>
#include <mge/graphics/DecalSet.h>
#include <mge/graphics/PostProcess.h>
#include <mge/graphics/ReflectionProbes.h>
#include <mge/graphics/RenderQueue.h>
#include <mge/graphics/SceneViews.h>
#include <mge/graphics/Water.h>

#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mge::python {

    class PyApplication;

    // mge::DecalMaterial with Python's textures (#524)
    struct PyDecalMaterial {
        std::shared_ptr<PyTexture2D> albedo;
        std::shared_ptr<PyTexture2D> normal;
        std::shared_ptr<PyTexture2D> metallicRoughness;
        mge::DecalMaterial values; // Without textures
    };

    // A camera of the frame (#528, mge_view of the C API)
    struct PyView {
        std::shared_ptr<PyTexture2D> target; // Null: the window
        glm::vec4 rect{0.0f, 0.0f, 1.0f, 1.0f};
        glm::mat4 view{1.0f};
        glm::mat4 projection{1.0f};
        std::uint32_t layers = 0xffffffffu;
        bool mirrored = false;
        bool sky = true;
        bool shadows = true;

        mge::SceneView scene() const;
    };

    // The 3D side of an app's frame (#383, the C API's RenderSetup.cpp and Views.cpp): draws are recorded
    // while on_render runs, then endFrame() gathers the lights and draws them from every view (shadows, sky,
    // draws), and runs post-processing. Also uploads the textures decoded on workers.
    class PyScenePass {
    public:
        struct AssetProgress {
            std::uint32_t requested = 0; // Asynchronous loads since the last reset
            std::uint32_t completed = 0; // Ready or failed
            std::uint32_t failed = 0;
            float fraction() const { return requested == 0 ? 1.0f : float(completed) / float(requested); }
        };

        explicit PyScenePass(PyApplication* app) : m_app(app) {}

        void init();     // Once the GPU is up
        void shutdown(); // Before the device goes away
        void update(float dt);
        void endFrame();

        void draw(std::shared_ptr<PyMesh> mesh, const glm::mat4& model, std::shared_ptr<PyTexture2D> texture,
                  const glm::vec4& tint);
        void drawTerrain(PyTerrain& terrain);
        void drawWater(std::shared_ptr<PyMesh> mesh, const glm::mat4& model, const mge::WaterMaterial& water,
                       double time);
        void addView(const PyView& view); // For this frame
        std::uint32_t drawLayers = 1;     // Of the next draws of this frame

        void setView(const glm::mat4& view);
        void setProjection(const glm::mat4& projection);
        const glm::mat4& projection() const { return m_projection; }
        const glm::mat4& view() const { return m_view; }

        void setLighting(const mge::Lighting& lighting) { m_lighting = lighting; }
        // The lighting of this frame: the game's, or the day/night cycle's with auto lighting
        mge::Lighting frameLighting() const;
        mge::DayNight& dayNight() { return m_dayNight; }

        void setPost(const std::optional<mge::PostSettings>& settings);
        void resetHistory() {
            if (m_post) m_post->resetHistory();
        }
        void setDecalMaterial(const std::string& name, const PyDecalMaterial& material);
        void setVolumetricFog(const std::optional<mge::VolumetricFogSettings>& settings) {
            m_volumetricFog = settings.value_or(mge::VolumetricFogSettings{});
        }
        void setScreenReflections(const std::optional<mge::ScreenReflectionSettings>& settings) {
            m_screenReflections = settings.value_or(mge::ScreenReflectionSettings{});
        }
        void refreshProbes() {
            if (m_probes) m_probes->invalidate();
        }
        void setGpuDriven(bool enabled) { m_gpuDriven = enabled; }
        void setShadows(const std::optional<mge::ShadowSettings>& settings);

        std::shared_ptr<PyTexture2D> loadAsync(const std::string& path);
        const AssetProgress& progress() const { return m_progress; }
        void resetProgress();
        void finishLoads();

        bool skyEnabled = true;
        bool autoLighting = false;
        float dayLengthSeconds = 0.0f; // 0 = the time of day only changes when the game sets it

    private:
        struct DrawItem {
            std::shared_ptr<PyMesh> mesh;
            glm::mat4 model{1.0f};
            std::shared_ptr<PyTexture2D> texture;
            const mge::Texture2D* tint = nullptr;
            std::uint32_t layers = 1;
        };
        struct TerrainItem {
            std::shared_ptr<mge::Terrain> terrain;
            std::uint32_t layers = 1;
        };
        struct WaterItem {
            std::shared_ptr<PyMesh> mesh;
            glm::mat4 model{1.0f};
            mge::WaterMaterial water;
            double time = 0.0;
            std::uint32_t layers = 1;
        };
        struct PendingTexture {
            std::weak_ptr<PyTexture2D> texture; // Expired: dropped while loading
            std::future<std::optional<mge::DecodedImage>> image;
        };

        // Of the 3D pass: with post-processing the scene renders into its HDR target
        SDL_GPUTextureFormat sceneFormat() const;
        void createRenderers();
        void drawViews();
        void
        updateReflections(const mge::SceneFrame& scene,
                          const std::function<void(mge::MeshRenderer&, const mge::SceneView&)>& draw,
                          const std::function<void(mge::ShadowPass&, const mge::SceneView&)>& castShadows);
        const mge::Texture2D* tintTexture(const glm::vec4& color);
        void pumpTextures(bool wait);

        PyApplication* m_app = nullptr;
        std::unique_ptr<mge::MeshRenderer> m_meshRenderer;
        std::unique_ptr<mge::SkyRenderer> m_skyRenderer;
        std::unique_ptr<mge::PostProcess> m_post; // Created by the first setPost
        std::unique_ptr<mge::SceneViews> m_sceneViews;
        bool m_gpuDriven = false;
        std::unique_ptr<mge::GpuScene> m_gpuScene;       // Made when the first frame needs it (#521)
        std::unique_ptr<mge::DecalSet> m_decals;         // Created by the first setDecalMaterial
        std::unique_ptr<mge::ReflectionProbes> m_probes; // Made when there is a component (#526)
        mge::ScreenReflectionSettings m_screenReflections;
        mge::VolumetricFogSettings m_volumetricFog;
        mge::ShadowSettings m_shadowSettings;
        std::vector<DrawItem> m_draws;
        std::vector<TerrainItem> m_terrains;
        std::vector<WaterItem> m_waters;
        std::vector<PyView> m_views;                               // Of this frame
        std::unordered_map<std::uint32_t, mge::Texture2D> m_tints; // 1×1 textures by RGB

        mge::DayNight m_dayNight;
        mge::Lighting m_lighting{};
        glm::mat4 m_view{1.0f};
        glm::mat4 m_projection{1.0f};
        bool m_customCamera = false;

        std::vector<PendingTexture> m_pending;
        AssetProgress m_progress;
    };

    // View and its Renderer methods (Views.cpp)
    void addViewMethods(nanobind::class_<PyRenderer>& cls);
    // Water and reflections (#526), in Water.cpp
    void addWaterMethods(nanobind::class_<PyRenderer>& cls);
    // Sprites and 2D lights (#529), in Lighting2D.cpp
    void addLighting2DMethods(nanobind::class_<PyRenderer>& cls);
    void addRigMethods(nanobind::class_<PyRenderer>& cls); // Rigs.cpp
    // Volumetric fog (#527), in VolumetricFog.cpp
    void addFogMethods(nanobind::class_<PyRenderer>& cls);

} // namespace mge::python
