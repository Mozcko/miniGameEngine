// net_arena view (#376): play the arena in a window. WASD moves, the mouse aims, left click / Space fires,
// Esc quits. With NET_ARENA_HOST=host:port it joins a dedicated server (NET_ARENA=server); otherwise it runs
// a server and one bot in-process over a simulated 100 ms link, so lag compensation is in play either way.
#include <examples/net_arena/Arena.h>
#include <mge/mge.h>
#include <mge/net/NetSimulator.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

namespace {

    class ArenaView : public mge::Application {
    public:
        ArenaView() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            if (!m_platform || !m_gpu) return false;
            auto& actions = m_platform->actions();
            actions.bindAxis("MoveX", mge::Key::D, mge::Key::A);
            actions.bindAxis("MoveZ", mge::Key::W, mge::Key::S);
            actions.bind("Fire", mge::MouseButton::Left);
            actions.bind("Fire", mge::Key::Space);
            actions.bind("Quit", mge::Key::Escape);
            m_platform->setCursorLocked(true);

            mge::net::ReplicationConfig replication;
            replication.compactTransforms = true;
            const char* host = std::getenv("NET_ARENA_HOST");
            if (host && *host) {
                const auto address = mge::net::Address::parse(host);
                m_transports.push_back(mge::net::UdpTransport::open());
                if (!address || !m_transports.back()) return false;
                m_player = std::make_unique<arena::Bot>(*m_transports.back(), *address, 0, replication);
            } else {
                m_simulator = std::make_unique<mge::net::NetSimulator>(376);
                m_simulator->setConditions({100.0f, 10.0f, 0.01f, 0.0f});
                m_transports.push_back(m_simulator->createEndpoint(4000));
                m_server = std::make_unique<arena::Server>(*m_transports.back(), replication);
                m_transports.push_back(m_simulator->createEndpoint(5000));
                m_player = std::make_unique<arena::Bot>(*m_transports.back(),
                                                        mge::net::Address::loopback(4000), 0, replication);
                m_transports.push_back(m_simulator->createEndpoint(5001));
                m_bot = std::make_unique<arena::Bot>(*m_transports.back(), mge::net::Address::loopback(4000),
                                                     2, replication);
            }

            mge::GpuDevice& device = m_gpu->device();
            m_renderer = std::make_unique<mge::MeshRenderer>(device, m_gpu->swapchainFormat());
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            if (!m_renderer->valid() || !m_ui->valid()) return false;
            const float side = arena::kHalfSize * 2.0f;
            m_floor = device.uploadMesh(mge::primitives::box({side, 0.2f, side}, {0.3f, 0.34f, 0.38f, 1.0f}));
            const float cylinder = arena::kHeight - 2.0f * arena::kRadius;
            m_other = device.uploadMesh(
                mge::primitives::capsule(arena::kRadius, cylinder, 24, 6, {1, 0.4f, 0.3f, 1}));
            m_lighting.sunDirection = glm::normalize(glm::vec3(-0.3f, -1.0f, -0.5f));
            m_lighting.skyAmbient = glm::vec3(0.45f, 0.5f, 0.6f);
            m_lighting.groundAmbient = glm::vec3(0.2f, 0.2f, 0.22f);
            return true;
        }

        void onUpdate(float) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            const mge::Vec2f look = m_platform->input().mouseDelta();
            m_yaw -= look.x * 0.0025f;
            m_pitch = glm::clamp(m_pitch - look.y * 0.0025f, -1.2f, 1.2f);
            if (m_platform->wasActionPressed("Fire")) m_fire = true;
        }

        void onFixedUpdate(float dt) override {
            if (m_simulator) m_simulator->advance(dt);
            m_now += dt;
            const double now = m_simulator ? m_simulator->now() : m_now;
            if (m_server) m_server->update(now, dt);
            // Movement relative to where the camera looks
            const float forward = m_platform->axis("MoveZ"), strafe = m_platform->axis("MoveX");
            arena::Input input;
            input.moveX = std::sin(m_yaw) * forward - std::cos(m_yaw) * strafe;
            input.moveZ = std::cos(m_yaw) * forward + std::sin(m_yaw) * strafe;
            input.yaw = m_yaw;
            input.pitch = m_pitch;
            input.fire = std::exchange(m_fire, false);
            m_player->update(now, dt, &input);
            if (m_bot) m_bot->update(now, dt);
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            const std::uint32_t width = frame->width, height = frame->height;
            mge::Registry& registry = m_player->registry();
            const mge::Entity self = m_player->self();
            glm::vec3 eye(0.0f, arena::kEyeHeight, -arena::kHalfSize);
            if (!self.isNull())
                eye = registry.get<mge::Transform>(self).position + glm::vec3(0.0f, arena::kEyeHeight, 0.0f);
            const glm::mat4 view = glm::lookAt(eye, eye + arena::aimDirection(m_yaw, m_pitch), {0, 1, 0});
            const float aspect = float(width) / float(height > 0 ? height : 1);
            const glm::mat4 viewProj =
                glm::perspectiveRH_ZO(glm::radians(70.0f), aspect, 0.05f, 100.0f) * view;
            if (m_renderer->begin(*frame->cmd, frame->swapchain, width, height,
                                  {0.55f, 0.68f, 0.85f, 1.0f})) {
                m_renderer->setCamera(viewProj, eye);
                m_renderer->setLighting(m_lighting);
                m_renderer->draw(m_floor, glm::translate(glm::mat4(1.0f), {0.0f, -0.1f, 0.0f}));
                registry.each<mge::net::NetworkId, mge::Transform>(
                    [&](mge::Entity e, mge::net::NetworkId&, mge::Transform& t) {
                        if (e == self) return; // First person
                        const glm::mat4 model = glm::translate(
                            glm::mat4(1.0f), t.position + glm::vec3(0.0f, arena::kHeight * 0.5f, 0.0f));
                        m_renderer->draw(m_other, model);
                    });
                m_renderer->end();
            }
            m_ui->begin(width, height, 1.0f);
            const glm::vec2 centre(float(width) * 0.5f, float(height) * 0.5f);
            m_ui->rect({centre.x - 8.0f, centre.y - 1.0f}, {16.0f, 2.0f}, glm::vec4(1.0f));
            m_ui->rect({centre.x - 1.0f, centre.y - 8.0f}, {2.0f, 16.0f}, glm::vec4(1.0f));
            m_ui->text({16.0f, 16.0f}, "NET ARENA  WASD MOVE  MOUSE AIM  CLICK FIRE  ESC QUIT",
                       glm::vec4(1.0f), 1.0f);
            m_ui->text({16.0f, 32.0f},
                       "HITS " + std::to_string(m_player->confirmedHits()) + " / " +
                           std::to_string(m_player->shots()) + " SHOTS",
                       {1.0f, 0.9f, 0.5f, 1.0f}, 2.0f);
            m_ui->flush(*frame->cmd, frame->swapchain);
        }

        void onShutdown() override {
            m_floor = {};
            m_other = {};
            m_ui.reset();
            m_renderer.reset();
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Net Arena";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        std::unique_ptr<mge::net::NetSimulator> m_simulator;
        std::vector<std::unique_ptr<mge::net::Transport>> m_transports;
        std::unique_ptr<arena::Server> m_server;
        std::unique_ptr<arena::Bot> m_player, m_bot;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::Renderer2D> m_ui;
        mge::GpuMesh m_floor, m_other;
        mge::Lighting m_lighting;
        float m_yaw = 0.0f, m_pitch = 0.0f;
        bool m_fire = false;
        double m_now = 0.0;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new ArenaView();
}
