// Navmesh demo (#209): red enemies chase the blue player through a dungeon, re-planning paths on a navmesh
// built from the level's triangles. Procedural level by default (no files); NAV_DUNGEON_MODEL=<file.glb>
// uses any glTF level instead (its walkable triangles become the navmesh).
// WASD / left stick: move (the player wanders on autopilot when idle). F3: show paths. Esc: quit.
#include <examples/nav_dungeon/DungeonLogic.h>
#include <examples/nav_dungeon/Guard.h>
#include <mge/mge.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cstdlib>
#include <memory>
#include <optional>
#include <string>

namespace {

    class NavDungeonApp : public mge::Application {
    public:
        NavDungeonApp() : mge::Application(makeConfig()) {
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
            actions.bindAxis("MoveZ", mge::Key::S, mge::Key::W);
            actions.bindAxis("MoveX", mge::GamepadAxis::LeftX);
            actions.bindAxis("MoveZ", mge::GamepadAxis::LeftY);
            actions.bind("Paths", mge::Key::F3);
            actions.bind("Quit", mge::Key::Escape);

            mge::MeshData level;
            glm::vec3 start(0.0f);
            const char* modelPath = std::getenv("NAV_DUNGEON_MODEL");
            if (modelPath && *modelPath) {
                if (std::optional<mge::GltfModel> model = mge::loadGltfFile(modelPath)) {
                    level = navdungeon::flattenGltf(*model);
                    start = model->bounds().center();
                    MGE_LOG_INFO("NavDungeon", "Level from ", modelPath, ": ", level.triangleCount(),
                                 " triangles");
                } else {
                    MGE_LOG_WARN("NavDungeon", "Could not load ", modelPath,
                                 ", using the procedural dungeon");
                }
            }
            if (level.empty()) {
                m_layout = navdungeon::generateLayout(7);
                level = navdungeon::buildDungeonMesh(m_layout);
                start = glm::vec3(m_layout.roomCenters.front().x + 0.5f, 0.0f,
                                  m_layout.roomCenters.front().y + 0.5f);
            }
            m_sim = std::make_unique<navdungeon::DungeonSim>(level, start, 1234u);
            if (!m_sim->valid()) {
                MGE_LOG_ERROR("NavDungeon", "No walkable surface near the start point");
                return false;
            }
            MGE_LOG_INFO("NavDungeon", "Navmesh: ", m_sim->navMesh().triangleCount(), " triangles, ",
                         m_sim->navMesh().regionCount(), " regions");
            // AI guard (#210) patrolling the last rooms of the procedural layout (sight cone needs its walls)
            if (m_layout.roomCenters.size() >= 3) {
                std::vector<glm::vec3> route;
                for (std::size_t i = m_layout.roomCenters.size() - 3; i < m_layout.roomCenters.size(); ++i)
                    route.emplace_back(m_layout.roomCenters[i].x + 0.5f, 0.0f,
                                       m_layout.roomCenters[i].y + 0.5f);
                m_guard = std::make_unique<navdungeon::Guard>(m_sim->navMesh(), m_layout, std::move(route));
            }

            mge::GpuDevice& device = m_gpu->device();
            m_renderer = std::make_unique<mge::MeshRenderer>(device, m_gpu->swapchainFormat());
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            m_debug = std::make_unique<mge::DebugDraw>(device);
            if (!m_ui->valid()) return false;
            m_levelMesh = device.uploadMesh(level);
            m_playerMesh =
                device.uploadMesh(mge::primitives::uvSphere(0.35f, 20, 12, {0.3f, 0.75f, 1.0f, 1.0f}));
            m_enemyMesh =
                device.uploadMesh(mge::primitives::box({0.5f, 0.7f, 0.5f}, {0.95f, 0.25f, 0.2f, 1.0f}));
            m_guardMesh =
                device.uploadMesh(mge::primitives::box({0.6f, 0.9f, 0.6f}, {0.95f, 0.8f, 0.2f, 1.0f}));

            m_lighting.sunDirection = glm::normalize(glm::vec3(-0.3f, -1.0f, -0.5f));
            m_lighting.sunColor = glm::vec3(1.0f, 0.9f, 0.8f);
            m_lighting.skyAmbient = glm::vec3(0.35f, 0.35f, 0.45f);
            m_lighting.groundAmbient = glm::vec3(0.15f, 0.12f, 0.1f);
            m_lighting.fog = true;
            m_lighting.fogColor = glm::vec3(0.05f, 0.05f, 0.08f);
            m_lighting.fogStart = 18.0f;
            m_lighting.fogEnd = 45.0f;
            m_showPaths = std::getenv("SANDBOX_DEBUG") != nullptr;
            return true;
        }

        void onFixedUpdate(float fixedDt) override {
            const glm::vec2 input(m_platform->axis("MoveX"), m_platform->axis("MoveZ"));
            m_sim->step(fixedDt, input);
            if (m_guard) m_guard->step(fixedDt, m_sim->playerPosition());
        }

