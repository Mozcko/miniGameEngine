// Highlands (#525): 4 km² of mountains, a sample per metre, made of noise when it starts. Walk or fly over
// them, dig, pile up and level the ground, and let boulders roll down. No files.
// WASD / left stick: move, mouse / right stick: look, Space / A: jump, F / Y: walk or fly, Ctrl: fast,
// left button / RT: dig, right button / LT: raise, L / X: level, G / RB: boulder, T: time of day,
// F5: shadows, F1: times, Esc: quit.
#include <mge/graphics/SceneViews.h>
#include <mge/graphics/Terrain.h>
#include <mge/mge.h>
#include <mge/procgen/MeshOps.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_precision.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

    constexpr int kSamples = 2049; // Metres along each side, plus one
    constexpr int kTextureSize = 256;
    constexpr float kTreeDistance = 420.0f;
    constexpr int kTreeCell = 64; // Metres
    // Layers of the terrain
    constexpr int kGrass = 0, kRock = 1, kSnow = 2, kGravel = 3;

    float smooth(float from, float to, float x) {
        const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    // Colours and normals of a ground whose height is `height(x, y)` in [0, 1], which repeats after 1
    struct GroundPictures {
        mge::Texture2D albedo;
        mge::Texture2D normal;
    };
    GroundPictures pictures(mge::GpuDevice& device, const glm::vec3& low, const glm::vec3& high, float bumps,
                            const std::function<float(float, float)>& height) {
        const auto at = [&](int x, int y) {
            const auto wrap = [](int i) {
                return float((i + kTextureSize) % kTextureSize) / float(kTextureSize);
            };
            return height(wrap(x), wrap(y));
        };
        std::vector<glm::u8vec4> colors, normals;
        for (int y = 0; y < kTextureSize; ++y) { // From the top
            for (int x = 0; x < kTextureSize; ++x) {
                const glm::vec3 color = glm::mix(low, high, at(x, y));
                const float dx = at(x + 1, y) - at(x - 1, y);
                const float dy = at(x, y - 1) - at(x, y + 1);
                const glm::vec3 n = glm::normalize(glm::vec3(-dx * bumps, -dy * bumps, 1.0f));
                colors.emplace_back(glm::u8vec3(glm::clamp(color, 0.0f, 1.0f) * 255.0f), 255);
                normals.emplace_back(glm::u8vec3((n * 0.5f + 0.5f) * 255.0f), 255);
            }
        }
        return {mge::Texture2D::fromPixels(device, kTextureSize, kTextureSize, &colors[0].r),
                mge::Texture2D::fromPixels(device, kTextureSize, kTextureSize, &normals[0].r)};
    }

    // Noise that repeats: a walk around two circles in 4D would be exact, but blending the edges is enough
    float tiling(const mge::Noise& noise, float x, float y, float cells, int octaves) {
        mge::FractalSettings fractal;
        fractal.octaves = octaves;
        const auto at = [&](float u, float v) {
            return noise.fbm(mge::NoiseType::Simplex, u * cells, v * cells, fractal);
        };
        const float a = glm::mix(at(x, y), at(x - 1.0f, y), x);
        const float b = glm::mix(at(x, y - 1.0f), at(x - 1.0f, y - 1.0f), x);
        return glm::mix(a, b, y);
    }

    class HighlandsApp : public mge::Application {
    public:
        HighlandsApp() : mge::Application(makeConfig()) {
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
            m_sky =
                std::make_unique<mge::SkyRenderer>(device, m_gpu->swapchainFormat(), device.depthFormat());
            m_views = std::make_unique<mge::SceneViews>(device);
            m_views->shadows.enabled = true;
            m_views->shadows.maxDistance = 260.0f;
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            m_trees = std::make_unique<mge::InstanceBuffer>(device);
            m_treeShadows = std::make_unique<mge::InstanceBuffer>(device);
            m_overlay.setVisible(false);
            if (!m_renderer->valid() || !m_ui->valid()) return false;

            makeGround();
            if (!makeTerrain()) return false;
            plantTrees();
            m_boulder =
                device.uploadMesh(mge::primitives::icosphere(1.0f, 2, glm::vec4(0.45f, 0.42f, 0.4f, 1.0f)));

            // The ground is solid: for the walker, and as a body that boulders roll on
            auto collider = std::make_shared<mge::MeshCollider>();
            collider->setHeightfield(m_field);
            m_collider = std::move(collider);
            const mge::Entity ground = registry().create();
            registry().add<mge::Transform>(ground);
            registry().add<mge::RigidBody>(ground, mge::RigidBody::staticMesh(m_collider));

            m_player = registry().create();
            const glm::vec3 start(-512.0f, 0.0f, -500.0f);
            registry().add<mge::Transform>(m_player).position = {start.x, m_field->height(start.x, start.z),
                                                                 start.z};
            auto& walker = registry().add<mge::CapsuleCharacterController>(m_player);
            walker.yaw = 38.0f;
            walker.pitch = 1.0f;
            walker.walkSpeed = 6.0f;
            walker.sprintMultiplier = 2.5f;
            walker.flySpeed = 40.0f;
            walker.flySprintMultiplier = 5.0f;
            walker.previousPosition = registry().get<mge::Transform>(m_player).position;
            mge::addCapsuleCharacterSystem(world(), *m_collider);
            world().addSystem(mge::SystemPhase::Fixed, "boulders", [this](mge::World& w, float dt) {
                m_physics.step(w.registry(), dt, w.jobs());
            });
            for (int i = 0; i < 5; ++i) {
                const float x = start.x + 11.0f + 2.5f * float(i), z = start.z + 8.0f + 3.0f * float(i % 3);
                const float radius = 0.7f + 0.35f * float(i % 4);
                boulder({x, m_field->height(x, z) + radius, z}, radius, glm::vec3(0.0f));
            }
            return true;
        }

        void onShutdown() override {
            m_tree = {};
            m_boulder = {};
            m_treeShadows.reset();
            m_trees.reset();
            m_terrain.reset();
            m_ui.reset();
            m_views.reset();
            m_sky.reset();
            m_renderer.reset();
        }

        void onUpdate(float dt) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Overlay")) m_overlay.setVisible(!m_overlay.visible());
            if (m_platform->wasActionPressed("Shadows")) m_views->shadows.enabled = !m_views->shadows.enabled;
            if (m_platform->isActionDown("Time")) m_day.advance(dt * 40.0f);

            auto& walker = registry().get<mge::CapsuleCharacterController>(m_player);
            if (m_platform->wasActionPressed("Fly")) walker.toggleMode();
            const mge::Vec2f mouse = m_platform->input().mouseDelta();
            walker.look(mouse.x * 0.12f + m_platform->axis("LookX") * 140.0f * dt,
                        -mouse.y * 0.12f - m_platform->axis("LookY") * 90.0f * dt);
            walker.input.moveForward = -m_platform->axis("MoveY");
            walker.input.moveRight = m_platform->axis("MoveX");
            walker.input.moveUp = m_platform->axis("MoveUp");
            walker.input.jump = m_platform->isActionDown("Jump");
            walker.input.sprint = m_platform->isActionDown("Fast");
            m_eye = mge::capsuleCharacterEyePosition(walker, registry().get<mge::Transform>(m_player),
                                                     time().alpha());

            m_target = m_field->raycast({m_eye, walker.forward()}, 60.0f);
            const float raise = m_platform->axis("Raise") + (m_platform->isActionDown("Pile") ? 1.0f : 0.0f) -
                                (m_platform->isActionDown("Dig") ? 1.0f : 0.0f);
            const bool level = m_platform->isActionDown("Level");
            if (m_target && (raise != 0.0f || level)) {
                const glm::vec2 center(m_target->point.x, m_target->point.z);
                constexpr float kRadius = 5.0f;
                if (raise != 0.0f) m_field->raise(center, kRadius, 5.0f * raise * dt);
                if (level)
                    m_field->flatten(center, kRadius, registry().get<mge::Transform>(m_player).position.y,
                                     std::min(4.0f * dt, 1.0f));
                m_splat->paint(center, kRadius * 0.8f, kGravel, std::min(3.0f * dt, 1.0f));
                // What lies there must notice that the ground is another one
                registry().each<mge::Transform, mge::RigidBody>(
                    [&](mge::Entity, mge::Transform& t, mge::RigidBody& body) {
                        if (glm::distance(t.position, m_target->point) < 2.0f * kRadius) body.wake();
                    });
            }
            if (m_platform->wasActionPressed("Boulder"))
                boulder(m_eye + walker.forward() * 3.0f, 0.6f + m_random.nextFloat01(),
                        walker.forward() * 12.0f);
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            m_terrain->update(&jobs());

            const auto& walker = registry().get<mge::CapsuleCharacterController>(m_player);
            const float aspect = float(frame->width) / float(std::max(frame->height, 1u));
            mge::SceneView view;
            view.camera = mge::viewCamera(glm::lookAt(m_eye, m_eye + walker.forward(), glm::vec3(0, 1, 0)),
                                          glm::perspectiveRH_ZO(glm::radians(60.0f), aspect, 0.2f, 4000.0f));
            gatherTrees(view.camera.frustum);

            const mge::SkySettings sky = m_day.sky();
            mge::Lighting base;
            base.fogStart = 250.0f;
            base.fogEnd = 2600.0f;
            mge::SceneFrame scene;
            scene.cmd = frame->cmd;
            scene.target = frame->swapchain;
            scene.width = frame->width;
            scene.height = frame->height;
            scene.lighting = m_day.lighting(base);
            scene.clearColor = glm::vec4(scene.lighting.fogColor, 1.0f);
            scene.skyRenderer = m_sky.get();
            scene.sky = &sky;
            const float alpha = time().alpha();
            const auto boulders = [&](const auto& draw) {
                for (const mge::Entity e : m_boulders) {
                    const auto& body = registry().get<mge::RigidBody>(e);
                    const auto& now = registry().get<mge::Transform>(e);
                    const glm::vec3 position = glm::mix(body.previousPosition, now.position, alpha);
                    const glm::quat rotation = glm::slerp(body.previousRotation, now.rotation, alpha);
                    draw(glm::scale(glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation),
                                    glm::vec3(body.radius)));
                }
            };
            m_views->render(
                *m_renderer, scene, {view},
                [&](mge::MeshRenderer& renderer, const mge::SceneView&) {
                    renderer.draw(*m_terrain);
                    mge::MeshMaterial stone;
                    stone.detailScale = 5.0f;
                    stone.detailStrength = 0.35f;
                    boulders([&](const glm::mat4& model) {
                        renderer.draw(m_boulder, model, nullptr, mge::MeshPass::Opaque, stone);
                    });
                    renderer.drawInstanced(m_tree, *m_trees, 0, m_trees->size());
                    m_triangles = renderer.stats().totalTriangles();
                },
                [&](mge::ShadowPass& pass, const mge::SceneView& of) {
                    pass.draw(*m_terrain, of.camera.position);
                    boulders([&](const glm::mat4& model) { pass.draw(m_boulder, model); });
                    pass.drawInstanced(m_tree, *m_treeShadows, 0, m_treeShadows->size());
                });
            drawUi(*frame);
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Highlands";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        mge::Registry& registry() { return world().registry(); }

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
            actions.bind("Jump", mge::Key::Space);
            actions.bind("Jump", mge::GamepadButton::South);
            actions.bind("Fast", mge::Key::LeftCtrl);
            actions.bind("Fast", mge::GamepadButton::LeftStick);
            actions.bind("Fly", mge::Key::F);
            actions.bind("Fly", mge::GamepadButton::North);
            actions.bind("Dig", mge::MouseButton::Left);
            actions.bind("Pile", mge::MouseButton::Right);
            actions.bindAxis("Raise", mge::GamepadAxis::LeftTrigger);
            actions.bindAxis("Raise", mge::GamepadAxis::RightTrigger, -1.0f);
            actions.bind("Level", mge::Key::L);
            actions.bind("Level", mge::GamepadButton::West);
            actions.bind("Boulder", mge::Key::G);
            actions.bind("Boulder", mge::GamepadButton::RightShoulder);
            actions.bind("Time", mge::Key::T);
            actions.bind("Shadows", mge::Key::F5);
            actions.bind("Overlay", mge::Key::F1);
            actions.bind("Quit", mge::Key::Escape);
        }

        // Hills, with ranges of mountains across them, and small bumps everywhere
        void makeGround() {
            const float half = float(kSamples - 1) * 0.5f;
            m_field =
                std::make_shared<mge::Heightfield>(glm::ivec2(kSamples), 1.0f, glm::vec3(-half, 0.0f, -half));
            const mge::Noise noise(525);
            m_field->generateRows(
                [&](const float* x, float z, float* out, std::size_t count) {
                    std::vector<float> zs(count, z), ridges(count), bumps(count), xs(x, x + count);
                    mge::FractalSettings fractal;
                    // Nothing in nature is as straight as the ridges of simplex noise
                    std::vector<float> bendX(count), bendZ(count);
                    fractal.octaves = 3;
                    fractal.frequency = 1.0f / 380.0f;
                    noise.fbmBatch(mge::NoiseType::Simplex, xs.data(), zs.data(), bendX.data(), count,
                                   fractal);
                    noise.fbmBatch(mge::NoiseType::Simplex, zs.data(), xs.data(), bendZ.data(), count,
                                   fractal);
                    for (std::size_t i = 0; i < count; ++i) {
                        xs[i] += 90.0f * bendX[i];
                        zs[i] += 90.0f * bendZ[i];
                    }
                    fractal.octaves = 4;
                    fractal.frequency = 1.0f / 1100.0f;
                    noise.fbmBatch(mge::NoiseType::Simplex, xs.data(), zs.data(), out, count, fractal);
                    fractal.octaves = 5;
                    fractal.frequency = 1.0f / 900.0f;
                    noise.ridgedBatch(mge::NoiseType::Simplex, xs.data(), zs.data(), ridges.data(), count,
                                      fractal);
                    fractal.octaves = 3;
                    fractal.frequency = 1.0f / 45.0f;
                    noise.fbmBatch(mge::NoiseType::Simplex, xs.data(), zs.data(), bumps.data(), count,
                                   fractal);
                    for (std::size_t i = 0; i < count; ++i) {
                        const float mountains = smooth(-0.25f, 0.45f, out[i]);
                        out[i] = 70.0f * out[i] + 380.0f * ridges[i] * ridges[i] * ridges[i] * mountains +
                                 (1.0f + 2.5f * mountains) * bumps[i];
                    }
                },
                &jobs());

            m_splat = std::make_shared<mge::SplatMap>(mge::SplatMap::over(*m_field, 2));
            mge::SplatRule gravel, snow, rock;
            gravel.layer = kGravel;
            gravel.maxHeight = -22.0f;
            gravel.heightBlend = 6.0f;
            snow.layer = kSnow;
            snow.minHeight = 105.0f;
            snow.heightBlend = 30.0f;
            snow.noise = 0.5f;
            rock.layer = kRock;
            rock.minSlope = 34.0f;
            rock.slopeBlend = 8.0f;
            m_splat->apply(*m_field, {gravel, snow, rock}, &jobs());
        }

        bool makeTerrain() {
            mge::GpuDevice& device = m_gpu->device();
            mge::TerrainSettings settings;
            settings.textureSize = kTextureSize;
            settings.shading = mge::Shading::Pbr;
            settings.variation = 0.12f;
            settings.variationSize = 55.0f;
            m_terrain = std::make_unique<mge::Terrain>(device, settings);
            m_terrain->setHeightfield(m_field);
            m_terrain->setSplatMap(m_splat);

            const mge::Noise noise(7);
            const auto add = [&](int ground, const GroundPictures& look, float tileSize, float roughness,
                                 bool triplanar = false) {
                mge::TerrainLayer layer;
                layer.albedo = &look.albedo;
                layer.normal = &look.normal;
                layer.tileSize = tileSize;
                layer.roughness = roughness;
                layer.triplanar = triplanar;
                return m_terrain->setLayer(ground, layer);
            };
            return add(kGrass,
                       pictures(
                           device, {0.14f, 0.17f, 0.07f}, {0.34f, 0.36f, 0.17f}, 2.2f,
                           [&](float x, float y) { return 0.5f + 0.5f * tiling(noise, x, y, 22.0f, 4); }),
                       5.0f, 0.95f) &&
                   add(kRock,
                       pictures(device, {0.22f, 0.2f, 0.19f}, {0.55f, 0.52f, 0.48f}, 9.0f,
                                [&](float x, float y) {
                                    const float crack = std::abs(tiling(noise, x, y, 5.0f, 5));
                                    return 0.25f + 0.75f * smooth(0.0f, 0.4f, crack);
                                }),
                       11.0f, 0.85f, true) &&
                   add(kSnow,
                       pictures(device, {0.8f, 0.84f, 0.92f}, {0.96f, 0.97f, 1.0f}, 2.0f,
                                [&](float x, float y) { return 0.5f + 0.5f * tiling(noise, x, y, 6.0f, 3); }),
                       9.0f, 0.55f) &&
                   add(kGravel,
                       pictures(
                           device, {0.24f, 0.19f, 0.14f}, {0.5f, 0.43f, 0.34f}, 6.0f,
                           [&](float x, float y) { return 0.5f + 0.5f * tiling(noise, x, y, 40.0f, 2); }),
                       4.0f, 0.95f);
        }

        // Where there is grass that isn't steep, in woods
        void plantTrees() {
            mge::MeshData tree = mge::primitives::cylinder(0.16f, 2.0f, 5, false, {0.3f, 0.21f, 0.14f, 1.0f});
            for (int i = 0; i < 3; ++i) {
                const glm::vec4 green(0.09f + 0.025f * float(i), 0.2f + 0.035f * float(i), 0.1f, 1.0f);
                mge::MeshData cone = mge::primitives::cone(1.7f - 0.42f * float(i), 2.6f, 7, green);
                for (glm::vec3& p : cone.positions) p.y += 2.0f + 1.35f * float(i);
                mge::appendMesh(tree, cone);
            }
            m_tree = m_gpu->device().uploadMesh(tree);

            const mge::Noise woods(11);
            const int cells = (kSamples - 1) / kTreeCell;
            m_treeCells.resize(std::size_t(cells) * std::size_t(cells));
            const float half = float(kSamples - 1) * 0.5f;
            for (int cz = 0; cz < cells; ++cz) {
                for (int cx = 0; cx < cells; ++cx) {
                    TreeCell& cell = m_treeCells[std::size_t(cz * cells + cx)];
                    mge::Pcg32 random(mge::hash2i(cx, cz, 525));
                    const glm::vec2 corner = glm::vec2(cx, cz) * float(kTreeCell) - half;
                    for (int i = 0; i < 70; ++i) {
                        const float z = random.nextFloat01(); // One after the other: arguments have no
                        const float x = random.nextFloat01(); // fixed order
                        const glm::vec2 p = corner + glm::vec2(x, z) * float(kTreeCell);
                        const float size = 0.8f + 0.9f * random.nextFloat01();
                        const float turn = random.nextFloat01() * 6.2831853f;
                        const float dense = woods.simplex(p.x * 0.006f, p.y * 0.006f);
                        if (dense < random.nextFloat01() * 1.2f - 0.15f) continue;
                        const float y = m_field->height(p.x, p.y);
                        if (y > 85.0f || m_splat->strongest(p.x, p.y) != kGrass ||
                            m_field->normal(p.x, p.y).y < 0.86f)
                            continue;
                        const glm::vec3 at(p.x, y + 0.6f * size, p.y);
                        const float shade = 0.8f + 0.4f * random.nextFloat01();
                        cell.trees.push_back(
                            {glm::rotate(glm::scale(glm::translate(glm::mat4(1.0f), at), glm::vec3(size)),
                                         turn, glm::vec3(0, 1, 0)),
                             glm::vec4(glm::vec3(shade), 1.0f)});
                        cell.bounds = cell.trees.size() == 1 ? mge::Aabb{at, at}
                                                             : mge::Aabb{glm::min(cell.bounds.min, at),
                                                                         glm::max(cell.bounds.max, at)};
                    }
                    cell.bounds.min -= glm::vec3(3.0f);
                    cell.bounds.max += glm::vec3(3.0f, 10.0f, 3.0f);
                }
            }
        }

        // Those near the camera; the ones behind it may still cast a shadow into the picture
        void gatherTrees(const mge::Frustum& frustum) {
            m_trees->clear();
            m_treeShadows->clear();
            for (const TreeCell& cell : m_treeCells) {
                if (cell.trees.empty()) continue;
                const float away = glm::distance(m_eye, glm::clamp(m_eye, cell.bounds.min, cell.bounds.max));
                if (away < 120.0f)
                    for (const mge::MeshInstance& tree : cell.trees) m_treeShadows->add(tree);
                if (away < kTreeDistance && frustum.intersects(cell.bounds))
                    for (const mge::MeshInstance& tree : cell.trees) m_trees->add(tree);
            }
            m_trees->upload();
            m_treeShadows->upload();
        }

        void boulder(const glm::vec3& position, float radius, const glm::vec3& velocity) {
            const mge::Entity e = registry().create();
            registry().add<mge::Transform>(e).position = position;
            mge::RigidBody body = mge::RigidBody::sphere(radius, 500.0f * radius * radius * radius);
            body.velocity = velocity;
            body.friction = 0.7f;
            body.restitution = 0.15f;
            registry().add<mge::RigidBody>(e, body);
            m_boulders.push_back(e);
            if (m_boulders.size() > 60) {
                registry().destroy(m_boulders.front());
                m_boulders.erase(m_boulders.begin());
            }
        }

        void drawUi(const mge::GpuFrame& frame) {
            const int scale = std::max(1, int(std::lround(frame.displayScale)));
            m_ui->begin(frame.width, frame.height, scale);
            const glm::vec2 middle = glm::vec2(float(frame.width), float(frame.height)) * 0.5f / float(scale);
            const glm::vec4 mark(1.0f, 1.0f, 1.0f, m_target ? 0.9f : 0.35f);
            m_ui->rect(middle - glm::vec2(1.5f), glm::vec2(3.0f), mark);
            m_ui->text({16.0f, 16.0f},
                       std::to_string(int(std::lround(m_eye.y))) + " M   " +
                           std::to_string(m_triangles / 1000) + "K TRIANGLES   " +
                           std::to_string(m_trees->size()) + " TREES",
                       glm::vec4(0.95f), 1.0f);
            m_ui->text({16.0f, 32.0f},
                       "CLICK: DIG / RAISE   L: LEVEL   G: BOULDER   F: FLY   T: TIME   F1: TIMES",
                       glm::vec4(0.9f, 0.92f, 0.96f, 1.0f), 1.0f);
            m_overlay.addFrame(float(time().unscaledDelta()) * 1000.0f, frame.acquireMs);
            m_overlay.setProfile(profiler());
            m_overlay.draw(*m_ui, {16.0f, 52.0f});
            m_ui->flush(*frame.cmd, frame.swapchain);
        }

        struct TreeCell {
            std::vector<mge::MeshInstance> trees;
            mge::Aabb bounds;
        };

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::SkyRenderer> m_sky;
        std::unique_ptr<mge::SceneViews> m_views;
        std::unique_ptr<mge::Renderer2D> m_ui;
        std::unique_ptr<mge::Terrain> m_terrain;
        std::unique_ptr<mge::InstanceBuffer> m_trees;
        std::unique_ptr<mge::InstanceBuffer> m_treeShadows;
        mge::DebugOverlay m_overlay;
        std::shared_ptr<mge::Heightfield> m_field;
        std::shared_ptr<mge::SplatMap> m_splat;
        std::shared_ptr<const mge::MeshCollider> m_collider;
        mge::PhysicsWorld m_physics;
        std::vector<TreeCell> m_treeCells;
        mge::GpuMesh m_tree;
        mge::GpuMesh m_boulder;
        std::vector<mge::Entity> m_boulders;
        mge::Entity m_player;
        mge::DayNight m_day{9.0f, 600.0f};
        mge::Pcg32 m_random{525};
        glm::vec3 m_eye{0.0f};
        std::optional<mge::HeightfieldHit> m_target;
        std::uint64_t m_triangles = 0;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new HighlandsApp();
}
