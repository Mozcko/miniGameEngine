// Physics puzzle (#510): take away the wood and cut the ropes until the golden ball rests on the green pad.
// Everything is drawn with Renderer2D and every sound is synthesized: there are no files. The rules are in
// GoldenDrop (headless, tested in tests/examples/test_golden_drop.cpp).
// Left click: remove or cut, R: again, N / P: next and previous level, Esc: quit.
// GOLDEN_DROP_LEVEL=1..4 starts at that level.
#include <examples/golden_drop/GoldenDrop.h>
#include <mge/mge.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>

namespace {

    using golden_drop::Material;
    using golden_drop::Puzzle;
    using golden_drop::State;

    const glm::vec4 kSky(0.13f, 0.16f, 0.24f, 1.0f);
    const glm::vec4 kGround(0.28f, 0.20f, 0.18f, 1.0f);
    const glm::vec4 kPad(0.36f, 0.80f, 0.45f, 1.0f);
    const glm::vec4 kRope(0.86f, 0.77f, 0.58f, 1.0f);
    const glm::vec4 kText(0.95f, 0.95f, 0.98f, 1.0f);

    glm::vec4 colorOf(Material material) {
        switch (material) {
        case Material::Wood: return {0.76f, 0.51f, 0.29f, 1.0f};
        case Material::Iron: return {0.48f, 0.54f, 0.63f, 1.0f};
        case Material::Gold: break;
        }
        return {1.0f, 0.79f, 0.24f, 1.0f};
    }

    class GoldenDropApp : public mge::Application {
    public:
        GoldenDropApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
            addModule<mge::AudioModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            m_audio = getModule<mge::AudioModule>();
            m_clickSound = m_audio->addSfx(mge::sfx::click(1));
            m_winSound = m_audio->addSfx(mge::sfx::powerUp(2));
            m_loseSound = m_audio->addSfx(mge::sfx::hurt(3));

            mge::ActionMap& actions = m_platform->actions();
            actions.bind("Take", mge::MouseButton::Left);
            actions.bind("Again", mge::Key::R);
            actions.bind("Next", mge::Key::N);
            actions.bind("Previous", mge::Key::P);
            actions.bind("Quit", mge::Key::Escape);

            m_ui = std::make_unique<mge::Renderer2D>(m_gpu->device(), m_gpu->swapchainFormat());
            const char* level = std::getenv("GOLDEN_DROP_LEVEL");
            start(level ? std::atoi(level) - 1 : 0);
            return m_ui->valid();
        }

        void onShutdown() override { m_ui.reset(); }

