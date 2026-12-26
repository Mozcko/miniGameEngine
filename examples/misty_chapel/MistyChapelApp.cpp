// Misty chapel (#527): volumetric fog in a chapel of pure code. In the morning the sun comes through the
// windows in shafts, which the pillars cut; at night a lantern swings, and the bars of its cage throw their
// shadows into the mist. WASD / left stick: move, mouse / right stick: look, Space / Shift: up / down, Ctrl:
// fast, F: fog, N: morning or night, Q / E: thinner or thicker, F1: times, Esc: quit.
#include <mge/graphics/SceneViews.h>
#include <mge/mge.h>
#include <mge/procgen/MeshOps.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace {

    constexpr float kHalfWidth = 5.5f;
    constexpr float kHalfLength = 14.0f;
    constexpr float kHeight = 9.0f;
    constexpr std::array<float, 5> kWindows = {-10.4f, -5.2f, 0.0f, 5.2f, 10.4f}; // Along z

    // A box from corner to corner
    void add(mge::MeshData& mesh, const glm::vec3& low, const glm::vec3& high, const glm::vec3& color) {
        mge::MeshData part = mge::primitives::box(high - low, glm::vec4(color, 1.0f));
        mge::transformMesh(part, glm::translate(glm::mat4(1.0f), (low + high) * 0.5f));
        mge::appendMesh(mesh, part);
    }

    class MistyChapelApp : public mge::Application {
    public:
        MistyChapelApp() : mge::Application(makeConfig()) {
            m_platform = &addModule<mge::PlatformModule>();
            m_gpu = &addModule<mge::GpuModule>();
        }

        bool onInit() override {
            bindControls();
            mge::GpuDevice& device = m_gpu->device();
            const SDL_GPUTextureFormat format = mge::PostProcess::kSceneFormat;
            m_post = std::make_unique<mge::PostProcess>(device, m_gpu->swapchainFormat());
            m_renderer = std::make_unique<mge::MeshRenderer>(device, format);
            m_sky = std::make_unique<mge::SkyRenderer>(device, format, device.depthFormat());
            m_views = std::make_unique<mge::SceneViews>(device);
            m_views->shadows.enabled = true;
            m_views->shadows.maxDistance = 45.0f;
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            m_overlay.setVisible(false);
            if (!m_post->valid() || !m_renderer->valid() || !m_ui->valid()) return false;
            mge::PostSettings look;
            look.tonemap = mge::Tonemap::Aces;
            look.exposure = 1.1f;
            look.bloom = true;
            look.bloomThreshold = 1.5f;
            look.bloomIntensity = 0.25f;
            look.antialiasing = mge::Antialiasing::Smaa;
            m_post->setSettings(look);

            m_fog.enabled = true;
            m_fog.density = 0.05f;
            m_fog.color = {0.95f, 0.97f, 1.0f};
            m_fog.anisotropy = 0.45f;
            m_fog.sun = 1.6f;
            m_fog.baseHeight = 1.0f; // Thicker near the floor
            m_fog.heightFalloff = 0.12f;
            m_fog.distance = 45.0f;
            m_fog.noise = 0.35f;
            m_fog.noiseSize = 3.0f;
            m_fog.wind = {0.12f, 0.03f, 0.2f};

            buildChapel();
            buildLantern();
            m_night = std::getenv("CHAPEL_NIGHT") != nullptr;
            return true;
        }

        void onShutdown() override {
            for (mge::GpuMesh* mesh : {&m_stone, &m_floor, &m_wood, &m_cage, &m_flame}) *mesh = {};
            m_ui.reset();
            m_views.reset();
            m_sky.reset();
            m_renderer.reset();
            m_post.reset();
        }

        void onUpdate(float dt) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Overlay")) m_overlay.setVisible(!m_overlay.visible());
            if (m_platform->wasActionPressed("Fog")) m_fog.enabled = !m_fog.enabled;
            if (m_platform->wasActionPressed("Night")) m_night = !m_night;
            m_fog.density =
                std::clamp(m_fog.density * std::exp(m_platform->axis("Density") * dt), 0.005f, 0.4f);

            const mge::Vec2f mouse = m_platform->input().mouseDelta();
            mge::CameraInput input;
            input.moveForward = -m_platform->axis("MoveY");
            input.moveRight = m_platform->axis("MoveX");
            input.moveUp = m_platform->axis("MoveUp");
            input.sprint = m_platform->isActionDown("Fast");
            input.lookX = mouse.x + m_platform->axis("LookX") * 1200.0f * dt;
            input.lookY = mouse.y + m_platform->axis("LookY") * 800.0f * dt;
            m_fly.speed = 3.0f;
            m_fly.update(dt, input);
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            const double now = time().elapsed();
            const mge::SkySettings sky = skyNow();
            mge::SceneFrame scene;
            scene.cmd = frame->cmd;
            scene.lighting = lightNow();
            scene.skyRenderer = m_sky.get();
            scene.sky = &sky;
            const glm::mat4 lantern = lanternAt(now);
            if (m_night) {
                mge::LocalLight light =
                    mge::LocalLight::point(glm::vec3(lantern[3]), {1.0f, 0.6f, 0.28f},
                                           3.2f + 0.25f * float(std::sin(now * 9.0)), 13.0f);
                light.castsShadow = true;
                light.id = 1;
                scene.localLights.push_back(light);
            }
            for (const glm::vec3& candle : candles())
                scene.localLights.push_back(
                    mge::LocalLight::point(candle, {1.0f, 0.55f, 0.2f}, m_night ? 1.6f : 1.0f, 3.5f));

            const auto draw = [&](mge::MeshRenderer& renderer, const mge::SceneView&) {
                const mge::MeshPass opaque = mge::MeshPass::Opaque;
                const glm::mat4 here(1.0f);
                renderer.draw(m_stone, here, nullptr, opaque, rough(0.9f, 5.0f, 0.35f));
                renderer.draw(m_floor, here, nullptr, opaque, rough(0.6f, 3.0f, 0.4f));
                renderer.draw(m_wood, here, nullptr, opaque, rough(0.55f, 9.0f, 0.3f));
                renderer.draw(m_cage, lantern, nullptr, opaque, mge::MeshMaterial::pbr(1.0f, 0.45f));
                const auto flame = [&](const glm::vec3& at, float size, float brightness) {
                    renderer.draw(
                        m_flame, glm::scale(glm::translate(here, at), glm::vec3(size)), nullptr, opaque,
                        mge::MeshMaterial::pbr(0.0f, 1.0f, glm::vec3(8.0f, 4.0f, 1.4f) * brightness));
                };
                flame(glm::vec3(lantern[3]), 0.13f, m_night ? 1.0f : 0.02f);
                for (const glm::vec3& candle : candles()) flame(candle, 0.035f, 1.0f);
            };
            const auto castShadows = [&](mge::ShadowPass& pass, const mge::SceneView&) {
                pass.draw(m_stone, glm::mat4(1.0f));
                pass.draw(m_wood, glm::mat4(1.0f));
                pass.draw(m_cage, lantern);
            };

            m_renderer->setVolumetricFog(m_fog, now);
            scene.target = m_post->beginScene(frame->width, frame->height);
            if (!scene.target) return;
            scene.width = m_post->sceneWidth();
            scene.height = m_post->sceneHeight();
            scene.post = m_post.get();
            const float aspect = float(scene.width) / float(std::max(scene.height, 1u));
            mge::SceneView view;
            view.camera = mge::viewCamera(
                glm::lookAt(m_fly.position(), m_fly.position() + m_fly.forward(), glm::vec3(0, 1, 0)),
                glm::perspectiveRH_ZO(glm::radians(62.0f), aspect, 0.1f, 200.0f));
            m_views->render(*m_renderer, scene, {view}, draw, castShadows);
            m_post->apply(*frame->cmd, frame->swapchain, float(now));
            drawUi(*frame);
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Misty chapel";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        void bindControls() {
            m_platform->setCursorLocked(true);
            mge::ActionMap& actions = m_platform->actions();
            actions.bindAxis("LookX", mge::GamepadAxis::RightX);
            actions.bindAxis("LookY", mge::GamepadAxis::RightY);
            actions.bindAxis("MoveX", mge::GamepadAxis::LeftX);
            actions.bindAxis("MoveY", mge::GamepadAxis::LeftY);
            actions.bindAxis("MoveX", mge::Key::D, mge::Key::A);
            actions.bindAxis("MoveY", mge::Key::S, mge::Key::W);
            actions.bindAxis("MoveUp", mge::Key::Space, mge::Key::LeftShift);
            actions.bindAxis("MoveUp", mge::GamepadAxis::RightTrigger);
            actions.bindAxis("MoveUp", mge::GamepadAxis::LeftTrigger, -1.0f);
            actions.bindAxis("Density", mge::Key::E, mge::Key::Q);
            actions.bind("Fast", mge::Key::LeftCtrl);
            actions.bind("Fast", mge::GamepadButton::LeftStick);
            actions.bind("Fog", mge::Key::F);
            actions.bind("Fog", mge::GamepadButton::West);
            actions.bind("Night", mge::Key::N);
            actions.bind("Night", mge::GamepadButton::North);
            actions.bind("Overlay", mge::Key::F1);
            actions.bind("Quit", mge::Key::Escape);
        }

        static mge::MeshMaterial rough(float roughness, float detail, float strength) {
            mge::MeshMaterial material = mge::MeshMaterial::pbr(0.0f, roughness);
            material.detailScale = detail;
            material.detailStrength = strength;
            return material;
        }

        void buildChapel() {
            const glm::vec3 stone(0.62f, 0.58f, 0.52f);
            const glm::vec3 dark(0.45f, 0.42f, 0.4f);
            mge::MeshData walls;
            // Both long walls, with tall windows
            for (const float side : {-1.0f, 1.0f}) {
                const float inner = side * kHalfWidth, outer = side * (kHalfWidth + 0.7f);
                const float x0 = std::min(inner, outer), x1 = std::max(inner, outer);
                add(walls, {x0, -0.5f, -kHalfLength}, {x1, 2.2f, kHalfLength}, stone);
                add(walls, {x0, 7.0f, -kHalfLength}, {x1, kHeight, kHalfLength}, stone);
                float from = -kHalfLength;
                for (const float z : kWindows) {
                    add(walls, {x0, 2.2f, from}, {x1, 7.0f, z - 0.75f}, stone);
                    // A mullion and a crossbar in the window
                    const float middle = side * (kHalfWidth + 0.35f);
                    add(walls, {middle - 0.07f, 2.2f, z - 0.07f}, {middle + 0.07f, 7.0f, z + 0.07f}, dark);
                    add(walls, {middle - 0.07f, 5.3f, z - 0.75f}, {middle + 0.07f, 5.44f, z + 0.75f}, dark);
                    from = z + 0.75f;
                }
                add(walls, {x0, 2.2f, from}, {x1, 7.0f, kHalfLength}, stone);
            }
            add(walls, {-6.2f, -0.5f, kHalfLength}, {6.2f, kHeight, kHalfLength + 0.7f}, stone);
            add(walls, {-6.2f, -0.5f, -kHalfLength - 0.7f}, {6.2f, kHeight, -kHalfLength}, stone);
            add(walls, {-6.2f, kHeight, -kHalfLength - 0.7f}, {6.2f, kHeight + 0.5f, kHalfLength + 0.7f},
                dark);
            // Pillars between the windows, turned on a lathe, and arches of stone from one to the other
            const mge::MeshData pillar = mge::lathe({{0.0f, 0.0f},
                                                     {0.5f, 0.0f},
                                                     {0.5f, 0.3f},
                                                     {0.36f, 0.5f},
                                                     {0.32f, 6.6f},
                                                     {0.5f, 7.0f},
                                                     {0.5f, 7.3f},
                                                     {0.0f, 7.3f}},
                                                    24);
            for (const float z : {-7.8f, -2.6f, 2.6f, 7.8f}) {
                for (const float x : {-3.4f, 3.4f}) {
                    mge::MeshData copy = pillar;
                    for (glm::vec4& color : copy.colors) color = glm::vec4(stone * 1.1f, 1.0f);
                    mge::transformMesh(copy, glm::translate(glm::mat4(1.0f), {x, 0.0f, z}));
                    mge::appendMesh(walls, copy);
                }
                add(walls, {-5.5f, 7.3f, z - 0.3f}, {5.5f, 7.8f, z + 0.3f}, dark);
            }
            // The altar on its steps
            add(walls, {-3.0f, 0.0f, -13.6f}, {3.0f, 0.2f, -9.8f}, stone);
            add(walls, {-2.4f, 0.2f, -13.4f}, {2.4f, 0.4f, -10.4f}, stone);
            add(walls, {-1.4f, 0.4f, -12.8f}, {1.4f, 1.4f, -11.8f}, stone * 1.15f);
            m_stone = m_gpu->device().uploadMesh(walls);

            mge::MeshData floor;
            mge::Pcg32 random(527);
            for (int z = 0; z < 20; z++) {
                for (int x = 0; x < 8; x++) {
                    const glm::vec3 low(-5.5f + 1.375f * float(x), -0.3f, -14.0f + 1.4f * float(z));
                    const float shade = 0.3f + 0.1f * random.nextFloat01();
                    add(floor, low + glm::vec3(0.012f, 0.0f, 0.012f), low + glm::vec3(1.363f, 0.3f, 1.388f),
                        glm::vec3(shade, shade * 0.95f, shade * 0.88f));
                }
            }
            add(floor, {-5.5f, -0.35f, -14.0f}, {5.5f, -0.015f, 14.0f}, glm::vec3(0.12f));
            m_floor = m_gpu->device().uploadMesh(floor);

            mge::MeshData benches;
            const glm::vec3 oak(0.32f, 0.19f, 0.1f);
            for (int row = 0; row < 7; row++) {
                const float z = -6.4f + 2.0f * float(row);
                for (const float side : {-1.0f, 1.0f}) {
                    const float a = side * 0.8f, b = side * 2.9f;
                    const float x0 = std::min(a, b), x1 = std::max(a, b);
                    add(benches, {x0, 0.42f, z - 0.2f}, {x1, 0.5f, z + 0.22f}, oak);
                    add(benches, {x0, 0.5f, z + 0.18f}, {x1, 1.0f, z + 0.24f}, oak);
                    for (const float x : {x0, x1 - 0.08f})
                        add(benches, {x, 0.0f, z - 0.2f}, {x + 0.08f, 1.08f, z + 0.26f}, oak * 0.8f);
                }
            }
            for (int i = 0; i < 6; i++) { // Candles on the altar
                const float x = -1.1f + 0.44f * float(i);
                add(benches, {x - 0.035f, 1.4f, -12.335f},
                    {x + 0.035f, candles()[std::size_t(i)].y - 0.04f, -12.265f}, {0.9f, 0.86f, 0.75f});
            }
            m_wood = m_gpu->device().uploadMesh(benches);
            m_flame = m_gpu->device().uploadMesh(mge::primitives::icosphere(1.0f, 2));
        }

        // Six bars between two plates, around the light in the middle, on a chain
        void buildLantern() {
            mge::MeshData cage;
            const glm::vec3 iron(0.25f, 0.23f, 0.22f);
            add(cage, {-0.3f, -0.42f, -0.3f}, {0.3f, -0.36f, 0.3f}, iron);
            add(cage, {-0.3f, 0.36f, -0.3f}, {0.3f, 0.42f, 0.3f}, iron);
            for (int i = 0; i < 6; i++) {
                const float angle = glm::radians(60.0f * float(i));
                const glm::vec3 at(0.27f * std::cos(angle), 0.0f, 0.27f * std::sin(angle));
                add(cage, at - glm::vec3(0.03f, 0.36f, 0.03f), at + glm::vec3(0.03f, 0.36f, 0.03f), iron);
            }
            add(cage, {-0.015f, 0.42f, -0.015f}, {0.015f, 5.2f, 0.015f}, iron);
            m_cage = m_gpu->device().uploadMesh(cage);
        }

        // Hangs from the roof and swings a little
        static glm::mat4 lanternAt(double now) {
            const float swing = 0.1f * float(std::sin(now * 1.1));
            glm::mat4 model = glm::translate(glm::mat4(1.0f), {0.0f, 8.4f, -1.0f});
            model = glm::rotate(model, swing, glm::normalize(glm::vec3(0.3f, 0.0f, 1.0f)));
            return glm::translate(model, {0.0f, -5.2f, 0.0f});
        }

        static const std::array<glm::vec3, 6>& candles() {
            static const std::array<glm::vec3, 6> kCandles = {{{-1.1f, 1.72f, -12.3f},
                                                               {-0.66f, 1.82f, -12.3f},
                                                               {-0.22f, 1.94f, -12.3f},
                                                               {0.22f, 1.88f, -12.3f},
                                                               {0.66f, 1.8f, -12.3f},
                                                               {1.1f, 1.7f, -12.3f}}};
            return kCandles;
        }

        mge::Lighting lightNow() const {
            mge::Lighting light;
            light.fog = false;
            light.sunDirection =
                glm::normalize(glm::vec3(-0.8f, -0.72f, 0.4f)); // Through the right windows
            if (m_night) {
                light.sunColor = glm::vec3(0.35f, 0.5f, 0.9f); // The moon
                light.skyAmbient = {0.05f, 0.07f, 0.12f};
                light.groundAmbient = {0.045f, 0.04f, 0.05f};
            } else {
                light.sunColor = glm::vec3(1.0f, 0.82f, 0.58f) * 9.0f;
                light.skyAmbient = {0.36f, 0.42f, 0.52f};
                light.groundAmbient = {0.40f, 0.32f, 0.24f};
            }
            return light;
        }

        mge::SkySettings skyNow() const {
            mge::SkySettings sky;
            sky.sunDirection = lightNow().sunDirection;
            if (m_night) {
                sky.zenithColor = {0.01f, 0.015f, 0.04f};
                sky.horizonColor = {0.03f, 0.045f, 0.09f};
                sky.groundColor = {0.01f, 0.01f, 0.015f};
                sky.sunColor = {0.3f, 0.35f, 0.45f};
                sky.starsIntensity = 0.8f;
            } else {
                sky.zenithColor = {0.5f, 0.75f, 1.3f};
                sky.horizonColor = {1.6f, 1.45f, 1.2f};
            }
            return sky;
        }

        void drawUi(const mge::GpuFrame& frame) {
            m_ui->begin(frame.width, frame.height, std::max(1, int(std::lround(frame.displayScale))));
            m_ui->text({16.0f, 16.0f},
                       std::string("F FOG: ") + (m_fog.enabled ? "ON" : "OFF") +
                           "   Q/E DENSITY   N: " + (m_night ? "MORNING" : "NIGHT") + "   F1: TIMES",
                       glm::vec4(0.95f), 1.0f);
            m_overlay.addFrame(float(time().unscaledDelta()) * 1000.0f, frame.acquireMs);
            m_overlay.setProfile(profiler());
            m_overlay.draw(*m_ui, {16.0f, 36.0f});
            m_ui->flush(*frame.cmd, frame.swapchain);
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        std::unique_ptr<mge::PostProcess> m_post;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::SkyRenderer> m_sky;
        std::unique_ptr<mge::SceneViews> m_views;
        std::unique_ptr<mge::Renderer2D> m_ui;
        mge::DebugOverlay m_overlay;
        mge::VolumetricFogSettings m_fog;
        mge::FlyController m_fly{glm::vec3(-2.3f, 1.8f, 12.8f), -76.0f, 5.0f};
        mge::GpuMesh m_stone;
        mge::GpuMesh m_floor;
        mge::GpuMesh m_wood;
        mge::GpuMesh m_cage; // Around the light, which is at its origin
        mge::GpuMesh m_flame;
        bool m_night = false;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new MistyChapelApp();
}
