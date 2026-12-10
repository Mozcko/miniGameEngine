// Catapult (#222): rigid bodies and a motorised hinge on mge_jolt. Space / South fires, R / North resets,
// Esc quits. CATAPULT_AUTOFIRE=1 fires after one second (smoke test); CATAPULT_CAPTURE=file.png saves frame
// CATAPULT_CAPTURE_FRAME (default 150) and quits.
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
            if (const char* path = std::getenv("CATAPULT_CAPTURE")) {
                m_capturePath = path;
                m_autoFire = true;
            }
            if (const char* frame = std::getenv("CATAPULT_CAPTURE_FRAME")) m_captureFrame = std::atoi(frame);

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
            if (!m_capturePath.empty() && time().frameCount() == std::uint64_t(m_captureFrame))
                capture(frame->width, frame->height);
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

        void capture(std::uint32_t width, std::uint32_t height) {
            mge::GpuDevice& device = m_gpu->device();
            const SDL_GPUTextureFormat format = m_gpu->swapchainFormat();
            mge::GpuTexture target = device.createRenderTarget(width, height, format);
            mge::CommandBuffer cmd = device.acquireCommandBuffer();
            render(cmd, target.get(), width, height);
            cmd.submitAndWait();
            const std::vector<std::uint8_t> pixels = device.downloadTexture(target, width, height);
            mge::Image image(width, height);
            const bool bgra = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM ||
                              format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
            for (std::uint32_t y = 0; y < height; ++y)
                for (std::uint32_t x = 0; x < width; ++x) {
                    const std::uint8_t* p = &pixels[(std::size_t(y) * width + x) * 4];
                    image.set(int(x), int(y),
                              {p[bgra ? 2 : 0] / 255.0f, p[1] / 255.0f, p[bgra ? 0 : 2] / 255.0f, 1.0f});
                }
            mge::writePng(image, m_capturePath);
            MGE_LOG_INFO("Catapult", "Captured ", m_capturePath);
            requestStop();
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
        std::string m_capturePath;
        int m_captureFrame = 150;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new CatapultApp();
}
