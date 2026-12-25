// Joints (#509): a rope bridge of hinges, a wrecking ball on a chain, a rotor with a motor, a weight on a
// spring and ragdolls, all on the engine's own solver. Space / South drops another ragdoll, C / West cuts the
// bridge, R / North resets, Esc quits.
#include <mge/mge.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace {

    using mge::Entity;
    using mge::RigidBody;

    constexpr float kLink = 0.4f; // Length of a link of the chain
    constexpr glm::vec3 kSpringTop{0.5f, 5.0f, 0.0f};
    constexpr glm::vec3 kWood{0.62f, 0.42f, 0.24f};
    constexpr glm::vec3 kSteel{0.45f, 0.48f, 0.55f};
    constexpr glm::vec3 kRed{0.8f, 0.25f, 0.2f};
    constexpr glm::vec3 kSkin{0.95f, 0.75f, 0.55f};
    constexpr glm::vec3 kBlue{0.25f, 0.4f, 0.75f};

    struct Look { // What to draw at an entity
        glm::vec3 color{1.0f};
    };

    class JointsApp : public mge::Application {
    public:
        JointsApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            if (!m_platform || !m_gpu) return false;
            auto& actions = m_platform->actions();
            actions.bind("Drop", mge::Key::Space);
            actions.bind("Drop", mge::GamepadButton::South);
            actions.bind("Cut", mge::Key::C);
            actions.bind("Cut", mge::GamepadButton::West);
            actions.bind("Reset", mge::Key::R);
            actions.bind("Reset", mge::GamepadButton::North);
            actions.bind("Quit", mge::Key::Escape);

            mge::GpuDevice& device = m_gpu->device();
            m_renderer = std::make_unique<mge::MeshRenderer>(device, m_gpu->swapchainFormat());
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            if (!m_renderer->valid() || !m_ui->valid()) return false;
            mge::ShadowSettings shadows;
            shadows.enabled = true;
            shadows.maxDistance = 60.0f;
            m_shadows = std::make_unique<mge::ShadowMap>(device, shadows);
            if (!m_shadows->valid()) m_shadows.reset();

            m_lighting.sunDirection = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.5f));
            m_lighting.sunColor = glm::vec3(1.0f, 0.95f, 0.85f);
            m_lighting.skyAmbient = glm::vec3(0.45f, 0.5f, 0.6f);
            m_lighting.groundAmbient = glm::vec3(0.2f, 0.18f, 0.15f);
            build();
            return true;
        }

        void onFixedUpdate(float dt) override { m_physics.step(world().registry(), dt); }

        void onUpdate(float) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Drop")) addRagdoll({-7.0f + float(m_ragdolls % 4), 7.0f, 0.0f});
            if (m_platform->wasActionPressed("Cut")) m_physics.removeJoint(m_bridgeMiddle);
            if (m_platform->wasActionPressed("Reset")) build();
        }

        void onRender() override {
            if (const mge::GpuFrame* frame = m_gpu->frame()) {
                render(*frame->cmd, frame->swapchain, frame->width, frame->height);
            }
        }

        void onShutdown() override {
            m_meshes.clear();
            m_shadows.reset();
            m_ui.reset();
            m_renderer.reset();
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Joints";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        // --- The scene ---

        Entity add(const RigidBody& body, const glm::vec3& position, const glm::vec3& color,
                   const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f)) {
            mge::Registry& registry = world().registry();
            const Entity entity = registry.create();
            registry.add<mge::Transform>(entity, position, rotation);
            registry.add<RigidBody>(entity, body);
            registry.add<Look>(entity, Look{color});
            return entity;
        }

        void build() {
            mge::Registry& registry = world().registry();
            std::vector<Entity> old;
            registry.each<Look>([&](Entity entity, Look&) { old.push_back(entity); });
            for (const Entity entity : old) registry.destroy(entity);
            m_physics = mge::PhysicsWorld();
            m_physics.settings().gravity = {0.0f, -15.0f, 0.0f};
            m_ragdolls = 0;
            add(RigidBody::box({30.0f, 0.5f, 12.0f}, 0.0f), {0.0f, -0.5f, 0.0f}, {0.4f, 0.55f, 0.35f});
            addBridge();
            addWreckingBall();
            addRotor();
            addSpring();
            addRagdoll({-7.5f, 5.5f, 0.0f});
            addRagdoll({-5.5f, 7.0f, 0.3f});
        }

        // Planks held to each other, and to a post at each end, by hinges
        void addBridge() {
            constexpr int kPlanks = 12;
            constexpr float kPitch = 0.6f;
            constexpr float kHeight = 2.5f;
            const float start = -10.0f;
            mge::Registry& registry = world().registry();
            Entity previous = add(RigidBody::box({0.4f, kHeight * 0.5f, 1.2f}, 0.0f),
                                  {start - 0.4f, kHeight * 0.5f, 0.0f}, kSteel);
            mge::HingeJointDesc hinge;
            for (int i = 0; i <= kPlanks; ++i) {
                const float x = start + kPitch * float(i);
                const bool last = i == kPlanks;
                const Entity next = last ? add(RigidBody::box({0.4f, kHeight * 0.5f, 1.2f}, 0.0f),
                                               {x + 0.4f, kHeight * 0.5f, 0.0f}, kSteel)
                                         : add(RigidBody::box({0.28f, 0.06f, 1.0f}, 8.0f),
                                               {x + kPitch * 0.5f, kHeight, 0.0f}, kWood);
                hinge.anchor = {x, kHeight, 0.0f};
                const mge::JointId joint = m_physics.addHingeJoint(registry, next, previous, hinge);
                if (i == kPlanks / 2) m_bridgeMiddle = joint;
                previous = next;
            }
        }

        void addWreckingBall() {
            constexpr int kLinks = 10;
            constexpr float kMass = 300.0f;
            const glm::vec3 top{4.5f, 6.0f, 0.0f};
            mge::Registry& registry = world().registry();
            add(RigidBody::box({0.15f, 3.0f, 0.15f}, 0.0f), {4.5f, 3.0f, -2.0f}, kSteel);
            const Entity arm = add(RigidBody::box({0.15f, 0.15f, 1.15f}, 0.0f), {4.5f, 6.15f, -1.0f}, kSteel);

            // Pulled back towards -x
            const glm::vec3 along = glm::normalize(glm::vec3(-1.0f, -0.45f, 0.0f));
            const glm::quat turned =
                glm::angleAxis(std::atan2(along.x, -along.y), glm::vec3(0.0f, 0.0f, 1.0f));
            Entity previous = arm;
            mge::BallJointDesc joint;
            for (int i = 0; i < kLinks; ++i) {
                joint.anchor = top + along * (kLink * float(i));
                const Entity link = add(RigidBody::capsule(0.06f, kLink, 1.0f),
                                        joint.anchor + along * (kLink * 0.5f), kSteel, turned);
                m_physics.addBallJoint(registry, link, previous, joint);
                previous = link;
            }
            joint.anchor = top + along * (kLink * float(kLinks));
            const Entity ball = add(RigidBody::sphere(0.6f, kMass), joint.anchor, {0.2f, 0.2f, 0.22f});
            m_physics.addBallJoint(registry, ball, previous, joint);
            // The links weigh nothing next to the ball: a rope along them keeps the chain from stretching
            mge::DistanceJointDesc rope;
            rope.anchorA = joint.anchor;
            rope.anchorB = top;
            rope.minDistance = 0.0f;
            m_physics.addDistanceJoint(registry, ball, arm, rope);

            for (int y = 0; y < 5; ++y) {
                for (int z = 0; z < 4; ++z) {
                    add(RigidBody::box(glm::vec3(0.4f), 10.0f),
                        {6.2f, 0.4f + 0.8f * float(y), -1.2f + 0.81f * float(z)},
                        {0.8f, 0.6f + 0.1f * float((y + z) % 2), 0.35f});
                }
            }
        }

        void addRotor() {
            mge::Registry& registry = world().registry();
            const Entity post = add(RigidBody::box({0.15f, 1.5f, 0.15f}, 0.0f), {10.5f, 1.5f, -0.6f}, kSteel);
            const glm::vec3 center{10.5f, 2.8f, 0.0f};
            const Entity blade = add(RigidBody::box({1.8f, 0.15f, 0.1f}, 10.0f), center, kRed);
            const Entity across = add(RigidBody::box({0.15f, 1.8f, 0.1f}, 10.0f), center, kRed);
            m_physics.addFixedJoint(registry, across, blade);
            mge::HingeJointDesc axle;
            axle.anchor = center;
            axle.motor = true;
            axle.motorSpeed = 2.5f;
            axle.maxMotorTorque = 400.0f;
            m_physics.addHingeJoint(registry, blade, post, axle);
        }

        void addSpring() {
            add(RigidBody::box({0.15f, 0.15f, 0.65f}, 0.0f), {0.5f, 5.15f, -0.5f}, kSteel);
            const Entity beam = add(RigidBody::box({0.15f, 2.5f, 0.15f}, 0.0f), {0.5f, 2.5f, -1.0f}, kSteel);
            m_weight = add(RigidBody::box(glm::vec3(0.35f), 5.0f), {0.5f, 3.4f, 0.0f}, kBlue);
            mge::DistanceJointDesc spring;
            spring.anchorA = {0.5f, 3.75f, 0.0f};
            spring.anchorB = kSpringTop;
            spring.frequency = 1.0f;
            spring.damping = 0.05f;
            m_physics.addDistanceJoint(world().registry(), m_weight, beam, spring);
        }

        // Nine bodies held by cones: the shoulders, hips, elbows and knees, and the neck
        void addRagdoll(const glm::vec3& hips) {
            ++m_ragdolls;
            mge::Registry& registry = world().registry();
            const glm::vec3 shirt = m_ragdolls % 2 == 0 ? kBlue : kRed;
            const Entity chest =
                add(RigidBody::box({0.22f, 0.3f, 0.13f}, 30.0f), hips + glm::vec3(0.0f, 0.3f, 0.0f), shirt);
            const auto limb = [&](Entity parent, const glm::vec3& joint, const RigidBody& body,
                                  const glm::vec3& center, float bend, const glm::vec3& color) {
                const Entity entity = add(body, hips + center, color);
                RigidBody& added = registry.get<RigidBody>(entity);
                added.linearDamping = 0.3f; // What hangs over an edge stops swinging
                added.angularDamping = 1.0f;
                mge::ConeJointDesc cone;
                cone.anchor = hips + joint;
                cone.coneAngle = bend;
                m_physics.addConeJoint(registry, entity, parent, cone);
                return entity;
            };
            limb(chest, {0.0f, 0.62f, 0.0f}, RigidBody::sphere(0.17f, 5.0f), {0.0f, 0.82f, 0.0f}, 0.6f,
                 kSkin);
            for (const float side : {-1.0f, 1.0f}) {
                const float arm = side * 0.31f;
                const float leg = side * 0.12f;
                const Entity upper = limb(chest, {arm, 0.55f, 0.0f}, RigidBody::capsule(0.07f, 0.36f, 3.0f),
                                          {arm, 0.38f, 0.0f}, 1.6f, shirt);
                limb(upper, {arm, 0.21f, 0.0f}, RigidBody::capsule(0.06f, 0.36f, 2.0f), {arm, 0.04f, 0.0f},
                     1.2f, kSkin);
                const Entity thigh = limb(chest, {leg, 0.0f, 0.0f}, RigidBody::capsule(0.09f, 0.45f, 8.0f),
                                          {leg, -0.22f, 0.0f}, 1.2f, kSteel);
                limb(thigh, {leg, -0.44f, 0.0f}, RigidBody::capsule(0.08f, 0.45f, 5.0f), {leg, -0.66f, 0.0f},
                     1.2f, kSkin);
            }
        }

        // --- Drawing ---

        const mge::GpuMesh& meshOf(const RigidBody& body, const glm::vec3& color) {
            const glm::vec3 size = body.shape == mge::ShapeType::Box ? body.halfExtents
                                   : body.shape == mge::ShapeType::Capsule
                                       ? glm::vec3(body.radius, body.height, 0)
                                       : glm::vec3(body.radius, 0, 0);
            const auto key = std::make_tuple(int(body.shape), size.x, size.y, size.z, color.r, color.g);
            auto it = m_meshes.find(key);
            if (it == m_meshes.end()) {
                const glm::vec4 tint(color, 1.0f);
                const mge::MeshData mesh =
                    body.shape == mge::ShapeType::Box ? mge::primitives::box(size * 2.0f, tint)
                    : body.shape == mge::ShapeType::Capsule
                        ? mge::primitives::capsule(size.x, size.y - 2.0f * size.x, 16, 6, tint)
                        : mge::primitives::uvSphere(size.x, 24, 16, tint);
                it = m_meshes.emplace(key, m_gpu->device().uploadMesh(mesh)).first;
            }
            return it->second;
        }

        template <typename Fn> void eachPart(Fn&& draw) {
            const float alpha = static_cast<float>(time().alpha());
            world().registry().each<mge::Transform, RigidBody, Look>(
                [&](Entity, mge::Transform& transform, RigidBody& body, Look& look) {
                    // Between the last two steps, so that it moves smoothly at any frame rate
                    const glm::vec3 position = glm::mix(body.previousPosition, transform.position, alpha);
                    const glm::quat rotation = glm::slerp(body.previousRotation, transform.rotation, alpha);
                    draw(meshOf(body, look.color),
                         glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation));
                });
            // The spring: a rod stretched up to the weight
            const mge::Transform& weight = world().registry().get<mge::Transform>(m_weight);
            const glm::vec3 up = weight.position + weight.rotation * glm::vec3(0.0f, 0.35f, 0.0f);
            draw(meshOf(RigidBody::box(glm::vec3(0.5f)), glm::vec3(0.95f)),
                 glm::translate(glm::mat4(1.0f), (up + kSpringTop) * 0.5f) *
                     glm::scale(glm::mat4(1.0f), glm::vec3(0.05f, kSpringTop.y - up.y, 0.05f)));
        }

        void render(mge::CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                    std::uint32_t height) {
            const float aspect = float(width) / float(height > 0 ? height : 1);
            const glm::vec3 eye(1.5f, 6.5f, 17.0f);
            const glm::mat4 view = glm::lookAt(eye, glm::vec3(0.5f, 2.2f, 0.0f), glm::vec3(0, 1, 0));
            const float fov = glm::radians(45.0f);
            const glm::mat4 viewProj = glm::perspectiveRH_ZO(fov, aspect, 0.1f, 200.0f) * view;
            if (m_shadows) {
                const mge::ShadowCascades cascades = mge::computeShadowCascades(
                    view, fov, aspect, 0.1f, m_lighting.sunDirection, m_shadows->settings());
                m_shadows->render(cmd, cascades, [&](mge::ShadowPass& pass) {
                    eachPart(
                        [&](const mge::GpuMesh& mesh, const glm::mat4& model) { pass.draw(mesh, model); });
                });
            }
            m_renderer->setShadows(m_shadows.get());
            if (m_renderer->begin(cmd, target, width, height, glm::vec4(0.62f, 0.75f, 0.9f, 1.0f))) {
                m_renderer->setCamera(viewProj, eye);
                m_renderer->setLighting(m_lighting);
                mge::MeshMaterial material;
                material.detailScale = 2.0f;
                material.detailStrength = 0.1f;
                eachPart([&](const mge::GpuMesh& mesh, const glm::mat4& model) {
                    m_renderer->draw(mesh, model, nullptr, mge::MeshPass::Opaque, material);
                });
                m_renderer->end();
            }
            m_ui->begin(width, height, 1.0f);
            m_ui->text({16.0f, 16.0f}, "JOINTS", glm::vec4(1.0f), 2.0f);
            m_ui->text({16.0f, 44.0f}, "SPACE: RAGDOLL   C: CUT THE BRIDGE   R: RESET   ESC: QUIT",
                       glm::vec4(1.0f), 1.0f);
            m_ui->text({16.0f, 60.0f},
                       std::to_string(m_physics.jointCount()) + " JOINTS, " +
                           std::to_string(m_physics.sleepingCount()) + " BODIES ASLEEP",
                       glm::vec4(1.0f, 0.9f, 0.5f, 1.0f), 1.0f);
            m_ui->flush(cmd, target);
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::PhysicsWorld m_physics;
        mge::JointId m_bridgeMiddle;
        Entity m_weight = mge::kNullEntity; // On the spring
        int m_ragdolls = 0;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::Renderer2D> m_ui;
        std::unique_ptr<mge::ShadowMap> m_shadows;
        std::map<std::tuple<int, float, float, float, float, float>, mge::GpuMesh> m_meshes;
        mge::Lighting m_lighting;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new JointsApp();
}
