// Split screen (#528): up to four players collect crystals in one window. Each one has a camera of their own,
// all share the map in the middle, and the hall has a mirror and a screen that shows what a security camera
// films. Who doesn't press a key is played by the computer. Shapes only: no files.
// Player 1: WASD, player 2: arrows, everyone: the left stick of their gamepad. 1 to 4: how many play,
// Tab: columns or rows, Esc: quit. SPLIT_PLAYERS=3 begins with three.
#include <mge/mge.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace {

    constexpr std::size_t kMaxPlayers = 4;
    constexpr float kHalf = 11.0f; // Of the hall
    constexpr int kToWin = 10;
    const std::array<glm::vec4, kMaxPlayers> kColors = {
        glm::vec4(0.95f, 0.35f, 0.25f, 1.0f), glm::vec4(0.25f, 0.6f, 0.98f, 1.0f),
        glm::vec4(0.45f, 0.85f, 0.35f, 1.0f), glm::vec4(0.98f, 0.8f, 0.25f, 1.0f)};
    const std::array<const char*, kMaxPlayers> kNames = {"RED", "BLUE", "GREEN", "YELLOW"};
    const std::array<glm::vec3, 5> kPillars = {glm::vec3(-5, 0, -3), glm::vec3(5, 0, -3), glm::vec3(-5, 0, 5),
                                               glm::vec3(5, 0, 5), glm::vec3(0, 0, 1)};
    constexpr float kPillarRadius = 0.7f;
    constexpr float kPlayerRadius = 0.45f;

    // What a view shows: all of them the hall, but only one player's mirror, and the marks only the map
    constexpr std::uint32_t kHall = 1u;
    constexpr std::uint32_t kMarks = 2u;
    constexpr std::uint32_t kScreen = 4u;
    std::uint32_t mirrorLayer(std::size_t player) {
        return 8u << player;
    }

    // On the back wall, looking to +z
    const mge::ViewWindow kMirror{{0.0f, 2.1f, -kHalf + 0.06f}, {4.5f, 0.0f, 0.0f}, {0.0f, 1.7f, 0.0f}};

    struct Player {
        glm::vec3 position{0.0f};
        float yaw = 0.0f; // 0 = to -z
        float speed = 0.0f;
        int score = 0;
        bool human = false;
        mge::Entity camera = mge::kNullEntity;
        glm::vec3 forward() const { return {-std::sin(yaw), 0.0f, -std::cos(yaw)}; }
    };

    class SplitScreenApp : public mge::Application {
    public:
        SplitScreenApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            bindControls();

            mge::GpuDevice& device = m_gpu->device();
            m_renderer = std::make_unique<mge::MeshRenderer>(device, m_gpu->swapchainFormat());
            m_painter = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            m_views = std::make_unique<mge::SceneViews>(device);
            if (!m_renderer->valid() || !m_painter->valid()) return false;
            m_views->shadows.enabled = true;
            m_views->shadows.resolution = 1024;
            m_views->shadows.cascadeCount = 2;
            m_views->shadows.maxDistance = 30.0f;

            using namespace mge::primitives;
            m_floor = device.uploadMesh(box({kHalf * 2, 0.2f, kHalf * 2}, {0.42f, 0.44f, 0.5f, 1.0f}));
            m_wall = device.uploadMesh(box({kHalf * 2, 1.0f, 0.4f}, {0.62f, 0.57f, 0.5f, 1.0f}));
            m_pillar = device.uploadMesh(cylinder(kPillarRadius, 3.0f, 20, true, {0.75f, 0.72f, 0.66f, 1}));
            m_crystal = device.uploadMesh(icosphere(0.32f, 0, {0.6f, 0.95f, 0.95f, 1.0f}));
            // Black, because what they show is their emissive texture
            const glm::vec4 black(0.0f, 0.0f, 0.0f, 1.0f);
            m_glass = device.uploadMesh(
                box({glm::length(kMirror.right) * 2, glm::length(kMirror.up) * 2, 0.02f}, black));
            m_screen = device.uploadMesh(box({4.8f, 2.7f, 0.05f}, black));
            m_frame = device.uploadMesh(box({5.1f, 3.0f, 0.1f}, {0.12f, 0.12f, 0.14f, 1.0f}));
            for (std::size_t i = 0; i < kMaxPlayers; i++) {
                m_body[i] = device.uploadMesh(capsule(kPlayerRadius, 1.5f, 24, 8, kColors[i]));
                m_mark[i] = device.uploadMesh(cone(0.9f, 2.2f, 3, kColors[i]));
                m_mirrors[i] = mge::RenderTexture(device, 640, 240, true);
            }
            m_map = mge::RenderTexture(device, 320, 320);
            m_film = mge::RenderTexture(device, 480, 270, true);

            m_lighting.sunDirection = glm::normalize(glm::vec3(-0.45f, -1.0f, -0.3f));
            m_lighting.fog = false;
            createCameras();
            const char* players = std::getenv("SPLIT_PLAYERS");
            start(players ? static_cast<std::size_t>(std::max(std::atoi(players), 1)) : 2);
            return true;
        }

        void onShutdown() override {
            for (mge::GpuMesh* mesh :
                 {&m_floor, &m_wall, &m_pillar, &m_crystal, &m_glass, &m_screen, &m_frame})
                *mesh = {};
            m_body = {};
            m_mark = {};
            m_mirrors = {};
            m_map = {};
            m_film = {};
            m_views.reset();
            m_painter.reset();
            m_renderer.reset();
        }

        void onFixedUpdate(float dt) override {
            if (m_pause > 0.0f) {
                m_pause -= dt;
                if (m_pause <= 0.0f) start(m_count);
                return;
            }
            for (std::size_t i = 0; i < m_count; i++) {
                const glm::vec2 wish = m_players[i].human ? stick(i) : seek(i);
                move(m_players[i], wish, dt);
                collect(i);
            }
        }

        void onUpdate(float dt) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Layout"))
                m_layout =
                    m_layout == mge::SplitLayout::Rows ? mge::SplitLayout::Columns : mge::SplitLayout::Rows;
            for (std::size_t i = 0; i < kMaxPlayers; i++) {
                if (m_platform->wasActionPressed("Play" + std::to_string(i + 1))) start(i + 1);
                if (glm::length(stick(i)) > 0.3f) m_players[i].human = true;
            }
            for (std::size_t i = 0; i < m_count; i++) follow(m_players[i], dt);
            aim(m_guard, {kHalf - 0.8f, 5.2f, kHalf - 0.8f},
                {4.0f * std::sin(static_cast<float>(time().elapsed()) * 0.4f), 0.0f, -2.0f});
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            const glm::uvec2 window(frame->width, frame->height);
            mge::SceneFrame scene;
            scene.cmd = frame->cmd;
            scene.target = frame->swapchain;
            scene.width = window.x;
            scene.height = window.y;
            scene.clearColor = {0.55f, 0.72f, 0.88f, 1.0f};
            scene.lighting = m_lighting;

            m_list.clear();
            addTexture(m_map, m_mapCamera, kHall | kMarks);
            addTexture(m_film, m_guard, kHall);
            for (std::size_t i = 0; i < m_count; i++) {
                mge::SceneView view;
                view.rect = mge::splitScreen(static_cast<int>(m_count), static_cast<int>(i), m_layout);
                view.layers = kHall | kScreen | mirrorLayer(i);
                view.camera = *mge::viewCamera(registry(), m_players[i].camera, view.size(window));
                // Each player sees something else in the mirror
                if (const auto reflected = mge::mirrorCamera(view.camera.position, kMirror, 60.0f)) {
                    mge::SceneView mirror;
                    mirror.camera = *reflected;
                    mirror.texture = &m_mirrors[i];
                    mirror.mirrored = true;
                    mirror.layers = kHall | kScreen;
                    m_list.push_back(mirror);
                }
                m_list.push_back(view);
            }
            m_views->render(
                *m_renderer, scene, m_list,
                [&](mge::MeshRenderer& renderer, const mge::SceneView& view) { draw(renderer, view); },
                [&](mge::ShadowPass& pass, const mge::SceneView&) {
                    forEachInHall([&](const mge::GpuMesh& mesh, const glm::mat4& model,
                                      const mge::MeshMaterial&) { pass.draw(mesh, model); });
                });

            const float density = std::max(std::round(frame->displayScale), 1.0f);
            m_painter->begin(window.x, window.y, density);
            drawHud(glm::vec2(window) / density);
            m_painter->flush(*frame->cmd, frame->swapchain);
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Split screen";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        mge::Registry& registry() { return world().registry(); }

        void bindControls() {
            mge::ActionMap& actions = m_platform->actions();
            using mge::Key;
            actions.bindAxis("Turn1", Key::D, Key::A);
            actions.bindAxis("Go1", Key::W, Key::S);
            actions.bindAxis("Turn2", Key::Right, Key::Left);
            actions.bindAxis("Go2", Key::Up, Key::Down);
            for (std::size_t i = 0; i < kMaxPlayers; i++) {
                const std::string number = std::to_string(i + 1);
                actions.bindAxis("Turn" + number, mge::GamepadAxis::LeftX, 1.0f, i);
                actions.bindAxis("Go" + number, mge::GamepadAxis::LeftY, -1.0f, i);
                actions.bind("Play" + number, std::array{Key::Num1, Key::Num2, Key::Num3, Key::Num4}[i]);
            }
            actions.bind("Layout", Key::Tab);
            actions.bind("Quit", Key::Escape);
        }

        void createCameras() {
            const auto create = [&](float fovDegrees) {
                const mge::Entity entity = registry().create();
                registry().add<mge::Transform>(entity);
                registry().add<mge::Camera>(entity).fovY = glm::radians(fovDegrees);
                return entity;
            };
            for (Player& player : m_players) player.camera = create(55.0f);
            m_guard = create(60.0f);
            // From above, -z up
            m_mapCamera = create(0.0f);
            mge::Camera& map = registry().get<mge::Camera>(m_mapCamera);
            map.projection = mge::ProjectionType::Orthographic;
            map.orthoHeight = kHalf * 2.0f + 1.0f;
            map.farPlane = 40.0f;
            mge::Transform& above = registry().get<mge::Transform>(m_mapCamera);
            above.position = {0.0f, 20.0f, 0.0f};
            above.rotation = glm::angleAxis(-glm::half_pi<float>(), glm::vec3(1, 0, 0));
        }

        void start(std::size_t count) {
            m_count = std::min(count, kMaxPlayers);
            m_pause = 0.0f;
            for (std::size_t i = 0; i < kMaxPlayers; i++) {
                Player& player = m_players[i];
                player.position = {static_cast<float>(i) * 4.0f - 6.0f, 0.0f, kHalf - 5.0f};
                player.yaw = player.speed = 0.0f;
                player.score = 0;
                follow(player, 1000.0f);
            }
            for (glm::vec3& crystal : m_crystals) crystal = freePlace();
        }

        // x: turn right, y: forwards
        glm::vec2 stick(std::size_t player) const {
            const std::string number = std::to_string(player + 1);
            return {m_platform->axis("Turn" + number), m_platform->axis("Go" + number)};
        }

        // The computer: to the closest crystal, and around the pillars
        glm::vec2 seek(std::size_t index) const {
            const Player& player = m_players[index];
            const auto distance = [&](const glm::vec3& place) {
                return glm::distance(place, player.position);
            };
            glm::vec3 there = *std::min_element(
                m_crystals.begin(), m_crystals.end(),
                [&](const glm::vec3& a, const glm::vec3& b) { return distance(a) < distance(b); });
            for (const glm::vec3& pillar : kPillars) {
                const glm::vec3 to = pillar - player.position, way = there - player.position;
                const float along = glm::dot(to, way) / std::max(glm::dot(way, way), 0.01f);
                const glm::vec3 side = player.position + way * along - pillar;
                const float room = kPillarRadius + kPlayerRadius + 0.3f;
                if (along > 0.0f && along < 1.0f && glm::length(to) < 4.0f && glm::length(side) < room) {
                    const glm::vec3 across = glm::normalize(glm::vec3(-way.z, 0.0f, way.x));
                    there = pillar + across * (glm::dot(side, across) < 0.0f ? -room : room) * 1.3f;
                }
            }
            const glm::vec3 way = there - player.position;
            const glm::vec3 ahead = player.forward();
            const glm::vec3 right(-ahead.z, 0.0f, ahead.x);
            const float turn = std::atan2(glm::dot(way, right), glm::dot(way, ahead));
            return {glm::clamp(turn * 2.0f, -1.0f, 1.0f), std::abs(turn) < 0.8f ? 0.85f : 0.2f};
        }

        void move(Player& player, const glm::vec2& wish, float dt) {
            player.yaw -= glm::clamp(wish.x, -1.0f, 1.0f) * 2.6f * dt;
            const float target = glm::clamp(wish.y, -0.5f, 1.0f) * 6.0f;
            player.speed += (target - player.speed) * std::min(dt * 6.0f, 1.0f);
            player.position += player.forward() * player.speed * dt;
            const auto pushOut = [&](const glm::vec3& centre, float room) {
                const glm::vec3 away = player.position - centre;
                const float distance = glm::length(away);
                if (distance > 0.001f && distance < room) player.position = centre + away * (room / distance);
            };
            for (const glm::vec3& pillar : kPillars) pushOut(pillar, kPillarRadius + kPlayerRadius);
            for (std::size_t i = 0; i < m_count; i++)
                if (&m_players[i] != &player) pushOut(m_players[i].position, kPlayerRadius * 2.0f);
            const float edge = kHalf - 0.2f - kPlayerRadius;
            player.position =
                glm::clamp(player.position, glm::vec3(-edge, 0, -edge), glm::vec3(edge, 0, edge));
        }

        void collect(std::size_t index) {
            Player& player = m_players[index];
            for (glm::vec3& crystal : m_crystals) {
                if (glm::distance(crystal, player.position) > 0.9f) continue;
                crystal = freePlace();
                if (++player.score < kToWin) continue;
                m_winner = index;
                m_pause = 4.0f;
                return;
            }
        }

        glm::vec3 freePlace() {
            for (;;) {
                const float edge = kHalf - 1.2f;
                // One by one: compilers call the arguments of a function in different orders
                const float z = m_random.range(-edge, edge);
                const float x = m_random.range(-edge, edge);
                const glm::vec3 place(x, 0.0f, z);
                const auto isNear = [&](const glm::vec3& other) {
                    return glm::distance(place, other) < 1.6f;
                };
                if (std::none_of(kPillars.begin(), kPillars.end(), isNear)) return place;
            }
        }

        void aim(mge::Entity camera, const glm::vec3& eye, const glm::vec3& target) {
            mge::Transform& transform = registry().get<mge::Transform>(camera);
            transform.position = eye;
            transform.rotation = glm::quatLookAt(glm::normalize(target - eye), glm::vec3(0, 1, 0));
        }

        // Behind the player, inside of the hall
        void follow(Player& player, float dt) {
            const float edge = kHalf - 0.5f;
            glm::vec3 wanted = player.position - player.forward() * 5.5f + glm::vec3(0.0f, 3.0f, 0.0f);
            wanted = glm::clamp(wanted, glm::vec3(-edge, 0, -edge), glm::vec3(edge, 10, edge));
            const glm::vec3 now = registry().get<mge::Transform>(player.camera).position;
            const glm::vec3 eye = glm::mix(now, wanted, 1.0f - std::exp(-5.0f * dt));
            aim(player.camera, eye, player.position + player.forward() * 2.5f + glm::vec3(0, 1.0f, 0));
        }

        void addTexture(mge::RenderTexture& texture, mge::Entity camera, std::uint32_t layers) {
            mge::SceneView view;
            view.texture = &texture;
            view.layers = layers;
            view.camera = *mge::viewCamera(registry(), camera, view.size({}));
            m_list.push_back(view);
        }

        // draw(mesh, model, material)
        template <class Draw> void forEachInHall(const Draw& draw) const {
            const auto at = [](const glm::vec3& place) { return glm::translate(glm::mat4(1.0f), place); };
            mge::MeshMaterial rough;
            rough.detailScale = 1.5f;
            rough.detailStrength = 0.25f;
            draw(m_floor, at({0.0f, -0.1f, 0.0f}), rough);
            for (int side = 0; side < 4; side++) {
                const glm::mat4 turned = glm::rotate(
                    glm::mat4(1.0f), static_cast<float>(side) * glm::half_pi<float>(), glm::vec3(0, 1, 0));
                const float height = side % 2 == 0 ? 4.2f : 1.4f;
                draw(m_wall,
                     glm::scale(glm::translate(turned, {0.0f, height * 0.5f, -kHalf - 0.15f}),
                                glm::vec3(1.0f, height, 1.0f)),
                     rough);
            }
            for (const glm::vec3& pillar : kPillars)
                draw(m_pillar, at(pillar + glm::vec3(0, 1.5f, 0)), rough);
            const auto seconds = static_cast<float>(time().elapsed());
            for (std::size_t i = 0; i < m_crystals.size(); i++) {
                const float phase = seconds * 2.0f + static_cast<float>(i);
                draw(m_crystal,
                     glm::rotate(at(m_crystals[i] + glm::vec3(0, 0.8f + 0.12f * std::sin(phase), 0)), phase,
                                 glm::vec3(0, 1, 0)),
                     mge::MeshMaterial::pbr(0.0f, 0.3f, glm::vec3(0.05f, 0.3f, 0.35f)));
            }
            for (std::size_t i = 0; i < m_count; i++)
                draw(m_body[i], at(m_players[i].position + glm::vec3(0, 0.75f, 0)), mge::MeshMaterial{});
        }

        // Shows the image of a texture as it is, whatever the light
        static mge::MeshMaterial showing(const mge::RenderTexture& texture, float brightness) {
            mge::MeshMaterial material = mge::MeshMaterial::pbr(0.0f, 1.0f, glm::vec3(brightness));
            material.emissiveTexture = &texture.texture();
            return material;
        }

        void draw(mge::MeshRenderer& renderer, const mge::SceneView& view) {
            forEachInHall(
                [&](const mge::GpuMesh& mesh, const glm::mat4& model, const mge::MeshMaterial& material) {
                    renderer.draw(mesh, model, nullptr, mge::MeshPass::Opaque, material);
                });
            const glm::mat4 none(1.0f);
            for (std::size_t i = 0; i < m_count; i++) {
                const Player& player = m_players[i];
                if (view.layers & mirrorLayer(i))
                    renderer.draw(m_glass, glm::translate(none, kMirror.center - glm::vec3(0, 0, 0.01f)),
                                  nullptr, mge::MeshPass::Opaque, showing(m_mirrors[i], 0.88f));
                if (view.layers & kMarks) {
                    // A triangle that points to where the player looks
                    glm::mat4 mark = glm::translate(none, player.position + glm::vec3(0, 6, 0));
                    mark = glm::rotate(mark, player.yaw, glm::vec3(0, 1, 0));
                    mark = glm::rotate(mark, -glm::half_pi<float>(), glm::vec3(1, 0, 0));
                    renderer.draw(m_mark[i], mark);
                }
            }
            if (view.layers & kScreen) { // Above the left wall, looking to +x
                const glm::mat4 screen = glm::rotate(glm::translate(none, {-kHalf + 0.1f, 2.9f, 1.0f}),
                                                     glm::half_pi<float>(), glm::vec3(0, 1, 0));
                renderer.draw(m_frame, glm::translate(screen, {0.0f, 0.0f, -0.06f}));
                renderer.draw(m_screen, screen, nullptr, mge::MeshPass::Opaque, showing(m_film, 0.95f));
            }
        }

        void drawHud(const glm::vec2& window) {
            const glm::vec4 dark(0.04f, 0.05f, 0.07f, 1.0f);
            const auto centred = [&](const std::string& text, glm::vec2 at, const glm::vec4& color,
                                     float scale) {
                at.x -= mge::Font::builtin().measure(text, scale).x * 0.5f;
                m_painter->text(at + glm::vec2(scale), text, dark, scale);
                m_painter->text(at, text, color, scale);
            };
            for (std::size_t i = 0; i < m_count; i++) {
                const mge::ViewRect part =
                    mge::splitScreen(static_cast<int>(m_count), static_cast<int>(i), m_layout);
                const glm::vec2 from = glm::vec2(part.x, part.y) * window;
                const glm::vec2 size = glm::vec2(part.width, part.height) * window;
                m_painter->rectOutline(from, size, dark, 2.0f);
                const Player& player = m_players[i];
                // In the outer corner, not under the map
                const glm::vec2 corner(part.x > 0.0f ? from.x + size.x - 174.0f : from.x, from.y);
                m_painter->rect(corner + glm::vec2(12), {150.0f, 26.0f}, {0.04f, 0.05f, 0.07f, 0.7f});
                m_painter->text(corner + glm::vec2(20, 17), kNames[i], kColors[i], 2.0f);
                m_painter->text(corner + glm::vec2(126, 17), std::to_string(player.score), glm::vec4(1.0f),
                                2.0f);
                if (!player.human)
                    m_painter->text(corner + glm::vec2(20, 44), "computer", {1.0f, 1.0f, 1.0f, 0.7f});
            }
            // The map: in the middle, or at the lower edge if that is where somebody plays
            const float side = std::min(window.x, window.y) * 0.27f;
            const float y = m_count >= 3 ? (window.y - side) * 0.5f : window.y - side - 12.0f;
            const glm::vec2 place = glm::floor(glm::vec2((window.x - side) * 0.5f, y));
            m_painter->rect(place - glm::vec2(3), glm::vec2(side + 6.0f), dark);
            m_painter->image(&m_map.texture(), place, glm::vec2(side));
            if (m_pause > 0.0f)
                centred(std::string(kNames[m_winner]) + " WINS", {window.x * 0.5f, window.y * 0.3f},
                        kColors[m_winner], 5.0f);
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::Renderer2D> m_painter;
        std::unique_ptr<mge::SceneViews> m_views;
        std::vector<mge::SceneView> m_list; // Of this frame
        mge::Lighting m_lighting;
        mge::GpuMesh m_floor, m_wall, m_pillar, m_crystal, m_glass, m_screen, m_frame;
        std::array<mge::GpuMesh, kMaxPlayers> m_body, m_mark;
        std::array<mge::RenderTexture, kMaxPlayers> m_mirrors;
        mge::RenderTexture m_map, m_film;

        std::array<Player, kMaxPlayers> m_players;
        std::array<glm::vec3, 9> m_crystals{};
        mge::Pcg32 m_random{528};
        mge::Entity m_guard = mge::kNullEntity;
        mge::Entity m_mapCamera = mge::kNullEntity;
        mge::SplitLayout m_layout = mge::SplitLayout::Columns;
        std::size_t m_count = 2;
        std::size_t m_winner = 0;
        float m_pause = 0.0f; // After somebody has won
    };

} // namespace

mge::Application* mge::createApplication() {
    return new SplitScreenApp();
}
