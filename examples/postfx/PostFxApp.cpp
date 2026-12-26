// Post-processing demo (#215): the scene renders into PostProcess's HDR target, then the chain runs into the
// swapchain and the HUD is drawn on top. 1: off, 2: modern (SSAO, bloom, ACES, grading, vignette, FXAA), 3:
// PS1 (low-res, 15-bit colour, dithering), 4: PS1 + a custom CRT pass, 5: film (modern with TAA instead of
// FXAA, and motion blur). POSTFX_PRESET=off|modern|ps1|crt|film picks the starting one. Zero assets.
#include <mge/core/Particles.h>
#include <mge/graphics/ParticleDraw.h>
#include <mge/mge.h>

#include <shaders/crt_frag.h>

#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>

namespace {

    enum class Preset {
        Off,
        Modern,
        Ps1,
        Crt,
        Film
    };

    const char* presetName(Preset preset) {
        switch (preset) {
        case Preset::Off: return "OFF";
        case Preset::Modern: return "MODERN (BLOOM, ACES, GRADE, VIGNETTE, FXAA)";
        case Preset::Ps1: return "PS1 (LOW-RES, 15-BIT, DITHER)";
        case Preset::Crt: return "PS1 + CUSTOM CRT PASS";
        case Preset::Film: return "FILM (MODERN WITH TAA AND MOTION BLUR)";
        }
        return "";
    }

    class PostFxApp : public mge::Application {
    public:
        PostFxApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            if (!m_platform || !m_gpu) return false;
            mge::ActionMap& actions = m_platform->actions();
            actions.bind("Quit", mge::Key::Escape);
            actions.bind("Off", mge::Key::Num1);
            actions.bind("Modern", mge::Key::Num2);
            actions.bind("Ps1", mge::Key::Num3);
            actions.bind("Crt", mge::Key::Num4);
            actions.bind("Film", mge::Key::Num5);

            mge::GpuDevice& device = m_gpu->device();
            // Everything drawn into the scene uses the HDR scene format; the HUD draws to the swapchain
            m_post = std::make_unique<mge::PostProcess>(device, m_gpu->swapchainFormat());
            m_renderer = std::make_unique<mge::MeshRenderer>(device, mge::PostProcess::kSceneFormat);
            m_particles = std::make_unique<mge::ParticleRenderer>(device, mge::PostProcess::kSceneFormat);
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            if (!m_post->valid() || !m_renderer->valid() || !m_particles->valid() || !m_ui->valid())
                return false;
            m_crtPass = m_post->addPass(mge::shaders::kCrtFrag);
            m_post->setPassParams(m_crtPass, {glm::vec4(0.08f, 0.6f, 0.0f, 0.0f), glm::vec4(0.0f),
                                              glm::vec4(0.0f), glm::vec4(0.0f)});

            namespace prim = mge::primitives;
            m_ground = device.uploadMesh(prim::plane(30.0f, 30.0f, 1, 1, {0.22f, 0.2f, 0.18f, 1.0f}));
            m_crate = device.uploadMesh(prim::box(glm::vec3(0.9f), {0.55f, 0.36f, 0.2f, 1.0f}));
            m_pillar = device.uploadMesh(prim::box({0.6f, 3.0f, 0.6f}, {0.45f, 0.45f, 0.5f, 1.0f}));
            // Crystals: vertex colours above 1 make them over-bright in the HDR target (bloom picks them up)
            m_crystal = device.uploadMesh(prim::icosphere(0.35f, 2, {0.6f, 2.4f, 3.0f, 1.0f}));
            m_comet = device.uploadMesh(prim::icosphere(0.22f, 2, {3.0f, 1.3f, 0.5f, 1.0f}));
            m_logs = device.uploadMesh(prim::box({1.2f, 0.25f, 1.2f}, {0.35f, 0.2f, 0.1f, 1.0f}));
            m_fire = mge::ParticleEmitter(mge::particles::fire());
            m_smoke = mge::ParticleEmitter(mge::particles::smoke());

            m_lighting.sunDirection = glm::normalize(glm::vec3(-0.3f, -1.0f, -0.5f));
            m_lighting.sunColor = glm::vec3(0.35f, 0.38f, 0.55f); // Moonlight
            m_lighting.skyAmbient = glm::vec3(0.35f, 0.38f, 0.5f);
            m_lighting.groundAmbient = glm::vec3(0.12f);
            m_lighting.fog = true;
            m_lighting.fogColor = glm::vec3(0.04f, 0.05f, 0.09f);
            m_lighting.fogStart = 10.0f;
            m_lighting.fogEnd = 28.0f;

            Preset preset = Preset::Modern;
            if (const char* env = std::getenv("POSTFX_PRESET")) {
                const std::string_view name(env);
                if (name == "off") preset = Preset::Off;
                if (name == "ps1") preset = Preset::Ps1;
                if (name == "crt") preset = Preset::Crt;
                if (name == "film") preset = Preset::Film;
            }
            setPreset(preset);
            return true;
        }

        void onFixedUpdate(float dt) override {
            m_time += dt;
            m_fire.update(dt, {0.0f, 0.3f, 0.0f});
            m_smoke.update(dt, {0.0f, 1.2f, 0.0f});
        }

