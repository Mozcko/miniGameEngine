#pragma once

#include <mge/c/mge_c.h>

#include <mge/audio/AudioModule.h>
#include <mge/core/Camera2D.h>
#include <mge/core/Application.h>
#include <mge/core/Clock.h>
#include <mge/core/Decals.h>
#include <mge/core/LocalLights.h>
#include <mge/core/Log.h>
#include <mge/core/Replay.h>
#include <mge/core/Time.h>
#include <mge/core/Touch.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/core/serial/Reflection.h>
#include <mge/gameplay/Abilities.h>
#include <mge/gameplay/Inventory.h>
#include <mge/gameplay/Quests.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/gpu/GpuMesh.h>
#include <mge/gpu/GpuModule.h>
#include <mge/graphics/DayNight.h>
#include <mge/graphics/DecalSet.h>
#include <mge/graphics/DynamicMesh.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/GpuParticles.h>
#include <mge/graphics/ParticleDraw.h>
#include <mge/graphics/PostProcess.h>
#include <mge/graphics/RenderTexture.h>
#include <mge/graphics/ReflectionProbes.h>
#include <mge/graphics/SceneViews.h>
#include <mge/graphics/Terrain.h>
#include <mge/graphics/ShadowMap.h>
#include <mge/graphics/Renderer2D.h>
#include <mge/graphics/Sky.h>
#include <mge/graphics/Texture2D.h>
#include <mge/physics/CharacterController.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/RigidBody.h>
#include <mge/platform/PlatformModule.h>
#include <mge/procgen/MeshData.h>
#include <mge/procgen/Primitives.h>
#include <mge/synth/Mixer.h>
#include <mge/synth/Music.h>
#include <mge/synth/Sfx.h>
#include <mge/ui/Subtitles.h>
#include <mge/ui/Ui.h>
#include <mge/voxel/Block.h>
#include <mge/voxel/Chunk.h>
#include <mge/voxel/VoxelRaycast.h>
#include <mge/voxel/VoxelWorld.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <cstdint>
#include <functional>
#include <future>
#include <optional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct mge_navmesh;
namespace mge {
    class NavMesh;
}

namespace mge::c_impl {
    const NavMesh& navMeshOf(const mge_navmesh& mesh); // Nav.cpp

    void setLastError(std::string message);
    // Ecs.cpp: the app's reflection (core + physics + runtime components), created on first use
    mge::Reflection& appReflection(mge_app& app);
    mge::Entity toEngineEntity(mge_entity e);
    mge_entity fromEngineEntity(mge::Entity e);
    mge::Registry* appRegistry(mge_app* app);
    // Handles tied to an app (#382) register a hook that makes them inert when the app shuts down
    void addShutdownHook(mge_app& app, const void* handle, std::function<void()> hook);
    void removeShutdownHook(mge_app* app, const void* handle);

    // Fx.cpp (#379): particle emitters and sequences owned by the game but stepped and drawn by the app
    void updateEffects(mge_app& app, float dt);
    // Abilities.cpp (#514): cooldowns, casts and effects
    void stepAbilities(mge_app& app, float dt);
    // Made on first use; null without an app that runs
    mge::AbilitySystem* abilitySystem(mge_app* app);
    // Items.cpp (#515): equipment of inventories that were loaded
    void stepItems(mge_app& app);
    // Quests.cpp (#516): time limits
    void stepQuests(mge_app& app, float dt);
    mge::DialogueRunner& dialogueRunner(mge_dialogue& dialogue); // Dialogue.cpp
    // Attributes.cpp (#513): time off the modifiers, changes to the event bus
    void stepAttributes(mge_app& app, float dt);
    bool anyEffects(const mge_app& app);
    // Moves the particles that live on the GPU, before the 3D pass
    void simulateEffects(mge_app& app, mge::CommandBuffer& cmd);
    void drawEffects(mge_app& app, mge::MeshRenderer& renderer, const mge::CameraMatrices& camera);
    void shutdownEffects(mge_app& app);
    // Models.cpp (#377): animators and poses step and joints upload before on_render; models draw at its end
    void prepareModels(mge_app& app, float dt);
    void updateActing(mge_app& app, float dt); // Before their poses
    bool anyModels(const mge_app& app);
    void enqueueModels(mge_app& app, mge::RenderQueue& queue);
    void drawModels(mge_app& app, mge::MeshRenderer& renderer, mge::RenderQueue& queue,
                    const mge::CameraMatrices& camera);
    void shutdownModels(mge_app& app);
    // RenderSetup.cpp (#381): asset uploads, day/night and lighting before on_update; renderer format for the
    // 3D pass (HDR when post-processing is on)
    void updateRenderSetup(mge_app& app, float dt);
    void shutdownRenderSetup(mge_app& app);
    SDL_GPUTextureFormat sceneFormat(const mge_app& app);
    // The lighting of this frame: the game's, or the day/night cycle's with auto lighting
    mge::Lighting frameLighting(const mge_app& app);
    // Views.cpp (#528), after on_render: shadows, the recorded draws from every view, post-processing
    void drawScene(mge_app& app);
    // Water.cpp (#526), before the views are drawn: takes the pictures of reflection probes
    void updateReflections(mge_app& app, const mge::SceneFrame& scene,
                           const std::function<void(mge::MeshRenderer&, const mge::SceneView&)>& draw,
                           const std::function<void(mge::ShadowPass&, const mge::SceneView&)>& castShadows);

