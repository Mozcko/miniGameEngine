// Lua scripting (#188): a ring of cubes whose motion is written in Lua. The script is embedded (zero-asset);
// run with LUA_SPIN_SCRIPT=path/to/spin.lua to load it from a file instead – edit and save it while the game
// runs to see the change without a restart (a script error is logged and the game keeps running). Esc quits.
#include <mge/lua/LuaScripting.h>
#include <mge/mge.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cstdlib>
#include <memory>

namespace {

    constexpr const char* kScript = R"(
-- Each cube bobs and spins; self keeps per-cube state across frames and reloads
local M = {}

function M.on_start(self)
  local t = mge.get(self.entity, "Transform")
  self.base = t.position[2]
  self.phase = t.position[1] * 0.7 + t.position[3] * 0.3
end

function M.on_update(self, dt)
  local t = mge.get(self.entity, "Transform")
  local now = mge.time()
  t.position[2] = self.base + math.sin(now * 2 + self.phase) * 0.5
  t.rotation = mge.quat_euler(now * 0.7, now + self.phase, 0)
  mge.set(self.entity, "Transform", t)
end

return M
)";

    class LuaSpinApp : public mge::Application {
    public:
        LuaSpinApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            if (!m_platform || !m_gpu) return false;
            m_platform->actions().bind("Quit", mge::Key::Escape);

            m_lua = std::make_unique<mge::LuaScripting>(world().registry());
            m_lua->attachInput(&m_platform->input(), &m_platform->actions());
            const char* file = std::getenv("LUA_SPIN_SCRIPT");
            if (!(file && *file && m_lua->loadFile("spin", file))) m_lua->loadString("spin", kScript);
            mge::addLuaSystem(world(), *m_lua);

            mge::Registry& registry = world().registry();
            for (int i = 0; i < 12; ++i) {
                const float a = float(i) / 12.0f * 6.2831853f;
                const mge::Entity cube = registry.create();
                registry.add<mge::Transform>(cube).position = {std::cos(a) * 4.0f, 0.0f, std::sin(a) * 4.0f};
                registry.add<mge::LuaScript>(cube).module = "spin";
            }

            m_renderer = std::make_unique<mge::MeshRenderer>(m_gpu->device(), m_gpu->swapchainFormat());
            if (!m_renderer->valid()) return false;
            m_cube = m_gpu->device().uploadMesh(
                mge::primitives::box(glm::vec3(1.0f), {0.95f, 0.55f, 0.25f, 1.0f}));
            m_lighting.sunDirection = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.3f));
            m_lighting.sunColor = glm::vec3(0.9f);
            m_lighting.skyAmbient = glm::vec3(0.35f, 0.38f, 0.45f);
            m_lighting.groundAmbient = glm::vec3(0.15f);
            return true;
        }

        void onUpdate(float) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            const float aspect = float(frame->width) / float(frame->height > 0 ? frame->height : 1);
            const glm::vec3 eye(0.0f, 6.0f, 10.0f);
            const glm::mat4 viewProj = glm::perspectiveRH_ZO(glm::radians(50.0f), aspect, 0.1f, 100.0f) *
                                       glm::lookAt(eye, glm::vec3(0.0f), glm::vec3(0, 1, 0));
            if (!m_renderer->begin(*frame->cmd, frame->swapchain, frame->width, frame->height,
                                   glm::vec4(0.1f, 0.12f, 0.16f, 1.0f)))
                return;
            m_renderer->setCamera(viewProj, eye);
            m_renderer->setLighting(m_lighting);
            world().registry().each<mge::Transform, mge::LuaScript>(
                [&](mge::Entity, mge::Transform& t, mge::LuaScript&) {
                    m_renderer->draw(m_cube, t.localMatrix());
                });
            m_renderer->end();
        }

        void onShutdown() override {
            m_cube = {};
            m_renderer.reset();
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Lua scripting";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        std::unique_ptr<mge::LuaScripting> m_lua;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        mge::GpuMesh m_cube;
        mge::Lighting m_lighting;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new LuaSpinApp();
}
