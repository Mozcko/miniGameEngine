// Lagoon hall (#526): a bath hall by the sea, all of code. A pool and the waves outside bend what is under
// them and mirror what is above; the polished floor mirrors what is in view, and the brass and the rest take
// their reflections from a probe in the hall. WASD / left stick: move, mouse / right stick: look, Space /
// Shift: up / down, Ctrl: fast, 1: reflection probe, 2: screen-space reflections, 3: refraction, T: time of
// day, F1: times, Esc: quit.
#include <mge/graphics/SceneViews.h>
#include <mge/mge.h>
#include <mge/procgen/MeshOps.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_precision.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

    constexpr float kPoolLevel = -0.18f;
    constexpr float kSeaLevel = -1.5f;

    // A box from corner to corner whose texture is as large on every side: tile = metres per repetition
    mge::MeshData slab(const glm::vec3& low, const glm::vec3& high, float tile) {
        mge::MeshData mesh = mge::primitives::box(high - low);
        mge::transformMesh(mesh, glm::translate(glm::mat4(1.0f), (low + high) * 0.5f));
        for (std::size_t i = 0; i < mesh.vertexCount(); i++) {
            const glm::vec3 p = mesh.positions[i] / tile;
            const glm::vec3 n = glm::abs(mesh.normals[i]);
            mesh.uvs[i] = n.y > 0.5f   ? glm::vec2(p.x, p.z)
                          : n.x > 0.5f ? glm::vec2(p.z, p.y)
                                       : glm::vec2(p.x, p.y);
        }
        return mesh;
    }

    // `count` x `count` tiles in two colours, with joints between them
    mge::Texture2D tiles(mge::GpuDevice& device, const glm::vec3& a, const glm::vec3& b,
                         const glm::vec3& joint, int count, float jointWidth) {
        constexpr int kSize = 256;
        const mge::Noise noise(526);
        std::vector<glm::u8vec4> pixels;
        for (int y = 0; y < kSize; y++) {
            for (int x = 0; x < kSize; x++) {
                const glm::vec2 at = (glm::vec2(x, y) + 0.5f) * (float(count) / float(kSize));
                const glm::ivec2 tile(at);
                const glm::vec2 inside = at - glm::vec2(tile);
                const float edge = std::min({inside.x, inside.y, 1.0f - inside.x, 1.0f - inside.y});
                const float vein =
                    std::abs(noise.simplex(at.x * 1.3f + float(tile.x * 7), at.y * 1.3f + float(tile.y * 5)));
                glm::vec3 color = (tile.x + tile.y) % 2 == 0 ? a : b;
                color *= 0.92f + 0.12f * std::min(vein * 3.0f, 1.0f);
                if (edge < jointWidth) color = joint;
                pixels.emplace_back(glm::u8vec3(glm::clamp(color, 0.0f, 1.0f) * 255.0f), 255);
            }
        }
        mge::TextureOptions options;
        options.mipmaps = true;
        return mge::Texture2D::fromPixels(device, kSize, kSize, &pixels[0].x, options);
    }

    class LagoonHallApp : public mge::Application {
    public:
        LagoonHallApp() : mge::Application(makeConfig()) {
            m_platform = &addModule<mge::PlatformModule>();
            m_gpu = &addModule<mge::GpuModule>();
        }

        bool onInit() override {
            bindControls();
            mge::GpuDevice& device = m_gpu->device();
            const SDL_GPUTextureFormat format = mge::PostProcess::kSceneFormat;
            m_post = std::make_unique<mge::PostProcess>(device, m_gpu->swapchainFormat());
            m_renderer = std::make_unique<mge::MeshRenderer>(device, format);
            m_sky = std::make_unique<mge::SkyRenderer>(device, format, device.depthFormat());
            m_environment = std::make_unique<mge::EnvironmentMap>(device);
            m_views = std::make_unique<mge::SceneViews>(device);
            m_views->shadows.enabled = true;
            m_views->shadows.maxDistance = 70.0f;
            m_probes = std::make_unique<mge::ReflectionProbes>(device);
            m_probes->shadows = m_views->shadows;
            m_probes->shadows.resolution = 1024;
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            m_overlay.setVisible(false);
            if (!m_post->valid() || !m_renderer->valid() || !m_probes->valid() || !m_ui->valid())
                return false;
            mge::PostSettings look;
            look.tonemap = mge::Tonemap::Aces;
            look.bloom = true;
            look.bloomThreshold = 1.2f;
            look.bloomIntensity = 0.35f;
            look.antialiasing = mge::Antialiasing::Smaa;
            m_post->setSettings(look);
            mge::ScreenReflectionSettings reflections;
            reflections.enabled = true;
            m_renderer->setScreenReflections(reflections);

            buildHall();
            buildSea();
            m_day.hour = 16.2f;

            // One probe for the hall, which ends at its walls
            const mge::Entity probe = world().registry().create();
            world().registry().add<mge::Transform>(probe).position = {0.0f, 4.0f, 0.0f};
            mge::ReflectionProbe hall;
            hall.size = {24.0f, 8.0f, 32.0f};
            hall.offset = {0.0f, -1.6f, 3.0f};
            hall.diffuse = 0.7f;
            world().registry().add<mge::ReflectionProbe>(probe, hall);

            const char* view = std::getenv("LAGOON_VIEW");
            if (view && std::string_view(view) == "shore")
                m_fly = mge::FlyController({9.0f, 1.2f, 26.0f}, 152.0f, -9.0f);
            return true;
        }

        void onShutdown() override {
            m_parts.clear();
            for (mge::Texture2D* texture : {&m_marble, &m_poolTiles, &m_plaster}) *texture = {};
            for (mge::GpuMesh* mesh : {&m_ball, &m_pool, &m_sea, &m_crate}) *mesh = {};
            m_ui.reset();
            m_probes.reset();
            m_views.reset();
            m_environment.reset();
            m_sky.reset();
            m_renderer.reset();
            m_post.reset();
        }

        void onUpdate(float dt) override {
            const auto pressed = [&](const char* action) { return m_platform->wasActionPressed(action); };
            if (pressed("Quit")) requestStop();
            if (pressed("Overlay")) m_overlay.setVisible(!m_overlay.visible());
            if (pressed("Probe")) m_probeOn = !m_probeOn;
            if (pressed("Refraction")) m_refraction = !m_refraction;
            if (pressed("Screen")) {
                mge::ScreenReflectionSettings settings = m_renderer->screenReflections();
                settings.enabled = !settings.enabled;
                m_renderer->setScreenReflections(settings);
            }
            if (m_platform->isActionDown("Time")) {
                m_day.advance(dt * 40.0f);
                m_probes->invalidate(); // The light in its picture is another one
            }
            const mge::Vec2f mouse = m_platform->input().mouseDelta();
            mge::CameraInput input;
            input.moveForward = -m_platform->axis("MoveY");
            input.moveRight = m_platform->axis("MoveX");
            input.moveUp = m_platform->axis("MoveUp");
            input.sprint = m_platform->isActionDown("Fast");
            input.lookX = mouse.x + m_platform->axis("LookX") * 1200.0f * dt;
            input.lookY = mouse.y + m_platform->axis("LookY") * 800.0f * dt;
            m_fly.speed = 4.0f;
            m_fly.update(dt, input);
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            const mge::SkySettings sky = m_day.sky();
            m_environment->update(*frame->cmd, sky);

            mge::Lighting base;
            base.fogStart = 60.0f;
            base.fogEnd = 420.0f;
            base.environment = m_environment.get();
            mge::SceneFrame scene;
            scene.cmd = frame->cmd;
            scene.lighting = m_day.lighting(base);
            scene.clearColor = glm::vec4(scene.lighting.fogColor, 1.0f);
            scene.skyRenderer = m_sky.get();
            scene.sky = &sky;
            for (const float x : {-7.5f, 7.5f}) { // Lamps between the pillars
                for (const float z : {-9.0f, 0.0f, 9.0f}) {
                    mge::LocalLight lamp;
                    lamp.position = {x, 3.6f, z};
                    lamp.color = glm::vec3(1.0f, 0.62f, 0.28f) * 1.6f;
                    lamp.range = 7.0f;
                    scene.localLights.push_back(lamp);
                }
            }

            const double now = time().elapsed();
            const auto draw = [&](mge::MeshRenderer& renderer, const mge::SceneView&) {
                drawSolid(renderer, now);
                renderer.drawWater(m_pool, glm::translate(glm::mat4(1.0f), {0.0f, kPoolLevel, 0.0f}), pool(),
                                   now);
                renderer.drawWater(m_sea, glm::translate(glm::mat4(1.0f), {0.0f, kSeaLevel, 116.0f}), sea(),
                                   now);
            };
            const auto castShadows = [&](mge::ShadowPass& pass, const mge::SceneView&) {
                for (const Part& part : m_parts) pass.draw(part.mesh, glm::mat4(1.0f));
                floating(now, [&](const glm::mat4& model) { pass.draw(m_crate, model); });
            };
            m_probes->update(*m_renderer, scene, world().registry(), draw, castShadows);
            m_renderer->setReflectionProbes(m_probeOn ? m_probes.get() : nullptr);

            scene.target = m_post->beginScene(frame->width, frame->height);
            if (!scene.target) return;
            scene.width = m_post->sceneWidth();
            scene.height = m_post->sceneHeight();
            scene.post = m_post.get();
            const float aspect = float(scene.width) / float(std::max(scene.height, 1u));
            mge::SceneView view;
            view.camera = mge::viewCamera(
                glm::lookAt(m_fly.position(), m_fly.position() + m_fly.forward(), glm::vec3(0, 1, 0)),
                glm::perspectiveRH_ZO(glm::radians(62.0f), aspect, 0.1f, 600.0f));
            m_views->render(*m_renderer, scene, {view}, draw, castShadows);
            m_post->apply(*frame->cmd, frame->swapchain, float(now));
            drawUi(*frame);
        }

    private:
        struct Part {
            mge::GpuMesh mesh;
            const mge::Texture2D* texture = nullptr;
            mge::MeshMaterial material;
        };

        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Lagoon hall";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        void bindControls() {
            m_platform->setCursorLocked(true);
            mge::ActionMap& actions = m_platform->actions();
            actions.bindAxis("LookX", mge::GamepadAxis::RightX);
            actions.bindAxis("LookY", mge::GamepadAxis::RightY);
            actions.bindAxis("MoveX", mge::GamepadAxis::LeftX);
            actions.bindAxis("MoveY", mge::GamepadAxis::LeftY);
            actions.bindAxis("MoveX", mge::Key::D, mge::Key::A);
            actions.bindAxis("MoveY", mge::Key::S, mge::Key::W);
            actions.bindAxis("MoveUp", mge::Key::Space, mge::Key::LeftShift);
            actions.bindAxis("MoveUp", mge::GamepadAxis::RightTrigger);
            actions.bindAxis("MoveUp", mge::GamepadAxis::LeftTrigger, -1.0f);
            actions.bind("Fast", mge::Key::LeftCtrl);
            actions.bind("Fast", mge::GamepadButton::LeftStick);
            actions.bind("Probe", mge::Key::Num1);
            actions.bind("Probe", mge::GamepadButton::West);
            actions.bind("Screen", mge::Key::Num2);
            actions.bind("Screen", mge::GamepadButton::North);
            actions.bind("Refraction", mge::Key::Num3);
            actions.bind("Refraction", mge::GamepadButton::East);
            actions.bind("Time", mge::Key::T);
            actions.bind("Overlay", mge::Key::F1);
            actions.bind("Quit", mge::Key::Escape);
        }

        static mge::MeshMaterial polished(float roughness) {
            mge::MeshMaterial material = mge::MeshMaterial::pbr(0.0f, roughness);
            material.sampler = mge::TextureSampler::linearRepeat();
            return material;
        }

        void add(const mge::MeshData& mesh, const mge::Texture2D* texture,
                 const mge::MeshMaterial& material) {
            m_parts.push_back({m_gpu->device().uploadMesh(mesh), texture, material});
        }

        // 24 x 32 m around the middle, 8 m high, open to the sea at +z and above the pool
        void buildHall() {
            mge::GpuDevice& device = m_gpu->device();
            m_marble =
                tiles(device, {0.82f, 0.78f, 0.7f}, {0.2f, 0.24f, 0.26f}, {0.12f, 0.12f, 0.12f}, 2, 0.012f);
            m_poolTiles =
                tiles(device, {0.35f, 0.68f, 0.72f}, {0.24f, 0.55f, 0.64f}, {0.75f, 0.8f, 0.8f}, 8, 0.05f);
            m_plaster =
                tiles(device, {0.78f, 0.66f, 0.52f}, {0.74f, 0.62f, 0.5f}, {0.6f, 0.5f, 0.4f}, 4, 0.02f);

            // The floor around the pool, which is 10 x 18 m
            mge::MeshData floor = slab({-12, -0.4f, -16}, {-5.2f, 0, 16}, 2.0f);
            mge::appendMesh(floor, slab({5.2f, -0.4f, -16}, {12, 0, 16}, 2.0f));
            mge::appendMesh(floor, slab({-5.2f, -0.4f, -16}, {5.2f, 0, -9.2f}, 2.0f));
            mge::appendMesh(floor, slab({-5.2f, -0.4f, 9.2f}, {5.2f, 0, 16}, 2.0f));
            add(floor, &m_marble, polished(0.14f));

            // The pool: deep at the back, and steps to walk in from the front
            mge::MeshData basin = slab({-5, -2.6f, -9}, {5, -2.4f, 9}, 2.0f);
            mge::appendMesh(basin, slab({-5.2f, -2.6f, -9.2f}, {-5, 0.02f, 9.2f}, 2.0f));
            mge::appendMesh(basin, slab({5, -2.6f, -9.2f}, {5.2f, 0.02f, 9.2f}, 2.0f));
            mge::appendMesh(basin, slab({-5, -2.6f, -9.2f}, {5, 0.02f, -9}, 2.0f));
            mge::appendMesh(basin, slab({-5, -2.6f, 9}, {5, 0.02f, 9.2f}, 2.0f));
            for (int i = 0; i < 6; i++) {
                const float z = 9.0f - 0.8f * float(i);
                mge::appendMesh(basin, slab({-5, -2.4f, z - 0.8f}, {5, -0.3f - 0.32f * float(i), z}, 2.0f));
            }
            add(basin, &m_poolTiles, polished(0.35f));

            // Walls, and a roof with an opening over the pool
            mge::MeshData walls = slab({-12.6f, -3, -16.6f}, {-12, 8, 16}, 4.0f);
            mge::appendMesh(walls, slab({12, -3, -16.6f}, {12.6f, 8, 16}, 4.0f));
            mge::appendMesh(walls, slab({-12, -3, -16.6f}, {12, 8, -16}, 4.0f));
            mge::appendMesh(walls, slab({-12.6f, 8, -16.6f}, {-4, 8.7f, 16.6f}, 4.0f));
            mge::appendMesh(walls, slab({4, 8, -16.6f}, {12.6f, 8.7f, 16.6f}, 4.0f));
            mge::appendMesh(walls, slab({-4, 8, -16.6f}, {4, 8.7f, -7}, 4.0f));
            mge::appendMesh(walls, slab({-4, 8, 7}, {4, 8.7f, 16.6f}, 4.0f));
            // Terrace and steps down into the sea
            mge::appendMesh(walls, slab({-16, -4, 16}, {16, -0.03f, 20}, 4.0f));
            for (int i = 0; i < 8; i++) {
                const float z = 20.0f + 0.7f * float(i);
                mge::appendMesh(walls, slab({-16, -4, z}, {16, -0.3f - 0.28f * float(i), z + 0.7f}, 4.0f));
            }
            add(walls, &m_plaster, polished(0.85f));

            // Pillars, turned on a lathe: beside the pool and at the open side
            const std::vector<glm::vec2> profile = {
                {0.0f, 0.0f},  {0.62f, 0.0f}, {0.62f, 0.25f}, {0.48f, 0.4f}, {0.42f, 0.5f}, {0.38f, 4.0f},
                {0.34f, 7.2f}, {0.5f, 7.5f},  {0.62f, 7.7f},  {0.62f, 8.0f}, {0.0f, 8.0f}};
            const mge::MeshData pillar = mge::lathe(profile, 28);
            mge::MeshData pillars;
            const auto place = [&](float x, float z) {
                mge::MeshData copy = pillar;
                mge::transformMesh(copy, glm::translate(glm::mat4(1.0f), {x, 0.0f, z}));
                for (glm::vec4& color : copy.colors) color = {0.86f, 0.82f, 0.74f, 1.0f};
                mge::appendMesh(pillars, copy);
            };
            for (const float x : {-7.5f, 7.5f}) {
                for (const float z : {-13.5f, -4.5f, 4.5f, 13.5f}) place(x, z);
            }
            for (const float x : {-2.6f, 2.6f}) place(x, 14.6f);
            add(pillars, nullptr, polished(0.4f));

            // Red cloth between the pillars and brass balls on stands
            mge::MeshData cloth;
            for (const float x : {-11.9f, 11.9f}) {
                for (const float z : {-9.0f, 0.0f, 9.0f}) {
                    mge::MeshData banner =
                        slab({x - 0.04f, 1.6f, z - 1.2f}, {x + 0.04f, 6.8f, z + 1.2f}, 1.0f);
                    for (glm::vec4& color : banner.colors) color = {0.55f, 0.05f, 0.06f, 1.0f};
                    mge::appendMesh(cloth, banner);
                }
            }
            add(cloth, nullptr, polished(0.9f));
            m_ball = device.uploadMesh(mge::primitives::icosphere(1.0f, 4));
            mge::MeshData crate = mge::primitives::box(glm::vec3(0.8f), {0.55f, 0.36f, 0.2f, 1.0f});
            m_crate = device.uploadMesh(crate);
            m_pool = device.uploadMesh(mge::primitives::plane(10.0f, 18.0f, 40, 72));
        }

        void buildSea() {
            m_sea = m_gpu->device().uploadMesh(mge::primitives::plane(240.0f, 200.0f, 200, 180));
            // Sand under the water, and rocks in it
            mge::MeshData sand =
                mge::primitives::plane(260.0f, 220.0f, 40, 40, glm::vec4(0.72f, 0.64f, 0.46f, 1.0f));
            const mge::Noise noise(9);
            for (glm::vec3& p : sand.positions) {
                const float away = std::max(p.z + 100.0f, 0.0f); // From the steps
                p.y = -0.8f - 0.05f * away + 0.7f * noise.simplex(p.x * 0.05f, p.z * 0.05f);
            }
            mge::recomputeNormals(sand, mge::NormalMode::Smooth);
            mge::transformMesh(sand, glm::translate(glm::mat4(1.0f), {0.0f, kSeaLevel, 120.0f}));
            add(sand, nullptr, polished(0.95f));

            mge::MeshData rocks;
            mge::Pcg32 random(526);
            for (int i = 0; i < 34; i++) {
                mge::MeshData rock =
                    mge::primitives::icosphere(1.0f, 3, glm::vec4(0.36f, 0.34f, 0.32f, 1.0f));
                for (glm::vec3& p : rock.positions)
                    p *= 1.0f + 0.35f * noise.simplex(p.x * 1.3f + float(i), p.y * 1.3f, p.z * 1.3f);
                mge::recomputeNormals(rock, mge::NormalMode::Smooth);
                const float side = i % 2 == 0 ? -1.0f : 1.0f;
                const float x = side * (6.0f + 40.0f * random.nextFloat01());
                const float z = 28.0f + 70.0f * random.nextFloat01();
                const float size = 0.8f + 3.0f * random.nextFloat01();
                mge::transformMesh(rock, glm::scale(glm::translate(glm::mat4(1.0f), {x, kSeaLevel - 0.3f, z}),
                                                    glm::vec3(size, size * 0.8f, size)));
                mge::appendMesh(rocks, rock);
            }
            mge::MeshMaterial stone = polished(0.8f);
            stone.detailScale = 4.0f;
            stone.detailStrength = 0.3f;
            add(rocks, nullptr, stone);
        }

        mge::WaterMaterial pool() const {
            mge::WaterMaterial water;
            water.waves.height = 0.03f;
            water.waves.length = 3.0f;
            water.ripples = 0.45f;
            water.rippleSize = 1.1f;
            water.absorption = {0.35f, 0.07f, 0.05f};
            water.color = {0.01f, 0.1f, 0.12f};
            water.roughness = 0.05f;
            water.refraction = m_refraction ? 1.0f : 0.0f;
            water.foam = 0.0f;
            return water;
        }

        mge::WaterMaterial sea() const {
            mge::WaterMaterial water;
            water.waves.height = 0.28f;
            water.waves.length = 11.0f;
            water.waves.direction = {0.35f, -1.0f};
            water.refraction = m_refraction ? 1.0f : 0.0f;
            water.foam = 0.5f;
            return water;
        }

        // Crates that lie on the water of the pool as it moves
        template <typename Draw> void floating(double now, const Draw& draw) const {
            const mge::WaterWaves waves = pool().waves;
            for (const glm::vec3& crate : {glm::vec3(-2.4f, 20.0f, -3.0f), glm::vec3(1.8f, 65.0f, -5.6f),
                                           glm::vec3(2.6f, -30.0f, 1.0f)}) {
                const glm::vec2 at(crate.x, crate.z);
                const glm::vec3 up = mge::waterNormal(waves, at, now);
                glm::mat4 model = glm::translate(
                    glm::mat4(1.0f), {at.x, kPoolLevel + mge::waterHeight(waves, at, now) + 0.12f, at.y});
                const glm::vec3 across = glm::normalize(glm::cross(up, glm::vec3(0.0f, 0.0f, 1.0f)));
                model = model * glm::mat4(glm::mat3(across, up, glm::cross(across, up)));
                draw(glm::rotate(model, glm::radians(crate.y), glm::vec3(0.0f, 1.0f, 0.0f)));
            }
        }

        void drawSolid(mge::MeshRenderer& renderer, double now) {
            for (const Part& part : m_parts)
                renderer.draw(part.mesh, glm::mat4(1.0f), part.texture, mge::MeshPass::Opaque, part.material);
            floating(now, [&](const glm::mat4& model) {
                renderer.draw(m_crate, model, nullptr, mge::MeshPass::Opaque, polished(0.7f));
            });
            const auto ball = [&](const glm::vec3& at, float radius, const mge::MeshMaterial& material) {
                renderer.draw(m_ball, glm::scale(glm::translate(glm::mat4(1.0f), at), glm::vec3(radius)),
                              nullptr, mge::MeshPass::Opaque, material);
            };
            ball({-6.2f, 0.7f, 7.0f}, 0.7f, mge::MeshMaterial::pbr(1.0f, 0.05f));
            ball({6.2f, 0.7f, 2.0f}, 0.7f, mge::MeshMaterial::pbr(1.0f, 0.3f));
            for (const float x : {-7.5f, 7.5f}) {
                for (const float z : {-9.0f, 0.0f, 9.0f})
                    ball({x, 3.6f, z}, 0.16f, mge::MeshMaterial::pbr(0.0f, 1.0f, {6.0f, 3.4f, 1.4f}));
            }
        }

        void drawUi(const mge::GpuFrame& frame) {
            const int scale = std::max(1, int(std::lround(frame.displayScale)));
            m_ui->begin(frame.width, frame.height, scale);
            const auto onOff = [](bool on) { return on ? std::string("ON") : std::string("OFF"); };
            m_ui->text({16.0f, 16.0f},
                       "1 PROBE: " + onOff(m_probeOn) +
                           "   2 SCREEN REFLECTIONS: " + onOff(m_renderer->screenReflections().enabled) +
                           "   3 REFRACTION: " + onOff(m_refraction) + "   T: TIME   F1: TIMES",
                       glm::vec4(0.95f), 1.0f);
            m_overlay.addFrame(float(time().unscaledDelta()) * 1000.0f, frame.acquireMs);
            m_overlay.setProfile(profiler());
            m_overlay.draw(*m_ui, {16.0f, 36.0f});
            m_ui->flush(*frame.cmd, frame.swapchain);
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        std::unique_ptr<mge::PostProcess> m_post;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::SkyRenderer> m_sky;
        std::unique_ptr<mge::EnvironmentMap> m_environment;
        std::unique_ptr<mge::SceneViews> m_views;
        std::unique_ptr<mge::ReflectionProbes> m_probes;
        std::unique_ptr<mge::Renderer2D> m_ui;
        mge::DebugOverlay m_overlay;
        mge::DayNight m_day;
        mge::FlyController m_fly{glm::vec3(3.4f, 1.9f, 12.5f), -106.0f, -11.0f};

        mge::Texture2D m_marble;
        mge::Texture2D m_poolTiles;
        mge::Texture2D m_plaster;
        std::vector<Part> m_parts; // In world space
        mge::GpuMesh m_ball;
        mge::GpuMesh m_crate;
        mge::GpuMesh m_pool;
        mge::GpuMesh m_sea;
        bool m_probeOn = true;
        bool m_refraction = true;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new LagoonHallApp();
}
