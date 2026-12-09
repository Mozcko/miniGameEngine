// Zero-asset Breakout (#234): coloured rects and the built-in font through Renderer2D, synthesized sounds.
// The rules live in BreakoutLogic (headless, tested in tests/examples/test_breakout.cpp).
// A/D or arrows: move, Space: launch, P: pause, R: restart, F1: performance, Esc: quit.
// Gamepad: left stick moves, South (A/Cross) launches, Start pauses, Back restarts.
// BREAKOUT_DEMO=1 lets the autopilot play.
#include <examples/breakout/BreakoutLogic.h>
#include <mge/mge.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>

namespace {
    using breakout::Breakout;
    using breakout::GameState;

    const std::array<glm::vec4, breakout::kBrickRows> kRowColors = {
        glm::vec4(0.93f, 0.33f, 0.36f, 1.0f), glm::vec4(0.96f, 0.56f, 0.27f, 1.0f),
        glm::vec4(0.98f, 0.82f, 0.30f, 1.0f), glm::vec4(0.45f, 0.80f, 0.40f, 1.0f),
        glm::vec4(0.31f, 0.67f, 0.93f, 1.0f), glm::vec4(0.62f, 0.47f, 0.90f, 1.0f)};

    class BreakoutApp : public mge::Application {
    public:
        BreakoutApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
            addModule<mge::AudioModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            m_audio = getModule<mge::AudioModule>();
            m_sounds.wall = m_audio->addSfx(mge::sfx::click(1));
            m_sounds.paddle = m_audio->addSfx(mge::sfx::click(2));
            m_sounds.brick = m_audio->addSfx(mge::sfx::coin(3));
            m_sounds.lifeLost = m_audio->addSfx(mge::sfx::hurt(4));
            m_sounds.won = m_audio->addSfx(mge::sfx::powerUp(5));
            m_sounds.lost = m_audio->addSfx(mge::sfx::explosion(6));

            mge::ActionMap& actions = m_platform->actions();
            actions.bindAxis("Move", mge::Key::D, mge::Key::A);
            actions.bindAxis("Move", mge::Key::Right, mge::Key::Left);
            actions.bind("Launch", mge::Key::Space);
            actions.bind("Pause", mge::Key::P);
            actions.bind("Restart", mge::Key::R);
            actions.bind("Overlay", mge::Key::F1);
            actions.bind("Quit", mge::Key::Escape);
            // Gamepad (#206)
            actions.bindAxis("Move", mge::GamepadAxis::LeftX);
            actions.bind("Launch", mge::GamepadButton::South);
            actions.bind("Pause", mge::GamepadButton::Start);
            actions.bind("Restart", mge::GamepadButton::Back);

            const char* demo = std::getenv("BREAKOUT_DEMO");
            m_demo = demo && std::string(demo) == "1";

            m_ui = std::make_unique<mge::Renderer2D>(m_gpu->device(), m_gpu->swapchainFormat());
            if (!m_ui->valid()) return false;
            m_overlay.setVisible(false);
            MGE_LOG_INFO("Breakout",
                         "A/D: move, Space: launch, P: pause, R: restart, F1: performance, Esc: quit");
            return true;
        }

        void onShutdown() override { m_ui.reset(); }