    class CApplication;

} // namespace mge::c_impl

struct mge_mesh {
    mge_app* app = nullptr;
    mge::GpuResourceId trackerId = 0;
    bool alive = false;
    mge::MeshData cpuMesh;
    mge::GpuMesh gpuMesh;
    bool dynamic = false; // Then it is dynamicMesh that is drawn (#512)
    mge::DynamicMesh dynamicMesh;

    const mge::GpuMesh& gpu() const { return dynamic ? dynamicMesh.mesh() : gpuMesh; }
};

struct mge_texture {
    mge_app* app = nullptr;
    mge::GpuResourceId trackerId = 0;
    bool alive = false;
    mge::Texture2D texture;
    std::unique_ptr<mge::RenderTexture> rendered; // mge_render_texture_create: then its image is the one
    const mge::Texture2D& gpu() const { return rendered ? rendered->texture() : texture; }
    mge_asset_state state = MGE_ASSET_READY; // mge_texture_load_async: Loading until uploaded (#381)
};

struct mge_font {
    mge_app* app = nullptr;
    mge::GpuFont font; // Headless without its texture
};

struct mge_audio_sample {
    mge_app* app = nullptr;
    mge::Sample sample;
    mge::SampleId sampleId = mge::kInvalidSample;
};

struct mge_block_registry {
    mge::BlockRegistry registry;
};

struct mge_voxel_world {
    const mge::BlockRegistry* registry = nullptr;
    std::unique_ptr<mge::VoxelWorld> world;
    std::unique_ptr<mge::BlockRegistry> ownedRegistry;
};

struct mge_terrain { // #525
    std::shared_ptr<mge::Heightfield> field;
    std::shared_ptr<mge::SplatMap> splat; // With the first paint or rule
    std::shared_ptr<mge::MeshCollider> collider;
    mge::TerrainSettings settings;
    mge_app* app = nullptr;              // nullptr after its shutdown too
    std::shared_ptr<mge::Terrain> drawn; // With the first layer or drawing
};

struct mge_camera2d {
    mge::Camera2D camera;
};

struct mge_app {
    mge::c_impl::CApplication* app = nullptr;
    mge::World* world = nullptr;
    // Scenes (#208): built-in components + runtime components described with mge_component_add_field
    std::unique_ptr<mge::Reflection> reflection;

    mge::PlatformModule* platform = nullptr;
    mge::GpuModule* gpu = nullptr;
    mge::AudioModule* audio = nullptr;

    // Renderers created on demand when GPU is available
    std::unique_ptr<mge::MeshRenderer> meshRenderer;
    std::unique_ptr<mge::SkyRenderer> skyRenderer;
    mge::DayNight dayNight;
    std::unique_ptr<mge::Renderer2D> uiRenderer;
    // Effects (#379): live handles the app steps every frame; detached (app = nullptr) at shutdown
    std::vector<mge_particle_emitter*> emitters;
    std::vector<mge_sequence*> sequences;
    std::unique_ptr<mge::ParticleRenderer> particleRenderer;
    std::unique_ptr<mge::GpuParticleRenderer> gpuParticleRenderer;
    // Immediate-mode UI toolkit (#378), created by the first mge_ui_begin
    std::unique_ptr<mge::ui::Context> ui;
    bool uiOpen = false;
    mge_font* uiFont = nullptr; // Its font (#533); nullptr: the built-in one
    bool uiDrawn = false;       // mge_ui_end ran this frame

