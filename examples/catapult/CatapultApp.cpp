// Catapult (#222): rigid bodies and a motorised hinge on mge_jolt. Space / South fires, R / North resets,
// Esc quits. CATAPULT_AUTOFIRE=1 fires after one second (smoke test). Screenshots: `mge capture --frames 150`
// (MGE_CAPTURE, which also turns autofire on).
#include <examples/catapult/Catapult.h>
#include <mge/mge.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdlib>
#include <map>
#include <memory>
#include <string>

namespace {

    class CatapultApp : public mge::Application {
    public:
        CatapultApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            if (!m_platform || !m_gpu) return false;
            auto& actions = m_platform->actions();
            actions.bind("Fire", mge::Key::Space);
            actions.bind("Fire", mge::GamepadButton::South);
            actions.bind("Reset", mge::Key::R);
            actions.bind("Reset", mge::GamepadButton::North);
            actions.bind("Quit", mge::Key::Escape);
            m_autoFire = std::getenv("CATAPULT_AUTOFIRE") != nullptr;
            if (std::getenv("MGE_CAPTURE"))
                m_autoFire = true; // Engine frame capture (#357): show a shot in flight

            mge::GpuDevice& device = m_gpu->device();
            m_renderer = std::make_unique<mge::MeshRenderer>(device, m_gpu->swapchainFormat());
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            if (!m_renderer->valid() || !m_ui->valid()) return false;
            mge::ShadowSettings shadows;
            shadows.enabled = true;
            shadows.maxDistance = 70.0f;
            m_shadows = std::make_unique<mge::ShadowMap>(device, shadows);
            if (!m_shadows->valid()) m_shadows.reset();
            m_box = device.uploadMesh(mge::primitives::box(glm::vec3(1.0f)));
            m_ball = device.uploadMesh(mge::primitives::uvSphere(0.5f, 24, 16));

            m_lighting.sunDirection = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.35f));
            m_lighting.sunColor = glm::vec3(1.0f, 0.95f, 0.85f);
            m_lighting.skyAmbient = glm::vec3(0.45f, 0.5f, 0.6f);
            m_lighting.groundAmbient = glm::vec3(0.2f, 0.18f, 0.15f);
            m_lighting.fog = true;
            m_lighting.fogColor = glm::vec3(0.62f, 0.75f, 0.9f);
            m_lighting.fogStart = 60.0f;
            m_lighting.fogEnd = 140.0f;
            return true;
        }

        void onFixedUpdate(float) override {
            if (m_autoFire && time().fixedStepCount() == 60) m_scene.fire();
            m_scene.step();
        }

        void onUpdate(float) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Fire")) m_scene.fire();
            if (m_platform->wasActionPressed("Reset")) m_scene.reset();
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            render(*frame->cmd, frame->swapchain, frame->width, frame->height);
        }

        void onShutdown() override {
            m_tinted.clear();
            m_box = {};
            m_ball = {};
            m_shadows.reset();
            m_ui.reset();
            m_renderer.reset();
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Catapult (Jolt)";
            config.width = 1280;
            config.height = 720;
            config.tickRate = 1.0 / catapult::Scene::kStep;
            return config;
        }

        glm::mat4 modelOf(const catapult::Part& part) {
            mge::JoltWorld& physics = m_scene.physics();
            return glm::translate(glm::mat4(1.0f), physics.position(part.body)) *
                   glm::mat4_cast(physics.rotation(part.body)) * glm::scale(glm::mat4(1.0f), part.size);
        }

        void render(mge::CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                    std::uint32_t height) {
            const float aspect = float(width) / float(height > 0 ? height : 1);
            // Side view; follows the stone while it flies
            const float follow = glm::clamp(m_scene.stoneRange(), 0.0f, 26.0f);
            const glm::vec3 look(4.0f + follow * 0.6f, 3.0f, 0.0f);
            const glm::vec3 eye = look + glm::vec3(-6.0f, 5.0f, 24.0f);
            const glm::mat4 view = glm::lookAt(eye, look, glm::vec3(0, 1, 0));
            const float fov = glm::radians(50.0f);
            const glm::mat4 viewProj = glm::perspectiveRH_ZO(fov, aspect, 0.1f, 200.0f) * view;

            if (m_shadows) {
                const mge::ShadowCascades cascades = mge::computeShadowCascades(
                    view, fov, aspect, 0.1f, m_lighting.sunDirection, m_shadows->settings());
                m_shadows->render(cmd, cascades, [&](mge::ShadowPass& pass) {
                    for (const catapult::Part& part : m_scene.parts())
                        if (part.size.x < 50.0f) pass.draw(part.sphere ? m_ball : m_box, modelOf(part));
                });
            }
            m_renderer->setShadows(m_shadows.get());
            if (m_renderer->begin(cmd, target, width, height, glm::vec4(m_lighting.fogColor, 1.0f))) {
                m_renderer->setCamera(viewProj, eye);
                m_renderer->setLighting(m_lighting);
                for (const catapult::Part& part : m_scene.parts()) {
                    mge::MeshMaterial material;
                    material.detailScale = 2.0f;
                    material.detailStrength = 0.15f;
                    drawTinted(part.sphere ? m_ball : m_box, modelOf(part), part.color, material);
                }
                m_renderer->end();
            }
            m_ui->begin(width, height, 1.0f);
            m_ui->text({16.0f, 16.0f}, "CATAPULT (JOLT PHYSICS)", glm::vec4(1.0f), 2.0f);
            m_ui->text({16.0f, 44.0f}, m_scene.fired() ? "R: RESET" : "SPACE: FIRE   R: RESET   ESC: QUIT",
                       glm::vec4(0.9f), 1.0f);
            m_ui->text({16.0f, 60.0f},
                       "CRATES KNOCKED: " + std::to_string(m_scene.cratesKnocked()) + " / " +
                           std::to_string(m_scene.crateCount()),
                       glm::vec4(1.0f, 0.9f, 0.5f, 1.0f), 1.0f);
            m_ui->flush(cmd, target);
        }

        // One mesh per colour, cached (the meshes are white; colours live in the vertices)
        void drawTinted(const mge::GpuMesh& base, const glm::mat4& model, const glm::vec4& color,
                        const mge::MeshMaterial& material) {
            const bool sphere = &base == &m_ball;
            const std::string key = std::string(sphere ? "s" : "b") + std::to_string(int(color.r * 255)) +
                                    "," + std::to_string(int(color.g * 255)) + "," +
                                    std::to_string(int(color.b * 255));
            auto it = m_tinted.find(key);
            if (it == m_tinted.end()) {
                const mge::MeshData mesh = sphere ? mge::primitives::uvSphere(0.5f, 24, 16, color)
                                                  : mge::primitives::box(glm::vec3(1.0f), color);
                it = m_tinted.emplace(key, m_gpu->device().uploadMesh(mesh)).first;
            }
            m_renderer->draw(it->second, model, nullptr, mge::MeshPass::Opaque, material);
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        catapult::Scene m_scene;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::Renderer2D> m_ui;
        std::unique_ptr<mge::ShadowMap> m_shadows;
        mge::GpuMesh m_box, m_ball;
        std::map<std::string, mge::GpuMesh> m_tinted;
        mge::Lighting m_lighting;
        bool m_autoFire = false;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new CatapultApp();
}