        void onUpdate(float /*dt*/) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Again")) start(m_level);
            if (m_platform->wasActionPressed("Next")) start(m_level + 1);
            if (m_platform->wasActionPressed("Previous")) start(m_level - 1);
            if (!m_platform->wasActionPressed("Take")) return;
            if (m_puzzle->state() != State::Playing) {
                start(m_puzzle->state() == State::Won ? m_level + 1 : m_level);
                return;
            }
            const mge::Vec2f mouse = m_platform->input().mousePosition();
            if (m_puzzle->click((glm::vec2(mouse.x, mouse.y) * m_pixelsPerPoint - m_corner) / m_scale)) {
                m_audio->play(m_clickSound, 0.6f);
            }
        }

        void onFixedUpdate(float dt) override {
            const State before = m_puzzle->state();
            m_puzzle->step(dt);
            if (m_puzzle->state() != before) {
                m_audio->play(m_puzzle->state() == State::Won ? m_winSound : m_loseSound, 0.7f);
            }
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            const glm::vec2 window(frame->width, frame->height);
            m_pixelsPerPoint = frame->displayScale;
            m_scale = std::min(window.x / golden_drop::kField.x, window.y / golden_drop::kField.y);
            m_corner = (window - golden_drop::kField * m_scale) * 0.5f;

            m_ui->begin(frame->width, frame->height);
            m_ui->rect({0.0f, 0.0f}, window, kSky);
            const float ground = toScreen({0.0f, golden_drop::kGroundLevel}).y;
            m_ui->rect({0.0f, ground}, {window.x, window.y - ground}, kGround);
            drawPuzzle(static_cast<float>(time().alpha()));
            drawText(window);
            m_ui->flush(*frame->cmd, frame->swapchain);
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "Golden drop";
            config.width = 1200;
            config.height = 720;
            return config;
        }

        void start(int level) {
            m_level = (level + golden_drop::kLevelCount) % golden_drop::kLevelCount;
            m_puzzle = std::make_unique<Puzzle>(m_level);
        }

        glm::vec2 toScreen(const glm::vec2& p) const { return m_corner + p * m_scale; }

        void drawPuzzle(float alpha) {
            for (const golden_drop::Rope& rope : m_puzzle->ropes()) {
                const glm::vec2 end = m_puzzle->pose(rope.load, alpha).position;
                m_ui->line(toScreen(rope.top), toScreen(end), kRope, 0.07f * m_scale);
                m_ui->circle(toScreen(rope.top), 0.13f * m_scale, colorOf(Material::Iron));
            }
            for (const golden_drop::Piece& piece : m_puzzle->pieces()) {
                const golden_drop::Pose pose = m_puzzle->pose(piece.entity, alpha);
                drawShape(m_puzzle->shape(piece.entity), pose, colorOf(piece.material));
            }
            const mge::Rect2& pad = m_puzzle->pad();
            m_ui->rect(toScreen(pad.min), glm::vec2(pad.size().x, 0.12f) * m_scale, kPad);
        }

        // Filled with its color inside a darker outline
        void drawShape(const mge::Collider2D& shape, const golden_drop::Pose& pose, const glm::vec4& color) {
            const glm::vec4 dark(glm::vec3(color) * 0.6f, 1.0f);
            const float edge = 0.06f * m_scale;
            const glm::vec2 center = toScreen(pose.position);
            const glm::vec2 right(std::cos(pose.angle), std::sin(pose.angle));
            const glm::vec2 down(-right.y, right.x);
            if (shape.shape == mge::Shape2DType::Circle) {
                const float radius = shape.radius * m_scale;
                m_ui->circle(center, radius, dark);
                m_ui->circle(center, radius - edge, color);
                m_ui->line(center, center + right * (radius - edge), dark, edge); // To see it roll
                return;
            }
            std::array<glm::vec2, mge::ConvexPolygon2D::kMaxPoints> corners = shape.corners.points;
            std::uint32_t count = shape.corners.count;
            if (shape.shape == mge::Shape2DType::Box) {
                const glm::vec2 h = shape.halfExtents;
                corners = {glm::vec2(-h.x, -h.y), glm::vec2(h.x, -h.y), h, glm::vec2(-h.x, h.y)};
                count = 4;
            }
            for (std::uint32_t i = 0; i < count; ++i) {
                corners[i] = center + (right * corners[i].x + down * corners[i].y) * m_scale;
            }
            m_ui->polygon(corners.data(), count, color);
            for (std::uint32_t i = 0; i < count; ++i) {
                m_ui->line(corners[i], corners[(i + 1) % count], dark, edge);
            }
        }

        void drawText(const glm::vec2& window) {
            const float size = std::max(std::round(m_scale / 24.0f), 1.0f);
            const float line = 14.0f * size;
            const std::string title =
                "Level " + std::to_string(m_level + 1) + " of " + std::to_string(golden_drop::kLevelCount);
            m_ui->text({line, line}, title, kText * glm::vec4(1.0f, 1.0f, 1.0f, 0.6f), size);
            m_ui->text({line, 2.2f * line}, "R: again   N, P: levels",
                       kText * glm::vec4(1.0f, 1.0f, 1.0f, 0.6f), std::max(size - 1.0f, 1.0f));
            m_ui->text({line, window.y - 1.1f * line}, m_puzzle->hint(), kText, size); // On the ground
            if (m_puzzle->state() == State::Playing) return;
            const bool won = m_puzzle->state() == State::Won;
            const std::string message = won ? "It's there! Clicks: " + std::to_string(m_puzzle->clicks())
                                            : std::string("Lost. Click to try again");
            const float width = 8.0f * 2.0f * size * static_cast<float>(message.size());
            const glm::vec2 at((window.x - width) * 0.5f, window.y * 0.4f);
            m_ui->rect(at - glm::vec2(line), glm::vec2(width, 16.0f * size) + 2.0f * line,
                       {0.0f, 0.0f, 0.0f, 0.6f});
            m_ui->text(at, message, won ? kPad : colorOf(Material::Gold), 2.0f * size);
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        std::unique_ptr<mge::Renderer2D> m_ui;
        mge::SampleId m_clickSound = mge::kInvalidSample;
        mge::SampleId m_winSound = mge::kInvalidSample;
        mge::SampleId m_loseSound = mge::kInvalidSample;

        std::unique_ptr<Puzzle> m_puzzle;
        int m_level = 0;
        float m_scale = 1.0f; // Pixels per unit
        float m_pixelsPerPoint = 1.0f;
        glm::vec2 m_corner{0.0f}; // Of the field, in pixels
    };

} // namespace

mge::Application* mge::createApplication() {
    return new GoldenDropApp();
}
