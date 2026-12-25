// Racing (#511): three laps against three cars, on the engine's own vehicles. The track, the cars, the hills
// and every sound are made in code: there are no files. The rules are in Race (headless, tested in
// tests/examples/test_racing.cpp).
// W/S or arrows: accelerate and brake, A/D: steer, Space: handbrake, C: look back, R: back on the road,
// P: autopilot, Enter: new race, Esc: quit. Gamepad: triggers, left stick, South, West, North, Start.
// RACING_AUTOPILOT=1 starts with the autopilot on.
#include <examples/racing/Race.h>
#include <mge/mge.h>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {

    using racing::Controls;
    using racing::kCars;
    using racing::Phase;
    using racing::Race;

    constexpr std::array<glm::vec3, kCars> kPaint = {
        {{0.85f, 0.2f, 0.15f}, {0.15f, 0.4f, 0.8f}, {0.95f, 0.7f, 0.1f}, {0.2f, 0.65f, 0.35f}}};
    const glm::vec4 kText(1.0f);
    const glm::vec4 kGold(1.0f, 0.82f, 0.3f, 1.0f);
    const glm::vec4 kShade(0.0f, 0.0f, 0.0f, 0.45f);

    constexpr std::size_t kMarks = 1500; // Pieces of tire marks: the oldest ones go away
    constexpr float kMarkLength = 0.6f;

    float between(mge::Pcg32& random, float least, float most) {
        return glm::mix(least, most, random.nextFloat01());
    }

    mge::MeshData boxAt(const glm::vec3& size, const glm::vec3& center, const glm::vec3& color) {
        mge::MeshData box = mge::primitives::box(size, glm::vec4(color, 1.0f));
        mge::transformMesh(box, glm::translate(glm::mat4(1.0f), center));
        return box;
    }

    // Around the center of the chassis; white where the paint goes
    mge::MeshData carMesh(const glm::vec3& paint) {
        const glm::vec3 glass(0.12f, 0.15f, 0.2f);
        const glm::vec3 dark(0.1f);
        mge::MeshData mesh = boxAt({1.8f, 0.42f, 4.2f}, {0.0f, -0.06f, 0.0f}, paint);
        const auto add = [&](const glm::vec3& size, const glm::vec3& center, const glm::vec3& color) {
            mesh = mge::mergeMeshes(mesh, boxAt(size, center, color));
        };
        add({1.5f, 0.42f, 1.9f}, {0.0f, 0.33f, 0.25f}, glass);
        add({1.4f, 0.08f, 1.5f}, {0.0f, 0.56f, 0.3f}, paint);
        add({0.4f, 0.02f, 4.22f}, {0.0f, 0.155f, 0.0f}, glm::vec3(0.95f));
        add({1.7f, 0.07f, 0.4f}, {0.0f, 0.5f, 1.95f}, dark); // Wing
        add({0.08f, 0.35f, 0.25f}, {-0.6f, 0.3f, 1.95f}, dark);
        add({0.08f, 0.35f, 0.25f}, {0.6f, 0.3f, 1.95f}, dark);
        add({1.9f, 0.1f, 0.3f}, {0.0f, -0.24f, -2.05f}, dark);
        for (const float side : {-0.65f, 0.65f}) {
            add({0.35f, 0.12f, 0.06f}, {side, 0.02f, -2.1f}, {1.0f, 1.0f, 0.85f});
            add({0.35f, 0.12f, 0.06f}, {side, 0.02f, 2.1f}, {0.7f, 0.05f, 0.05f});
        }
        return mesh;
    }

    // Around its axle, x
    mge::MeshData wheelMesh() {
        const auto lying = [](mge::MeshData mesh) {
            mge::transformMesh(
                mesh, glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f)));
            return mesh;
        };
        mge::MeshData mesh = lying(mge::primitives::cylinder(racing::kWheelRadius, 0.28f, 20, true,
                                                             glm::vec4(0.09f, 0.09f, 0.1f, 1.0f)));
        mesh =
            mge::mergeMeshes(mesh, lying(mge::primitives::cylinder(racing::kWheelRadius * 0.6f, 0.3f, 6, true,
                                                                   glm::vec4(0.7f, 0.7f, 0.75f, 1.0f))));
        // Spokes, to see it turn
        return mge::mergeMeshes(mesh, boxAt({0.31f, 0.08f, 0.5f}, glm::vec3(0.0f), glm::vec3(0.3f)));
    }

    mge::MeshData treeMesh() {
        mge::MeshData mesh = boxAt({0.4f, 2.0f, 0.4f}, {0.0f, 1.0f, 0.0f}, {0.4f, 0.28f, 0.18f});
        for (int i = 0; i < 3; ++i) {
            const auto level = static_cast<float>(i);
            mge::MeshData cone = mge::primitives::cone(2.0f - 0.45f * level, 2.4f, 9,
                                                       glm::vec4(0.16f, 0.36f + 0.04f * level, 0.2f, 1.0f));
            mge::transformMesh(cone, glm::translate(glm::mat4(1.0f), {0.0f, 2.6f + 1.4f * level, 0.0f}));
            mesh = mge::mergeMeshes(mesh, cone);
        }
        return mesh;
    }

    // Two rows of black and white squares across the road
    mge::MeshData startLineMesh(const racing::Track& track) {
        constexpr int kSquares = 10;
        constexpr float kSize = 2.0f * racing::Track::kHalfWidth / float(kSquares);
        mge::MeshData mesh;
        for (int i = 0; i < 2 * kSquares; ++i) {
            const int row = i / kSquares;
            const int column = i % kSquares;
            const racing::RoadPoint road = track.at((float(row) + 0.5f) * kSize);
            const float side = (float(column) + 0.5f) * kSize - racing::Track::kHalfWidth;
            const glm::vec3 color((row + column) % 2 == 0 ? 0.95f : 0.08f);
            mge::MeshData square = boxAt({kSize, 0.08f, kSize}, {side, 0.0f, 0.0f}, color);
            const glm::mat3 turned(road.right, road.up, -road.forward);
            mge::transformMesh(square, glm::translate(glm::mat4(1.0f), road.position) * glm::mat4(turned));
            mesh = mge::mergeMeshes(mesh, square);
        }
        return mesh;
    }

    // One second that repeats without a click: an engine at 60 Hz with its overtones
    mge::Sample engineSample(int rate) {
        mge::Sample sample;
        sample.data.resize(static_cast<std::size_t>(rate));
        for (std::size_t i = 0; i < sample.data.size(); ++i) {
            const float turn = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(rate);
            float value = 0.0f;
            for (int k = 1; k <= 12; ++k) {
                const auto n = static_cast<float>(k);
                value += std::sin(turn * 60.0f * n + n * n) / n;
                value += 0.6f * std::sin(turn * 30.0f * n + n) / n; // Cylinders aren't all alike
            }
            sample.data[i] = 0.22f * value;
        }
        return sample;
    }

    // Tires: noise around a squeal
    mge::Sample skidSample(int rate) {
        mge::Pcg32 random(7);
        mge::Sample sample;
        const auto count = static_cast<std::size_t>(rate);
        std::vector<float> noise(count);
        for (float& value : noise) value = between(random, -1.0f, 1.0f);
        sample.data.resize(count);
        float low = 0.0f;
        float band = 0.0f;
        const float f = 2.0f * std::sin(glm::pi<float>() * 900.0f / static_cast<float>(rate));
        for (std::size_t pass = 0; pass < 2; ++pass) { // The second goes on from the end of the first
            for (std::size_t i = 0; i < count; ++i) {
                low += f * band;
                band += f * (noise[i] - low - 0.25f * band);
                sample.data[i] = 0.35f * band;
            }
        }
        return sample;
    }

    std::string clockText(float seconds) {
        const int hundredths = static_cast<int>(std::max(seconds, 0.0f) * 100.0f);
        std::array<char, 32> text{};
        std::snprintf(text.data(), text.size(), "%d:%02d.%02d", hundredths / 6000, hundredths / 100 % 60,
                      hundredths % 100);
        return text.data();
    }

    class RacingApp : public mge::Application {
    public:
        RacingApp() : mge::Application(makeConfig()) {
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
            m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            m_sky =
                std::make_unique<mge::SkyRenderer>(device, m_gpu->swapchainFormat(), device.depthFormat());
            m_particles = std::make_unique<mge::ParticleRenderer>(device, m_gpu->swapchainFormat());
            m_instances = std::make_unique<mge::InstanceBuffer>(device);
            if (!m_renderer->valid() || !m_ui->valid() || !m_sky->valid() || !m_particles->valid()) {
                return false;
            }
            mge::ShadowSettings shadows;
            shadows.enabled = true;
            shadows.maxDistance = 90.0f;
            m_shadows = std::make_unique<mge::ShadowMap>(device, shadows);
            if (!m_shadows->valid()) m_shadows.reset();
            m_lighting = m_day.lighting(mge::Lighting{});
            m_lighting.fogStart = 120.0f;
            m_lighting.fogEnd = 330.0f;

            start();
            const racing::Track& track = m_race->track();
            m_road = device.uploadMesh(track.roadMesh());
            m_startLine = device.uploadMesh(startLineMesh(track));
            m_ground = device.uploadMesh(track.groundMesh());
            for (const glm::vec3& paint : kPaint) m_carMeshes.push_back(device.uploadMesh(carMesh(paint)));
            m_wheel = device.uploadMesh(wheelMesh());
            m_tree = device.uploadMesh(treeMesh());
            m_box = device.uploadMesh(mge::primitives::box(glm::vec3(1.0f)));
            plantTrees();

            mge::ParticleEmitterDesc smoke = mge::particles::smoke();
            smoke.capacity = 400;
            smoke.rate = 0.0f; // Only bursts
            smoke.lifeMin = 0.6f;
            smoke.lifeMax = 1.1f;
            for (glm::vec4& color : smoke.colorOverLife.colors) {
                color = glm::vec4(glm::vec3(0.85f), color.a * 0.6f);
            }
            m_smoke = mge::ParticleEmitter(smoke);

            const int rate = m_audio->mixer().sampleRate();
            const mge::SampleId engine = m_audio->addSample(engineSample(rate));
            const mge::SampleId skid = m_audio->addSample(skidSample(rate));
            mge::SampleVoiceDesc loop;
            loop.loop = true;
            loop.priority = 1;
            loop.gain = 0.0f;
            for (mge::VoiceHandle& voice : m_engines) {
                voice = m_audio->mixer().playSampleVoice(engine, loop);
            }
            m_skid = m_audio->mixer().playSampleVoice(skid, loop);
            m_beep = m_audio->addSfx(mge::sfx::click(3));
            m_go = m_audio->addSfx(mge::sfx::powerUp(5));
            const char* autopilot = std::getenv("RACING_AUTOPILOT");
            m_autopilot = autopilot && std::string(autopilot) == "1";
            return true;
        }

        void onShutdown() override {
            m_carMeshes.clear();
            for (mge::GpuMesh* mesh : {&m_road, &m_startLine, &m_ground, &m_wheel, &m_tree, &m_box})
                *mesh = {};
            m_shadows.reset();
            m_instances.reset();
            m_particles.reset();
            m_sky.reset();
            m_ui.reset();
            m_renderer.reset();
        }

        void onUpdate(float dt) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Restart")) start();
            if (m_platform->wasActionPressed("Autopilot")) m_autopilot = !m_autopilot;
            if (m_platform->wasActionPressed("Reset")) {
                m_race->putBack(0);
                m_snapCamera = true;
            }
            m_camera.setLookBack(m_platform->actions().isDown(m_platform->input(), "LookBack"));
            updateCamera(dt);
            updateSounds();
        }

        void onFixedUpdate(float dt) override {
            const float before = m_race->time();
            std::optional<Controls> controls;
            if (!m_autopilot) {
                controls =
                    Controls{m_platform->axis("Throttle"), m_platform->axis("Steer"),
                             m_platform->actions().isDown(m_platform->input(), "Handbrake") ? 1.0f : 0.0f};
            }
            m_race->step(dt, controls);
            if (before < 0.0f && std::floor(before) != std::floor(m_race->time())) {
                m_audio->play(m_race->time() >= 0.0f ? m_go : m_beep, 0.7f);
            }
            markTires();
            m_smoke.update(dt);
        }

        void onRender() override {
            if (const mge::GpuFrame* frame = m_gpu->frame()) {
                render(*frame->cmd, frame->swapchain, frame->width, frame->height);
            }
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Racing";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        void bindControls() {
            mge::ActionMap& actions = m_platform->actions();
            actions.bindAxis("Throttle", mge::Key::W, mge::Key::S);
            actions.bindAxis("Throttle", mge::Key::Up, mge::Key::Down);
            actions.bindAxis("Throttle", mge::GamepadAxis::RightTrigger);
            actions.bindAxis("Throttle", mge::GamepadAxis::LeftTrigger, -1.0f);
            actions.bindAxis("Steer", mge::Key::D, mge::Key::A);
            actions.bindAxis("Steer", mge::Key::Right, mge::Key::Left);
            actions.bindAxis("Steer", mge::GamepadAxis::LeftX);
            actions.bind("Handbrake", mge::Key::Space);
            actions.bind("Handbrake", mge::GamepadButton::South);
            actions.bind("LookBack", mge::Key::C);
            actions.bind("LookBack", mge::GamepadButton::West);
            actions.bind("Reset", mge::Key::R);
            actions.bind("Reset", mge::GamepadButton::North);
            actions.bind("Autopilot", mge::Key::P);
            actions.bind("Restart", mge::Key::Enter);
            actions.bind("Restart", mge::GamepadButton::Start);
            actions.bind("Quit", mge::Key::Escape);
        }

        void start() {
            m_race = std::make_unique<Race>();
            m_marks.clear();
            m_nextMark = 0;
            m_lastMark = {};
            m_snapCamera = true;
            // The camera doesn't go through the hills or the crates, but it may through the cars
            m_camera.setCollisionProbe([this](const glm::vec3& origin, const glm::vec3& direction,
                                              float most) -> std::optional<float> {
                const auto hit = m_race->physics().raycast(m_race->registry(), mge::Ray{origin, direction},
                                                           most, m_race->racer(0).car);
                if (!hit || m_race->registry().has<mge::Vehicle>(hit->entity)) return std::nullopt;
                return hit->distance;
            });
        }

        void plantTrees() {
            const racing::Track& track = m_race->track();
            mge::Pcg32 random(511);
            while (m_trees.size() < 260) {
                const float edge = racing::Track::kExtent - 4.0f;
                glm::vec3 place(between(random, -edge, edge), 0.0f, between(random, -edge, edge));
                place.y = track.groundHeight(place.x, place.z);
                const glm::vec3 road = track.at(track.nearest(place)).position;
                if (glm::distance(glm::vec2(road.x, road.z), glm::vec2(place.x, place.z)) < 16.0f) continue;
                const float size = between(random, 0.8f, 1.7f);
                m_trees.push_back(glm::scale(
                    glm::rotate(glm::translate(glm::mat4(1.0f), place - glm::vec3(0.0f, 0.3f, 0.0f)),
                                between(random, 0.0f, glm::two_pi<float>()), glm::vec3(0.0f, 1.0f, 0.0f)),
                    glm::vec3(size)));
            }
        }

        // Where something that moves is drawn: between the last two steps
        mge::WheelPose poseOf(mge::Entity entity) const {
            const float alpha = static_cast<float>(time().alpha());
            const auto& transform = m_race->registry().get<mge::Transform>(entity);
            const auto& body = m_race->registry().get<mge::RigidBody>(entity);
            return {glm::mix(body.previousPosition, transform.position, alpha),
                    glm::slerp(body.previousRotation, transform.rotation, alpha)};
        }

        void updateCamera(float dt) {
            const mge::Entity car = m_race->racer(0).car;
            const mge::WheelPose pose = poseOf(car);
            if (m_snapCamera) m_camera.snap(pose.position, pose.rotation);
            m_snapCamera = false;
            m_camera.update(dt, pose.position, pose.rotation,
                            m_race->registry().get<mge::RigidBody>(car).velocity);
        }

        // Dark strips where a tire slides, and smoke
        void markTires() {
            for (std::size_t c = 0; c < kCars; ++c) {
                const mge::Vehicle& car = m_race->vehicle(c);
                for (std::size_t w = 0; w < car.wheels.size(); ++w) {
                    const mge::VehicleWheel& wheel = car.wheels[w];
                    std::optional<glm::vec3>& last = m_lastMark[c * 4 + w];
                    if (!wheel.grounded || wheel.skid < 2.5f) {
                        last.reset();
                        continue;
                    }
                    const glm::vec3 here = wheel.contactPoint + wheel.contactNormal * 0.02f;
                    if (!last) last = here;
                    const glm::vec3 along = here - *last;
                    const float length = glm::length(along);
                    if (length < kMarkLength) continue;
                    if (length < 3.0f) {
                        const glm::vec3 forward = along / length;
                        const glm::vec3 right = glm::normalize(glm::cross(forward, wheel.contactNormal));
                        const glm::mat4 model(glm::vec4(right * 0.24f, 0.0f),
                                              glm::vec4(glm::cross(right, forward) * 0.01f, 0.0f),
                                              glm::vec4(-along, 0.0f), glm::vec4(here - along * 0.5f, 1.0f));
                        if (m_marks.size() < kMarks) {
                            m_marks.push_back(model);
                        } else {
                            m_marks[m_nextMark] = model;
                            m_nextMark = (m_nextMark + 1) % kMarks;
                        }
                        m_smoke.burst(1, here);
                    }
                    last = here;
                }
            }
        }

        void updateSounds() {
            mge::Mixer& mixer = m_audio->mixer();
            float skid = 0.0f;
            for (const mge::VehicleWheel& wheel : m_race->vehicle(0).wheels) {
                skid = std::max(skid, wheel.grounded ? wheel.skid : 0.0f);
            }
            mixer.setVoiceParams(m_skid, std::clamp((skid - 2.0f) * 0.05f, 0.0f, 0.3f), 0.0f);
            for (std::size_t i = 0; i < kCars; ++i) {
                const mge::Vehicle& car = m_race->vehicle(i);
                // Five gears: the revolutions go up with the speed in each of them
                constexpr float kGear = 9.5f;
                const float speed = std::abs(car.speed);
                const float gear = std::min(std::floor(speed / kGear), 4.0f);
                const float idle = m_race->phase() == Phase::Countdown ? 0.2f : 0.0f;
                const float turns = std::max((speed - gear * kGear) / kGear, idle);
                const float pitch = 0.75f + 0.13f * gear + 0.75f * turns;
                const glm::vec3 away = poseOf(m_race->racer(i).car).position - m_camera.position();
                const float distance = glm::length(away);
                const glm::vec3 right =
                    glm::normalize(glm::cross(m_camera.lookDirection(), glm::vec3(0.0f, 1.0f, 0.0f)));
                const float pan = i == 0 ? 0.0f : glm::dot(away, right) / std::max(distance, 1.0f) * 0.7f;
                const float gain = (0.1f + 0.08f * std::abs(car.throttle)) * std::min(8.0f / distance, 1.2f);
                mixer.setVoiceParams(m_engines[i], gain, pan, 1500.0f + 2500.0f * std::abs(car.throttle),
                                     pitch);
            }
        }

        // --- Drawing ---

        // Everything that moves, and the crates
        template <typename Fn> void eachPart(Fn&& draw) {
            for (std::size_t i = 0; i < kCars; ++i) {
                const mge::WheelPose body = poseOf(m_race->racer(i).car);
                draw(m_carMeshes[i],
                     glm::translate(glm::mat4(1.0f), body.position) * glm::mat4_cast(body.rotation));
                const mge::Vehicle& car = m_race->vehicle(i);
                for (std::size_t w = 0; w < car.wheels.size(); ++w) {
                    const mge::WheelPose wheel = mge::wheelPose(car, w, body.position, body.rotation);
                    draw(m_wheel,
                         glm::translate(glm::mat4(1.0f), wheel.position) * glm::mat4_cast(wheel.rotation));
                }
            }
        }

        struct Range {
            std::uint32_t first = 0;
            std::uint32_t count = 0;
        };
        Range addInstances(const std::vector<glm::mat4>& models, const glm::vec4& tint) {
            const Range range{m_instances->size(), static_cast<std::uint32_t>(models.size())};
            for (const glm::mat4& model : models) m_instances->add({model, tint, glm::vec4(0.0f)});
            return range;
        }

        void render(mge::CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                    std::uint32_t height) {
            const float aspect = float(width) / float(height > 0 ? height : 1);
            const glm::vec3 eye = m_camera.position();
            const glm::mat4 view =
                glm::lookAt(eye, eye + m_camera.lookDirection(), glm::vec3(0.0f, 1.0f, 0.0f));
            const float fov = glm::radians(m_camera.fov());
            const glm::mat4 viewProj = glm::perspectiveRH_ZO(fov, aspect, 0.2f, 600.0f) * view;

            m_instances->clear();
            const Range trees = addInstances(m_trees, glm::vec4(1.0f));
            const Range marks = addInstances(m_marks, glm::vec4(0.1f, 0.1f, 0.11f, 1.0f));
            m_crates.clear();
            for (const mge::Entity crate : m_race->crates()) {
                const mge::WheelPose pose = poseOf(crate);
                m_crates.push_back(
                    glm::scale(glm::translate(glm::mat4(1.0f), pose.position) * glm::mat4_cast(pose.rotation),
                               glm::vec3(0.8f)));
            }
            const Range crates = addInstances(m_crates, glm::vec4(0.75f, 0.52f, 0.3f, 1.0f));
            m_instances->upload();

            if (m_shadows) {
                const mge::ShadowCascades cascades = mge::computeShadowCascades(
                    view, fov, aspect, 0.2f, m_lighting.sunDirection, m_shadows->settings());
                m_shadows->render(cmd, cascades, [&](mge::ShadowPass& pass) {
                    eachPart(
                        [&](const mge::GpuMesh& mesh, const glm::mat4& model) { pass.draw(mesh, model); });
                    pass.drawInstanced(m_tree, *m_instances, trees.first, trees.count);
                    pass.drawInstanced(m_box, *m_instances, crates.first, crates.count);
                });
            }
            m_renderer->setShadows(m_shadows.get());
            if (m_renderer->begin(cmd, target, width, height, glm::vec4(0.6f, 0.75f, 0.95f, 1.0f))) {
                m_renderer->setCamera(viewProj, eye);
                m_renderer->setLighting(m_lighting);
                m_sky->draw(*m_renderer, glm::inverse(viewProj), eye, m_day.sky());
                mge::MeshMaterial rough;
                rough.detailScale = 1.5f;
                rough.detailStrength = 0.12f;
                const glm::mat4 still(1.0f);
                m_renderer->draw(m_ground, still, nullptr, mge::MeshPass::Opaque, rough);
                m_renderer->draw(m_road, still, nullptr, mge::MeshPass::Opaque, rough);
                m_renderer->draw(m_startLine, still);
                eachPart(
                    [&](const mge::GpuMesh& mesh, const glm::mat4& model) { m_renderer->draw(mesh, model); });
                m_renderer->drawInstanced(m_tree, *m_instances, trees.first, trees.count);
                m_renderer->drawInstanced(m_box, *m_instances, crates.first, crates.count, nullptr,
                                          mge::MeshPass::Opaque, rough);
                if (marks.count > 0) {
                    m_renderer->drawInstanced(m_box, *m_instances, marks.first, marks.count);
                }
                const glm::mat4 toWorld = glm::inverse(view);
                m_particles->add(m_smoke, eye, glm::vec3(toWorld[0]), glm::vec3(toWorld[1]));
                m_particles->flush(*m_renderer);
                m_renderer->end();
            }
            m_ui->begin(width, height, 1.0f);
            drawHud({width, height});
            m_ui->flush(cmd, target);
        }

        void centered(const glm::vec2& window, float y, const std::string& text, float size,
                      const glm::vec4& color) {
            const float width = 8.0f * size * static_cast<float>(text.size());
            m_ui->rect({(window.x - width) * 0.5f - 2.0f * size, y - 2.0f * size},
                       {width + 4.0f * size, 12.0f * size}, kShade);
            m_ui->text({(window.x - width) * 0.5f, y}, text, color, size);
        }

        void drawHud(const glm::vec2& window) {
            const racing::Racer& me = m_race->racer(0);
            const float size = std::max(std::round(window.y / 360.0f), 1.0f);
            const float line = 12.0f * size;

            m_ui->rect({line * 0.5f, line * 0.5f}, {15.0f * line, 4.7f * line}, kShade);
            m_ui->text({line, line},
                       "LAP " + std::to_string(m_race->lap(0)) + "/" + std::to_string(racing::kLaps) +
                           "  POS " + std::to_string(m_race->position(0)) + "/" + std::to_string(kCars),
                       kText, size);
            m_ui->text({line, 2.2f * line}, "TIME " + clockText(me.finish ? *me.finish : m_race->time()),
                       kText, size);
            m_ui->text({line, 3.4f * line}, "BEST " + (me.bestLap ? clockText(*me.bestLap) : "-:--.--"),
                       kGold, size);

            const int speed = static_cast<int>(std::abs(m_race->vehicle(0).speed) * 3.6f);
            const std::string digits = std::to_string(speed);
            const float big = 3.0f * size;
            const glm::vec2 corner = window - glm::vec2(10.0f * line, 3.4f * line);
            m_ui->rect(corner - glm::vec2(0.5f * line), {10.0f * line, 3.4f * line}, kShade);
            m_ui->text(corner + glm::vec2(8.0f * big * static_cast<float>(3 - digits.size()), 0.0f), digits,
                       kText, big);
            m_ui->text(corner + glm::vec2(6.4f * line, 1.0f * line), "KM/H", kText, size);

            drawMap({window.x - 9.5f * line, 0.5f * line}, 9.0f * line);

            if (m_race->phase() == Phase::Countdown) {
                centered(window, window.y * 0.3f,
                         std::to_string(static_cast<int>(std::ceil(-m_race->time()))), 6.0f * size, kGold);
            } else if (m_race->time() < 1.0f) {
                centered(window, window.y * 0.3f, "GO!", 6.0f * size, {0.5f, 1.0f, 0.5f, 1.0f});
            } else if (m_race->phase() == Phase::Finished) {
                const int position = m_race->position(0);
                centered(window, window.y * 0.3f,
                         position == 1 ? "YOU WIN!" : "POSITION " + std::to_string(position), 4.0f * size,
                         kGold);
                centered(window, window.y * 0.3f + 50.0f * size, "ENTER: RACE AGAIN", size, kText);
            }
            const char* help =
                m_autopilot ? "AUTOPILOT (P)   C: LOOK BACK   ENTER: AGAIN"
                            : "WASD: DRIVE   SPACE: HANDBRAKE   C: LOOK BACK   R: ON THE ROAD   P: AUTOPILOT";
            const float small = std::max(size - 1.0f, 1.0f);
            const float width = 8.0f * small * static_cast<float>(std::string(help).size());
            m_ui->rect({line * 0.5f, window.y - 15.0f * small}, {width + line, 14.0f * small}, kShade);
            m_ui->text({line, window.y - 12.0f * small}, help, kText, small);
        }

        void drawMap(const glm::vec2& corner, float size) {
            m_ui->rect(corner, glm::vec2(size), kShade);
            const racing::Track& track = m_race->track();
            const auto onMap = [&](const glm::vec3& p) {
                return corner + size * (0.5f + 0.42f * glm::vec2(p.x, p.z) / 125.0f);
            };
            constexpr int kPieces = 90;
            const float piece = track.length() / float(kPieces);
            for (int i = 0; i < kPieces; ++i) {
                m_ui->line(onMap(track.at(piece * float(i)).position),
                           onMap(track.at(piece * float(i + 1)).position), {0.8f, 0.8f, 0.85f, 1.0f},
                           size * 0.02f);
            }
            for (std::size_t i = kCars; i-- > 0;) { // The player's on top
                const glm::vec2 at = onMap(poseOf(m_race->racer(i).car).position);
                m_ui->circle(at, size * (i == 0 ? 0.04f : 0.03f), kText);
                m_ui->circle(at, size * (i == 0 ? 0.03f : 0.022f), glm::vec4(kPaint[i], 1.0f));
            }
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::Renderer2D> m_ui;
        std::unique_ptr<mge::SkyRenderer> m_sky;
        std::unique_ptr<mge::ShadowMap> m_shadows;
        std::unique_ptr<mge::ParticleRenderer> m_particles;
        std::unique_ptr<mge::InstanceBuffer> m_instances;
        mge::GpuMesh m_road;
        mge::GpuMesh m_startLine;
        mge::GpuMesh m_ground;
        mge::GpuMesh m_wheel;
        mge::GpuMesh m_tree;
        mge::GpuMesh m_box;
        std::vector<mge::GpuMesh> m_carMeshes;
        std::vector<glm::mat4> m_trees;
        std::vector<glm::mat4> m_crates;
        mge::DayNight m_day; // Always 10 in the morning
        mge::Lighting m_lighting;

        std::array<mge::VoiceHandle, kCars> m_engines{};
        mge::VoiceHandle m_skid{};
        mge::SampleId m_beep = mge::kInvalidSample;
        mge::SampleId m_go = mge::kInvalidSample;

        std::unique_ptr<Race> m_race;
        mge::ChaseCamera m_camera;
        bool m_snapCamera = true;
        bool m_autopilot = false;
        std::vector<glm::mat4> m_marks;
        std::size_t m_nextMark = 0;
        std::array<std::optional<glm::vec3>, kCars * 4> m_lastMark; // Of each wheel, while it slides
        mge::ParticleEmitter m_smoke;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new RacingApp();
}