        void onUpdate(float) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Paths")) m_showPaths = !m_showPaths;
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            const glm::vec3 player = m_sim->playerPosition();
            const float aspect =
                static_cast<float>(frame->width) / static_cast<float>(frame->height > 0 ? frame->height : 1);
            const glm::mat4 proj = glm::perspectiveRH_ZO(glm::radians(50.0f), aspect, 0.1f, 120.0f);
            const glm::vec3 eye = player + glm::vec3(0.0f, 14.0f, 9.0f);
            const glm::mat4 view = glm::lookAt(eye, player, glm::vec3(0.0f, 1.0f, 0.0f));

            if (m_renderer->begin(*frame->cmd, frame->swapchain, frame->width, frame->height,
                                  glm::vec4(0.05f, 0.05f, 0.08f, 1.0f))) {
                m_renderer->setCamera(proj * view, eye);
                m_renderer->setLighting(m_lighting);
                m_renderer->draw(m_levelMesh, glm::mat4(1.0f));
                m_renderer->draw(m_playerMesh,
                                 glm::translate(glm::mat4(1.0f), player + glm::vec3(0, 0.35f, 0)));
                for (const navdungeon::Enemy& enemy : m_sim->enemies()) {
                    m_renderer->draw(m_enemyMesh, glm::translate(glm::mat4(1.0f),
                                                                 enemy.position + glm::vec3(0, 0.35f, 0)));
                }
                if (m_guard) {
                    m_renderer->draw(
                        m_guardMesh,
                        glm::translate(glm::mat4(1.0f), m_guard->position() + glm::vec3(0, 0.45f, 0)));
                    // Sight cone: red while alerted
                    const glm::vec4 color = m_guard->alerted() ? glm::vec4(1.0f, 0.2f, 0.2f, 1.0f)
                                                               : glm::vec4(1.0f, 0.9f, 0.3f, 1.0f);
                    const std::vector<glm::vec3> cone =
                        mge::sightConeOutline(m_guard->position() + glm::vec3(0, 0.1f, 0), m_guard->forward(),
                                              m_guard->settings().sight);
                    for (std::size_t i = 1; i < cone.size(); ++i) m_debug->line(cone[i - 1], cone[i], color);
                    if (const mge::PerceivedTarget* t = m_guard->perception().best())
                        m_debug->sphere(t->lastKnownPosition - glm::vec3(0, 1.0f, 0), 0.2f, color);
                }
                if (m_showPaths) {
                    const glm::vec3 lift(0.0f, 0.05f, 0.0f);
                    for (const navdungeon::Enemy& enemy : m_sim->enemies()) {
                        const std::vector<glm::vec3>& points = enemy.path.points;
                        for (std::size_t i = enemy.cursor; i < points.size(); ++i) {
                            const glm::vec3 from = i == enemy.cursor ? enemy.position : points[i - 1];
                            m_debug->line(from + lift, points[i] + lift, {1.0f, 0.6f, 0.2f, 1.0f});
                        }
                    }
                    const std::vector<glm::vec3>& points = m_sim->playerPath().points;
                    for (std::size_t i = 1; i < points.size(); ++i) {
                        m_debug->line(points[i - 1] + lift, points[i] + lift, {0.3f, 0.8f, 1.0f, 1.0f});
                    }
                }
                m_debug->flush(*m_renderer);
                m_renderer->end();
            }

            m_ui->begin(frame->width, frame->height, 1.0f);
            m_ui->text({16.0f, 16.0f}, "CAUGHT: " + std::to_string(m_sim->catches()), glm::vec4(1.0f), 2.0f);
            m_ui->text({16.0f, 44.0f}, "WASD MOVE (IDLE = AUTOPILOT)  F3 PATHS  ESC QUIT",
                       glm::vec4(0.8f, 0.8f, 0.9f, 1.0f), 1.0f);
            if (m_guard)
                m_ui->text({16.0f, 60.0f}, "GUARD: " + m_guard->state(), glm::vec4(1.0f, 0.9f, 0.3f, 1.0f),
                           1.0f);
            m_ui->flush(*frame->cmd, frame->swapchain);
        }

        void onShutdown() override {
            m_levelMesh = {};
            m_playerMesh = {};
            m_enemyMesh = {};
            m_guardMesh = {};
            m_debug.reset();
            m_renderer.reset();
            m_ui.reset();
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Navmesh dungeon";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        navdungeon::Layout m_layout;
        std::unique_ptr<navdungeon::DungeonSim> m_sim;
        std::unique_ptr<navdungeon::Guard> m_guard;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::Renderer2D> m_ui;
        std::unique_ptr<mge::DebugDraw> m_debug;
        mge::GpuMesh m_levelMesh;
        mge::GpuMesh m_playerMesh;
        mge::GpuMesh m_guardMesh;
        mge::GpuMesh m_enemyMesh;
        mge::Lighting m_lighting;
        bool m_showPaths = false;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new NavDungeonApp();
}
