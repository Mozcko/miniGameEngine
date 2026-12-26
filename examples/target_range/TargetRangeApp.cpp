// Target range (#524): everything that you shoot keeps the mark, also the targets that move. The holes, the
// paint, the stickers, and the lines and signs of the range are decals. No files.
// Mouse or right stick: aim, WASD or left stick: walk, left button / RB: shoot, 1 to 3 or wheel / X: rifle,
// paint, stickers, C / Y: clean up, F1: times, Esc: quit.
#include <mge/graphics/DecalSet.h>
#include <mge/graphics/SceneViews.h>
#include <mge/mge.h>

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
#include <vector>

namespace {

    constexpr std::array<const char*, 3> kGunNames = {"RIFLE", "PAINT", "STICKERS"};
    constexpr float kEyeHeight = 1.7f;
    constexpr int kTextureSize = 128;

    // Component: a box around the Transform of its entity
    struct Block {
        glm::vec3 size{1.0f};
        glm::vec4 color{1.0f};
        float roughness = 0.9f;
    };
    // Component: goes to and fro along x
    struct Slider {
        float center = 0.0f;
        float reach = 0.0f;
        float speed = 1.0f;
    };

    float smooth(float from, float to, float x) {
        const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    // paint(p): colour at p, from (-1, -1) at the bottom left to (1, 1)
    mge::Texture2D picture(mge::GpuDevice& device, const std::function<glm::vec4(glm::vec2)>& paint) {
        std::vector<std::uint8_t> rgba;
        for (int y = 0; y < kTextureSize; y++) {
            for (int x = 0; x < kTextureSize; x++) {
                const glm::vec2 p(float(2 * x + 1) / float(kTextureSize) - 1.0f,
                                  1.0f - float(2 * y + 1) / float(kTextureSize));
                const glm::vec4 color = glm::clamp(paint(p), 0.0f, 1.0f);
                for (int c = 0; c < 4; c++) rgba.push_back(std::uint8_t(std::lround(color[c] * 255.0f)));
            }
        }
        return mge::Texture2D::fromPixels(device, kTextureSize, kTextureSize, rgba.data());
    }

    // Normals of a surface whose height is `height(p)`
    mge::Texture2D bumps(mge::GpuDevice& device, const std::function<float(glm::vec2)>& height) {
        return picture(device, [&](glm::vec2 p) {
            constexpr float kStep = 1.0f / float(kTextureSize);
            const float x = height(p + glm::vec2(kStep, 0.0f)) - height(p - glm::vec2(kStep, 0.0f));
            const float y = height(p + glm::vec2(0.0f, kStep)) - height(p - glm::vec2(0.0f, kStep));
            const glm::vec3 n = glm::normalize(glm::vec3(-x, -y, 2.0f * kStep));
            return glm::vec4(n * 0.5f + 0.5f, 1.0f);
        });
    }

    class TargetRangeApp : public mge::Application {
    public:
        TargetRangeApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
            addModule<mge::AudioModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            m_audio = getModule<mge::AudioModule>();
            bindControls();
            mge::GpuDevice& device = m_gpu->device();
            m_renderer = std::make_unique<mge::MeshRenderer>(device, m_gpu->swapchainFormat());
            m_views = std::make_unique<mge::SceneViews>(device);
            m_views->shadows.enabled = true;
            m_views->shadows.maxDistance = 40.0f;
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            m_decals = std::make_unique<mge::DecalSet>(device);
            m_overlay.setVisible(false);
            if (!m_renderer->valid() || !m_ui->valid() || !createMaterials()) return false;
            m_box = device.uploadMesh(mge::primitives::box(glm::vec3(1.0f)));
            mge::SfxParams shot = mge::sfx::explosion();
            shot.gain = 0.25f;
            m_shotSound = m_audio->addSfx(shot);
            m_splatSound = m_audio->addSfx(mge::sfx::hurt());
            m_stickSound = m_audio->addSfx(mge::sfx::click());

            m_lighting.sunDirection = glm::normalize(glm::vec3(-0.7f, -0.75f, -0.6f));
            m_lighting.sunColor = {0.62f, 0.5f, 0.38f};
            m_lighting.skyAmbient = {0.24f, 0.27f, 0.36f};
            m_lighting.groundAmbient = {0.16f, 0.14f, 0.13f};
            m_lighting.fogColor = {0.42f, 0.42f, 0.5f};

            build();
            mge::addDecalSystem(world());
            world().addSystem(mge::SystemPhase::Fixed, "sliders", [this](mge::World& w, float dt) {
                m_time += dt;
                w.registry().each<mge::Transform, Slider>(
                    [&](mge::Entity, mge::Transform& t, Slider& slider) {
                        t.position.x = slider.center + slider.reach * std::sin(m_time * slider.speed);
                    });
            });
            // Somebody was here before
            for (int i = 0; i < 60; i++) {
                const float y = random(0.0f, 3.4f); // One after the other: arguments have no fixed order
                const float x = random(-5.5f, 5.5f);
                const glm::vec3 toward(x, y, -9.0f);
                shoot({glm::vec3(0.0f, kEyeHeight, 4.0f), toward - glm::vec3(0.0f, kEyeHeight, 4.0f)},
                      i % 3 == 0   ? 0u
                      : i % 5 == 0 ? 2u
                                   : 1u);
            }
            return true;
        }

        void onShutdown() override {
            m_box = {};
            m_tints.clear();
            m_decals.reset();
            m_ui.reset();
            m_views.reset();
            m_renderer.reset();
        }

        void onUpdate(float dt) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Overlay")) m_overlay.setVisible(!m_overlay.visible());
            if (m_platform->wasActionPressed("Rifle")) m_gun = 0;
            if (m_platform->wasActionPressed("Paint")) m_gun = 1;
            if (m_platform->wasActionPressed("Stickers")) m_gun = 2;
            if (m_platform->wasActionPressed("Next") || m_platform->input().wheel() != 0.0f)
                m_gun = (m_gun + 1) % kGunNames.size();
            if (m_platform->wasActionPressed("Clean")) {
                for (const mge::Entity mark : m_marks)
                    if (registry().valid(mark)) registry().destroy(mark);
                m_marks.clear();
            }

            const mge::Vec2f mouse = m_platform->input().mouseDelta();
            m_yaw -= mouse.x * 0.0022f + m_platform->axis("LookX") * 2.4f * dt;
            m_pitch -= mouse.y * 0.0022f + m_platform->axis("LookY") * 1.6f * dt;
            m_pitch = std::clamp(m_pitch, -1.4f, 1.4f);
            const glm::quat heading = glm::angleAxis(m_yaw, glm::vec3(0, 1, 0));
            m_position +=
                heading * glm::vec3(m_platform->axis("MoveX"), 0.0f, m_platform->axis("MoveY")) * (3.5f * dt);
            m_position.x = std::clamp(m_position.x, -5.5f, 5.5f);
            m_position.z = std::clamp(m_position.z, 1.6f, 6.5f); // Behind the counter
            m_look = heading * glm::angleAxis(m_pitch, glm::vec3(1, 0, 0));
            if (m_platform->wasActionPressed("Shoot")) {
                shoot({m_position, m_look * glm::vec3(0, 0, -1)}, m_gun);
                m_audio->play(m_gun == 0 ? m_shotSound : m_gun == 1 ? m_splatSound : m_stickSound);
            }
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            mge::TransformSystem::update(registry()); // The decals on the targets go with them
            m_decals->update(registry());
            m_renderer->setDecals(m_decals.get());

            mge::SceneFrame scene;
            scene.cmd = frame->cmd;
            scene.target = frame->swapchain;
            scene.width = frame->width;
            scene.height = frame->height;
            scene.clearColor = glm::vec4(m_lighting.fogColor, 1.0f);
            scene.lighting = m_lighting;
            const float swing = 0.12f * std::sin(m_time * 1.3f);
            for (const float x : {-3.5f, 0.0f, 3.5f}) {
                mge::LocalLight lamp = mge::LocalLight::spot({x, 4.3f, -5.6f}, {swing, -0.75f, -1.0f},
                                                             {1.0f, 0.85f, 0.6f}, 0.8f, 9.0f, 20.0f, 48.0f);
                scene.localLights.push_back(lamp);
            }
            mge::SceneView view;
            const float aspect = float(frame->width) / float(std::max(frame->height, 1u));
            view.camera = mge::viewCamera(
                glm::inverse(glm::translate(glm::mat4(1.0f), m_position) * glm::mat4_cast(m_look)),
                glm::perspectiveRH_ZO(glm::radians(55.0f), aspect, 0.1f, 60.0f));
            m_views->render(
                *m_renderer, scene, {view},
                [&](mge::MeshRenderer& renderer, const mge::SceneView&) {
                    registry().each<mge::WorldTransform, Block>(
                        [&](mge::Entity, mge::WorldTransform& at, Block& block) {
                            mge::MeshMaterial material = mge::MeshMaterial::pbr(0.0f, block.roughness);
                            material.detailStrength = 0.06f;
                            renderer.draw(m_box, glm::scale(at.matrix, block.size), tint(block.color),
                                          mge::MeshPass::Opaque, material);
                        });
                },
                [&](mge::ShadowPass& pass, const mge::SceneView&) {
                    registry().each<mge::WorldTransform, Block>(
                        [&](mge::Entity, mge::WorldTransform& at, Block& block) {
                            pass.draw(m_box, glm::scale(at.matrix, block.size));
                        });
                });
            drawUi(*frame);
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Target range";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        mge::Registry& registry() { return world().registry(); }
        float random(float from, float to) { return from + (to - from) * m_random.nextFloat01(); }

        void bindControls() {
            m_platform->setCursorLocked(true);
            mge::ActionMap& actions = m_platform->actions();
            actions.bindAxis("LookX", mge::GamepadAxis::RightX);
            actions.bindAxis("LookY", mge::GamepadAxis::RightY);
            actions.bindAxis("MoveX", mge::GamepadAxis::LeftX);
            actions.bindAxis("MoveY", mge::GamepadAxis::LeftY);
            actions.bindAxis("MoveX", mge::Key::D, mge::Key::A);
            actions.bindAxis("MoveY", mge::Key::S, mge::Key::W);
            actions.bind("Shoot", mge::MouseButton::Left);
            actions.bind("Shoot", mge::GamepadButton::RightShoulder);
            actions.bind("Rifle", mge::Key::Num1);
            actions.bind("Paint", mge::Key::Num2);
            actions.bind("Stickers", mge::Key::Num3);
            actions.bind("Next", mge::GamepadButton::West);
            actions.bind("Clean", mge::Key::C);
            actions.bind("Clean", mge::GamepadButton::North);
            actions.bind("Overlay", mge::Key::F1);
            actions.bind("Quit", mge::Key::Escape);
        }

        bool createMaterials() {
            mge::GpuDevice& device = m_gpu->device();
            const mge::Noise noise(524);

            // A crater with a dark hole, and cracks around it
            const auto edge = [&](glm::vec2 p, float wobble) {
                const glm::vec2 around = glm::normalize(p + glm::vec2(1e-4f));
                return glm::length(p) * (1.0f + wobble * noise.simplex(around.x * 2.1f, around.y * 2.1f));
            };
            const mge::Texture2D hole = picture(device, [&](glm::vec2 p) {
                const float r = edge(p, 0.25f);
                const float dust = smooth(0.85f, 0.3f, r) * 0.55f;
                const float dark = smooth(0.24f, 0.17f, r);
                return glm::vec4(glm::mix(glm::vec3(0.62f, 0.6f, 0.56f), glm::vec3(0.02f), dark),
                                 std::max(dust, dark));
            });
            const mge::Texture2D crater = bumps(device, [&](glm::vec2 p) {
                const float r = edge(p, 0.35f);
                return -0.3f * smooth(0.55f, 0.1f, r) + 0.06f * smooth(0.75f, 0.55f, r);
            });
            // Paint: a blot with rays and drops, thick at its edges
            const auto blot = [&](glm::vec2 p) {
                float field = 0.0f;
                mge::Pcg32 drops(7);
                for (int i = 0; i < 22; i++) {
                    const float angle = drops.nextFloat01() * 6.2831853f;
                    const float away = i < 6 ? 0.18f : 0.3f + 0.55f * drops.nextFloat01();
                    const float size = (i < 6 ? 0.16f : 0.1f) * (1.15f - away) + 0.02f;
                    const glm::vec2 d = p - away * glm::vec2(std::cos(angle), std::sin(angle));
                    field += size * size / std::max(glm::dot(d, d), 1e-4f);
                }
                return field;
            };
            const mge::Texture2D paint = picture(device, [&](glm::vec2 p) {
                const float f = blot(p);
                return glm::vec4(glm::vec3(0.8f + 0.2f * smooth(1.0f, 2.0f, f)),
                                 smooth(0.85f, 1.0f, f) *
                                     smooth(1.0f, 0.93f, std::max(std::abs(p.x), std::abs(p.y))));
            });
            const mge::Texture2D thick =
                bumps(device, [&](glm::vec2 p) { return 0.05f * smooth(0.85f, 1.6f, blot(p)); });
            const mge::Texture2D smile = picture(device, [&](glm::vec2 p) {
                const float r = glm::length(p);
                const bool eyes = glm::length((glm::abs(p) * glm::vec2(1, 0) + p * glm::vec2(0, 1) -
                                               glm::vec2(0.3f, 0.28f)) *
                                              glm::vec2(1.6f, 1.0f)) < 0.17f;
                const bool mouth = p.y < -0.05f && std::abs(r - 0.55f) < 0.06f;
                const glm::vec3 face = r > 0.8f ? glm::vec3(1.0f) : glm::vec3(1.0f, 0.8f, 0.1f);
                return glm::vec4(eyes || mouth ? glm::vec3(0.08f) : face, smooth(0.95f, 0.92f, r));
            });
            const mge::Texture2D rings = picture(device, [&](glm::vec2 p) {
                const float r = glm::length(p);
                const bool red = int(r * 5.0f) % 2 == 0;
                return glm::vec4(red ? glm::vec3(0.75f, 0.08f, 0.06f) : glm::vec3(0.92f, 0.9f, 0.85f),
                                 smooth(0.99f, 0.96f, r));
            });
            const mge::Texture2D hazard = picture(device, [&](glm::vec2 p) {
                const bool dark = glm::fract((p.x * 8.0f + p.y) * 0.5f) < 0.5f;
                const float worn = noise.simplex(p.x * 9.0f, p.y * 2.0f) * 0.5f + 0.5f;
                return glm::vec4(dark ? glm::vec3(0.05f) : glm::vec3(0.95f, 0.7f, 0.05f),
                                 0.65f + 0.35f * smooth(0.1f, 0.4f, worn));
            });
            const mge::Texture2D arrow = picture(device, [&](glm::vec2 p) {
                const bool head = p.x > 0.1f && std::abs(p.y) < (0.8f - p.x) * 0.9f;
                const bool shaft = p.x > -0.8f && p.x <= 0.1f && std::abs(p.y) < 0.2f;
                return glm::vec4(glm::vec3(1.0f), head || shaft ? 1.0f : 0.0f);
            });
            const auto add = [&](const char* name, const mge::Texture2D* albedo, const mge::Texture2D* normal,
                                 float roughness, float emissive = 0.0f) {
                mge::DecalMaterial material;
                material.albedo = albedo;
                material.normal = normal;
                material.roughness = roughness;
                material.emissive = emissive;
                return m_decals->setMaterial(name, material);
            };
            return add("hole", &hole, &crater, 1.0f) && add("paint", &paint, &thick, 0.15f) &&
                   add("smile", &smile, nullptr, 0.35f) && add("rings", &rings, nullptr, 0.6f) &&
                   add("hazard", &hazard, nullptr, 0.8f) && add("arrow", &arrow, nullptr, 0.5f, 1.6f);
        }

        // 1x1 textures by colour, as the mesh is white
        const mge::Texture2D* tint(const glm::vec4& color) {
            for (const Tint& t : m_tints)
                if (t.color == color) return t.texture.get();
            const glm::u8vec4 pixel(color * 255.0f);
            m_tints.push_back({color, std::make_unique<mge::Texture2D>(
                                          mge::Texture2D::fromPixels(m_gpu->device(), 1, 1, &pixel.r))});
            return m_tints.back().texture.get();
        }

        mge::Entity block(const glm::vec3& center, const glm::vec3& size, const glm::vec3& color,
                          float turned = 0.0f, float roughness = 0.9f) {
            const mge::Entity e = registry().create();
            mge::Transform& t = registry().add<mge::Transform>(e);
            t.position = center;
            t.rotation = glm::angleAxis(glm::radians(turned), glm::vec3(0, 1, 0));
            registry().add<Block>(e, Block{size, glm::vec4(color, 1.0f), roughness});
            return e;
        }

        // The decal in the space of the block, so that it moves with it
        mge::Entity mark(mge::Entity on, const mge::Decal& decal, const glm::vec3& point,
                         const glm::vec3& normal, float angle = 0.0f) {
            const mge::Entity e = mge::placeDecal(registry(), decal, point, normal, angle);
            registry().add<mge::Parent>(e, mge::Parent{on});
            return e;
        }

        static mge::Decal decal(const char* material, const glm::vec3& size,
                                const glm::vec4& color = glm::vec4(1.0f)) {
            mge::Decal d;
            d.material = material;
            d.size = size;
            d.color = color;
            return d;
        }

        void build() {
            const glm::vec3 concrete(0.5f, 0.5f, 0.52f), wood(0.5f, 0.34f, 0.2f), steel(0.6f, 0.63f, 0.67f);
            const mge::Entity floor = block({0, -0.25f, -2}, {14, 0.5f, 20}, concrete * 0.8f, 0.0f, 0.7f);
            const mge::Entity wall = block({0, 2, -9.25f}, {14, 4, 0.5f}, concrete);
            block({-6.75f, 1.5f, -4}, {0.5f, 3, 10}, concrete);
            block({6.75f, 1.5f, -4}, {0.5f, 3, 10}, concrete);
            block({0, 0.45f, 1.0f}, {12, 0.9f, 0.4f}, wood);
            block({0, 4.4f, -5.6f}, {13, 0.15f, 0.15f}, steel * 0.5f);
            for (const float x : {-3.5f, 0.0f, 3.5f})
                block({x, 4.3f, -5.6f}, {0.5f, 0.15f, 0.3f}, steel * 0.4f);
            block({-4.6f, 0.5f, -6.2f}, {1, 1, 1}, wood * 1.2f, 20.0f);
            block({-4.4f, 1.3f, -6.3f}, {0.6f, 0.6f, 0.6f}, wood, -15.0f);
            block({4.7f, 0.6f, -5.4f}, {1.2f, 1.2f, 1.2f}, wood * 1.1f, -30.0f);
            block({1.2f, 0.4f, -7.6f}, {1.6f, 0.8f, 0.5f}, steel, 8.0f, 0.4f);

            for (int i = 0; i < 3; i++) {
                const float z = -4.4f - 1.2f * float(i);
                const mge::Entity target =
                    block({0, 1.7f, z}, {1.3f, 1.3f, 0.1f}, {0.8f, 0.76f, 0.66f}, 0.0f, 0.5f);
                registry().add<Slider>(
                    target, Slider{2.6f * float(i - 1), 1.0f + 0.4f * float(i), 0.9f - 0.2f * float(i)});
                mark(target, decal("rings", {1.2f, 1.2f, 0.12f}), {0, 0, 0.05f}, {0, 0, 1});
                block({0, 0.05f, z}, {11.5f, 0.1f, 0.12f}, steel * 0.7f, 0.0f, 0.4f);
            }
            mark(floor, decal("hazard", {12.0f, 0.4f, 0.2f}), {0, 0.25f, 1.6f}, {0, 1, 0});
            mark(floor, decal("hazard", {12.0f, 0.4f, 0.2f}), {0, 0.25f, 4.6f}, {0, 1, 0});
            for (const float x : {-2.0f, 2.0f}) { // Lanes, also up the wall
                const glm::vec4 white(0.9f, 0.9f, 0.85f, 0.75f);
                mark(floor, decal("line", {0.12f, 9.5f, 0.2f}, white), {x, 0.25f, -2.3f}, {0, 1, 0});
                mark(wall, decal("line", {0.12f, 4.0f, 0.2f}, white), {x, 0, 0.25f}, {0, 0, 1});
            }
            m_decals->setMaterial("line", {});
            mark(wall, decal("arrow", {0.9f, 0.9f, 0.2f}, {0.2f, 0.9f, 0.4f, 1.0f}), {5.6f, 1.2f, 0.25f},
                 {0, 0, 1});
        }

        struct Hit {
            mge::Entity block;
            glm::vec3 point{0.0f}; // Of the block
            glm::vec3 normal{0.0f};
        };
        std::optional<Hit> aim(const mge::Ray& ray) {
            std::optional<Hit> nearest;
            float closest = 1e9f;
            registry().each<mge::Transform, Block>([&](mge::Entity e, mge::Transform& t, Block& b) {
                const glm::quat back = glm::conjugate(t.rotation);
                const mge::Ray local(back * (ray.origin - t.position), back * ray.direction);
                const std::optional<float> distance =
                    mge::intersectRayAabb(local, {b.size * -0.5f, b.size * 0.5f});
                if (!distance || *distance >= closest) return;
                closest = *distance;
                Hit hit;
                hit.block = e;
                hit.point = local.at(closest);
                const glm::vec3 side = glm::abs(hit.point) / b.size; // 0.5 on the side that it hit
                const int axis = side.x > side.y ? (side.x > side.z ? 0 : 2) : (side.y > side.z ? 1 : 2);
                hit.normal[axis] = hit.point[axis] > 0.0f ? 1.0f : -1.0f;
                nearest = hit;
            });
            return nearest;
        }

        void shoot(const mge::Ray& ray, std::size_t gun) {
            const std::optional<Hit> hit = aim(ray);
            if (!hit) return;
            mge::Decal decal;
            decal.order = 1; // Above the signs
            decal.lifetime = 90.0f;
            decal.fade = 5.0f;
            const float turned = random(0.0f, 360.0f);
            if (gun == 0) {
                decal.material = "hole";
                decal.size = glm::vec3(random(0.22f, 0.3f));
            } else if (gun == 1) {
                const float hue = random(0.0f, 6.2831853f);
                decal.material = "paint";
                decal.size = glm::vec3(random(0.7f, 1.2f)); // Deep: also around corners
                decal.color = glm::vec4(0.5f + 0.5f * glm::cos(hue + glm::vec3(0.0f, 2.1f, 4.2f)), 1.0f);
            } else {
                decal.material = "smile";
                decal.size = {0.4f, 0.4f, 0.1f};
            }
            m_marks.push_back(
                mark(hit->block, decal, hit->point, hit->normal, gun == 2 ? turned / 12.0f - 15.0f : turned));
        }

        void drawUi(const mge::GpuFrame& frame) {
            const int scale = std::max(1, int(std::lround(frame.displayScale)));
            m_ui->begin(frame.width, frame.height, scale);
            const glm::vec2 middle = glm::vec2(float(frame.width), float(frame.height)) * 0.5f / float(scale);
            m_ui->rect({middle.x - 6.0f, middle.y - 0.5f}, {13.0f, 1.0f}, glm::vec4(1.0f));
            m_ui->rect({middle.x - 0.5f, middle.y - 6.0f}, {1.0f, 13.0f}, glm::vec4(1.0f));
            m_ui->text({16.0f, 16.0f},
                       std::string(kGunNames[m_gun]) + "   DECALS: " + std::to_string(m_decals->count()),
                       glm::vec4(0.95f), 1.0f);
            m_ui->text({16.0f, 32.0f}, "CLICK: SHOOT   1 2 3: CHANGE   C: CLEAN   F1: TIMES   ESC: QUIT",
                       glm::vec4(0.85f, 0.87f, 0.92f, 1.0f), 1.0f);
            m_overlay.addFrame(float(time().unscaledDelta()) * 1000.0f, frame.acquireMs);
            m_overlay.setProfile(profiler());
            m_overlay.draw(*m_ui, {16.0f, 52.0f});
            m_ui->flush(*frame.cmd, frame.swapchain);
        }

        struct Tint {
            glm::vec4 color;
            std::unique_ptr<mge::Texture2D> texture;
        };

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::SceneViews> m_views;
        std::unique_ptr<mge::DecalSet> m_decals;
        std::unique_ptr<mge::Renderer2D> m_ui;
        mge::DebugOverlay m_overlay;
        mge::GpuMesh m_box;
        std::vector<Tint> m_tints;
        mge::SampleId m_shotSound = mge::kInvalidSample;
        mge::SampleId m_splatSound = mge::kInvalidSample;
        mge::SampleId m_stickSound = mge::kInvalidSample;
        mge::Lighting m_lighting;
        std::vector<mge::Entity> m_marks; // What was shot
        mge::Pcg32 m_random{524};
        glm::vec3 m_position{-0.6f, kEyeHeight, 1.7f};
        glm::quat m_look{1.0f, 0.0f, 0.0f, 0.0f};
        float m_yaw = -0.08f;
        float m_pitch = -0.07f;
        std::size_t m_gun = 0;
        float m_time = 0.0f;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new TargetRangeApp();
}