    // Abilities and effects (#514), created on first use
    std::unique_ptr<mge::AbilitySystem> abilities;
    // Items (#515), created on first use
    std::unique_ptr<mge::ItemSystem> items;
    std::string itemData; // Of the last mge_item_get_info
    // Quests (#516), created on first use
    std::unique_ptr<mge::QuestLog> quests;
    std::string actionLabel; // The last one
    std::string questText;   // The last string returned by value

    // Handles tied to the app (#382): run (then cleared) when it shuts down
    std::unordered_map<const void*, std::function<void()>> shutdownHooks;
    // Rendering setup (#381): 3D draws recorded during on_render, drawn when the pass opens (after shadows)
    struct DrawItem {
        mge_mesh* mesh = nullptr;
        glm::mat4 model{1.0f};
        mge_texture* texture = nullptr;
        const mge::Texture2D* tint = nullptr; // mge_renderer_draw_mesh's colour (used without a texture)
        std::uint32_t layers = 1;
    };
    std::vector<DrawItem> drawList;
    struct TerrainDraw {
        std::shared_ptr<mge::Terrain> terrain;
        std::uint32_t layers = 1;
    };
    std::vector<TerrainDraw> terrains; // Drawn in this frame (#525)
    struct WaterDraw {
        mge_mesh* mesh = nullptr;
        glm::mat4 model{1.0f};
        mge::WaterMaterial water;
        double time = 0.0;
        std::uint32_t layers = 1;
    };
    std::vector<WaterDraw> waters; // Drawn in this frame (#526)
    std::uint32_t drawLayers = 1;  // Of the next draws
    std::vector<mge_view> views;   // Of this frame (#528)
    // 1×1 textures holding mge_renderer_draw_mesh colours, by RGBA8 value (texture × vertex colour = tint)
    std::unordered_map<std::uint32_t, mge::Texture2D> tintTextures;
    std::unique_ptr<mge::PostProcess> post; // Created by the first mge_renderer_set_post
    std::unique_ptr<mge::SceneViews> sceneViews;
    bool gpuDriven = false; // Draws through gpuScene (#521), made when the first frame needs it
    std::unique_ptr<mge::GpuScene> gpuScene;
    std::unique_ptr<mge::DecalSet> decals;         // Created by the first mge_decal_material_set
    std::unique_ptr<mge::ReflectionProbes> probes; // Made when there is a component (#526)
    mge::ScreenReflectionSettings screenReflections;
    mge::VolumetricFogSettings volumetricFog;
    mge::ShadowSettings shadowSettings;
    bool skyEnabled = true;
    bool autoLighting = false;
    float dayLengthSeconds = 0.0f; // 0 = the time of day only changes when the game sets it
    struct PendingTexture {
        mge_texture* texture = nullptr;
        std::future<std::optional<mge::DecodedImage>> image;
    };
    std::vector<PendingTexture> pendingTextures;
    mge_asset_progress assetProgress{0, 0, 0, 1.0f};

    // Camera view and projection
    glm::mat4 viewMatrix{1.0f};
    glm::mat4 projMatrix{1.0f};
    bool customCamera = false;
    mge::Lighting currentLighting{};

    // Input action and axis bindings
    std::unordered_map<std::string, mge::InputBinding> actionBindings;
    struct AxisBinding {
        mge::InputBinding negative;
        mge::InputBinding positive;
    };
    std::unordered_map<std::string, AxisBinding> axisBindings;
    struct GamepadButtonBinding {
        std::size_t gamepad = 0;
        mge::GamepadButton button = mge::GamepadButton::South;
    };
    struct GamepadAxisBinding {
        std::size_t gamepad = 0;
        mge::GamepadAxis axis = mge::GamepadAxis::LeftX;
        float scale = 1.0f;
    };
    std::unordered_map<std::string, std::vector<GamepadButtonBinding>> gamepadActionBindings;
    std::unordered_map<std::string, std::vector<GamepadAxisBinding>> gamepadAxisBindings;
    // Input state used when there is no platform module (headless games and tests)
    mge::InputState headlessInput;
    mge::InputState& input() { return platform ? platform->input() : headlessInput; }
    mge::Gestures gestures;
    mge::ui::Subtitles subtitles;
    // Shared with the handle, which the game may destroy first
    std::shared_ptr<const mge::ui::SubtitleTrack> subtitleTrack;
    void updateGestures(float dt) {
        gestures.update(input(), dt, [this](const mge::Touch& touch) { return ui && ui->wantsTouch(touch); });
    }
    std::optional<mge::StateHash> replayState; // What mge_replay_add_state got this frame

    // glTF models (#377): loaded models (detached, app = nullptr, at shutdown) and the skinning joints
    std::vector<mge_model*> models;
    std::unique_ptr<mge::JointPalette> palette;
};

