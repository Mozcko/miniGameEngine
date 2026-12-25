// Windy yard (#512): a flag, curtains, laundry, a tablecloth and ropes, on the engine's own solver. Walk
// through them, and throw balls at them. No files: the cloths' patterns are made in code.
// WASD: walk, mouse or right stick: look, Space: jump, left click / RT: throw a ball, F / North: more wind,
// T / West: throw the tablecloth again, R: reset, Esc: quit.
// YARD_WALK=1 walks through the curtains by itself.
#include <mge/mge.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

    using mge::Entity;
    using mge::RigidBody;
    using mge::SoftBody;

    constexpr std::array<float, 3> kWinds = {4.0f, 14.0f, 0.0f}; // m/s
    constexpr std::array<const char*, 3> kWindNames = {"BREEZE", "GALE", "NONE"};
    constexpr glm::vec3 kWood{0.5f, 0.35f, 0.22f};
    constexpr glm::vec3 kPlaster{0.86f, 0.8f, 0.7f};
    constexpr glm::vec3 kGrass{0.42f, 0.56f, 0.3f};

    struct Look { // How an entity is drawn
        glm::vec3 color{1.0f};
        int cloth = -1; // Pattern of a cloth
    };

    // The ground, and a wall with a doorway
    bool isSolid(const glm::ivec3& block) {
        if (block.y < 0) return true;
        const bool wall = block.z == -4 && block.x >= -7 && block.x < 7 && block.y < 4;
        const bool doorway = (block.x == -1 || block.x == 0) && block.y < 3;
        return wall && !doorway;
    }

    mge::Image stripes(const glm::vec3& one, const glm::vec3& other, bool across) {
        constexpr std::uint32_t kSize = 8;
        std::vector<std::uint8_t> pixels;
        for (std::uint32_t y = 0; y < kSize; ++y) {
            for (std::uint32_t x = 0; x < kSize; ++x) {
                const glm::vec3 color = (across ? y : x) / 2 % 2 == 0 ? one : other;
                for (int i = 0; i < 3; ++i) pixels.push_back(static_cast<std::uint8_t>(color[i] * 255.0f));
                pixels.push_back(255);
            }
        }
        return mge::Image::fromPixels(kSize, kSize, std::move(pixels));
    }

    class WindyYardApp : public mge::Application {
    public:
        WindyYardApp() : mge::Application(makeConfig()) {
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
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            m_sky =
                std::make_unique<mge::SkyRenderer>(device, m_gpu->swapchainFormat(), device.depthFormat());
            if (!m_renderer->valid() || !m_ui->valid() || !m_sky->valid()) return false;
            mge::ShadowSettings shadows;
            shadows.enabled = true;
            shadows.maxDistance = 35.0f;
            m_shadows = std::make_unique<mge::ShadowMap>(device, shadows);
            if (!m_shadows->valid()) m_shadows.reset();
            m_instances = std::make_unique<mge::InstanceBuffer>(device);
            mge::DayNight day;
            day.hour = 9.5f;
            m_skySettings = day.sky();
            m_lighting = day.lighting(mge::Lighting{});
            // On this side of the wall
            m_skySettings.sunDirection.z = -std::abs(m_skySettings.sunDirection.z) - 0.35f;
            m_skySettings.sunDirection = glm::normalize(m_skySettings.sunDirection);
            m_lighting.sunDirection = m_skySettings.sunDirection;

            m_cube = device.uploadMesh(mge::primitives::box(glm::vec3(1.0f)));
            m_ball = device.uploadMesh(mge::primitives::uvSphere(1.0f, 24, 16));
            m_body = device.uploadMesh(mge::primitives::capsule(0.3f, 1.2f, 20, 8));
            const glm::vec3 white(0.95f, 0.94f, 0.9f);
            for (const mge::Image& image :
                 {stripes({0.8f, 0.16f, 0.14f}, white, true), stripes({0.2f, 0.4f, 0.65f}, white, false),
                  stripes({0.75f, 0.45f, 0.15f}, {0.85f, 0.62f, 0.25f}, false)}) {
                m_patterns.push_back(
                    mge::Texture2D::fromPixels(device, image.width(), image.height(), image.data()));
            }

            // The character walks first, then the cloths make way for it
            mge::addCharacterSystem(world(), isSolid);
            mge::addPhysicsSystem(world(), m_physics);
            m_camera.config().distance = 5.0f;
            m_camera.setCollisionProbe(
                [](const glm::vec3& origin, const glm::vec3& direction, float most) -> std::optional<float> {
                    const auto hit = mge::raycastBlocks(mge::Ray(origin, direction), most, isSolid);
                    return hit ? std::optional<float>(hit->distance) : std::nullopt;
                });
            const char* walk = std::getenv("YARD_WALK");
            m_walksAlone = walk && std::string(walk) == "1";
            build();
            return true;
        }

        void onShutdown() override {
            m_soft.clear();
            m_patterns.clear();
            for (mge::GpuMesh* mesh : {&m_cube, &m_ball, &m_body}) *mesh = {};
            m_instances.reset();
            m_shadows.reset();
            m_sky.reset();
            m_ui.reset();
            m_renderer.reset();
        }

        void onFixedUpdate(float dt) override {
            // Gusts: slow waves that don't repeat
            m_time += dt;
            const float gust =
                0.7f + 0.35f * std::sin(m_time * 1.3f) + 0.25f * std::sin(m_time * 3.1f + 1.0f);
            const float turn = 0.5f * std::sin(m_time * 0.7f) + 0.3f * std::sin(m_time * 2.3f);
            m_physics.settings().wind =
                glm::vec3(std::cos(turn), 0.1f, std::sin(turn)) * (kWinds[m_wind] * gust);
        }

        void onUpdate(float dt) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Wind")) m_wind = (m_wind + 1) % kWinds.size();
            if (m_platform->wasActionPressed("Reset")) build();
            if (m_platform->wasActionPressed("Tablecloth")) {
                world().registry().destroy(m_tablecloth);
                addTablecloth();
            }
            if (m_platform->wasActionPressed("Throw")) throwBall();

            mge::Registry& registry = world().registry();
            auto& character = registry.get<mge::CharacterController>(m_player);
            const auto& transform = registry.get<mge::Transform>(m_player);
            mge::ThirdPersonCameraInput look;
            const mge::Vec2f mouse = m_platform->input().mouseDelta();
            look.lookX = mouse.x + m_platform->axis("LookX") * 900.0f * dt;
            look.lookY = mouse.y + m_platform->axis("LookY") * 600.0f * dt;
            const float alpha = static_cast<float>(time().alpha());
            const glm::vec3 feet = glm::mix(character.previousPosition, transform.position, alpha);
            m_camera.update(dt, feet, look);

            character.yaw = m_camera.yaw();
            character.input.moveForward = m_walksAlone ? 0.6f : m_platform->axis("Forward");
            character.input.moveRight = m_walksAlone ? 0.0f : m_platform->axis("Right");
            character.input.jump = m_platform->actions().isDown(m_platform->input(), "Jump");
        }

        void onRender() override {
            if (const mge::GpuFrame* frame = m_gpu->frame()) {
                render(*frame->cmd, frame->swapchain, frame->width, frame->height);
            }
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Windy yard";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        void bindControls() {
            m_platform->setCursorLocked(true);
            mge::ActionMap& actions = m_platform->actions();
            actions.bindAxis("Forward", mge::Key::W, mge::Key::S);
            actions.bindAxis("Forward", mge::GamepadAxis::LeftY, -1.0f);
            actions.bindAxis("Right", mge::Key::D, mge::Key::A);
            actions.bindAxis("Right", mge::GamepadAxis::LeftX);
            actions.bindAxis("LookX", mge::GamepadAxis::RightX);
            actions.bindAxis("LookY", mge::GamepadAxis::RightY);
            actions.bind("Jump", mge::Key::Space);
            actions.bind("Jump", mge::GamepadButton::South);
            actions.bind("Throw", mge::MouseButton::Left);
            actions.bind("Throw", mge::GamepadButton::RightShoulder);
            actions.bind("Wind", mge::Key::F);
            actions.bind("Wind", mge::GamepadButton::North);
            actions.bind("Tablecloth", mge::Key::T);
            actions.bind("Tablecloth", mge::GamepadButton::West);
            actions.bind("Reset", mge::Key::R);
            actions.bind("Quit", mge::Key::Escape);
        }

        // --- The scene ---

        Entity addBox(const glm::vec3& size, const glm::vec3& center, const glm::vec3& color = kWood) {
            return addBody(RigidBody::box(size * 0.5f, 0.0f), center, color);
        }
        Entity addBody(const RigidBody& body, const glm::vec3& center, const glm::vec3& color) {
            mge::Registry& registry = world().registry();
            const Entity entity = registry.create();
            registry.add<mge::Transform>(entity, center);
            registry.add<RigidBody>(entity, body).previousPosition = center;
            registry.add<Look>(entity, Look{color});
            return entity;
        }
        Entity addSoft(const SoftBody& soft, const glm::vec3& color, int pattern = -1) {
            mge::Registry& registry = world().registry();
            const Entity entity = registry.create();
            registry.add<SoftBody>(entity, soft);
            registry.add<Look>(entity, Look{color, pattern});
            return entity;
        }

        void build() {
            mge::Registry& registry = world().registry();
            std::vector<Entity> old;
            registry.each<Look>([&](Entity entity, Look&) { old.push_back(entity); });
            for (const Entity entity : old) registry.destroy(entity);
            m_balls.clear();
            m_physics = mge::PhysicsWorld({}, isSolid);

            m_player = registry.create();
            registry.add<Look>(m_player, Look{{0.25f, 0.45f, 0.4f}});
            const glm::vec3 feet(0.0f, 0.0f, 1.5f);
            registry.add<mge::Transform>(m_player, feet);
            auto& character = registry.add<mge::CharacterController>(m_player);
            character.previousPosition = feet;
            character.walkSpeed = 3.0f;
            m_camera.setAngles(-90.0f, -12.0f);
            m_camera.snap(feet);

            addFlag();
            addCurtains();
            addLaundry();
            addLantern();
            // The table
            addBox({1.6f, 0.08f, 1.1f}, {3.6f, 0.86f, -1.0f});
            for (const float x : {2.9f, 4.3f}) {
                for (const float z : {-1.45f, -0.55f}) addBox({0.1f, 0.82f, 0.1f}, {x, 0.41f, z});
            }
            addTablecloth();
        }

        // Held along one side
        void addFlag() {
            const glm::vec3 pole(5.5f, 2.6f, -2.2f);
            addBox({0.1f, 5.2f, 0.1f}, pole);
            SoftBody flag = SoftBody::cloth(pole + glm::vec3(0.08f, 2.5f, 0.0f), {1.8f, 0.0f, 0.0f},
                                            {0.0f, -1.2f, 0.0f}, 19, 13, 0.25f);
            for (int row = 0; row < flag.rows; ++row) flag.pin(flag.particle(0, row));
            addSoft(flag, glm::vec3(1.0f), 0);
        }

        // Held at every other particle of the top, with folds: the cloth is wider than its place
        void addCurtains() {
            addBox({2.0f, 0.06f, 0.06f}, {0.0f, 2.95f, -3.5f});
            for (const float side : {-1.0f, 1.0f}) {
                SoftBody curtain = SoftBody::cloth({side < 0.0f ? -0.98f : 0.02f, 2.88f, -3.5f},
                                                   {0.96f, 0.0f, 0.0f}, {0.0f, -2.75f, 0.0f}, 17, 36, 0.8f);
                curtain.spacing.x *= 1.35f;
                curtain.friction = 0.1f;
                for (int column = 0; column < curtain.columns; column += 2) {
                    curtain.pin(curtain.particle(column));
                    curtain.pins.back().offset.z += column % 4 == 0 ? 0.05f : -0.05f;
                }
                addSoft(curtain, glm::vec3(1.0f), 2);
            }
        }

        // Two sheets, held by pegs to a line
        void addLaundry() {
            const glm::vec3 from(-6.2f, 2.3f, -0.6f), to(-2.4f, 2.3f, -0.6f);
            for (const glm::vec3& end : {from, to}) addBox({0.1f, 2.4f, 0.1f}, {end.x, 1.2f, end.z});
            SoftBody line = SoftBody::rope(from, to, 39, 3.84f, 0.012f, 0.3f);
            line.pin(0);
            line.pin(line.particle(38));
            for (const int start : {4, 21}) {
                const glm::vec3 first = line.positions[line.particle(start)];
                const glm::vec3 last = line.positions[line.particle(start + 13)];
                SoftBody sheet = SoftBody::cloth(first, last - first, {0.0f, -1.5f, 0.0f}, 14, 16, 0.4f);
                for (int column = 0; column < sheet.columns; ++column) { // As the line hangs
                    for (int row = 0; row < sheet.rows; ++row) {
                        sheet.positions[sheet.particle(column, row)].y +=
                            line.positions[line.particle(start + column)].y -
                            glm::mix(first.y, last.y, static_cast<float>(column) / 13.0f);
                    }
                }
                for (int column = 0; column < sheet.columns; ++column) {
                    if (column % 6 > 1 && column != 13) continue;
                    line.pin(line.particle(start + column));
                    sheet.pin(sheet.particle(column));
                }
                addSoft(sheet, start < 20 ? glm::vec3(0.95f) : glm::vec3(1.0f), start < 20 ? -1 : 1);
            }
            addSoft(line, {0.85f, 0.8f, 0.65f});
        }

        // A joint carries the lantern, and a rope that is pinned to it shows it
        void addLantern() {
            mge::Registry& registry = world().registry();
            const glm::vec3 top(2.2f, 3.4f, -2.2f);
            addBox({0.12f, 0.12f, 1.0f}, top + glm::vec3(0.0f, 0.06f, -0.45f));
            const Entity lantern = addBody(RigidBody::sphere(0.16f, 2.0f), top - glm::vec3(0.0f, 1.4f, 0.0f),
                                           {1.0f, 0.75f, 0.3f});
            registry.get<RigidBody>(lantern).angularDamping = 2.0f;
            const glm::vec3 ring = top - glm::vec3(0.0f, 1.24f, 0.0f);
            mge::DistanceJointDesc desc;
            desc.anchorA = ring;
            desc.anchorB = top;
            desc.minDistance = 0.0f;
            m_physics.addDistanceJoint(registry, lantern, mge::kNullEntity, desc);
            SoftBody rope = SoftBody::rope(top, ring, 13, 0.0f, 0.015f, 0.1f);
            rope.pin(0);
            rope.pin(12, registry, lantern);
            addSoft(rope, {0.6f, 0.5f, 0.35f});
        }

        void addTablecloth() {
            SoftBody cloth =
                SoftBody::cloth({2.55f, 1.6f, -1.85f}, {2.1f, 0.0f, 0.0f}, {0.0f, 0.15f, 1.7f}, 29, 23, 1.0f);
            cloth.radius = 0.03f;
            cloth.friction = 0.9f;
            m_tablecloth = addSoft(cloth, glm::vec3(1.0f), 1);
        }

        void throwBall() {
            constexpr std::size_t kMost = 12;
            if (m_balls.size() == kMost) {
                world().registry().destroy(m_balls.front());
                m_balls.erase(m_balls.begin());
            }
            const glm::vec3 way = m_camera.lookDirection();
            const Entity ball =
                addBody(RigidBody::sphere(0.16f, 1.0f), m_camera.pivot() + way * 0.6f, {0.85f, 0.35f, 0.2f});
            world().registry().get<RigidBody>(ball).velocity = way * 13.0f + glm::vec3(0.0f, 2.0f, 0.0f);
            m_balls.push_back(ball);
        }

        // --- Drawing ---

        // The soft bodies' meshes, between the last two steps
        void updateSoftMeshes() {
            const float alpha = static_cast<float>(time().alpha());
            m_drawn = 0;
            world().registry().each<SoftBody, Look>([&](Entity, SoftBody& soft, Look& look) {
                if (m_drawn == m_soft.size()) m_soft.emplace_back();
                SoftDraw& draw = m_soft[m_drawn++];
                mge::SoftMeshOptions options;
                options.color = glm::vec4(look.color, 1.0f);
                mge::buildSoftBodyMesh(soft, alpha, m_softMesh, options);
                draw.mesh.update(m_gpu->device(), m_softMesh);
                draw.pattern = look.cloth;
            });
        }

        // Everything else: draw(mesh, model, color)
        template <typename Fn> void eachPart(Fn&& draw) {
            const glm::mat4 identity(1.0f);
            const auto block = [&](const glm::vec3& size, const glm::vec3& center, const glm::vec3& color) {
                draw(m_cube, glm::scale(glm::translate(identity, center), size), color);
            };
            block({60.0f, 1.0f, 60.0f}, {0.0f, -0.5f, 0.0f}, kGrass);
            block({6.0f, 4.0f, 1.0f}, {-4.0f, 2.0f, -3.5f}, kPlaster);
            block({6.0f, 4.0f, 1.0f}, {4.0f, 2.0f, -3.5f}, kPlaster);
            block({2.0f, 1.0f, 1.0f}, {0.0f, 3.5f, -3.5f}, kPlaster);

            const float alpha = static_cast<float>(time().alpha());
            mge::Registry& registry = world().registry();
            registry.each<mge::Transform, RigidBody, Look>([&](Entity, mge::Transform& transform,
                                                               RigidBody& body, Look& look) {
                const glm::vec3 position = glm::mix(body.previousPosition, transform.position, alpha);
                const glm::quat rotation = glm::slerp(body.previousRotation, transform.rotation, alpha);
                const glm::mat4 model = glm::translate(identity, position) * glm::mat4_cast(rotation);
                const bool box = body.shape == mge::ShapeType::Box;
                draw(box ? m_cube : m_ball,
                     glm::scale(model, box ? body.halfExtents * 2.0f : glm::vec3(body.radius)), look.color);
            });
            const auto& character = registry.get<mge::CharacterController>(m_player);
            const glm::vec3 feet =
                glm::mix(character.previousPosition, registry.get<mge::Transform>(m_player).position, alpha);
            draw(m_body, glm::translate(identity, feet + glm::vec3(0.0f, 0.9f, 0.0f)),
                 registry.get<Look>(m_player).color);
        }

        void render(mge::CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                    std::uint32_t height) {
            updateSoftMeshes();
            // One draw for each mesh
            m_instances->clear();
            struct Batch {
                const mge::GpuMesh* mesh;
                std::uint32_t first = 0, count = 0;
            };
            std::array<Batch, 3> batches{{{&m_cube}, {&m_ball}, {&m_body}}};
            for (Batch& batch : batches) {
                batch.first = m_instances->size();
                eachPart([&](const mge::GpuMesh& mesh, const glm::mat4& model, const glm::vec3& color) {
                    if (&mesh == batch.mesh) m_instances->add({model, glm::vec4(color, 1.0f)});
                });
                batch.count = m_instances->size() - batch.first;
            }
            m_instances->upload();

            const float aspect = float(width) / float(height > 0 ? height : 1);
            const glm::vec3 eye = m_camera.position();
            const glm::mat4 view =
                glm::lookAt(eye, eye + m_camera.lookDirection(), glm::vec3(0.0f, 1.0f, 0.0f));
            const float fov = glm::radians(60.0f);
            const glm::mat4 viewProj = glm::perspectiveRH_ZO(fov, aspect, 0.1f, 200.0f) * view;
            if (m_shadows) {
                const mge::ShadowCascades cascades = mge::computeShadowCascades(
                    view, fov, aspect, 0.1f, m_lighting.sunDirection, m_shadows->settings());
                m_shadows->render(cmd, cascades, [&](mge::ShadowPass& pass) {
                    for (const Batch& batch : batches) {
                        pass.drawInstanced(*batch.mesh, *m_instances, batch.first, batch.count);
                    }
                    for (std::size_t i = 0; i < m_drawn; ++i) {
                        pass.draw(m_soft[i].mesh.mesh(), glm::mat4(1.0f));
                    }
                });
            }
            m_renderer->setShadows(m_shadows.get());
            if (m_renderer->begin(cmd, target, width, height, glm::vec4(0.6f, 0.75f, 0.9f, 1.0f))) {
                m_renderer->setCamera(viewProj, eye);
                m_renderer->setLighting(m_lighting);
                m_sky->draw(*m_renderer, glm::inverse(viewProj), eye, m_skySettings);
                mge::MeshMaterial rough;
                rough.detailScale = 2.0f;
                rough.detailStrength = 0.12f;
                for (const Batch& batch : batches) {
                    m_renderer->drawInstanced(*batch.mesh, *m_instances, batch.first, batch.count, nullptr,
                                              mge::MeshPass::Opaque, rough);
                }
                for (std::size_t i = 0; i < m_drawn; ++i) {
                    const int pattern = m_soft[i].pattern;
                    m_renderer->draw(m_soft[i].mesh.mesh(), glm::mat4(1.0f),
                                     pattern >= 0 ? &m_patterns[static_cast<std::size_t>(pattern)] : nullptr);
                }
                m_renderer->end();
            }
            m_ui->begin(width, height, 1.0f);
            m_ui->text({16.0f, 16.0f}, "WINDY YARD", glm::vec4(1.0f), 2.0f);
            m_ui->text({16.0f, 44.0f},
                       "WASD: WALK   CLICK: THROW A BALL   F: WIND   T: TABLECLOTH   R: RESET   ESC: QUIT",
                       glm::vec4(1.0f), 1.0f);
            m_ui->text({16.0f, 60.0f}, std::string("WIND: ") + kWindNames[m_wind], glm::vec4(1.0f), 1.0f);
            m_ui->flush(cmd, target);
        }

        struct SoftDraw {
            mge::DynamicMesh mesh;
            int pattern = -1;
        };

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::Renderer2D> m_ui;
        std::unique_ptr<mge::SkyRenderer> m_sky;
        std::unique_ptr<mge::ShadowMap> m_shadows;
        std::unique_ptr<mge::InstanceBuffer> m_instances;
        mge::GpuMesh m_cube, m_ball, m_body;
        std::vector<mge::Texture2D> m_patterns;
        std::vector<SoftDraw> m_soft; // Those of the frame before stay, for their buffers
        std::size_t m_drawn = 0;
        mge::MeshData m_softMesh;

        mge::PhysicsWorld m_physics;
        mge::ThirdPersonCamera m_camera;
        mge::SkySettings m_skySettings;
        mge::Lighting m_lighting;
        Entity m_player = mge::kNullEntity;
        Entity m_tablecloth = mge::kNullEntity;
        std::vector<Entity> m_balls;
        std::size_t m_wind = 0;
        float m_time = 0.0f;
        bool m_walksAlone = false;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new WindyYardApp();
}
