// Outpost (#517): a small strategy game. Your base trains soldiers; find the three towers in the fog and
// destroy them, before their raids destroy your base. The rules are in Outpost (headless, tested in
// tests/examples/test_outpost.cpp). Shapes and synthesized sounds: no files.
// Left button: choose (a click, a box, two clicks for all of a kind; Shift: add or take out), right button:
// go there (drag: which way to face; Shift: afterwards), F: formation, S: stop, Ctrl + 1…9: keep a group,
// 1…9: choose it, arrows or the edges of the window: look around, wheel: zoom, R: again, Esc: quit.
// OUTPOST_DEMO=1 plays by itself, OUTPOST_DEMO=30 begins half a minute later.
#include <examples/outpost/Outpost.h>
#include <mge/mge.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

namespace {

    using mge::Entity;
    using outpost::Fighter;
    using outpost::Game;
    using outpost::Kind;

    const glm::vec4 kText(0.93f, 0.95f, 0.9f, 1.0f);
    const glm::vec4 kDim(0.62f, 0.68f, 0.6f, 1.0f);
    const glm::vec4 kPanel(0.05f, 0.07f, 0.06f, 0.88f);
    const glm::vec4 kChosen(0.55f, 1.0f, 0.55f, 1.0f);
    const glm::vec3 kColors[] = {{0.25f, 0.55f, 0.95f}, {0.92f, 0.3f, 0.22f}}; // Of the teams
    constexpr auto kSize = static_cast<std::uint32_t>(outpost::kSize);
    constexpr float kHalf = static_cast<float>(outpost::kSize) * 0.5f;
    constexpr std::array<const char*, 5> kFormations = {"Box", "Line", "Column", "Wedge", "Circle"};

    class OutpostApp : public mge::Application {
    public:
        OutpostApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
            addModule<mge::AudioModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            m_audio = getModule<mge::AudioModule>();
            m_shotSound = m_audio->addSfx(mge::sfx::click(9));
            m_hitSound = m_audio->addSfx(mge::sfx::explosion(4));
            m_orderSound = m_audio->addSfx(mge::sfx::coin(2));
            bindControls();

            mge::GpuDevice& device = m_gpu->device();
            m_renderer = std::make_unique<mge::MeshRenderer>(device, m_gpu->swapchainFormat());
            m_painter = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            m_instances = std::make_unique<mge::InstanceBuffer>(device);
            if (!m_renderer->valid() || !m_painter->valid()) return false;
            mge::ShadowSettings shadows;
            shadows.enabled = true;
            shadows.maxDistance = 80.0f;
            m_shadows = std::make_unique<mge::ShadowMap>(device, shadows);
            if (!m_shadows->valid()) m_shadows.reset();
            m_lighting = mge::Lighting{};
            m_lighting.sunDirection = glm::normalize(glm::vec3(-0.5f, -1.0f, -0.35f));
            m_lighting.fog = false;

            const float size = static_cast<float>(outpost::kSize);
            // The first row of the textures is that of z = 0
            mge::MeshData ground = mge::primitives::plane(size, size);
            for (glm::vec2& uv : ground.uvs) uv.y = 1.0f - uv.y;
            m_ground = device.uploadMesh(ground);
            m_cube = device.uploadMesh(mge::primitives::box(glm::vec3(1.0f)));
            m_rock = device.uploadMesh(mge::primitives::icosphere(0.76f, 1));
            m_body = device.uploadMesh(mge::primitives::capsule(0.28f, 1.1f, 12, 4));
            m_drum = device.uploadMesh(mge::primitives::cylinder(1.0f, 1.0f, 20));

            const char* demo = std::getenv("OUTPOST_DEMO");
            const float ahead = demo ? static_cast<float>(std::atof(demo)) : 0.0f;
            m_demo = ahead > 0.0f;
            start();
            if (m_demo) playAhead(ahead);
            return true;
        }

        void onShutdown() override {
            for (mge::GpuMesh* mesh : {&m_ground, &m_cube, &m_rock, &m_body, &m_drum}) *mesh = {};
            m_meadow = {};
            m_fogTexture = {};
            m_shadows.reset();
            m_instances.reset();
            m_painter.reset();
            m_renderer.reset();
        }