namespace mge::c_impl {

    class CApplication : public Application {
    public:
        CApplication(const ApplicationConfig& config, mge_app_callbacks callbacks)
            : Application(config), m_callbacks(callbacks) {
            m_cApp.app = this;
            m_cApp.world = &world();
        }

        mge_app& cApp() { return m_cApp; }

    protected:
        bool onInit() override {
            m_cApp.platform = getModule<PlatformModule>();
            m_cApp.gpu = getModule<GpuModule>();
            m_cApp.audio = getModule<AudioModule>();
            if (!m_cApp.platform) replay().setInput(&m_cApp.headlessInput);

            if (m_cApp.gpu) {
                m_cApp.meshRenderer =
                    std::make_unique<MeshRenderer>(m_cApp.gpu->device(), m_cApp.gpu->swapchainFormat());
                m_cApp.skyRenderer = std::make_unique<SkyRenderer>(
                    m_cApp.gpu->device(), m_cApp.gpu->swapchainFormat(), m_cApp.gpu->device().depthFormat());
                m_cApp.uiRenderer =
                    std::make_unique<Renderer2D>(m_cApp.gpu->device(), m_cApp.gpu->swapchainFormat());
            }

            if (m_callbacks.on_init) {
                if (!m_callbacks.on_init(&m_cApp, m_callbacks.user_data)) {
                    return false;
                }
            }
            return true;
        }

        void onFixedUpdate(float fixedDt) override {
            stepItems(m_cApp);
            stepQuests(m_cApp, fixedDt);
            stepAbilities(m_cApp, fixedDt);
            stepAttributes(m_cApp, fixedDt);
            if (m_callbacks.on_fixed_update) {
                m_callbacks.on_fixed_update(&m_cApp, fixedDt, m_callbacks.user_data);
            }
        }

        void onUpdate(float dt) override {
            updateRenderSetup(m_cApp, dt);
            m_cApp.subtitles.update(dt);
            if (m_cApp.platform) m_cApp.updateGestures(time().unscaledDelta());
            if (m_callbacks.on_update) {
                m_callbacks.on_update(&m_cApp, dt, m_callbacks.user_data);
            }
            updateEffects(m_cApp, dt);
        }

        void onRender() override {
            prepareModels(m_cApp, time().delta());

            if (m_cApp.gpu) {
                const auto* frame = m_cApp.gpu->frame();
                if (frame && m_cApp.uiRenderer) {
                    m_cApp.uiRenderer->begin(frame->width, frame->height, frame->displayScale);
                }
            }

            if (m_callbacks.on_render) {
                m_callbacks.on_render(&m_cApp, m_callbacks.user_data);
            }
            // SDL only sends typed text while text input is on: on while a field of a drawn UI has the focus
            if (m_cApp.platform && m_cApp.ui)
                m_cApp.platform->setTextInputActive(m_cApp.uiDrawn && m_cApp.ui->wantsTextInput());
            m_cApp.uiDrawn = false;

            // Without a platform module nobody starts the input frame: do it here, so injected edges last
            // exactly one frame. Their gestures are told in the next one.
            if (!m_cApp.platform) {
                m_cApp.updateGestures(time().unscaledDelta());
                m_cApp.headlessInput.beginFrame();
            }

            drawScene(m_cApp);

            if (m_cApp.gpu) {
                const auto* frame = m_cApp.gpu->frame();
                // vertexCount() reports the last flush, so it can't gate the first one: flush skips an empty
                // batch itself
                if (frame && m_cApp.uiRenderer) {
                    m_cApp.uiRenderer->flush(*frame->cmd, frame->swapchain);
                }
            }
        }

        void onShutdown() override {
            if (m_callbacks.on_shutdown) {
                m_callbacks.on_shutdown(&m_cApp, m_callbacks.user_data);
            }
            shutdownEffects(m_cApp);
            {
                const auto hooks = std::move(m_cApp.shutdownHooks);
                m_cApp.shutdownHooks.clear();
                for (const auto& hook : hooks) hook.second();
            }
            shutdownModels(m_cApp);
            shutdownRenderSetup(m_cApp);
            // Destroy renderers and textures before GpuModule destroys the device
            m_cApp.tintTextures.clear();
            m_cApp.meshRenderer.reset();
            m_cApp.skyRenderer.reset();
            m_cApp.uiRenderer.reset();
        }

    private:
        mge_app_callbacks m_callbacks{};
        mge_app m_cApp;
    };

} // namespace mge::c_impl