        void onUpdate(float /*dt*/) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Overlay")) m_overlay.toggle();
            // Edge-triggered actions are latched here and consumed on the next fixed step
            m_pendingLaunch = m_pendingLaunch || m_platform->wasActionPressed("Launch");
            m_pendingPause = m_pendingPause || m_platform->wasActionPressed("Pause");
            m_pendingRestart = m_pendingRestart || m_platform->wasActionPressed("Restart");
        }

        void onFixedUpdate(float dt) override {
            breakout::Input input = m_demo ? breakout::autopilot(m_game) : breakout::Input{};
            if (!m_demo) {
                input.move = m_platform->axis("Move");
                input.launch = m_pendingLaunch;
            }
            input.pause = m_pendingPause;
            input.restart = m_pendingRestart;
            m_pendingLaunch = m_pendingPause = m_pendingRestart = false;

            const breakout::StepEvents events = m_game.step(input, dt);
            if (events.wallBounces > 0) m_audio->play(m_sounds.wall, 0.3f);
            if (events.paddleBounce) m_audio->play(m_sounds.paddle, 0.5f);
            if (events.bricksHit > 0) m_audio->play(m_sounds.brick, 0.4f);
            if (events.lifeLost && !events.lost) m_audio->play(m_sounds.lifeLost, 0.6f);
            if (events.won) m_audio->play(m_sounds.won, 0.7f);
            if (events.lost) m_audio->play(m_sounds.lost, 0.7f);
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            // Integer scale that fits the field, centred (letterboxed)
            const float fit = std::min(static_cast<float>(frame->width) / breakout::kFieldWidth,
                                       static_cast<float>(frame->height) / breakout::kFieldHeight);
            const float scale = std::max(1.0f, std::floor(fit));
            m_ui->begin(frame->width, frame->height, scale);
            const glm::vec2 offset =
                glm::floor((m_ui->size() - glm::vec2(breakout::kFieldWidth, breakout::kFieldHeight)) * 0.5f);
            drawScene(offset);
            m_overlay.addFrame(time().unscaledDelta() * 1000.0f, frame->acquireMs);
            m_overlay.draw(*m_ui, {8.0f, 28.0f});
            m_ui->flush(*frame->cmd, frame->swapchain);
        }

    private:
        void drawScene(const glm::vec2& offset) {
            mge::Renderer2D& ui = *m_ui;
            ui.rect({0.0f, 0.0f}, ui.size(), {0.02f, 0.02f, 0.04f, 1.0f});
            ui.rect(offset, {breakout::kFieldWidth, breakout::kFieldHeight}, {0.07f, 0.08f, 0.13f, 1.0f});

            for (const breakout::Brick& brick : m_game.bricks()) {
                glm::vec4 color = kRowColors[static_cast<std::size_t>(brick.row)];
                if (brick.row == 0 && brick.hits == 1) color = glm::mix(color, glm::vec4(1.0f), 0.45f);
                ui.rect(offset + brick.box.min, brick.box.size(), color);
                ui.rect(offset + brick.box.min, {brick.box.size().x, 2.0f},
                        glm::mix(color, glm::vec4(1.0f), 0.3f));
            }

            const breakout::Box paddle = m_game.paddleBox();
            ui.rect(offset + paddle.min, paddle.size(), {0.85f, 0.88f, 0.95f, 1.0f});

            const glm::vec2 ball = m_game.ballPosition();
            if (m_game.state() != GameState::Lost) {
                const glm::vec2 r(breakout::kBallRadius);
                ui.rect(offset + ball - r, r * 2.0f, {1.0f, 1.0f, 1.0f, 1.0f});
            }

            const glm::vec4 hud(0.9f, 0.9f, 0.95f, 1.0f);
            ui.text(offset + glm::vec2(8.0f, 12.0f), "SCORE " + std::to_string(m_game.score()), hud);
            const std::string lives = "LIVES " + std::to_string(m_game.lives());
            ui.text(offset + glm::vec2(breakout::kFieldWidth - 8.0f - 8.0f * static_cast<float>(lives.size()),
                                       12.0f),
                    lives, hud);

            const char* message = nullptr;
            if (m_game.paused())
                message = "PAUSED";
            else if (m_game.state() == GameState::Serving)
                message = m_demo ? "DEMO" : "SPACE TO LAUNCH";
            else if (m_game.state() == GameState::Won)
                message = "YOU WIN!  R TO RESTART";
            else if (m_game.state() == GameState::Lost)
                message = "GAME OVER  R TO RESTART";
            if (message) {
                const float width = 8.0f * 2.0f * static_cast<float>(std::string(message).size());
                ui.text(offset + glm::vec2((breakout::kFieldWidth - width) * 0.5f, 250.0f), message,
                        {1.0f, 0.95f, 0.6f, 1.0f}, 2.0f);
            }
        }

        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Breakout";
            config.width = 960;
            config.height = 720;
            return config;
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        struct Sounds {
            mge::SampleId wall = mge::kInvalidSample;
            mge::SampleId paddle = mge::kInvalidSample;
            mge::SampleId brick = mge::kInvalidSample;
            mge::SampleId lifeLost = mge::kInvalidSample;
            mge::SampleId won = mge::kInvalidSample;
            mge::SampleId lost = mge::kInvalidSample;
        };
        Sounds m_sounds;
        std::unique_ptr<mge::Renderer2D> m_ui;
        mge::DebugOverlay m_overlay;
        Breakout m_game;
        bool m_demo = false;
        bool m_pendingLaunch = false;
        bool m_pendingPause = false;
        bool m_pendingRestart = false;
    };
}

mge::Application* mge::createApplication() {
    return new BreakoutApp();
}