        void onUpdate(float) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Off")) setPreset(Preset::Off);
            if (m_platform->wasActionPressed("Modern")) setPreset(Preset::Modern);
            if (m_platform->wasActionPressed("Ps1")) setPreset(Preset::Ps1);
            if (m_platform->wasActionPressed("Crt")) setPreset(Preset::Crt);
            if (m_platform->wasActionPressed("Film")) setPreset(Preset::Film);
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            SDL_GPUTexture* scene = m_post->beginScene(frame->width, frame->height);
            if (!scene) return;
            const std::uint32_t width = m_post->sceneWidth();
            const std::uint32_t height = m_post->sceneHeight();
            const float aspect = float(width) / float(height);
            const float orbit = m_time * 0.15f;
            const glm::vec3 eye(std::sin(orbit) * 9.0f, 3.5f, std::cos(orbit) * 9.0f);
            const glm::mat4 view = glm::lookAt(eye, glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0, 1, 0));
            const glm::mat4 proj = glm::perspectiveRH_ZO(glm::radians(55.0f), aspect, 0.1f, 100.0f);
            // TAA (#523) draws each frame a fraction of a pixel aside, and it and motion blur need to know
            // what moves: both calls do nothing without them
            const mge::CameraMatrices camera = m_post->setCamera(mge::viewCamera(view, proj));
            m_renderer->setMotion(m_post->motion());

            if (m_renderer->begin(*frame->cmd, scene, width, height, glm::vec4(m_lighting.fogColor, 1.0f))) {
                m_renderer->setCamera(camera.viewProjection, eye);
                m_renderer->setLighting(m_lighting);
                m_renderer->draw(m_ground, glm::mat4(1.0f));
                m_renderer->draw(m_logs, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.12f, 0.0f)));
                const glm::vec3 comet(std::cos(m_time * 5.0f) * 3.9f, 2.0f, std::sin(m_time * 5.0f) * 3.9f);
                m_renderer->draw(m_comet, glm::translate(glm::mat4(1.0f), comet));
                for (int i = 0; i < 6; ++i) {
                    const float angle = float(i) * 1.0472f;
                    const glm::vec3 ring(std::cos(angle) * 5.0f, 0.0f, std::sin(angle) * 5.0f);
                    m_renderer->draw(m_pillar, glm::translate(glm::mat4(1.0f), ring + glm::vec3(0, 1.5f, 0)));
                    const float bob = 3.4f + 0.15f * std::sin(m_time * 2.0f + angle);
                    m_renderer->draw(m_crystal, glm::translate(glm::mat4(1.0f), ring + glm::vec3(0, bob, 0)));
                    const glm::vec3 cratePos = ring * 0.6f + glm::vec3(0, 0.45f, 0);
                    m_renderer->draw(m_crate, glm::rotate(glm::translate(glm::mat4(1.0f), cratePos),
                                                          m_time * 0.5f + angle, glm::vec3(0, 1, 0)));
                }
                const glm::mat4 inv = glm::inverse(view);
                m_particles->add(m_smoke, eye, glm::vec3(inv[0]), glm::vec3(inv[1]));
                m_particles->add(m_fire, eye, glm::vec3(inv[0]), glm::vec3(inv[1]));
                m_particles->flush(*m_renderer);
                m_renderer->end();
            }
            {
                MGE_PROFILE_SCOPE(profiler(), "postfx");
                m_post->setDepth(m_renderer->depthTexture(), proj); // SSAO (#366, in the modern preset)
                m_post->apply(*frame->cmd, frame->swapchain, m_time);
            }

            m_ui->begin(frame->width, frame->height, 1);
            const std::string line = std::string("POST-PROCESSING: ") + presetName(m_preset) +
                                     "   1 OFF  2 MODERN  3 PS1  4 CRT  5 FILM   ESC QUIT";
            m_ui->text({16.0f, 16.0f}, line, glm::vec4(0.95f), 1.0f);
            m_ui->flush(*frame->cmd, frame->swapchain);
        }

        void onShutdown() override {
            m_ground = {};
            m_crate = {};
            m_pillar = {};
            m_crystal = {};
            m_comet = {};
            m_logs = {};
            m_particles.reset();
            m_renderer.reset();
            m_post.reset();
            m_ui.reset();
        }

    private:
        void setPreset(Preset preset) {
            m_preset = preset;
            mge::PostSettings settings;
            if (preset == Preset::Modern) settings = mge::PostSettings::modern();
            if (preset == Preset::Film) {
                settings = mge::PostSettings::modern();
                settings.antialiasing = mge::Antialiasing::Taa;
                settings.motionBlur = 0.5f; // The shutter is open half of the frame, as in films
            }
            if (preset == Preset::Ps1 || preset == Preset::Crt) settings = mge::PostSettings::ps1();
            m_post->setSettings(settings);
            m_post->setPassEnabled(m_crtPass, preset == Preset::Crt);
        }

        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Post-processing";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        std::unique_ptr<mge::PostProcess> m_post;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::ParticleRenderer> m_particles;
        std::unique_ptr<mge::Renderer2D> m_ui;
        mge::GpuMesh m_ground;
        mge::GpuMesh m_crate;
        mge::GpuMesh m_pillar;
        mge::GpuMesh m_crystal;
        mge::GpuMesh m_comet;
        mge::GpuMesh m_logs;
        mge::ParticleEmitter m_fire;
        mge::ParticleEmitter m_smoke;
        mge::Lighting m_lighting;
        Preset m_preset = Preset::Modern;
        int m_crtPass = -1;
        float m_time = 0.0f;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new PostFxApp();
}
