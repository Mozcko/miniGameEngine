// Particles demo (#213): a bonfire with smoke, sword-hit sparks every second (3D billboards, additive and
// alpha) and a 2D explosion in the HUD every two seconds (Batch2D). Zero assets.
#include <mge/core/Particles.h>
#include <mge/graphics/ParticleDraw.h>
#include <mge/mge.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <memory>

namespace {

    class ParticlesApp : public mge::Application {
    public:
        ParticlesApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            if (!m_platform || !m_gpu) return false;
            m_platform->actions().bind("Quit", mge::Key::Escape);

            mge::GpuDevice& device = m_gpu->device();
            m_renderer = std::make_unique<mge::MeshRenderer>(device, m_gpu->swapchainFormat());
            m_particles = std::make_unique<mge::ParticleRenderer>(device, m_gpu->swapchainFormat());
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            if (!m_renderer->valid() || !m_particles->valid() || !m_ui->valid()) return false;
            m_ground =
                device.uploadMesh(mge::primitives::plane(20.0f, 20.0f, 1, 1, {0.18f, 0.16f, 0.14f, 1.0f}));
            m_logs = device.uploadMesh(mge::primitives::box({1.2f, 0.25f, 1.2f}, {0.35f, 0.2f, 0.1f, 1.0f}));

            m_fire = mge::ParticleEmitter(mge::particles::fire());
            m_smoke = mge::ParticleEmitter(mge::particles::smoke());
            m_sparks = mge::ParticleEmitter(mge::particles::sparks());
            mge::ParticleEmitterDesc boom = mge::particles::explosion();
            boom.sizeMin = 4.0f; // 2D: units are HUD pixels / 10
            boom.sizeMax = 8.0f;
            m_explosion = mge::ParticleEmitter(boom);

            m_lighting.sunColor = glm::vec3(0.15f, 0.15f, 0.2f);
            m_lighting.skyAmbient = glm::vec3(0.2f, 0.2f, 0.3f);
            m_lighting.groundAmbient = glm::vec3(0.1f);
            m_lighting.fog = false;
            return true;
        }

        void onFixedUpdate(float dt) override {
            m_time += dt;
            m_fire.update(dt, {0.0f, 0.3f, 0.0f});
            m_smoke.update(dt, {0.0f, 1.2f, 0.0f});
            // A sword hits the anvil every second
            if (std::fmod(m_time, 1.0f) < dt) {
                m_sparks.play();
            }
            m_sparks.update(dt, {2.5f, 0.8f, 0.5f}, glm::angleAxis(glm::radians(-30.0f), glm::vec3(0, 0, 1)));
            if (std::fmod(m_time, 2.0f) < dt) {
                m_explosion.clear();
                m_explosion.play();
            }
            m_explosion.update(dt);
        }

        void onUpdate(float) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            const float aspect = float(frame->width) / float(frame->height > 0 ? frame->height : 1);
            const glm::vec3 eye(0.0f, 3.0f, 8.0f), target(0.5f, 1.0f, 0.0f);
            const glm::mat4 view = glm::lookAt(eye, target, glm::vec3(0, 1, 0));
            const glm::mat4 proj = glm::perspectiveRH_ZO(glm::radians(55.0f), aspect, 0.1f, 100.0f);
            if (m_renderer->begin(*frame->cmd, frame->swapchain, frame->width, frame->height,
                                  glm::vec4(0.03f, 0.03f, 0.06f, 1.0f))) {
                m_renderer->setCamera(proj * view, eye);
                m_renderer->setLighting(m_lighting);
                m_renderer->draw(m_ground, glm::mat4(1.0f));
                m_renderer->draw(m_logs, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.12f, 0.0f)));
                const glm::mat4 inv = glm::inverse(view);
                const glm::vec3 right(inv[0]), up(inv[1]);
                m_particles->add(m_smoke, eye, right, up);
                m_particles->add(m_fire, eye, right, up);
                m_particles->add(m_sparks, eye, right, up);
                m_particles->flush(*m_renderer);
                m_renderer->end();
            }
            m_ui->begin(frame->width, frame->height, 1);
            mge::ParticleDraw2DOptions options;
            options.pixelsPerUnit = 10.0f;
            options.offset = {float(frame->width) - 140.0f, 140.0f};
            mge::drawParticles2D(*m_ui, m_explosion, options);
            m_ui->text({16.0f, 16.0f}, "PARTICLES: BONFIRE + SMOKE, SWORD SPARKS, 2D EXPLOSION   ESC QUIT",
                       glm::vec4(0.9f), 1.0f);
            m_ui->flush(*frame->cmd, frame->swapchain);
        }

        void onShutdown() override {
            m_ground = {};
            m_logs = {};
            m_particles.reset();
            m_renderer.reset();
            m_ui.reset();
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Particles";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::ParticleRenderer> m_particles;
        std::unique_ptr<mge::Renderer2D> m_ui;
        mge::GpuMesh m_ground;
        mge::GpuMesh m_logs;
        mge::ParticleEmitter m_fire;
        mge::ParticleEmitter m_smoke;
        mge::ParticleEmitter m_sparks;
        mge::ParticleEmitter m_explosion;
        mge::Lighting m_lighting;
        float m_time = 0.0f;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new ParticlesApp();
}
