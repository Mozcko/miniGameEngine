// Paper stage (#534): two foxes cut out of paper in a little theatre. Each one is a RigPlayer2D: a skeleton
// with pictures, meshes that bend (tail, scarf), feet that IK keeps on the ground, clips that blend and a
// wave that plays over them. They come from assets/rigs/fox_ske.json, a DragonBones file. A / D or left
// stick: run, Space / A button: jump, E / X button: wave, C: the other colours, mouse: where the fox looks,
// Esc: quit. Until something is pressed, the fox does it all by itself.
#include <mge/mge.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace {

    constexpr glm::vec2 kStage{800.0f, 450.0f}; // What is seen of the world, in the units of the foxes
    constexpr float kFloor = 385.0f;
    constexpr float kRunSpeed = 230.0f;
    constexpr float kJumpSpeed = 520.0f;
    constexpr float kGravity = 1500.0f;

    // The head's bone points up, from the neck between the ears; its eyes look to the front
    constexpr float kEyes = 1.3f;

    struct Fox {
        mge::RigPlayer2D rig;
        glm::vec2 position{0.0f, kFloor};
        glm::vec2 velocity{0.0f};
        float facing = 1.0f;
        bool onFloor = true;

        mge::RigDraw draw() const {
            mge::RigDraw where;
            where.position = position;
            where.scale = {facing, 1.0f};
            return where;
        }
        glm::vec2 worldOf(const glm::vec2& point) const {
            return mge::transformPoint2D(draw().place(), point);
        }

        void lookAt(const glm::vec2& world, float weight) {
            mge::RigGoal2D goal;
            goal.target = mge::transformPoint2D(mge::inverse2D(draw().place()), world);
            goal.facing = kEyes;
            goal.maxTurn = 0.6f;
            goal.weight = weight;
            rig.setGoal("head", goal);
        }
        void wave() {
            mge::RigPlay2D over;
            over.layer = 1;
            rig.play("wave", over);
        }
    };

    struct Orders {
        float run = 0.0f;
        bool jump = false;
        bool wave = false;
    };

    // What the fox does while nobody plays
    Orders act(float time) {
        const float t = std::fmod(time, 14.0f);
        const auto passes = [&](float at) { return t >= at && t < at + 0.05f; };
        Orders orders;
        if (t > 1.0f && t < 2.3f) orders.run = 1.0f;
        if (t > 7.0f && t < 8.3f) orders.run = -1.0f;
        orders.jump = passes(1.4f) || passes(7.4f) || passes(11.5f);
        orders.wave = passes(3.4f) || passes(10.0f);
        return orders;
    }

    class PaperStageApp : public mge::Application {
    public:
        PaperStageApp() : mge::Application(makeConfig()) {
            m_platform = &addModule<mge::PlatformModule>();
            m_gpu = &addModule<mge::GpuModule>();
            m_audio = &addModule<mge::AudioModule>();
        }

    protected:
        bool onInit() override {
            std::optional<mge::Rig2D> rig = mge::loadRig2D("rigs/fox_ske.json");
            if (!rig) return false;
            m_foxRig = std::make_shared<const mge::Rig2D>(std::move(*rig));
            mge::TextureOptions options;
            options.mipmaps = true;
            m_foxes = mge::Texture2D::fromFile(m_gpu->device(), m_foxRig->texture, options);
            if (!m_foxes) return false;

            m_player.rig = mge::RigPlayer2D(m_foxRig);
            m_player.position.x = 190.0f;
            m_friend.rig = mge::RigPlayer2D(m_foxRig);
            m_friend.rig.setSkin("arctic");
            m_friend.rig.setPiece("lantern", ""); // There is only one
            m_friend.rig.setTime(1.3f);
            m_friend.position.x = 620.0f;
            m_friend.facing = -1.0f;

            m_step = m_audio->addSfx(mge::sfx::click(5));
            m_hello = m_audio->addSfx(mge::sfx::jump(9));

            mge::ActionMap& actions = m_platform->actions();
            actions.bindAxis("Run", mge::Key::D, mge::Key::A);
            actions.bindAxis("Run", mge::Key::Right, mge::Key::Left);
            actions.bindAxis("Run", mge::GamepadAxis::LeftX);
            actions.bind("Jump", mge::Key::Space);
            actions.bind("Jump", mge::GamepadButton::South);
            actions.bind("Wave", mge::Key::E);
            actions.bind("Wave", mge::GamepadButton::West);
            actions.bind("Colours", mge::Key::C);
            actions.bind("Quit", mge::Key::Escape);

            m_ui = std::make_unique<mge::Renderer2D>(m_gpu->device(), m_gpu->swapchainFormat());
            return m_ui->valid();
        }

        void onUpdate(float dt) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Colours")) {
                m_arctic = !m_arctic;
                m_player.rig.setSkin(m_arctic ? "arctic" : "default");
                m_friend.rig.setSkin(m_arctic ? "default" : "arctic");
            }
            m_time += dt;
            const Orders orders = readOrders();
            movePlayer(orders, dt);

            // The other one looks at whoever is there, and answers
            const glm::vec2 eyes = m_player.worldOf({20.0f, -115.0f});
            m_friend.facing = m_player.position.x < m_friend.position.x ? -1.0f : 1.0f;
            m_friend.lookAt(eyes, 1.0f);
            if (m_player.rig.fired("hello")) m_answer = 0.7f;
            if (m_answer > 0.0f && (m_answer -= dt) <= 0.0f) m_friend.wave();
            m_friend.rig.update(dt);

            for (const Fox* fox : {&m_player, &m_friend}) {
                if (fox->rig.fired("step") && fox->onFloor) m_audio->play(m_step, 0.12f);
                if (fox->rig.fired("hello")) m_audio->play(m_hello, 0.25f);
            }
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            const glm::vec2 window(frame->width, frame->height);
            m_pixelsPerPoint = frame->displayScale;
            m_camera.viewport = window;
            m_camera.zoom = std::max(window.x / kStage.x, window.y / kStage.y);
            m_camera.position = {kStage.x * 0.5f, kStage.y - window.y * 0.5f / m_camera.zoom};

            m_lights.clear();
            m_lights.ambient = {0.34f, 0.37f, 0.52f};
            mge::Light2D lantern;
            lantern.color = {1.0f, 0.78f, 0.45f};
            lantern.intensity = 0.95f + 0.05f * std::sin(m_time * 9.0f) * std::sin(m_time * 5.3f);
            lantern.range = 330.0f;
            lantern.height = 45.0f;
            lantern.castsShadow = false;
            m_lights.add(lantern, lanternPlace());
            mge::Light2D moon;
            moon.color = {0.55f, 0.65f, 1.0f};
            moon.intensity = 0.5f;
            moon.range = 520.0f;
            moon.height = 120.0f;
            moon.castsShadow = false;
            m_lights.add(moon, {600.0f, 90.0f});

            m_ui->begin(frame->width, frame->height);
            m_ui->setLighting(m_lights, m_camera, &jobs());
            drawScenery();
            for (const Fox* fox : {&m_friend, &m_player}) drawFox(*fox);
            drawFront();
            m_ui->setLit(false);
            // The light itself, on top of what it lights
            const glm::vec2 glow = toScreen(lanternPlace());
            for (const float radius : {30.0f, 20.0f, 11.0f})
                m_ui->circle(glow, radius * m_camera.zoom, {1.0f, 0.8f, 0.45f, 0.07f});
            const float scale = std::max(std::round(window.y / 540.0f), 1.0f);
            m_ui->text({16.0f * scale, window.y - 22.0f * scale},
                       m_alone ? "Paper stage: press a key to play"
                               : "A/D run  Space jump  E wave  C colours",
                       {0.95f, 0.9f, 0.8f, 0.8f}, scale);
            m_ui->flush(*frame->cmd, frame->swapchain);
        }

        void onShutdown() override {
            m_ui.reset();
            m_foxes = {};
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "Paper stage";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        glm::vec2 toScreen(const glm::vec2& world) const { return m_camera.worldToScreen(world); }
        glm::vec2 lanternPlace() const {
            return m_player.worldOf(
                mge::transformPoint2D(m_player.rig.jointMatrix("lantern"), {20.0f, 0.0f}));
        }

        Orders readOrders() {
            Orders orders;
            const mge::InputState& input = m_platform->input();
            orders.run = std::clamp(m_platform->axis("Run"), -1.0f, 1.0f);
            orders.jump = m_platform->wasActionPressed("Jump");
            orders.wave = m_platform->wasActionPressed("Wave");
            const mge::Vec2f mouse = input.mousePosition();
            const glm::vec2 pointer = glm::vec2(mouse.x, mouse.y) * m_pixelsPerPoint;
            if (orders.run != 0.0f || orders.jump || orders.wave) m_alone = false;
            if (m_alone) {
                m_look = m_friend.worldOf({20.0f, -115.0f});
                return act(m_time);
            }
            m_look = m_camera.screenToWorld(pointer);
            return orders;
        }

        void movePlayer(const Orders& orders, float dt) {
            Fox& fox = m_player;
            const float wanted = orders.run * kRunSpeed;
            const float change = 1400.0f * dt;
            fox.velocity.x += std::clamp(wanted - fox.velocity.x, -change, change);
            if (orders.jump && fox.onFloor) {
                fox.velocity.y = -kJumpSpeed;
                fox.onFloor = false;
                fox.rig.play("jump");
            }
            if (!fox.onFloor) fox.velocity.y += kGravity * dt;
            fox.position += fox.velocity * dt;
            fox.position.x = std::clamp(fox.position.x, 60.0f, kStage.x - 60.0f);
            if (fox.position.y >= kFloor) {
                fox.position.y = kFloor;
                fox.velocity.y = 0.0f;
                fox.onFloor = true;
            }
            if (orders.run != 0.0f) fox.facing = orders.run < 0.0f ? -1.0f : 1.0f;
            if (orders.wave) fox.wave();

            const float speed = std::abs(fox.velocity.x);
            if (!fox.onFloor) {
                if (fox.velocity.y > 60.0f) fox.rig.play("fall");
            } else if (speed > 30.0f) {
                // As fast as its feet have to go not to slip
                mge::RigPlay2D run;
                run.speed = std::max(speed / kRunSpeed, 0.4f);
                fox.rig.play("run", run);
            } else {
                fox.rig.play("idle");
            }
            fox.lookAt(m_look, orders.run != 0.0f ? 0.3f : 1.0f);
            fox.rig.update(dt);
        }

        void drawFox(const Fox& fox) {
            // Its place on the screen: the camera only moves and zooms
            mge::RigDraw draw = fox.draw();
            const float height = std::clamp((kFloor - fox.position.y) / 120.0f, 0.0f, 1.0f);
            const glm::vec2 shadow = toScreen({fox.position.x, kFloor + 6.0f});
            glm::vec2 round[16];
            for (std::size_t i = 0; i < std::size(round); ++i) {
                const float angle = 0.3927f * static_cast<float>(i);
                round[i] =
                    shadow + glm::vec2(std::cos(angle) * (44.0f - 18.0f * height), std::sin(angle) * 4.5f) *
                                 m_camera.zoom;
            }
            m_ui->polygon(round, std::size(round), {0.05f, 0.04f, 0.1f, 0.45f - 0.25f * height});
            // Thick paper: its shadow falls on what is behind
            draw.scale *= m_camera.zoom;
            mge::RigDraw behind = draw;
            behind.position = toScreen(fox.position + glm::vec2(-5.0f, 6.0f));
            behind.tint = {0.0f, 0.0f, 0.05f, 0.25f};
            mge::drawRig2D(*m_ui, &m_foxes, fox.rig, behind);
            draw.position = toScreen(fox.position);
            mge::drawRig2D(*m_ui, &m_foxes, fox.rig, draw);
        }

        // --- Paper ---------------------------------------------------------------------------------------
        void paper(const glm::vec2* corners, std::size_t count, const glm::vec4& color) {
            glm::vec2 screen[16];
            count = std::min(count, std::size(screen));
            for (std::size_t i = 0; i < count; ++i) screen[i] = toScreen(corners[i]);
            m_ui->polygon(screen, count, color);
        }

        // Hills from one side to the other, and what is under them
        void hills(float base, float height, float seed, const glm::vec3& color) {
            constexpr int kSteps = 80;
            const auto top = [&](float x) {
                return base - height * (0.5f + 0.3f * std::sin(x * 0.011f + seed) +
                                        0.2f * std::sin(x * 0.027f + seed * 2.3f));
            };
            for (const bool shade : {true, false}) {
                const float raise = shade ? 5.0f : 0.0f;
                const glm::vec4 paint = shade ? glm::vec4(0.0f, 0.0f, 0.08f, 0.22f) : glm::vec4(color, 1.0f);
                for (int i = 0; i < kSteps; ++i) {
                    const float a = kStage.x * static_cast<float>(i) / static_cast<float>(kSteps);
                    const float b = kStage.x * static_cast<float>(i + 1) / static_cast<float>(kSteps);
                    const glm::vec2 slice[4] = {
                        {a, top(a) - raise}, {b, top(b) - raise}, {b, kStage.y}, {a, kStage.y}};
                    paper(slice, 4, paint);
                }
            }
        }

        void pine(const glm::vec2& foot, float size, const glm::vec3& color) {
            const auto part = [&](const glm::vec2& offset, const glm::vec4& paint, bool trunk) {
                const glm::vec2 at = foot + offset;
                if (trunk) {
                    const glm::vec2 log[4] = {
                        at + glm::vec2(-0.05f, -0.3f) * size, at + glm::vec2(0.05f, -0.3f) * size,
                        at + glm::vec2(0.07f, 0.0f) * size, at + glm::vec2(-0.07f, 0.0f) * size};
                    paper(log, 4, paint);
                    return;
                }
                for (int i = 0; i < 3; ++i) {
                    const float f = static_cast<float>(i);
                    const float y = -0.2f - 0.24f * f;
                    const float w = 0.34f - 0.08f * f;
                    const glm::vec2 fir[3] = {at + glm::vec2(-w, y) * size,
                                              at + glm::vec2(0.0f, y - 0.42f) * size,
                                              at + glm::vec2(w, y) * size};
                    paper(fir, 3, paint * glm::vec4(glm::vec3(1.0f + 0.12f * f), 1.0f));
                }
            };
            part({-3.0f, 3.0f}, {0.0f, 0.0f, 0.08f, 0.25f}, false);
            part({}, {0.42f, 0.28f, 0.24f, 1.0f}, true);
            part({}, glm::vec4(color, 1.0f), false);
        }

        void drawScenery() {
            m_ui->setLit(false);
            const glm::vec4 bands[] = {{0.10f, 0.12f, 0.27f, 1.0f},
                                       {0.14f, 0.17f, 0.35f, 1.0f},
                                       {0.20f, 0.23f, 0.43f, 1.0f},
                                       {0.29f, 0.29f, 0.49f, 1.0f}};
            m_ui->rect({0.0f, 0.0f}, m_camera.viewport, bands[0]);
            for (int i = 1; i < 4; ++i) {
                const float y = toScreen({0.0f, 60.0f * static_cast<float>(i)}).y;
                m_ui->rect({0.0f, y}, {m_camera.viewport.x, m_camera.viewport.y - y}, bands[i]);
            }
            mge::Pcg32 rng(534);
            for (int i = 0; i < 40; ++i) {
                const float x = kStage.x * rng.nextFloat01();
                const float y = 170.0f * rng.nextFloat01();
                const float blink = 0.6f + 0.4f * std::sin(m_time * 1.5f + x);
                m_ui->circle(toScreen({x, y}), (0.6f + 0.8f * rng.nextFloat01()) * m_camera.zoom,
                             {1.0f, 0.97f, 0.85f, 0.75f * blink});
            }
            m_ui->circle(toScreen({597.0f, 93.0f}), 38.0f * m_camera.zoom, {0.0f, 0.0f, 0.1f, 0.25f});
            m_ui->circle(toScreen({600.0f, 90.0f}), 37.0f * m_camera.zoom, {0.98f, 0.94f, 0.8f, 1.0f});
            m_ui->circle(toScreen({612.0f, 80.0f}), 8.0f * m_camera.zoom, {0.9f, 0.85f, 0.7f, 1.0f});
            m_ui->circle(toScreen({590.0f, 102.0f}), 5.0f * m_camera.zoom, {0.9f, 0.85f, 0.7f, 1.0f});

            m_ui->setLit(true);
            hills(270.0f, 110.0f, 0.4f, {0.52f, 0.56f, 0.80f});
            hills(310.0f, 90.0f, 2.1f, {0.45f, 0.56f, 0.70f});
            for (const float x : {60.0f, 150.0f, 330.0f, 415.0f, 520.0f, 700.0f})
                pine({x, 318.0f + 10.0f * std::sin(x)}, 120.0f + 25.0f * std::sin(x * 0.7f),
                     {0.36f, 0.62f, 0.60f});
            hills(362.0f, 40.0f, 4.0f, {0.50f, 0.66f, 0.50f});
            const glm::vec2 floor[4] = {{0.0f, 368.0f}, {kStage.x, 368.0f}, kStage, {0.0f, kStage.y}};
            paper(floor, 4, {0.60f, 0.72f, 0.46f, 1.0f});
        }

        void drawFront() {
            hills(438.0f, 26.0f, 1.0f, {0.34f, 0.46f, 0.36f});
            for (const float x : {-6.0f, 806.0f}) pine({x, 436.0f}, 330.0f, {0.24f, 0.42f, 0.42f});
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        std::unique_ptr<mge::Renderer2D> m_ui;
        std::shared_ptr<const mge::Rig2D> m_foxRig;
        mge::Texture2D m_foxes;
        mge::Lighting2D m_lights;
        mge::Camera2D m_camera;
        mge::SampleId m_step{};
        mge::SampleId m_hello{};
        Fox m_player;
        Fox m_friend;
        glm::vec2 m_look{0.0f};
        float m_pixelsPerPoint = 1.0f;
        float m_time = 0.0f;
        float m_answer = 0.0f;
        bool m_alone = true;
        bool m_arctic = false;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new PaperStageApp();
}