        void onFixedUpdate(float dt) override {
            if (m_demo) m_game->autopilot();
            m_game->step(dt);
            for (const outpost::Shot& shot : m_game->takeShots()) {
                const glm::vec3 middle = (shot.from + shot.to) * 0.5f;
                if (shot.team != outpost::kPlayer &&
                    !m_game->fog().visible(glm::ivec2(shot.to.x, shot.to.z), outpost::kPlayer)) {
                    continue;
                }
                m_tracers.push_back({shot.from, shot.to, shot.team, kTracerTime});
                if (glm::distance(middle, m_centre) < 30.0f) {
                    m_audio->play(shot.kills ? m_hitSound : m_shotSound, shot.kills ? 0.4f : 0.12f);
                }
            }
        }

        void onUpdate(float dt) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Again")) start();
            for (Tracer& tracer : m_tracers) tracer.left -= dt;
            m_tracers.erase(std::remove_if(m_tracers.begin(), m_tracers.end(),
                                           [](const Tracer& tracer) { return tracer.left <= 0.0f; }),
                            m_tracers.end());
            m_markerLeft = std::max(m_markerLeft - dt, 0.0f);

            const mge::Vec2f at = m_platform->input().mousePosition();
            m_mouse = glm::vec2(at.x, at.y) * m_mouseScale;
            if (m_demo) {
                followArmy(dt);
            } else {
                look(dt);
                command();
            }
            showFog(dt);
        }

        void onRender() override {
            if (const mge::GpuFrame* frame = m_gpu->frame()) {
                const float density = std::max(std::round(frame->displayScale), 1.0f);
                m_mouseScale = frame->displayScale / density;
                m_window = glm::vec2(frame->width, frame->height) / density;
                drawWorld(*frame);
                m_painter->begin(frame->width, frame->height, density);
                m_hud.begin(m_window, {});
                drawHud();
                m_hud.end();
                mge::drawUi(*m_painter, m_hud.drawList());
                m_painter->flush(*frame->cmd, frame->swapchain);
            }
        }

    private:
        struct Tracer {
            glm::vec3 from, to;
            int team;
            float left;
        };

        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Outpost";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        void bindControls() {
            mge::ActionMap& actions = m_platform->actions();
            actions.bindAxis("Right", mge::Key::Right, mge::Key::Left);
            actions.bindAxis("Down", mge::Key::Down, mge::Key::Up);
            actions.bind("Choose", mge::MouseButton::Left);
            actions.bind("Go", mge::MouseButton::Right);
            actions.bind("More", mge::Key::LeftShift);
            actions.bind("Keep", mge::Key::LeftCtrl);
            actions.bind("Formation", mge::Key::F);
            actions.bind("Stop", mge::Key::S);
            actions.bind("Again", mge::Key::R);
            actions.bind("Quit", mge::Key::Escape);
            constexpr std::array<mge::Key, 9> kDigits = {mge::Key::Num1, mge::Key::Num2, mge::Key::Num3,
                                                         mge::Key::Num4, mge::Key::Num5, mge::Key::Num6,
                                                         mge::Key::Num7, mge::Key::Num8, mge::Key::Num9};
            for (std::size_t i = 0; i < kDigits.size(); ++i) {
                actions.bind("Group" + std::to_string(i + 1), kDigits[i]);
            }
        }

        void start() {
            m_game = std::make_unique<Game>();
            m_selection = {};
            m_tracers.clear();
            m_fogPicture = {};
            m_fogPicture.hidden = 0.96f;
            m_fogPicture.update(m_game->fog(), outpost::kPlayer, 0.0f);
            const glm::vec3 base = m_game->registry().get<mge::Transform>(m_game->base()).position;
            m_centre = base + glm::vec3(5.0f, 0.0f, -4.0f);

            // Grass, lighter and darker, and bare ground around the rocks
            const mge::Noise noise(11);
            std::vector<std::uint8_t> meadow(std::size_t{kSize} * kSize * 4, 255);
            for (std::uint32_t i = 0; i < kSize * kSize; ++i) {
                const glm::ivec2 cell(i % kSize, i / kSize);
                const float light =
                    0.9f + 0.35f * noise.fbm(mge::NoiseType::Simplex, static_cast<float>(cell.x) * 0.13f,
                                             static_cast<float>(cell.y) * 0.13f);
                const bool stone = m_game->orders().cost(cell) <= 0.0f;
                const glm::vec3 color =
                    (stone ? glm::vec3(0.38f, 0.36f, 0.32f) : glm::vec3(0.3f, 0.43f, 0.23f)) * light;
                for (int c = 0; c < 3; ++c) {
                    meadow[std::size_t{i} * 4 + static_cast<std::size_t>(c)] =
                        static_cast<std::uint8_t>(glm::clamp(color[c], 0.0f, 1.0f) * 255.0f);
                }
            }
            mge::GpuDevice& device = m_gpu->device();
            m_meadow = mge::Texture2D::fromPixels(device, kSize, kSize, meadow.data());
            m_fogTexture = mge::Texture2D::fromPixels(device, kSize, kSize, m_fogPicture.pixels().data());
        }

        // --- What the player does ---

        glm::vec3 eye() const { return m_centre + glm::vec3(0.0f, 0.82f, 0.57f) * m_distance; }
        glm::mat4 viewMatrix() const { return glm::lookAt(eye(), m_centre, glm::vec3(0.0f, 1.0f, 0.0f)); }
        glm::mat4 projection() const {
            return glm::perspectiveRH_ZO(kFov, m_window.x / std::max(m_window.y, 1.0f), 0.5f, 200.0f);
        }
        mge::ScreenView screen() const { return {projection() * viewMatrix(), m_window}; }

        void keepInside() {
            m_centre.x = glm::clamp(m_centre.x, 8.0f, 2.0f * kHalf - 8.0f);
            m_centre.z = glm::clamp(m_centre.z, 6.0f, 2.0f * kHalf - 6.0f);
        }

        void look(float dt) {
            glm::vec2 way(m_platform->axis("Right"), m_platform->axis("Down"));
            constexpr float kEdge = 6.0f;
            const bool isInside = glm::clamp(m_mouse, glm::vec2(0.5f), m_window) == m_mouse;
            if (isInside && !m_gesture.box()) {
                way.x += (m_mouse.x > m_window.x - kEdge ? 1.0f : 0.0f) - (m_mouse.x < kEdge ? 1.0f : 0.0f);
                way.y += (m_mouse.y > m_window.y - kEdge ? 1.0f : 0.0f) - (m_mouse.y < kEdge ? 1.0f : 0.0f);
            }
            m_centre += glm::vec3(way.x, 0.0f, way.y) * (m_distance * 0.9f * dt);
            m_distance = glm::clamp(m_distance * std::pow(0.9f, m_platform->input().wheel()), 14.0f, 45.0f);
            keepInside();
        }

        // The demo looks at the soldiers
        void showFog(float dt) {
            if (m_fogPicture.update(m_game->fog(), outpost::kPlayer, dt)) {
                m_fogTexture.updateRegion(m_gpu->device(), 0, 0, kSize, kSize, m_fogPicture.pixels().data());
            }
        }

        // Only the rules, which are much faster than the pictures
        void playAhead(float seconds) {
            constexpr float kStep = 1.0f / 60.0f;
            for (float at = 0.0f; at < seconds; at += kStep) {
                m_game->autopilot();
                m_game->step(kStep);
            }
            m_game->takeShots();
            showFog(10.0f);
            followArmy(10.0f);
        }

        void followArmy(float dt) {
            const std::vector<Entity> all = m_game->soldiers(outpost::kPlayer);
            if (all.empty()) return;
            glm::vec3 middle(0.0f);
            for (const Entity entity : all) {
                middle +=
                    m_game->registry().get<mge::Transform>(entity).position / static_cast<float>(all.size());
            }
            m_centre += (middle - m_centre) * std::min(dt * 1.5f, 1.0f);
            m_distance = 27.0f;
            keepInside();
            m_selection.select(m_game->registry(), all);
        }

        void command() {
            mge::Registry& registry = m_game->registry();
            const mge::ScreenView view = screen();
            const bool more = m_platform->isActionDown("More");
            if (m_platform->wasActionPressed("Choose")) m_gesture.press(m_mouse);
            m_gesture.move(m_mouse);
            if (m_platform->actions().wasReleased(m_platform->input(), "Choose")) {
                if (const auto done = m_gesture.release(m_mouse, time().elapsed())) {
                    m_selection.apply(registry, view, *done,
                                      more ? mge::SelectMode::Toggle : mge::SelectMode::Replace);
                }
            }
            for (int i = 1; i <= 9; ++i) {
                if (!m_platform->wasActionPressed("Group" + std::to_string(i))) continue;
                if (m_platform->isActionDown("Keep")) {
                    m_selection.store(registry, i);
                } else {
                    m_selection.recall(registry, i, more ? mge::SelectMode::Add : mge::SelectMode::Replace);
                }
            }
            if (m_platform->wasActionPressed("Formation")) {
                m_formation = (m_formation + 1) % kFormations.size();
            }
            const std::vector<Entity>& chosen = m_selection.entities(registry);
            if (m_platform->wasActionPressed("Stop")) m_game->orders().stop(registry, chosen);

            if (m_platform->wasActionPressed("Go")) m_goFrom = view.ground(m_mouse);
            if (m_goFrom && m_platform->actions().wasReleased(m_platform->input(), "Go")) {
                mge::GroupOrders::Options options;
                options.formation = static_cast<mge::Formation>(m_formation);
                options.queue = more;
                const glm::vec3 to = view.ground(m_mouse).value_or(*m_goFrom);
                if (glm::distance(to, *m_goFrom) > 1.0f) {
                    options.facing = glm::vec2(to.x - m_goFrom->x, to.z - m_goFrom->z);
                }
                if (m_game->orders().move(registry, chosen, *m_goFrom, options) > 0) {
                    m_marker = *m_goFrom;
                    m_markerLeft = 0.6f;
                    m_audio->play(m_orderSound, 0.25f);
                }
                m_goFrom.reset();
            }
        }

        // --- Drawing ---

        // How bright a place is, under the fog
        float light(const glm::vec3& at) const {
            const glm::ivec2 cell = glm::clamp(glm::ivec2(at.x, at.z), 0, outpost::kSize - 1);
            const std::size_t i = static_cast<std::size_t>(cell.y) * kSize + static_cast<std::size_t>(cell.x);
            return 1.0f - static_cast<float>(m_fogPicture.pixels()[i * 4 + 3]) / 255.0f;
        }

        // Everything that stands: draw(mesh, model, color)
        template <typename Fn> void eachPart(Fn&& draw) {
            const glm::mat4 identity(1.0f);
            for (const glm::ivec2 cell : m_game->rocks()) {
                const float odd = static_cast<float>((cell.x * 7 + cell.y * 13) % 10) * 0.1f;
                const glm::vec3 at(static_cast<float>(cell.x) + 0.5f, 0.25f,
                                   static_cast<float>(cell.y) + 0.5f);
                const glm::mat4 model = glm::rotate(glm::translate(identity, at), odd * 6.0f, {0, 1, 0});
                draw(m_rock, glm::scale(model, glm::vec3(1.05f, 0.65f + 0.6f * odd, 1.0f)),
                     glm::vec3(0.5f, 0.48f, 0.44f) * (0.85f + 0.3f * odd) * light(at));
            }
            m_game->registry().each<Fighter, mge::Transform, mge::Selectable>(
                [&](Entity entity, const Fighter& fighter, const mge::Transform& transform,
                    const mge::Selectable& selectable) {
                    if (!m_game->seen(entity)) return;
                    const glm::vec3 at = transform.position;
                    const glm::vec3 color = kColors[selectable.team] * std::max(light(at), 0.35f);
                    const glm::vec3 grey = glm::vec3(0.62f) * std::max(light(at), 0.35f);
                    const glm::mat4 model = glm::rotate(glm::translate(identity, at), fighter.yaw, {0, 1, 0});
                    const auto box = [&](const glm::vec3& centre, const glm::vec3& size,
                                         const glm::vec3& tint) {
                        draw(m_cube, glm::scale(glm::translate(model, centre), size), tint);
                    };
                    if (fighter.kind == Kind::Soldier) {
                        draw(m_body, glm::translate(model, {0.0f, 0.55f, 0.0f}), color);
                        box({0.24f, 0.75f, 0.3f}, {0.1f, 0.1f, 0.7f}, grey * 0.5f);
                    } else if (fighter.kind == Kind::Tower) {
                        draw(m_drum, glm::scale(glm::translate(model, {0, 1.3f, 0}), {0.6f, 2.6f, 0.6f}),
                             grey);
                        draw(m_drum, glm::scale(glm::translate(model, {0, 2.9f, 0}), {0.85f, 0.6f, 0.85f}),
                             color);
                        box({0.0f, 3.0f, 0.9f}, {0.22f, 0.22f, 1.2f}, grey * 0.5f);
                    } else {
                        const glm::mat4 square = glm::translate(identity, at);
                        const auto block = [&](const glm::vec3& centre, const glm::vec3& size,
                                               const glm::vec3& tint) {
                            draw(m_cube, glm::scale(glm::translate(square, centre), size), tint);
                        };
                        block({0.0f, 0.7f, 0.0f}, {2.8f, 1.4f, 2.8f}, grey);
                        block({0.0f, 1.6f, 0.0f}, {2.1f, 0.5f, 2.1f}, color);
                        block({0.0f, 0.5f, 1.41f}, {0.9f, 1.0f, 0.06f}, grey * 0.35f);
                        block({0.9f, 2.6f, -0.9f}, {0.1f, 1.8f, 0.1f}, grey);
                        block({0.45f, 3.2f, -0.9f}, {0.9f, 0.5f, 0.06f}, color);
                    }
                });
        }

        void drawWorld(const mge::GpuFrame& frame) {
            struct Batch {
                const mge::GpuMesh* mesh;
                std::uint32_t first = 0, count = 0;
            };
            std::array<Batch, 4> batches{{{&m_rock}, {&m_cube}, {&m_body}, {&m_drum}}};
            m_instances->clear();
            for (Batch& batch : batches) {
                batch.first = m_instances->size();
                eachPart([&](const mge::GpuMesh& mesh, const glm::mat4& model, const glm::vec3& color) {
                    if (&mesh == batch.mesh) m_instances->add({model, glm::vec4(color, 1.0f)});
                });
                batch.count = m_instances->size() - batch.first;
            }
            // Rings under those that are chosen, and tracers: they have no light nor shadow
            const std::uint32_t marks = m_instances->size();
            m_game->registry().each<mge::Selectable, mge::Transform>(
                [&](Entity, const mge::Selectable& selectable, const mge::Transform& transform) {
                    if (selectable.selected) ring(transform.position, selectable.radius, kChosen);
                });
            if (m_markerLeft > 0.0f) ring(m_marker, 0.4f + m_markerLeft * 1.5f, kChosen);
            const std::uint32_t rings = m_instances->size() - marks;
            for (const Tracer& tracer : m_tracers) {
                const glm::vec3 way = tracer.to - tracer.from;
                const glm::mat4 along = glm::inverse(
                    glm::lookAt((tracer.from + tracer.to) * 0.5f, tracer.to, glm::vec3(0, 1, 0)));
                m_instances->add({glm::scale(along, {0.05f, 0.05f, glm::length(way)}),
                                  glm::vec4(glm::mix(kColors[tracer.team], glm::vec3(1.0f), 0.6f), 1.0f)});
            }
            m_instances->upload();

            const glm::mat4 view = viewMatrix();
            if (m_shadows) {
                const mge::ShadowCascades cascades =
                    mge::computeShadowCascades(view, kFov, m_window.x / std::max(m_window.y, 1.0f), 0.5f,
                                               m_lighting.sunDirection, m_shadows->settings());
                m_shadows->render(*frame.cmd, cascades, [&](mge::ShadowPass& pass) {
                    for (const Batch& batch : batches) {
                        pass.drawInstanced(*batch.mesh, *m_instances, batch.first, batch.count);
                    }
                });
            }
            m_renderer->setShadows(m_shadows.get());
            if (!m_renderer->begin(*frame.cmd, frame.swapchain, frame.width, frame.height,
                                   glm::vec4(0.01f, 0.015f, 0.012f, 1.0f))) {
                return;
            }
            m_renderer->setCamera(projection() * view, eye());
            m_renderer->setLighting(m_lighting);
            mge::MeshMaterial smooth;
            smooth.sampler.magFilter = smooth.sampler.minFilter = mge::TextureFilter::Linear;
            smooth.detailScale = 3.0f;
            smooth.detailStrength = 0.2f;
            const glm::mat4 ground = glm::translate(glm::mat4(1.0f), {kHalf, 0.0f, kHalf});
            m_renderer->draw(m_ground, ground, &m_meadow, mge::MeshPass::Opaque, smooth);
            mge::MeshMaterial rough;
            rough.detailScale = 3.0f;
            rough.detailStrength = 0.1f;
            for (const Batch& batch : batches) {
                m_renderer->drawInstanced(*batch.mesh, *m_instances, batch.first, batch.count, nullptr,
                                          mge::MeshPass::Opaque, rough);
            }
            // The fog lies on the ground; what stands on it got darker by itself
            smooth.detailStrength = 0.0f;
            m_renderer->draw(m_ground, glm::translate(ground, {0.0f, 0.03f, 0.0f}), &m_fogTexture,
                             mge::MeshPass::Transparent, smooth);
            mge::MeshMaterial glow;
            glow.flash = glm::vec4(glm::vec3(kChosen), 1.0f);
            m_renderer->drawInstanced(m_cube, *m_instances, marks, rings, nullptr, mge::MeshPass::Opaque,
                                      glow);
            glow.flash = glm::vec4(1.0f, 0.9f, 0.6f, 1.0f);
            m_renderer->drawInstanced(m_cube, *m_instances, marks + rings,
                                      m_instances->size() - marks - rings, nullptr, mge::MeshPass::Opaque,
                                      glow);
            m_renderer->end();
        }

        void ring(const glm::vec3& centre, float radius, const glm::vec4& color) {
            constexpr int kParts = 16;
            for (int i = 0; i < kParts; ++i) {
                const glm::mat4 turned =
                    glm::rotate(glm::translate(glm::mat4(1.0f), {centre.x, 0.06f, centre.z}),
                                static_cast<float>(i) * 6.2831853f / static_cast<float>(kParts), {0, 1, 0});
                m_instances->add(
                    {glm::scale(glm::translate(turned, {0.0f, 0.0f, radius}),
                                {radius * 6.2831853f / static_cast<float>(kParts), 0.03f, 0.06f}),
                     color});
            }
        }

        void drawHud() {
            mge::Registry& registry = m_game->registry();
            const mge::ScreenView view = screen();
            // The health of those that lost some, or are chosen
            registry.each<Fighter, mge::Transform, mge::Selectable>([&](Entity entity, const Fighter& fighter,
                                                                        const mge::Transform& transform,
                                                                        const mge::Selectable& selectable) {
                const bool hurt = fighter.health < fighter.most;
                if ((!hurt && !selectable.selected) || !m_game->seen(entity)) return;
                const float high = fighter.kind == Kind::Soldier ? 1.5f : 3.8f;
                const auto spot =
                    view.project(transform.position + glm::vec3(0.0f, high, 0.0f), selectable.radius);
                if (!spot) return;
                const glm::vec2 size(std::max(spot->radius * 1.7f, 16.0f), 4.0f);
                const glm::vec2 corner = glm::round(spot->centre - size * 0.5f);
                m_hud.drawRect({corner - 1.0f, size + 2.0f}, {0.0f, 0.0f, 0.0f, 0.7f});
                m_hud.drawRect({corner, {size.x * fighter.health / fighter.most, size.y}},
                               glm::vec4(kColors[selectable.team] * 1.05f, 1.0f));
            });
            if (const auto box = m_gesture.box()) {
                m_hud.drawRect({(*box)[0], (*box)[1] - (*box)[0]}, glm::vec4(glm::vec3(kChosen), 0.12f));
                m_hud.drawOutline({(*box)[0], (*box)[1] - (*box)[0]}, kChosen, 1.0f);
            }

            const std::size_t soldiers = m_game->soldiers(outpost::kPlayer).size();
            m_hud.drawRect({{12.0f, 12.0f}, {292.0f, 66.0f}}, kPanel);
            m_hud.drawText({22.0f, 20.0f}, "Towers left: " + std::to_string(m_game->towers().size()), kText,
                           2.0f);
            m_hud.drawText({22.0f, 44.0f},
                           "Soldiers " + std::to_string(soldiers) + "   Kills " +
                               std::to_string(m_game->kills()),
                           kDim, 1.0f);
            m_hud.drawText({22.0f, 60.0f},
                           "Chosen " + std::to_string(m_selection.entities(registry).size()) +
                               "   F: " + kFormations[m_formation],
                           kDim, 1.0f);
            drawMap(view);
            if (m_game->won()) {
                centered("The towers are gone. R: again", kChosen);
            } else if (m_game->lost()) {
                centered("Your base has fallen. R: again", glm::vec4(kColors[1], 1.0f));
            }
        }

        // The whole map in a corner: 3 pixels per cell
        void drawMap(const mge::ScreenView& view) {
            constexpr float kCell = 3.0f;
            const glm::vec2 size(static_cast<float>(outpost::kSize) * kCell);
            const glm::vec2 corner = m_window - size - 14.0f;
            m_hud.drawRect({corner - 3.0f, size + 6.0f}, kPanel);
            m_hud.drawImage({corner, size}, &m_meadow, {0.0f, 0.0f}, {1.0f, 1.0f}, glm::vec4(1.0f));
            m_hud.drawImage({corner, size}, &m_fogTexture, {0.0f, 0.0f}, {1.0f, 1.0f}, glm::vec4(1.0f));
            m_game->registry().each<Fighter, mge::Transform, mge::Selectable>(
                [&](Entity entity, const Fighter& fighter, const mge::Transform& transform,
                    const mge::Selectable& selectable) {
                    if (!m_game->seen(entity)) return;
                    const float dot = fighter.kind == Kind::Soldier ? 3.0f : 7.0f;
                    const glm::vec2 at =
                        corner + glm::vec2(transform.position.x, transform.position.z) * kCell;
                    m_hud.drawRect({glm::round(at - dot * 0.5f), glm::vec2(dot)},
                                   glm::vec4(kColors[selectable.team] * 1.05f, 1.0f));
                });
            // What the window shows
            const auto topLeft = view.ground({0.0f, 0.0f});
            const auto bottomRight = view.ground({m_window.x, m_window.y});
            if (topLeft && bottomRight) {
                const glm::vec2 low = glm::max(glm::vec2(topLeft->x, topLeft->z), glm::vec2(0.0f));
                const glm::vec2 high =
                    glm::min(glm::vec2(bottomRight->x, bottomRight->z), glm::vec2(2.0f * kHalf));
                m_hud.drawOutline({corner + low * kCell, (high - low) * kCell}, kDim, 1.0f);
            }
        }

        void centered(const std::string& text, const glm::vec4& color) {
            const float width = 24.0f * static_cast<float>(text.size());
            const glm::vec2 at((m_window.x - width) * 0.5f, m_window.y * 0.3f);
            m_hud.drawRect({at - 14.0f, {width + 28.0f, 52.0f}}, kPanel);
            m_hud.drawText(at, text, color, 3.0f);
        }

        static constexpr float kTracerTime = 0.09f;
        static constexpr float kFov = 0.7f;

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        mge::SampleId m_shotSound{}, m_hitSound{}, m_orderSound{};
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::Renderer2D> m_painter;
        std::unique_ptr<mge::InstanceBuffer> m_instances;
        std::unique_ptr<mge::ShadowMap> m_shadows;
        mge::GpuMesh m_ground, m_cube, m_rock, m_body, m_drum;
        mge::Texture2D m_meadow, m_fogTexture;
        mge::Lighting m_lighting;
        mge::ui::Context m_hud;

        std::unique_ptr<Game> m_game;
        mge::FogPicture m_fogPicture;
        mge::Selection m_selection;
        mge::SelectGesture m_gesture;
        std::size_t m_formation = 0;
        std::optional<glm::vec3> m_goFrom; // Where the right button went down
        glm::vec3 m_marker{0.0f};
        float m_markerLeft = 0.0f;
        std::vector<Tracer> m_tracers;
        bool m_demo = false;

        glm::vec3 m_centre{0.0f}; // What the camera looks at
        float m_distance = 30.0f;
        glm::vec2 m_window{1280.0f, 720.0f}; // Logical pixels
        glm::vec2 m_mouse{0.0f};
        float m_mouseScale = 1.0f;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new OutpostApp();
}
