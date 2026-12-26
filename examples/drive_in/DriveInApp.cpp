// Drive-in (#532): a cinema in a field at night. The film is a video file on a texture, which also lights the
// cars; its sound comes from the screen, and the subtitles from a .vtt file. WASD / left stick: move, mouse /
// right stick: look, Space: pause, left / right: 2 s back or on, up / down: volume, F: all of the window, C:
// subtitles, Esc: quit.
#include <mge/graphics/SceneViews.h>
#include <mge/graphics/UiDraw.h>
#include <mge/mge.h>
#include <mge/procgen/MeshOps.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {

    constexpr glm::vec2 kScreenSize{16.0f, 9.0f};
    constexpr glm::vec3 kScreenCenter{0.0f, 6.6f, -14.0f};

    mge::MeshData boxAt(const glm::vec3& center, const glm::vec3& size, const glm::vec3& color) {
        mge::MeshData mesh = mge::primitives::box(size, glm::vec4(color, 1.0f));
        mge::transformMesh(mesh, glm::translate(glm::mat4(1.0f), center));
        return mesh;
    }

    // Looks towards +z, with the picture on all of it. Black, because the light of the field doesn't show on
    // it
    mge::MeshData screenMesh() {
        mge::MeshData mesh;
        for (const glm::vec2& corner : {glm::vec2(0, 0), glm::vec2(1, 0), glm::vec2(1, 1), glm::vec2(0, 1)}) {
            mesh.positions.push_back(kScreenCenter + glm::vec3((corner - 0.5f) * kScreenSize, 0.0f));
            mesh.normals.emplace_back(0.0f, 0.0f, 1.0f);
            mesh.colors.emplace_back(0.0f, 0.0f, 0.0f, 1.0f);
            mesh.uvs.push_back(corner);
        }
        mesh.indices = {0, 1, 2, 0, 2, 3};
        return mesh;
    }

    // Seen from behind by the camera: it looks towards -z
    mge::MeshData carMesh(const glm::vec3& paint) {
        const glm::vec3 dark(0.03f);
        mge::MeshData car = boxAt({0.0f, 0.62f, 0.0f}, {1.8f, 0.6f, 4.2f}, paint);
        mge::appendMesh(car, boxAt({0.0f, 1.12f, 0.25f}, {1.55f, 0.5f, 2.2f}, dark));
        mge::appendMesh(car, boxAt({0.0f, 1.4f, 0.25f}, {1.6f, 0.08f, 2.0f}, paint));
        for (const float x : {-0.86f, 0.86f})
            for (const float z : {-1.35f, 1.35f})
                mge::appendMesh(car, boxAt({x, 0.33f, z}, {0.22f, 0.62f, 0.62f}, dark));
        return car;
    }

    // The colour of the light that a picture throws
    glm::vec3 averageColor(const std::vector<std::uint8_t>& rgba) {
        glm::vec3 sum(0.0f);
        float count = 0.0f;
        for (std::size_t i = 0; i + 3 < rgba.size(); i += std::size_t(97) * 4, count += 1.0f)
            sum += glm::vec3(rgba[i], rgba[i + 1], rgba[i + 2]);
        return count > 0.0f ? sum / (255.0f * count) : sum;
    }

    class DriveInApp : public mge::Application {
    public:
        DriveInApp() : mge::Application(makeConfig()) {
            m_platform = &addModule<mge::PlatformModule>();
            m_gpu = &addModule<mge::GpuModule>();
            m_audio = &addModule<mge::AudioModule>();
        }

        bool onInit() override {
            bindControls();
            mge::GpuDevice& device = m_gpu->device();
            const SDL_GPUTextureFormat format = mge::PostProcess::kSceneFormat;
            m_post = std::make_unique<mge::PostProcess>(device, m_gpu->swapchainFormat());
            m_renderer = std::make_unique<mge::MeshRenderer>(device, format);
            m_sky = std::make_unique<mge::SkyRenderer>(device, format, device.depthFormat());
            m_views = std::make_unique<mge::SceneViews>(device);
            m_ui2d = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            if (!m_post->valid() || !m_renderer->valid() || !m_ui2d->valid()) return false;
            mge::PostSettings look;
            look.tonemap = mge::Tonemap::Aces;
            look.bloom = true;
            look.bloomThreshold = 1.0f;
            look.bloomIntensity = 0.25f;
            look.antialiasing = mge::Antialiasing::Fxaa;
            m_post->setSettings(look);

            m_ground = device.uploadMesh(boxAt({0, -0.5f, 0}, {160, 1, 160}, {0.10f, 0.16f, 0.08f}));
            mge::MeshData frame = boxAt(kScreenCenter - glm::vec3(0, 0, 0.3f),
                                        {kScreenSize.x + 0.8f, kScreenSize.y + 0.8f, 0.5f}, glm::vec3(0.12f));
            for (const float x : {-6.0f, 0.0f, 6.0f})
                mge::appendMesh(frame, boxAt({x, 1.0f, -14.3f}, {0.4f, 2.4f, 0.4f}, glm::vec3(0.1f)));
            m_frame = device.uploadMesh(frame);
            m_screen = device.uploadMesh(screenMesh());
            for (const glm::vec3& paint : {glm::vec3(0.55f, 0.07f, 0.06f), glm::vec3(0.08f, 0.2f, 0.5f),
                                           glm::vec3(0.75f, 0.7f, 0.6f), glm::vec3(0.1f, 0.35f, 0.25f)})
                m_cars.push_back(device.uploadMesh(carMesh(paint)));

            mge::VideoSettings film{&jobs(), &m_audio->mixer()};
            film.loop = true;
            film.volume = 0.7f;
            if (!m_film.open("videos/race.mpg", film)) return false;
            m_track = mge::ui::SubtitleTrack::load("videos/race.vtt");
            const char* full = std::getenv("DRIVE_IN_FULL");
            m_fullWindow = full && std::string(full) == "1";
            return true;
        }

        void onShutdown() override {
            m_film.close();
            m_picture = {};
            m_cars.clear();
            for (mge::GpuMesh* mesh : {&m_ground, &m_frame, &m_screen}) *mesh = {};
            m_ui2d.reset();
            m_views.reset();
            m_sky.reset();
            m_renderer.reset();
            m_post.reset();
        }

        void onUpdate(float dt) override {
            const auto pressed = [&](const char* action) { return m_platform->wasActionPressed(action); };
            if (pressed("Quit")) requestStop();
            if (pressed("Full")) m_fullWindow = !m_fullWindow;
            if (pressed("Subtitles")) m_subtitles.settings.enabled = !m_subtitles.settings.enabled;
            if (pressed("Pause")) m_film.playing() ? m_film.pause() : m_film.play();
            if (pressed("Back")) m_film.seek(m_film.time() - 2.0);
            if (pressed("On")) m_film.seek(m_film.time() + 2.0);
            if (pressed("Louder")) m_film.setVolume(std::min(m_film.volume() + 0.1f, 1.0f));
            if (pressed("Softer")) m_film.setVolume(m_film.volume() - 0.1f);

            if (m_film.update(dt)) m_glow = averageColor(m_film.pixels());
            m_subtitles.follow(m_track ? &*m_track : nullptr, float(m_film.time()));
            m_subtitles.update(dt);

            const mge::Vec2f mouse = m_platform->input().mouseDelta();
            mge::CameraInput input;
            input.moveForward = -m_platform->axis("MoveY");
            input.moveRight = m_platform->axis("MoveX");
            input.lookX = mouse.x + m_platform->axis("LookX") * 1200.0f * dt;
            input.lookY = mouse.y + m_platform->axis("LookY") * 800.0f * dt;
            m_fly.speed = 4.0f;
            m_fly.update(dt, input);
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            m_picture.update(m_gpu->device(), m_film);
            drawField(*frame);
            drawUi(*frame);
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Drive-in";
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
            actions.bind("Pause", mge::Key::Space);
            actions.bind("Pause", mge::GamepadButton::South);
            actions.bind("Back", mge::Key::Left);
            actions.bind("Back", mge::GamepadButton::DpadLeft);
            actions.bind("On", mge::Key::Right);
            actions.bind("On", mge::GamepadButton::DpadRight);
            actions.bind("Louder", mge::Key::Up);
            actions.bind("Louder", mge::GamepadButton::DpadUp);
            actions.bind("Softer", mge::Key::Down);
            actions.bind("Softer", mge::GamepadButton::DpadDown);
            actions.bind("Full", mge::Key::F);
            actions.bind("Full", mge::GamepadButton::North);
            actions.bind("Subtitles", mge::Key::C);
            actions.bind("Quit", mge::Key::Escape);
        }

        void drawField(const mge::GpuFrame& frame) {
            mge::SkySettings sky;
            sky.zenithColor = {0.004f, 0.006f, 0.02f};
            sky.horizonColor = {0.02f, 0.025f, 0.05f};
            sky.groundColor = {0.01f, 0.01f, 0.012f};
            sky.sunColor = glm::vec3(0.0f);
            sky.starsIntensity = 1.0f;
            mge::SceneFrame scene;
            scene.cmd = frame.cmd;
            scene.skyRenderer = m_sky.get();
            scene.sky = &sky;
            scene.lighting.sunDirection = glm::normalize(glm::vec3(0.4f, -1.0f, 0.3f));
            scene.lighting.sunColor = glm::vec3(0.05f, 0.06f, 0.1f); // The moon
            scene.lighting.skyAmbient = glm::vec3(0.03f, 0.035f, 0.06f);
            scene.lighting.groundAmbient = glm::vec3(0.01f);
            scene.lighting.fogColor = sky.horizonColor;
            scene.lighting.fogStart = 30.0f;
            scene.lighting.fogEnd = 90.0f;
            // What the film throws on the field, from three places because the screen is wide
            for (const float x : {-5.0f, 0.0f, 5.0f})
                scene.localLights.push_back(
                    mge::LocalLight::point(kScreenCenter + glm::vec3(x, 0.0f, 1.5f), m_glow, 1.6f, 34.0f));

            const auto draw = [&](mge::MeshRenderer& renderer, const mge::SceneView&) {
                const mge::MeshPass opaque = mge::MeshPass::Opaque;
                mge::MeshMaterial grass = mge::MeshMaterial::pbr(0.0f, 0.95f);
                grass.detailScale = 3.0f;
                grass.detailStrength = 0.5f;
                renderer.draw(m_ground, glm::mat4(1.0f), nullptr, opaque, grass);
                renderer.draw(m_frame, glm::mat4(1.0f), nullptr, opaque, mge::MeshMaterial::pbr(0.0f, 0.8f));
                if (m_picture) {
                    // It gives light and takes none, so the picture goes in the emissive texture
                    mge::MeshMaterial film = mge::MeshMaterial::pbr(0.0f, 1.0f, glm::vec3(1.0f));
                    film.emissiveTexture = &m_picture.texture();
                    renderer.draw(m_screen, glm::mat4(1.0f), nullptr, opaque, film);
                }
                for (std::size_t i = 0; i < 7; i++) {
                    const float row = i < 3 ? 0.0f : 1.0f;
                    const float x = i < 3 ? (float(i) - 1.0f) * 4.2f : (float(i) - 4.5f) * 4.6f;
                    glm::mat4 model = glm::translate(glm::mat4(1.0f), {x, 0.0f, -2.5f + row * 6.5f});
                    model = glm::rotate(model, -x * 0.03f, glm::vec3(0, 1, 0));
                    renderer.draw(m_cars[i * 3 % m_cars.size()], model, nullptr, opaque,
                                  mge::MeshMaterial::pbr(0.0f, 0.5f));
                }
            };
            scene.target = m_post->beginScene(frame.width, frame.height);
            if (!scene.target) return;
            scene.width = m_post->sceneWidth();
            scene.height = m_post->sceneHeight();
            scene.post = m_post.get();
            mge::SceneView view;
            view.camera = mge::viewCamera(
                glm::lookAt(m_fly.position(), m_fly.position() + m_fly.forward(), glm::vec3(0, 1, 0)),
                glm::perspectiveRH_ZO(glm::radians(58.0f),
                                      float(scene.width) / float(std::max(scene.height, 1u)), 0.1f, 200.0f));
            m_views->render(*m_renderer, scene, {view}, draw);
            m_post->apply(*frame.cmd, frame.swapchain, float(time().elapsed()));
        }

        void drawUi(const mge::GpuFrame& frame) {
            const float scale = std::max(1.0f, std::round(frame.displayScale));
            m_ui2d->begin(frame.width, frame.height, scale);
            const glm::vec2 size = glm::vec2(frame.width, frame.height) / scale;
            if (m_fullWindow && m_picture) {
                // As large as it fits
                const glm::vec2 picture(m_film.info().width * m_film.info().pixelAspect,
                                        m_film.info().height);
                const glm::vec2 shown = picture * std::min(size.x / picture.x, size.y / picture.y);
                m_ui2d->rect({0, 0}, size, {0, 0, 0, 1});
                m_ui2d->image(&m_picture.texture(), (size - shown) * 0.5f, shown);
            }
            char text[64];
            std::snprintf(text, sizeof(text), "%s %04.1f / %04.1f", m_film.playing() ? ">" : "||",
                          m_film.time(), m_film.seconds());
            m_ui2d->text({16, size.y - 26}, text, {1, 1, 1, 0.9f});
            const float width = size.x - 180.0f;
            m_ui2d->rect({164, size.y - 20}, {width, 4}, {1, 1, 1, 0.25f});
            m_ui2d->rect({164, size.y - 20}, {width * float(m_film.time() / m_film.seconds()), 4},
                         {1.0f, 0.75f, 0.2f, 0.9f});

            m_ui.begin(size, {});
            m_subtitles.draw(m_ui, 48.0f);
            m_ui.end();
            mge::drawUi(*m_ui2d, m_ui.drawList());
            m_ui2d->flush(*frame.cmd, frame.swapchain);
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        std::unique_ptr<mge::PostProcess> m_post;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::SkyRenderer> m_sky;
        std::unique_ptr<mge::SceneViews> m_views;
        std::unique_ptr<mge::Renderer2D> m_ui2d;
        mge::GpuMesh m_ground, m_frame, m_screen;
        std::vector<mge::GpuMesh> m_cars;

        mge::VideoPlayer m_film;
        mge::VideoTexture m_picture;
        std::optional<mge::ui::SubtitleTrack> m_track;
        mge::ui::Context m_ui;
        mge::ui::Subtitles m_subtitles;
        glm::vec3 m_glow{0.0f};
        mge::FlyController m_fly{{0.0f, 2.9f, 9.0f}, -90.0f, 5.0f};
        bool m_fullWindow = false;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new DriveInApp();
}
