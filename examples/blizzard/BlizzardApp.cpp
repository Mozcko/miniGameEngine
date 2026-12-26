// Blizzard (#522): 120,000 snowflakes and 30,000 embers, all of them simulated by the GPU. They land on what
// the camera sees, whatever it is: the snow lies down, the embers jump. No files.
// Mouse or right stick: look around, wheel: closer, Space / South: throw a log into the fire, F / North: the
// wind, C / West: collisions on and off, Esc: quit.
#include <mge/graphics/GpuParticles.h>
#include <mge/mge.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace {

    constexpr std::array<const char*, 3> kWindNames = {"BREEZE", "GALE", "NONE"};
    constexpr std::array<glm::vec3, 3> kWinds = {glm::vec3(2.5f, 0.0f, 0.8f), glm::vec3(13.0f, 0.0f, 3.0f),
                                                 glm::vec3(0.0f)};
    constexpr glm::vec3 kFire{0.0f, 0.25f, 1.0f};
    constexpr float kSnowDrag = 0.8f;

    mge::ParticleEmitterDesc snowflakes() {
        mge::ParticleEmitterDesc d;
        d.capacity = 120000;
        d.rate = 17000.0f;
        d.shape = mge::EmitterShape::Box;
        d.boxHalfExtents = {16.0f, 0.5f, 14.0f};
        d.direction = {0.0f, -1.0f, 0.0f};
        d.coneAngle = 40.0f;
        d.speedMin = 1.0f;
        d.speedMax = 3.0f;
        d.lifeMin = 6.0f;
        d.lifeMax = 7.0f;
        d.sizeMin = 0.03f;
        d.sizeMax = 0.06f;
        d.drag = kSnowDrag;
        d.colorOverLife = {{0.0f, 0.05f, 0.9f, 1.0f},
                           {glm::vec4(0.8f, 0.86f, 1.0f, 0.0f), glm::vec4(0.8f, 0.86f, 1.0f, 0.9f),
                            glm::vec4(0.7f, 0.76f, 0.9f, 0.9f), glm::vec4(0.7f, 0.76f, 0.9f, 0.0f)},
                           4};
        return d;
    }

    mge::ParticleEmitterDesc embers() {
        mge::ParticleEmitterDesc d;
        d.capacity = 30000;
        d.rate = 700.0f;
        d.shape = mge::EmitterShape::Cone;
        d.radius = 0.25f;
        d.coneAngle = 35.0f;
        d.speedMin = 2.0f;
        d.speedMax = 6.5f;
        d.lifeMin = 0.8f;
        d.lifeMax = 2.5f;
        d.sizeMin = 0.015f;
        d.sizeMax = 0.04f;
        d.gravity = {0.4f, -6.0f, 0.0f};
        d.drag = 0.5f;
        d.colorOverLife = {{0.0f, 0.4f, 1.0f, 1.0f},
                           {glm::vec4(1.0f, 0.9f, 0.5f, 1.0f), glm::vec4(1.0f, 0.45f, 0.1f, 1.0f),
                            glm::vec4(0.6f, 0.08f, 0.02f, 0.0f), glm::vec4(0.0f)},
                           3};
        d.blend = mge::ParticleBlend::Additive;
        d.seed = 2;
        return d;
    }

    class BlizzardApp : public mge::Application {
    public:
        BlizzardApp() : mge::Application(makeConfig()) {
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
            m_particles = std::make_unique<mge::GpuParticleRenderer>(device, m_gpu->swapchainFormat());
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            m_overlay.setVisible(false);
            if (!m_renderer->valid() || !m_particles->valid() || !m_ui->valid()) return false;

            m_box = device.uploadMesh(mge::primitives::box(glm::vec3(1.0f)));
            m_cone = device.uploadMesh(mge::primitives::cone(1.0f, 1.0f, 9));
            m_log = device.uploadMesh(mge::primitives::cylinder(0.09f, 1.1f, 10));
            m_instances = std::make_unique<mge::InstanceBuffer>(device);
            build();
            if (!m_instances->upload()) return false;

            m_snow = mge::GpuParticleEmitter(device, snowflakes());
            m_snow.collision.enabled = true;
            m_snow.collision.bounce = 0.0f;
            m_snow.collision.friction = 1.0f;
            m_embers = mge::GpuParticleEmitter(device, embers());
            m_embers.collision.enabled = true;
            m_embers.collision.bounce = 0.5f;
            m_flames = mge::GpuParticleEmitter(device, mge::particles::fire());
            m_smoke = mge::GpuParticleEmitter(device, mge::particles::smoke());
            if (!m_snow.valid() || !m_embers.valid() || !m_flames.valid() || !m_smoke.valid()) return false;
            setWind(0);
            // It has been snowing for a while
            for (int step = 0; step < 300; step++) {
                stepParticles(1.0f / 60.0f);
                if (step % 20 != 0) continue;
                mge::CommandBuffer cmd = device.acquireCommandBuffer();
                for (mge::GpuParticleEmitter* emitter : {&m_snow, &m_embers, &m_flames, &m_smoke})
                    m_particles->simulate(cmd, *emitter);
                cmd.submit();
            }

            m_lighting.sunDirection = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.5f)); // The moon
            m_lighting.sunColor = {0.16f, 0.19f, 0.28f};
            m_lighting.skyAmbient = {0.1f, 0.12f, 0.19f};
            m_lighting.groundAmbient = {0.07f, 0.08f, 0.11f};
            m_lighting.fog = true;
            m_lighting.fogColor = {0.045f, 0.055f, 0.09f};
            m_lighting.fogStart = 12.0f;
            m_lighting.fogEnd = 38.0f;
            m_camera.config().distance = 9.5f;
            m_camera.config().minDistance = 3.0f;
            m_camera.config().maxDistance = 16.0f;
            m_camera.setAngles(-75.0f, -13.0f);
            m_camera.snap(glm::vec3(0.0f));
            return true;
        }

        void onShutdown() override {
            m_snow = {};
            m_embers = {};
            m_flames = {};
            m_smoke = {};
            for (mge::GpuMesh* mesh : {&m_box, &m_cone, &m_log}) *mesh = {};
            m_instances.reset();
            m_ui.reset();
            m_particles.reset();
            m_renderer.reset();
        }

        void onFixedUpdate(float dt) override {
            m_time += dt;
            stepParticles(dt);
        }

        void onUpdate(float dt) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Wind")) setWind((m_wind + 1) % kWinds.size());
            if (m_platform->wasActionPressed("Log")) m_embers.burst(12000, kFire);
            if (m_platform->wasActionPressed("Collisions"))
                m_snow.collision.enabled = m_embers.collision.enabled = !m_embers.collision.enabled;
            if (m_platform->wasActionPressed("Overlay")) m_overlay.setVisible(!m_overlay.visible());
            mge::ThirdPersonCameraInput look;
            const mge::Vec2f mouse = m_platform->input().mouseDelta();
            look.lookX = mouse.x + m_platform->axis("LookX") * 900.0f * dt;
            look.lookY = mouse.y + m_platform->axis("LookY") * 600.0f * dt;
            look.zoom = m_platform->input().wheel();
            m_camera.update(dt, glm::vec3(0.0f), look);
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            mge::CommandBuffer& cmd = *frame->cmd;
            // What the last frame saw is what they land on
            for (mge::GpuParticleEmitter* emitter : {&m_snow, &m_embers, &m_flames, &m_smoke})
                m_particles->simulate(cmd, *emitter, &m_renderer->sceneDepth());

            mge::Transform eye;
            m_camera.apply(eye);
            eye.position.y = std::max(eye.position.y, 0.3f);
            const float aspect = float(frame->width) / float(std::max(frame->height, 1u));
            const mge::CameraMatrices camera = mge::viewCamera(
                glm::inverse(glm::translate(glm::mat4(1.0f), eye.position) * glm::mat4_cast(eye.rotation)),
                glm::perspectiveRH_ZO(glm::radians(55.0f), aspect, 0.1f, 60.0f));
            const glm::vec4 night(m_lighting.fogColor, 1.0f);
            if (m_renderer->begin(cmd, frame->swapchain, frame->width, frame->height, night)) {
                m_renderer->setCamera(camera.viewProjection, camera.position);
                m_renderer->setLighting(m_lighting);
                const float flicker = 0.3f * std::sin(m_time * 11.0f) + 0.2f * std::sin(m_time * 23.0f);
                m_renderer->setLocalLights({mge::LocalLight::point(
                    kFire + glm::vec3(0.0f, 0.9f, 0.0f), {1.0f, 0.5f, 0.2f}, 1.5f + 0.5f * flicker, 11.0f)});
                mge::MeshMaterial rough;
                rough.detailScale = 3.0f;
                rough.detailStrength = 0.12f;
                for (const Parts& parts : m_parts) {
                    m_renderer->drawInstanced(*parts.mesh, *m_instances, parts.first, parts.count, nullptr,
                                              mge::MeshPass::Opaque, rough);
                }
                m_particles->draw(*m_renderer, m_smoke, camera);
                m_particles->draw(*m_renderer, m_snow, camera);
                m_particles->draw(*m_renderer, m_flames, camera);
                m_particles->draw(*m_renderer, m_embers, camera);
                m_renderer->end();
            }
            drawUi(*frame);
        }

    private:
        struct Parts { // Of the scene, with the same mesh
            const mge::GpuMesh* mesh;
            std::uint32_t first;
            std::uint32_t count;
        };

        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Blizzard";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        void bindControls() {
            m_platform->setCursorLocked(true);
            mge::ActionMap& actions = m_platform->actions();
            actions.bindAxis("LookX", mge::GamepadAxis::RightX);
            actions.bindAxis("LookY", mge::GamepadAxis::RightY);
            actions.bind("Log", mge::Key::Space);
            actions.bind("Log", mge::GamepadButton::South);
            actions.bind("Wind", mge::Key::F);
            actions.bind("Wind", mge::GamepadButton::North);
            actions.bind("Collisions", mge::Key::C);
            actions.bind("Collisions", mge::GamepadButton::West);
            actions.bind("Overlay", mge::Key::F1);
            actions.bind("Quit", mge::Key::Escape);
        }

        // The drag brings the flakes to the speed of the wind
        void setWind(std::size_t wind) {
            m_wind = wind;
            mge::ParticleEmitterDesc desc = m_snow.desc();
            desc.gravity = (kWinds[wind] + glm::vec3(0.0f, -2.2f, 0.0f)) * kSnowDrag;
            m_snow.setDesc(desc);
        }

        void stepParticles(float dt) {
            // From where the wind comes, so that it falls around the fire
            m_snow.update(dt, glm::vec3(0.0f, 9.0f, 0.0f) - kWinds[m_wind] * 0.6f);
            m_embers.update(dt, kFire);
            m_flames.update(dt, kFire);
            m_smoke.update(dt, kFire + glm::vec3(0.0f, 1.0f, 0.0f));
        }

        void add(const mge::GpuMesh& mesh, const glm::vec3& center, const glm::vec3& size,
                 const glm::vec3& color, const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f)) {
            const glm::mat4 model = glm::translate(glm::mat4(1.0f), center) * glm::mat4_cast(rotation) *
                                    glm::scale(glm::mat4(1.0f), size);
            const std::uint32_t index = m_instances->add({model, glm::vec4(color, 1.0f)});
            if (m_parts.empty() || m_parts.back().mesh != &mesh) m_parts.push_back({&mesh, index, 0});
            m_parts.back().count++;
        }

        // A hut, fir trees and a fire
        void build() {
            const glm::vec3 snow(0.75f, 0.8f, 0.9f), wood(0.4f, 0.26f, 0.15f), green(0.12f, 0.25f, 0.17f);
            add(m_box, {0.0f, -0.5f, 0.0f}, {80.0f, 1.0f, 80.0f}, snow);
            add(m_box, {-3.6f, 1.1f, -2.0f}, {3.2f, 2.2f, 3.0f}, wood);
            add(m_box, {-3.6f, 0.8f, -0.48f}, {0.8f, 1.6f, 0.06f}, wood * 0.5f);
            add(m_box, {-3.6f, 2.05f, -2.0f}, {2.1f, 2.1f, 2.98f}, wood,
                glm::angleAxis(0.7854f, glm::vec3(0, 0, 1))); // Up to the roof
            for (const float side : {-1.0f, 1.0f}) {
                add(m_box, {-3.6f + side * 0.95f, 2.75f, -2.0f}, {2.4f, 0.16f, 3.6f}, snow,
                    glm::angleAxis(-side * 0.7f, glm::vec3(0, 0, 1)));
            }
            struct Tree {
                glm::vec3 foot;
                float height;
            };
            std::vector<Tree> trees;
            mge::Pcg32 random(522);
            for (int i = 0; i < 46; i++) {
                const float angle = 6.2831853f * random.nextFloat01();
                const float away = 7.0f + 13.0f * random.nextFloat01();
                const float height = 2.5f + 2.5f * random.nextFloat01();
                const glm::vec3 foot(std::cos(angle) * away, 0.0f, std::sin(angle) * away);
                trees.push_back({foot, height});
                add(m_box, foot + glm::vec3(0.0f, 0.3f, 0.0f), {0.22f, 0.6f, 0.22f}, wood);
            }
            add(m_box, {1.9f, 0.3f, 2.0f}, {1.5f, 0.12f, 0.45f}, wood,
                glm::angleAxis(0.7f, glm::vec3(0, 1, 0)));
            add(m_box, {1.9f, 0.12f, 2.0f}, {0.9f, 0.24f, 0.3f}, wood,
                glm::angleAxis(0.7f, glm::vec3(0, 1, 0)));
            for (const Tree& tree : trees) {
                for (int level = 0; level < 3; level++) {
                    const float up = float(level) / 3.0f;
                    add(m_cone, tree.foot + glm::vec3(0.0f, 0.5f + tree.height * (0.2f + up * 0.75f), 0.0f),
                        {1.1f - up, tree.height * 0.45f, 1.1f - up}, green * (1.0f + 0.4f * up));
                }
            }
            for (int i = 0; i < 5; i++) {
                const glm::quat around = glm::angleAxis(1.2566f * float(i), glm::vec3(0, 1, 0));
                add(m_log, glm::vec3(kFire.x, 0.22f, kFire.z) + around * glm::vec3(0.28f, 0.0f, 0.0f),
                    glm::vec3(1.0f), wood * 0.6f, around * glm::angleAxis(1.0f, glm::vec3(0, 0, 1)));
            }
        }

        void drawUi(const mge::GpuFrame& frame) {
            m_ui->begin(frame.width, frame.height, std::max(1, int(std::lround(frame.displayScale))));
            const std::size_t count = std::size_t(m_snow.aliveAtMost()) + m_embers.aliveAtMost() +
                                      m_flames.aliveAtMost() + m_smoke.aliveAtMost();
            m_ui->text({16.0f, 16.0f},
                       std::to_string(count) + " PARTICLES   WIND: " + kWindNames[m_wind] +
                           "   COLLISIONS: " + (m_embers.collision.enabled ? "ON" : "OFF"),
                       glm::vec4(0.9f), 1.0f);
            m_ui->text({16.0f, 32.0f}, "SPACE: LOG   F: WIND   C: COLLISIONS   F1: TIMES   ESC: QUIT",
                       glm::vec4(0.6f, 0.65f, 0.75f, 1.0f), 1.0f);
            m_overlay.addFrame(float(time().unscaledDelta()) * 1000.0f, frame.acquireMs);
            m_overlay.setProfile(profiler());
            m_overlay.draw(*m_ui, {16.0f, 52.0f});
            m_ui->flush(*frame.cmd, frame.swapchain);
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::GpuParticleRenderer> m_particles;
        std::unique_ptr<mge::Renderer2D> m_ui;
        mge::DebugOverlay m_overlay;
        mge::GpuMesh m_box, m_cone, m_log;
        std::unique_ptr<mge::InstanceBuffer> m_instances;
        std::vector<Parts> m_parts;
        mge::GpuParticleEmitter m_snow, m_embers, m_flames, m_smoke;
        mge::Lighting m_lighting;
        mge::ThirdPersonCamera m_camera;
        std::size_t m_wind = 0;
        float m_time = 0.0f;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new BlizzardApp();
}
