// action3d (#225): the playable third-person action slice. The rules live in Action3D (headless, tested);
// this file is the view: procedural skinned characters (Humanoid), a third-person camera with lock-on and
// wall collision, sun shadows, a flickering bonfire light with fire particles, sparks on hits, synthesized
// sounds, HUD, death screen and a pause / settings menu. No asset files. Keyboard + mouse: WASD move, mouse
// look, Space roll, LMB / J light, RMB / K heavy, E rest at the bonfire, Q / MMB lock-on, Esc pause. Gamepad:
// left stick move, right stick look, East roll, RB light, LB heavy, South rest, R3 lock-on, Start pause.
// Debug: ACTION3D_CAPTURE=file.png saves frame 90 (ACTION3D_CAPTURE_FRAME=n) and quits; ACTION3D_DEMO=1 walks
// to the skeletons and fights.
#include <examples/action3d/Action3D.h>
#include <examples/action3d/Humanoid.h>
#include <mge/mge.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {

    using action3d::EnemyState;
    using action3d::EventKind;
    using action3d::PlayerAction;

    enum class Screen : std::uint8_t {
        Game,
        Pause,
        Settings
    };

    struct Character {
        mge::ModelInstance instance;
        mge::Entity body; // Entity with SkinnedModelComponent + AnimationPlayer
        float runTime = 0.0f;
    };

    class Action3DApp : public mge::Application {
    public:
        Action3DApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
            addModule<mge::AudioModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            m_audio = getModule<mge::AudioModule>();
            if (!m_platform || !m_gpu) return false;
            bindInput();
            m_demo = std::getenv("ACTION3D_DEMO") != nullptr;
            if (const char* capture = std::getenv("ACTION3D_CAPTURE")) m_capturePath = capture;
            if (const char* frame = std::getenv("ACTION3D_CAPTURE_FRAME")) m_captureFrame = std::atoi(frame);

            m_game.setSaveFile(mge::userDataPath("miniGameEngine", "action3d") / "save.json");
            if (!m_demo && m_capturePath.empty() && m_game.loadFromFile())
                MGE_LOG_INFO("Action3D", "Continued from the last bonfire (", m_game.souls(), " souls)");

            mge::GpuDevice& device = m_gpu->device();
            const SDL_GPUTextureFormat format = m_gpu->swapchainFormat();
            m_renderer = std::make_unique<mge::MeshRenderer>(device, format);
            m_ui2d = std::make_unique<mge::Renderer2D>(device, format);
            m_particles = std::make_unique<mge::ParticleRenderer>(device, format);
            m_palette = std::make_unique<mge::JointPalette>(device);
            if (!m_renderer->valid() || !m_ui2d->valid() || !m_particles->valid() || !m_palette->valid())
                return false;
            mge::ShadowSettings shadows;
            shadows.enabled = true;
            shadows.maxDistance = 30.0f;
            m_shadows = std::make_unique<mge::ShadowMap>(device, shadows);
            if (!m_shadows->valid()) m_shadows.reset(); // Renders without shadows

            m_arenaMesh = device.uploadMesh(m_game.arena().mesh);
            m_bonfireMesh = device.uploadMesh(bonfireMesh());
            m_soulMesh =
                device.uploadMesh(mge::primitives::uvSphere(0.25f, 16, 10, {0.5f, 0.9f, 1.0f, 1.0f}));

            m_playerModel = mge::uploadModel(device, action3d::buildHumanoid({}));
            action3d::HumanoidStyle bones;
            bones.body = {0.85f, 0.82f, 0.72f, 1.0f};
            bones.skin = {0.92f, 0.9f, 0.82f, 1.0f};
            bones.legs = {0.7f, 0.68f, 0.6f, 1.0f};
            bones.blade = {0.5f, 0.45f, 0.4f, 1.0f};
            bones.bulk = 0.7f;
            m_skeletonModel = mge::uploadModel(device, action3d::buildHumanoid(bones));
            m_player = spawn(m_playerModel);
            for (std::size_t i = 0; i < m_game.enemies().size(); ++i)
                m_enemies.push_back(spawn(m_skeletonModel));

            // Camera: spring arm against the dungeon's collision mesh
            mge::ThirdPersonCameraConfig cameraConfig;
            cameraConfig.distance = 4.5f;
            cameraConfig.pivotOffset = {0.0f, 1.6f, 0.0f};
            cameraConfig.sensitivity = m_sensitivity;
            m_camera = mge::ThirdPersonCamera(cameraConfig, -90.0f, -15.0f);
            m_camera.setCollisionProbe([this](const glm::vec3& origin, const glm::vec3& direction,
                                              float maxDistance) -> std::optional<float> {
                if (auto hit = m_game.arena().collider.raycast(mge::Ray(origin, direction), maxDistance))
                    return hit->distance;
                return std::nullopt;
            });
            m_camera.snap(m_game.playerPosition());

            m_fire = mge::ParticleEmitter(mge::particles::fire());
            m_sparks = mge::ParticleEmitter(mge::particles::sparks());
            mge::ParticleEmitterDesc souls = mge::particles::fire();
            souls.rate = 12.0f;
            m_soulWisps = mge::ParticleEmitter(souls);

            if (m_audio) {
                m_sndSwing = m_audio->addSfx(mge::sfx::mutate(mge::sfx::click(), 0.4f, 7));
                m_sndHit = m_audio->addSfx(mge::sfx::hurt(3));
                m_sndPlayerHit = m_audio->addSfx(mge::sfx::explosion(5));
                m_sndRest = m_audio->addSfx(mge::sfx::powerUp(2));
                m_sndSouls = m_audio->addSfx(mge::sfx::coin(4));
                m_sndRoll = m_audio->addSfx(mge::sfx::jump(6));
                m_sndClick = m_audio->addSfx(mge::sfx::click(1));
            }
            m_platform->setCursorLocked(!m_demo && m_capturePath.empty());
            return true;
        }

        void onFixedUpdate(float) override {
            if (m_screen != Screen::Game) return;
            action3d::Input input = m_demo ? demoInput() : m_pending;
            if (!m_demo) {
                const glm::vec2 stick(m_platform->axis("MoveX"), m_platform->axis("MoveZ"));
                const glm::vec3 move = m_camera.right() * stick.x - m_camera.flatForward() * stick.y;
                input.move = glm::vec2(move.x, move.z);
                if (glm::length(input.move) > 1.0f) input.move = glm::normalize(input.move);
            }
            m_pending = {};
            m_game.step(input);
            for (const action3d::Event& e : m_game.events()) onEvent(e);
            m_game.events().clear();
            if (m_game.dead()) m_deathTimer += action3d::Game::kStep;
            if (m_deathTimer > 3.0f) {
                m_deathTimer = 0.0f;
                m_game.respawn();
                m_camera.clearLockOn();
                m_lockedEnemy = -1;
                m_camera.snap(m_game.playerPosition());
            }
        }

        void onUpdate(float dt) override {
            if (m_platform->wasActionPressed("Pause")) {
                m_screen = m_screen == Screen::Game ? Screen::Pause : Screen::Game;
                m_platform->setCursorLocked(m_screen == Screen::Game && !m_demo);
            }
            if (m_screen == Screen::Game) {
                // Edge-triggered actions are latched until the next fixed step consumes them
                m_pending.light |= m_platform->wasActionPressed("Light");
                m_pending.heavy |= m_platform->wasActionPressed("Heavy");
                m_pending.roll |= m_platform->wasActionPressed("Roll");
                m_pending.interact |= m_platform->wasActionPressed("Rest");
                if (m_platform->wasActionPressed("LockOn")) toggleLockOn();
            }
            updateLockOn();

            mge::ThirdPersonCameraInput look;
            if (m_screen == Screen::Game) {
                const mge::Vec2f mouse = m_platform->input().mouseDelta();
                look.lookX = mouse.x + m_platform->axis("LookX") * 600.0f * dt;
                look.lookY = mouse.y + m_platform->axis("LookY") * 600.0f * dt;
            }
            m_camera.config().sensitivity = m_sensitivity;
            m_camera.config().invertY = m_invertY;
            m_camera.update(m_screen == Screen::Game ? dt : 0.0f, m_game.playerPosition(), look);

            m_shake = std::max(0.0f, m_shake - dt * 3.0f);
            m_flicker += dt;
            const glm::vec3 bonfire = m_game.arena().bonfire;
            m_fire.update(dt, bonfire + glm::vec3(0.0f, 0.2f, 0.0f));
            m_sparks.update(dt);
            if (m_game.drop().active != m_soulWisps.emitting()) {
                if (m_game.drop().active)
                    m_soulWisps.play();
                else
                    m_soulWisps.stop();
            }
            m_soulWisps.update(dt, m_game.drop().position + glm::vec3(0.0f, 0.3f, 0.0f));
            animate(dt);
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            renderTo(*frame->cmd, frame->swapchain, frame->width, frame->height);
            if (!m_capturePath.empty() && time().frameCount() == std::uint64_t(m_captureFrame))
                capture(frame->width, frame->height);
        }

        void onShutdown() override {
            m_playerModel = {};
            m_skeletonModel = {};
            m_arenaMesh = {};
            m_bonfireMesh = {};
            m_soulMesh = {};
            m_shadows.reset();
            m_palette.reset();
            m_particles.reset();
            m_ui2d.reset();
            m_renderer.reset();
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Action 3D";
            config.width = 1280;
            config.height = 720;
            config.tickRate = 1.0 / action3d::Game::kStep;
            return config;
        }

        void bindInput() {
            auto& actions = m_platform->actions();
            actions.bindAxis("MoveX", mge::Key::D, mge::Key::A);
            actions.bindAxis("MoveZ", mge::Key::S, mge::Key::W);
            actions.bindAxis("MoveX", mge::GamepadAxis::LeftX);
            actions.bindAxis("MoveZ", mge::GamepadAxis::LeftY);
            actions.bindAxis("LookX", mge::GamepadAxis::RightX);
            actions.bindAxis("LookY", mge::GamepadAxis::RightY);
            actions.bind("Light", mge::MouseButton::Left);
            actions.bind("Light", mge::Key::J);
            actions.bind("Light", mge::GamepadButton::RightShoulder);
            actions.bind("Heavy", mge::MouseButton::Right);
            actions.bind("Heavy", mge::Key::K);
            actions.bind("Heavy", mge::GamepadButton::LeftShoulder);
            actions.bind("Roll", mge::Key::Space);
            actions.bind("Roll", mge::GamepadButton::East);
            actions.bind("Rest", mge::Key::E);
            actions.bind("Rest", mge::GamepadButton::South);
            actions.bind("LockOn", mge::Key::Q);
            actions.bind("LockOn", mge::MouseButton::Middle);
            actions.bind("LockOn", mge::GamepadButton::RightStick);
            actions.bind("Pause", mge::Key::Escape);
            actions.bind("Pause", mge::GamepadButton::Start);
        }

        Character spawn(const mge::GpuModel& model) {
            Character c;
            c.instance = mge::instantiateModel(m_registry, model);
            m_registry.each<mge::SkinnedModelComponent>(
                [&](mge::Entity e, mge::SkinnedModelComponent& skinned) {
                    if (skinned.model == &model && !m_registry.has<mge::AnimationPlayer>(e)) c.body = e;
                });
            m_registry.add<mge::AnimationPlayer>(c.body,
                                                 mge::AnimationPlayer{action3d::kIdle, 0.0f, 0.0f, true});
            return c;
        }

        // A ring of stones, logs and a sword stuck in the ashes
        static mge::MeshData bonfireMesh() {
            mge::MeshData mesh;
            for (int i = 0; i < 8; ++i) {
                const float a = float(i) * 0.785398f;
                mge::MeshData stone = mge::primitives::box({0.25f, 0.18f, 0.25f}, {0.35f, 0.33f, 0.3f, 1.0f});
                for (glm::vec3& p : stone.positions)
                    p += glm::vec3(std::sin(a) * 0.55f, 0.09f, std::cos(a) * 0.55f);
                mge::appendMesh(mesh, stone);
            }
            for (int i = 0; i < 3; ++i) {
                mge::MeshData log = mge::primitives::box({0.7f, 0.12f, 0.12f}, {0.3f, 0.18f, 0.1f, 1.0f});
                const glm::mat4 r = glm::rotate(glm::mat4(1.0f), float(i) * 1.047f, glm::vec3(0, 1, 0));
                for (glm::vec3& p : log.positions)
                    p = glm::vec3(r * glm::vec4(p + glm::vec3(0, 0.08f, 0), 1.0f));
                for (glm::vec3& n : log.normals) n = glm::mat3(r) * n;
                mge::appendMesh(mesh, log);
            }
            mge::MeshData blade = mge::primitives::box({0.06f, 1.0f, 0.12f}, {0.55f, 0.5f, 0.45f, 1.0f});
            for (glm::vec3& p : blade.positions) p += glm::vec3(0.0f, 0.5f, 0.0f);
            mge::appendMesh(mesh, blade);
            return mesh;
        }

        void onEvent(const action3d::Event& e) {
            const glm::vec3 chest = e.position + glm::vec3(0.0f, 1.2f, 0.0f);
            switch (e.kind) {
            case EventKind::Attack:
            case EventKind::Rolled: play(e.kind == EventKind::Rolled ? m_sndRoll : m_sndSwing, 0.35f); break;
            case EventKind::EnemyHit:
            case EventKind::EnemyStaggered:
                m_sparks.burst(24, chest);
                m_shake = std::max(m_shake, 0.25f);
                play(m_sndHit, 0.5f);
                break;
            case EventKind::PlayerHit:
                m_sparks.burst(16, chest);
                m_shake = 0.6f;
                play(m_sndPlayerHit, 0.45f);
                break;
            case EventKind::EnemyKilled: play(m_sndSouls, 0.5f); break;
            case EventKind::SoulsRecovered: play(m_sndSouls, 0.7f); break;
            case EventKind::Rested:
            case EventKind::Respawned:
                play(m_sndRest, 0.5f);
                m_restFlash = 1.0f;
                break;
            case EventKind::PlayerDied: m_camera.clearLockOn(); break;
            default: break;
            }
        }

        void play(mge::SampleId id, float gain) {
            if (m_audio) m_audio->play(id, gain);
        }

        void toggleLockOn() {
            if (m_lockedEnemy >= 0) {
                m_lockedEnemy = -1;
                m_camera.clearLockOn();
                return;
            }
            // The game's candidate is in front of the player; fall back to the camera's view
            int target = m_game.lockOnCandidate();
            if (target < 0) {
                std::vector<glm::vec3> positions;
                std::vector<int> indices;
                for (std::size_t i = 0; i < m_game.enemies().size(); ++i)
                    if (m_game.enemies()[i].alive()) {
                        positions.push_back(m_game.enemies()[i].position);
                        indices.push_back(int(i));
                    }
                if (auto best =
                        mge::selectLockOnTarget(m_camera.position(), m_camera.forward(), positions, 15.0f))
                    target = indices[*best];
            }
            m_lockedEnemy = target;
            play(m_sndClick, 0.4f);
        }

        void updateLockOn() {
            if (m_lockedEnemy >= 0) {
                const action3d::Enemy& enemy = m_game.enemies()[std::size_t(m_lockedEnemy)];
                if (!enemy.alive() || m_game.dead() ||
                    glm::distance(enemy.position, m_game.playerPosition()) > 18.0f) {
                    m_lockedEnemy = -1;
                    m_camera.clearLockOn();
                } else {
                    m_camera.setLockOnTarget(enemy.position + glm::vec3(0.0f, 1.2f, 0.0f));
                }
            }
        }

        // ACTION3D_DEMO: walk to the nearest skeleton, attack in range, roll now and then, rest when hurt
        action3d::Input demoInput() {
            action3d::Input input;
            ++m_demoTick;
            const glm::vec3 me = m_game.playerPosition();
            int nearest = -1;
            float best = 1e9f;
            for (std::size_t i = 0; i < m_game.enemies().size(); ++i) {
                const action3d::Enemy& e = m_game.enemies()[i];
                const float d = glm::distance(e.position, me);
                if (e.alive() && d < best) {
                    best = d;
                    nearest = int(i);
                }
            }
            glm::vec3 goal =
                nearest >= 0 ? m_game.enemies()[std::size_t(nearest)].position : m_game.arena().bonfire;
            if (m_game.health() < 40.0f) goal = m_game.arena().bonfire;
            glm::vec3 to = goal - me;
            to.y = 0.0f;
            if (glm::length(to) > 1.4f)
                input.move = glm::normalize(glm::vec2(to.x, to.z));
            else if (nearest >= 0 && glm::length(to) <= 1.8f) {
                input.move = glm::normalize(glm::vec2(to.x, to.z) + glm::vec2(1e-4f)) * 0.1f;
                input.light = m_demoTick % 50 == 0;
                input.heavy = m_demoTick % 170 == 0;
                input.roll = m_demoTick % 230 == 0;
            }
            input.interact = m_game.nearBonfire() && m_game.health() < 40.0f;
            return input;
        }

        // Clip and time of a character from the rules' state (the clips share the rules' timings)
        void animate(float dt) {
            const action3d::Rules& rules = m_game.rules;
            const glm::vec3 position = m_game.playerPosition();
            const float speed =
                glm::length(glm::vec2(position.x - m_lastPlayer.x, position.z - m_lastPlayer.z)) /
                std::max(dt, 1e-4f);
            m_lastPlayer = position;
            int clip = action3d::kIdle;
            float t = m_game.actionTime();
            bool loop = false;
            switch (m_game.action()) {
            case PlayerAction::Move:
                if (speed > 0.5f) {
                    clip = action3d::kRun;
                    m_player.runTime += dt * std::clamp(speed / rules.runSpeed, 0.5f, 1.3f);
                    t = m_player.runTime;
                } else {
                    t = m_flicker;
                }
                loop = true;
                break;
            case PlayerAction::Roll: clip = action3d::kRoll; break;
            case PlayerAction::LightAttack: clip = action3d::kLight; break;
            case PlayerAction::HeavyAttack: clip = action3d::kHeavy; break;
            case PlayerAction::Hit: clip = action3d::kHit; break;
            case PlayerAction::Dead:
                clip = action3d::kDeath;
                t = m_deathTimer;
                break;
            }
            place(m_player, position, m_game.playerYaw(), clip, t, loop);

            for (std::size_t i = 0; i < m_enemies.size() && i < m_game.enemies().size(); ++i) {
                const action3d::Enemy& e = m_game.enemies()[i];
                Character& c = m_enemies[i];
                int eclip = action3d::kIdle;
                float et = e.timer;
                bool eloop = false;
                const auto segment = [&](float duration, float from, float to) {
                    eclip = action3d::kHeavy;
                    et = from + (to - from) * std::clamp(e.timer / std::max(duration, 1e-4f), 0.0f, 1.0f);
                };
                switch (e.state) {
                case EnemyState::Patrol:
                case EnemyState::Chase:
                    eclip = action3d::kRun;
                    c.runTime += dt * (e.state == EnemyState::Chase ? 1.0f : 0.6f);
                    et = c.runTime;
                    eloop = true;
                    break;
                case EnemyState::Notice:
                    et = m_flicker;
                    eloop = true;
                    break;
                case EnemyState::Windup: segment(rules.enemyWindup, 0.0f, 0.45f); break;
                case EnemyState::Strike: segment(rules.enemyActive, 0.45f, 0.65f); break;
                case EnemyState::Recover: segment(rules.enemyRecover, 0.65f, 1.0f); break;
                case EnemyState::Stagger: eclip = action3d::kHit; break;
                case EnemyState::Dead: eclip = action3d::kDeath; break;
                }
                place(c, e.position, e.yaw, eclip, et, eloop);
            }
            mge::updateSkinnedModels(m_registry, 0.0f);
            mge::TransformSystem::update(m_registry);
        }

        void place(Character& c, const glm::vec3& position, float yaw, int clip, float t, bool loop) {
            mge::Transform& root = m_registry.get<mge::Transform>(c.instance.entities[0]);
            root.position = position;
            root.rotation = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            mge::AnimationPlayer& player = m_registry.get<mge::AnimationPlayer>(c.body);
            player.clip = clip;
            player.time = t;
            player.loop = loop;
            player.speed = 0.0f; // Time is set from the rules
        }

        mge::Lighting lighting() const {
            mge::Lighting l;
            l.sunDirection = glm::normalize(glm::vec3(-0.35f, -1.0f, -0.45f));
            l.sunColor = glm::vec3(0.45f, 0.5f, 0.65f); // Moonlight through the broken roof
            l.skyAmbient = glm::vec3(0.26f, 0.27f, 0.36f);
            l.groundAmbient = glm::vec3(0.14f, 0.11f, 0.09f);
            l.fog = true;
            l.fogColor = glm::vec3(0.03f, 0.03f, 0.05f);
            l.fogStart = 14.0f;
            l.fogEnd = 40.0f;
            return l;
        }

        void renderTo(mge::CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                      std::uint32_t height) {
            const float aspect = float(width) / float(height > 0 ? height : 1);
            mge::Transform camTransform;
            m_camera.apply(camTransform);
            if (m_shake > 0.0f) {
                const float s = m_shake * m_shake * 0.08f;
                camTransform.position +=
                    glm::vec3(std::sin(m_flicker * 71.0f), std::sin(m_flicker * 53.0f), 0.0f) * s;
            }
            const float fovY = glm::radians(55.0f);
            const glm::mat4 view = glm::inverse(camTransform.localMatrix());
            const glm::mat4 proj = glm::perspectiveRH_ZO(fovY, aspect, 0.1f, 80.0f);
            const glm::mat4 viewProj = proj * view;
            const glm::vec3 eye = camTransform.position;

            const mge::Lighting light = lighting();
            m_renderer->setLighting(light);
            m_palette->clear();
            const bool skinned = mge::prepareSkinnedModels(m_registry, *m_palette);
            if (m_shadows && m_shadowsOn) {
                const mge::ShadowCascades cascades = mge::computeShadowCascades(
                    view, fovY, aspect, 0.1f, light.sunDirection, m_shadows->settings());
                m_shadows->render(cmd, cascades, [&](mge::ShadowPass& pass) {
                    pass.draw(m_arenaMesh, glm::mat4(1.0f));
                    pass.draw(m_bonfireMesh, glm::translate(glm::mat4(1.0f), m_game.arena().bonfire));
                    if (skinned) mge::drawSkinnedModels(m_registry, pass, *m_palette);
                });
                m_renderer->setShadows(m_shadows.get());
            } else {
                m_renderer->setShadows(nullptr);
            }
            // Bonfire: a warm flickering point light; the soul drop glows blue
            const glm::vec3 bonfire = m_game.arena().bonfire;
            const float flicker =
                0.85f + 0.1f * std::sin(m_flicker * 13.0f) + 0.05f * std::sin(m_flicker * 31.0f);
            std::vector<mge::LocalLight> lights;
            lights.push_back(mge::LocalLight::point(bonfire + glm::vec3(0.0f, 0.8f, 0.0f),
                                                    {1.0f, 0.55f, 0.2f},
                                                    (2.2f + m_restFlash * 3.0f) * flicker, 9.0f));
            if (m_game.drop().active)
                lights.push_back(mge::LocalLight::point(m_game.drop().position + glm::vec3(0.0f, 0.5f, 0.0f),
                                                        {0.4f, 0.8f, 1.0f}, 1.5f, 3.5f));
            m_renderer->setLocalLights(lights);
            m_restFlash = std::max(0.0f, m_restFlash - 0.02f);

            if (m_renderer->begin(cmd, target, width, height, glm::vec4(light.fogColor, 1.0f))) {
                m_renderer->setCamera(viewProj, eye);
                m_renderer->draw(m_arenaMesh, glm::mat4(1.0f));
                m_renderer->draw(m_bonfireMesh, glm::translate(glm::mat4(1.0f), bonfire));
                if (m_game.drop().active) {
                    const float bob = 0.4f + 0.1f * std::sin(m_flicker * 2.0f);
                    m_renderer->draw(m_soulMesh, glm::translate(glm::mat4(1.0f), m_game.drop().position +
                                                                                     glm::vec3(0, bob, 0)));
                }
                if (skinned) mge::drawSkinnedModels(m_registry, *m_renderer, *m_palette);
                const glm::mat4 inv = glm::inverse(view);
                const glm::vec3 right(inv[0]), up(inv[1]);
                m_particles->add(m_fire, eye, right, up);
                m_particles->add(m_soulWisps, eye, right, up);
                m_particles->add(m_sparks, eye, right, up);
                m_particles->flush(*m_renderer);
                m_renderer->end();
            }

            const glm::vec2 screen{float(width), float(height)};
            m_ui.begin(screen, m_screen == Screen::Game ? mge::ui::UiInput{}
                                                        : mge::ui::uiInputFrom(m_platform->input()));
            buildUi(viewProj, screen);
            m_ui.end();
            m_ui2d->begin(width, height, 1);
            if (m_game.dead()) {
                const float a = std::min(1.0f, m_deathTimer / 1.5f);
                m_ui2d->rect({0, screen.y * 0.4f}, {screen.x, screen.y * 0.2f}, {0, 0, 0, 0.7f * a});
                const std::string text = "YOU DIED";
                const float scale = 6.0f;
                m_ui2d->text(
                    {screen.x * 0.5f - float(text.size()) * 4.0f * scale, screen.y * 0.5f - 4.0f * scale},
                    text, {0.75f, 0.1f, 0.08f, a}, scale);
            }
            mge::drawUi(*m_ui2d, m_ui.drawList());
            m_ui2d->flush(cmd, target);
        }

        void buildUi(const glm::mat4& viewProj, const glm::vec2& screen) {
            // Enemy health bars over their heads (hidden at full health) and the lock-on marker
            for (std::size_t i = 0; i < m_game.enemies().size(); ++i) {
                const action3d::Enemy& e = m_game.enemies()[i];
                if (!e.alive()) continue;
                const bool locked = int(i) == m_lockedEnemy;
                if (e.health < m_game.rules.enemyHealth || locked) {
                    if (auto p = mge::ui::worldToScreen(viewProj, e.position + glm::vec3(0, 2.1f, 0), screen))
                        m_ui.healthBar(*p, e.health / m_game.rules.enemyHealth, {60, 6});
                }
                if (locked) {
                    if (auto p = mge::ui::worldToScreen(viewProj, e.position + glm::vec3(0, 1.2f, 0), screen))
                        m_ui.healthBar(*p, 1.0f, {8, 8}, {1.0f, 1.0f, 1.0f, 0.9f});
                }
            }
            m_ui.beginPanel("hud", mge::ui::Rect{{16, 16}, {300, 0}});
            m_ui.progressBar(m_game.health() / m_game.rules.maxHealth, "HP", {0.75f, 0.15f, 0.12f, 1.0f});
            m_ui.progressBar(m_game.stamina() / m_game.rules.maxStamina, "STAMINA",
                             {0.25f, 0.7f, 0.3f, 1.0f});
            m_ui.endPanel();
            m_ui.beginPanel("souls", mge::ui::Anchor::BottomRight, {180, 0});
            mge::ui::TextOptions right;
            right.align = mge::ui::Align::Right;
            m_ui.label("Souls " + std::to_string(m_game.souls()), right);
            m_ui.endPanel();
            if (m_game.nearBonfire() && !m_game.dead() && m_screen == Screen::Game) {
                m_ui.beginPanel("prompt", mge::ui::Anchor::Bottom, {260, 0});
                mge::ui::TextOptions center;
                center.align = mge::ui::Align::Center;
                m_ui.label("E / A: rest at the bonfire", center);
                m_ui.endPanel();
            }
            if (m_screen == Screen::Pause) pauseMenu();
            if (m_screen == Screen::Settings) settingsMenu();
        }

        void pauseMenu() {
            m_ui.beginPanel("pause", mge::ui::Anchor::Center, {300, 0});
            mge::ui::TextOptions title;
            title.align = mge::ui::Align::Center;
            m_ui.label("PAUSED", title);
            if (m_ui.button("Resume")) resume();
            if (m_ui.button("Settings")) m_screen = Screen::Settings;
            if (m_ui.button("Quit")) requestStop();
            m_ui.endPanel();
        }

        void settingsMenu() {
            m_ui.beginPanel("settings", mge::ui::Anchor::Center, {420, 0});
            mge::ui::TextOptions title;
            title.align = mge::ui::Align::Center;
            m_ui.label("SETTINGS", title);
            m_ui.slider("Look sensitivity", m_sensitivity, 0.03f, 0.5f, 0.01f);
            m_ui.toggle("Invert Y", m_invertY);
            m_ui.toggle("Shadows", m_shadowsOn);
            if (m_ui.slider("Volume", m_volume, 0.0f, 1.0f, 0.05f) && m_audio)
                m_audio->setMasterVolume(m_volume);
            if (m_ui.button("Back") || m_ui.backPressed()) m_screen = Screen::Pause;
            m_ui.endPanel();
        }

        void resume() {
            m_screen = Screen::Game;
            m_platform->setCursorLocked(!m_demo);
        }

        void capture(std::uint32_t width, std::uint32_t height) {
            mge::GpuDevice& device = m_gpu->device();
            const SDL_GPUTextureFormat format = m_gpu->swapchainFormat();
            mge::GpuTexture target = device.createRenderTarget(width, height, format);
            mge::CommandBuffer cmd = device.acquireCommandBuffer();
            renderTo(cmd, target.get(), width, height);
            cmd.submitAndWait();
            std::vector<std::uint8_t> pixels = device.downloadTexture(target, width, height);
            mge::Image image(width, height);
            const bool bgra = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM ||
                              format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
            for (std::uint32_t y = 0; y < height; ++y)
                for (std::uint32_t x = 0; x < width; ++x) {
                    const std::uint8_t* p = &pixels[(std::size_t(y) * width + x) * 4];
                    image.set(int(x), int(y),
                              {p[bgra ? 2 : 0] / 255.0f, p[1] / 255.0f, p[bgra ? 0 : 2] / 255.0f, 1.0f});
                }
            mge::writePng(image, m_capturePath);
            MGE_LOG_INFO("Action3D", "Captured ", m_capturePath);
            requestStop();
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        action3d::Game m_game;
        action3d::Input m_pending;
        mge::Registry m_registry;
        mge::GpuModel m_playerModel;
        mge::GpuModel m_skeletonModel;
        Character m_player;
        std::vector<Character> m_enemies;
        mge::ThirdPersonCamera m_camera;
        int m_lockedEnemy = -1;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::Renderer2D> m_ui2d;
        std::unique_ptr<mge::ParticleRenderer> m_particles;
        std::unique_ptr<mge::JointPalette> m_palette;
        std::unique_ptr<mge::ShadowMap> m_shadows;
        mge::GpuMesh m_arenaMesh;
        mge::GpuMesh m_bonfireMesh;
        mge::GpuMesh m_soulMesh;
        mge::ParticleEmitter m_fire;
        mge::ParticleEmitter m_sparks;
        mge::ParticleEmitter m_soulWisps;
        mge::ui::Context m_ui;
        Screen m_screen = Screen::Game;
        mge::SampleId m_sndSwing{}, m_sndHit{}, m_sndPlayerHit{}, m_sndRest{}, m_sndSouls{}, m_sndRoll{},
            m_sndClick{};
        glm::vec3 m_lastPlayer{0.0f};
        float m_deathTimer = 0.0f;
        float m_shake = 0.0f;
        float m_flicker = 0.0f;
        float m_restFlash = 0.0f;
        float m_sensitivity = 0.15f;
        float m_volume = 1.0f;
        bool m_invertY = false;
        bool m_shadowsOn = true;
        bool m_demo = false;
        int m_demoTick = 0;
        std::string m_capturePath;
        int m_captureFrame = 90;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new Action3DApp();
}
