// noir_room (#417): the view of the narrative vertical slice. The rules (NoirRoomRules, headless and tested)
// own the story; this file draws them: a procedural office at night with a skyline in the rain, a tungsten
// desk lamp casting shadows, moonlight through the window, a holoscreen that lights the room when the news is
// on, framed camera cuts and cutscenes from the ShotDirector (grade + letterbox), the dialogue box with a
// countdown on timed choices, and close-up inspection of the lamp and the notebook. No asset files (ADR
// 0004). Keys: WASD / left stick walk, E / South use, Space / Enter / click advance and choose. Inspecting:
// drag (or A/D, W/S, right stick) turns the prop, click picks, Tab / North turns the page, Esc / East puts it
// down. NOIR_ROOM_DEMO=1 plays the case by itself (snapshots); NOIR_ROOM_SIZE=1280x800 sets the window size.
#include <examples/noir_room/NoirRoomRules.h>
#include <mge/mge.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace {

    using noir::Cue;
    using noir::Mode;
    using noir::Prop;

    constexpr float kInspectFov = 0.6981317f; // 40°

    void boxAt(mge::MeshData& mesh, const glm::vec3& center, const glm::vec3& size, const glm::vec4& color) {
        mge::MeshData b = mge::primitives::box(size, color);
        mge::transformMesh(b, glm::translate(glm::mat4(1.0f), center));
        mge::appendMesh(mesh, b);
    }

    // Walls, floor, furniture and the street outside (static; drawn and shadowed as one mesh)
    mge::MeshData roomMesh(const noir::RoomLayout& l) {
        mge::MeshData m;
        const glm::vec3 h = l.halfSize;
        const glm::vec4 wall{0.2f, 0.23f, 0.2f, 1.0f};
        const glm::vec4 wainscot{0.2f, 0.11f, 0.06f, 1.0f};
        const glm::vec4 wood{0.34f, 0.19f, 0.09f, 1.0f};
        boxAt(m, {0.0f, -0.05f, 0.0f}, {2 * h.x, 0.1f, 2 * h.z}, {0.24f, 0.15f, 0.08f, 1.0f}); // Floor
        boxAt(m, {0.0f, 2 * h.y + 0.05f, 0.0f}, {2 * h.x, 0.1f, 2 * h.z}, {0.14f, 0.14f, 0.13f, 1.0f});
        boxAt(m, {-h.x - 0.05f, h.y, 0.0f}, {0.1f, 2 * h.y, 2 * h.z}, wall); // Left
        boxAt(m, {h.x + 0.05f, h.y, 0.0f}, {0.1f, 2 * h.y, 2 * h.z}, wall);  // Right
        boxAt(m, {0.0f, h.y, h.z + 0.05f}, {2 * h.x, 2 * h.y, 0.1f}, wall);  // Front (behind the camera)
        // Back wall around the window opening
        const float wx0 = l.window.x - l.windowSize.x * 0.5f, wx1 = l.window.x + l.windowSize.x * 0.5f;
        const float wy0 = l.window.y - l.windowSize.y * 0.5f, wy1 = l.window.y + l.windowSize.y * 0.5f;
        const float bz = -h.z - 0.05f;
        boxAt(m, {(-h.x + wx0) * 0.5f, h.y, bz}, {wx0 + h.x, 2 * h.y, 0.1f}, wall);
        boxAt(m, {(wx1 + h.x) * 0.5f, h.y, bz}, {h.x - wx1, 2 * h.y, 0.1f}, wall);
        boxAt(m, {l.window.x, wy0 * 0.5f, bz}, {l.windowSize.x, wy0, 0.1f}, wall);
        boxAt(m, {l.window.x, (wy1 + 2 * h.y) * 0.5f, bz}, {l.windowSize.x, 2 * h.y - wy1, 0.1f}, wall);
        // Window frame, mullions and sill
        const glm::vec4 frame{0.1f, 0.08f, 0.06f, 1.0f};
        boxAt(m, {l.window.x, l.window.y, -h.z}, {0.04f, l.windowSize.y, 0.06f}, frame);
        boxAt(m, {l.window.x, l.window.y + 0.1f, -h.z}, {l.windowSize.x, 0.04f, 0.06f}, frame);
        boxAt(m, {l.window.x, wy0 - 0.02f, -h.z + 0.08f}, {l.windowSize.x + 0.2f, 0.04f, 0.2f}, wood);
        // Wainscot strips along the walls
        boxAt(m, {-h.x + 0.01f, 0.45f, 0.0f}, {0.02f, 0.9f, 2 * h.z}, wainscot);
        boxAt(m, {h.x - 0.01f, 0.45f, 0.0f}, {0.02f, 0.9f, 2 * h.z}, wainscot);
        boxAt(m, {(-h.x + wx0) * 0.5f, 0.45f, -h.z + 0.01f}, {wx0 + h.x, 0.9f, 0.02f}, wainscot);
        boxAt(m, {(wx1 + h.x) * 0.5f, 0.45f, -h.z + 0.01f}, {h.x - wx1, 0.9f, 0.02f}, wainscot);
        // Desk: top, two pedestals; a chair behind it
        const glm::vec3 d = l.desk;
        boxAt(m, {d.x, l.deskTop - 0.025f, d.z}, {1.6f, 0.05f, 0.7f}, wood);
        boxAt(m, {d.x - 0.6f, (l.deskTop - 0.05f) * 0.5f, d.z}, {0.36f, l.deskTop - 0.05f, 0.64f}, wainscot);
        boxAt(m, {d.x + 0.6f, (l.deskTop - 0.05f) * 0.5f, d.z}, {0.36f, l.deskTop - 0.05f, 0.64f}, wainscot);
        boxAt(m, {d.x, l.deskTop - 0.2f, d.z - 0.3f}, {0.84f, 0.3f, 0.03f}, wainscot);
        const glm::vec4 leather{0.25f, 0.08f, 0.06f, 1.0f};
        boxAt(m, {d.x, 0.45f, d.z - 0.6f}, {0.5f, 0.08f, 0.5f}, leather);
        boxAt(m, {d.x, 0.8f, d.z - 0.82f}, {0.5f, 0.65f, 0.08f}, leather);
        boxAt(m, {d.x, 0.2f, d.z - 0.6f}, {0.06f, 0.4f, 0.06f}, frame);
        // Filing cabinet, coat rack with a hat, a door with a frosted pane, a rug
        boxAt(m, {2.55f, 0.65f, -2.15f}, {0.5f, 1.3f, 0.6f}, {0.22f, 0.26f, 0.24f, 1.0f});
        for (int i = 0; i < 3; ++i)
            boxAt(m, {2.55f, 0.3f + float(i) * 0.4f, -1.84f}, {0.2f, 0.03f, 0.02f},
                  {0.6f, 0.55f, 0.4f, 1.0f});
        boxAt(m, {-2.6f, 0.9f, -2.1f}, {0.05f, 1.8f, 0.05f}, frame);
        boxAt(m, {-2.6f, 0.02f, -2.1f}, {0.4f, 0.04f, 0.4f}, frame);
        boxAt(m, {-2.6f, 1.72f, -2.05f}, {0.36f, 0.03f, 0.36f}, {0.12f, 0.1f, 0.09f, 1.0f});
        boxAt(m, {-2.6f, 1.8f, -2.05f}, {0.2f, 0.14f, 0.2f}, {0.12f, 0.1f, 0.09f, 1.0f});
        boxAt(m, {-h.x + 0.03f, 1.05f, 0.9f}, {0.06f, 2.1f, 1.0f}, wood);
        boxAt(m, {-h.x + 0.07f, 1.4f, 0.9f}, {0.02f, 0.7f, 0.7f}, {0.9f, 0.85f, 0.7f, 1.0f});
        boxAt(m, {0.5f, 0.005f, -0.8f}, {3.0f, 0.01f, 2.0f}, {0.3f, 0.07f, 0.06f, 1.0f});
        // Holoscreen frame on the right wall
        boxAt(m, {l.screen.x + 0.03f, l.screen.y, l.screen.z}, {0.04f, 1.0f, 1.5f},
              {0.05f, 0.05f, 0.06f, 1.0f});
        // Outside: a street of dark facades with lit windows (over-bright, so bloom catches them)
        for (int b = 0; b < 7; ++b) {
            const float x = -6.0f + float(b) * 2.0f;
            const float height = 6.0f + float((b * 5) % 4) * 2.5f;
            const float z = -7.0f - float((b * 3) % 3) * 1.5f;
            boxAt(m, {x, height * 0.5f - 2.0f, z}, {1.8f, height, 1.0f}, {0.05f, 0.05f, 0.07f, 1.0f});
            for (int r = 0; r < int(height); ++r)
                for (int c = 0; c < 3; ++c) {
                    if ((r * 7 + c * 3 + b * 5) % 4 != 0) continue;
                    boxAt(m, {x - 0.5f + float(c) * 0.5f, float(r) - 1.5f, z + 0.51f}, {0.22f, 0.3f, 0.02f},
                          (b + r) % 3 == 0 ? glm::vec4(2.4f, 0.6f, 1.6f, 1.0f)
                                           : glm::vec4(2.2f, 1.7f, 0.7f, 1.0f));
                }
        }
        boxAt(m, {-1.4f, 1.6f, -3.6f}, {0.08f, 0.9f, 0.08f}, {0.08f, 0.08f, 0.09f, 1.0f}); // Fire escape
        boxAt(m, {-1.4f, 1.0f, -3.3f}, {2.4f, 0.05f, 0.8f}, {0.08f, 0.08f, 0.09f, 1.0f});
        return m;
    }

    mge::MeshData detectiveMesh() {
        namespace prim = mge::primitives;
        mge::MeshData m;
        auto add = [&](mge::MeshData part, const glm::vec3& at) {
            mge::transformMesh(part, glm::translate(glm::mat4(1.0f), at));
            mge::appendMesh(m, part);
        };
        add(prim::capsule(0.22f, 0.9f, 16, 4, {0.66f, 0.53f, 0.34f, 1.0f}),
            {0.0f, 0.67f, 0.0f}); // Trench coat
        add(prim::icosphere(0.12f, 2, {0.78f, 0.6f, 0.48f, 1.0f}), {0.0f, 1.48f, 0.0f});
        add(prim::box({0.04f, 0.04f, 0.06f}, {0.75f, 0.56f, 0.45f, 1.0f}), {0.0f, 1.47f, -0.12f}); // Nose
        add(prim::cylinder(0.24f, 0.015f, 20, true, {0.12f, 0.1f, 0.09f, 1.0f}), {0.0f, 1.57f, 0.0f});
        add(prim::cylinder(0.14f, 0.11f, 20, true, {0.12f, 0.1f, 0.09f, 1.0f}), {0.0f, 1.63f, 0.0f});
        return m;
    }

    mge::MeshData screenMesh(bool on) {
        mge::MeshData m;
        if (!on) {
            boxAt(m, glm::vec3(0.0f), {0.01f, 0.85f, 1.35f}, {0.03f, 0.035f, 0.04f, 1.0f});
            return m;
        }
        boxAt(m, glm::vec3(0.0f), {0.01f, 0.85f, 1.35f}, {0.2f, 0.75f, 1.1f, 1.0f});
        for (int i = 0; i < 5; ++i)
            boxAt(m, {-0.006f, 0.28f - float(i) * 0.12f, -0.1f + 0.05f * float(i % 2)},
                  {0.004f, 0.05f, 0.9f - 0.12f * float(i)}, {0.9f, 2.0f, 2.4f, 1.0f});
        boxAt(m, {-0.006f, -0.33f, 0.0f}, {0.004f, 0.08f, 1.3f}, {2.2f, 0.5f, 0.4f, 1.0f}); // News ticker
        return m;
    }

    mge::SfxParams noiseSfx(float frequency, float sustain, float decay, float lowpass, float gain) {
        mge::SfxParams p;
        p.wave = mge::Waveform::Noise;
        p.baseFrequency = frequency;
        p.sustain = sustain;
        p.decay = decay;
        p.lowPassCutoff = lowpass;
        p.gain = gain;
        return p;
    }

    class NoirRoomApp : public mge::Application {
    public:
        NoirRoomApp() : mge::Application(makeConfig()) {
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
            m_demo = std::getenv("NOIR_ROOM_DEMO") != nullptr;
            m_room.setAutosavePath(mge::userDataPath("miniGameEngine", "noir_room") / "checkpoint.sav");

            mge::GpuDevice& device = m_gpu->device();
            const SDL_GPUTextureFormat format = m_gpu->swapchainFormat();
            m_post = std::make_unique<mge::PostProcess>(device, format);
            m_renderer = std::make_unique<mge::MeshRenderer>(device, mge::PostProcess::kSceneFormat);
            m_particles = std::make_unique<mge::ParticleRenderer>(device, mge::PostProcess::kSceneFormat);
            m_inspectMeshes = std::make_unique<mge::MeshRenderer>(device, format);
            m_ui2d = std::make_unique<mge::Renderer2D>(device, format);
            if (!m_post->valid() || !m_renderer->valid() || !m_particles->valid() ||
                !m_inspectMeshes->valid() || !m_ui2d->valid())
                return false;
            m_inspect = std::make_unique<mge::InspectRenderer>(*m_inspectMeshes);

            mge::ShadowSettings shadows;
            shadows.enabled = true;
            shadows.resolution = 1024;
            shadows.cascadeCount = 1;
            shadows.maxDistance = 14.0f;
            shadows.casterPadding = 8.0f;
            shadows.localLights = 1;
            shadows.atlasTiles = 2;
            m_shadows = std::make_unique<mge::ShadowMap>(device, shadows);
            if (!m_shadows->valid()) m_shadows.reset();

            const noir::RoomLayout& layout = m_room.layout();
            m_roomMesh = device.uploadMesh(roomMesh(layout));
            m_detective = device.uploadMesh(detectiveMesh());
            m_lamp = device.uploadMesh(NoirRoom::lampMesh());
            m_notebook[0] = device.uploadMesh(NoirRoom::notebookMesh(0));
            m_notebook[1] = device.uploadMesh(NoirRoom::notebookMesh(1));
            m_screen[0] = device.uploadMesh(screenMesh(false));
            m_screen[1] = device.uploadMesh(screenMesh(true));

            mge::ParticleEmitterDesc rain = mge::particles::rain();
            rain.capacity = 1024;
            rain.rate = 600.0f;
            rain.boxHalfExtents = {2.6f, 0.2f, 1.6f};
            rain.lifeMin = 0.4f;
            rain.lifeMax = 0.5f;
            rain.colorOverLife = mge::ParticleGradient::constant({0.75f, 0.8f, 1.0f, 0.45f});
            m_rain = mge::ParticleEmitter(rain);

            mge::PostSettings post;
            post.bloom = true;
            post.bloomThreshold = 0.9f;
            post.bloomIntensity = 0.7f;
            post.tonemap = mge::Tonemap::Aces;
            post.exposure = 1.5f;
            post.colorGrading = true;
            post.vignette = 0.55f;
            post.antialiasing = mge::Antialiasing::Fxaa;
            post.ssao = true;
            post.ssaoRadius = 0.35f;
            m_postSettings = post;

            m_box.width = 720.0f;
            m_box.charactersPerSecond =
                m_demo ? 0.0f : 45.0f; // The demo shows whole lines (stable snapshots)
            m_box.keepLineWithOptions = true;

            if (m_audio) {
                mge::SfxParams step = mge::sfx::click(3);
                step.baseFrequency = 140.0f;
                step.gain = 0.25f;
                m_sndStep = m_audio->addSfx(step);
                m_sndUse = m_audio->addSfx(mge::sfx::click(1));
                m_sndClue = m_audio->addSfx(mge::sfx::powerUp(9));
                mge::SfxParams screw = noiseSfx(2400.0f, 0.04f, 0.08f, 5000.0f, 0.2f);
                screw.wave = mge::Waveform::NoiseLoop;
                m_sndScrew = m_audio->addSfx(screw);
                m_sndStatic = m_audio->addSfx(noiseSfx(3000.0f, 0.5f, 0.6f, 0.0f, 0.45f));
                m_sndPage = m_audio->addSfx(noiseSfx(1800.0f, 0.03f, 0.15f, 6000.0f, 0.3f));
                m_sndScreenOn = m_audio->addSfx(mge::sfx::powerUp(4));
                m_sndScreenOff = m_audio->addSfx(mge::sfx::mutate(mge::sfx::jump(2), 0.3f, 5));
                m_sndThunder = m_audio->addSfx(noiseSfx(80.0f, 0.6f, 2.2f, 600.0f, 0.8f));
                const mge::SampleId rainLoop = m_audio->addSfx(noiseSfx(1000.0f, 2.0f, 0.0f, 2500.0f, 0.5f));
                mge::SampleVoiceDesc loop;
                loop.gain = 0.25f;
                loop.loop = true;
                m_audio->mixer().playSampleVoice(rainLoop, loop);
            }
            return true;
        }

        void onFixedUpdate(float dt) override {
            noir::NoirInput input = m_demo ? demoInput(dt) : m_pending;
            if (!m_demo) {
                const mge::narrative::ShotState& shot = m_room.director().state();
                glm::vec3 forward = shot.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
                glm::vec3 right = shot.rotation * glm::vec3(1.0f, 0.0f, 0.0f);
                forward.y = right.y = 0.0f;
                forward = glm::length(forward) > 1e-4f ? glm::normalize(forward) : glm::vec3(0, 0, -1);
                right = glm::length(right) > 1e-4f ? glm::normalize(right) : glm::vec3(1, 0, 0);
                const glm::vec2 stick(m_platform->axis("MoveX"), m_platform->axis("MoveZ"));
                const glm::vec3 move = right * stick.x - forward * stick.y;
                input.move = {move.x, move.z};
                if (m_room.mode() == Mode::Inspect)
                    input.rotate +=
                        glm::vec2(stick.x, stick.y) * 240.0f * dt +
                        glm::vec2(m_platform->axis("LookX"), m_platform->axis("LookY")) * 240.0f * dt;
            }
            m_pending = {};
            m_room.update(dt, input);
            for (Cue cue : m_room.takeCues()) playCue(cue);
            m_rain.update(dt, {m_room.layout().window.x, 3.6f, -4.2f});
            m_box.update(dt);
        }

        void onUpdate(float) override {
            if (m_demo) return;
            const mge::InputState& in = m_platform->input();
            const Mode mode = m_room.mode();
            if (mode == Mode::Explore) {
                if (m_platform->wasActionPressed("Use")) m_pending.interact = true;
                if (m_platform->wasActionPressed("Back")) requestStop();
            } else if (mode == Mode::Inspect) {
                if (m_platform->wasActionPressed("Back")) m_pending.back = true;
                if (m_platform->wasActionPressed("Page")) m_pending.nextPage = true;
                const bool down = in.isDown(mge::MouseButton::Left);
                if (down) {
                    const mge::Vec2f d = in.mouseDelta();
                    m_pending.rotate += glm::vec2(d.x, d.y);
                    m_dragged += std::abs(d.x) + std::abs(d.y);
                }
                if (in.wasReleased(mge::MouseButton::Left)) {
                    if (m_dragged < 4.0f) pickAt(glm::vec2(in.mousePosition().x, in.mousePosition().y));
                    m_dragged = 0.0f;
                }
            } else if (mode == Mode::Solved && !m_room.dialogue().running()) {
                if (m_platform->wasActionPressed("Back")) requestStop();
            }
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            m_frameSize = {float(frame->width), float(frame->height)};
            const mge::narrative::ShotState& shot = m_room.director().state();

            // Grade from the director; the inspection darkens and blurs the room behind the prop (DoF)
            mge::PostSettings settings = m_postSettings;
            const mge::narrative::ShotGrade& g = shot.grade;
            settings.grade = {g.contrast, g.saturation, g.temperature, g.tint, g.lift, g.gamma, g.gain};
            const bool inspecting = m_room.mode() == Mode::Inspect;
            if (inspecting) {
                settings.exposure *= 0.45f;
                settings.dof = true;
                settings.focalDistance = 0.3f;
                settings.focalRegion = 0.1f;
                settings.focalFalloff = 0.5f;
                settings.maxBlurRadius = 10.0f;
            }
            settings.exposure *= 1.0f + 0.8f * m_room.lightning();
            m_post->setSettings(settings);

            SDL_GPUTexture* scene = m_post->beginScene(frame->width, frame->height);
            if (!scene) return;
            const std::uint32_t width = m_post->sceneWidth(), height = m_post->sceneHeight();
            const float aspect = float(width) / float(height > 0 ? height : 1);
            const glm::mat4 view =
                glm::inverse(glm::translate(glm::mat4(1.0f), shot.position) * glm::mat4_cast(shot.rotation));
            const glm::mat4 proj = glm::perspectiveRH_ZO(shot.fovY, aspect, 0.05f, 40.0f);
            m_viewProjection = proj * view;
            renderScene(*frame->cmd, scene, width, height, view, proj, aspect, shot);
            m_post->setDepth(m_renderer->depthTexture(), proj);
            m_post->apply(*frame->cmd, frame->swapchain, float(m_room.time()));

            if (inspecting) renderInspect(*frame->cmd, frame->swapchain, frame->width, frame->height);
            renderUi(*frame->cmd, frame->swapchain, frame->width, frame->height, shot);
        }

        void onShutdown() override {
            m_roomMesh = {};
            m_detective = {};
            m_lamp = {};
            m_notebook[0] = {};
            m_notebook[1] = {};
            m_screen[0] = {};
            m_screen[1] = {};
            m_shadows.reset();
            m_inspect.reset();
            m_inspectMeshes.reset();
            m_particles.reset();
            m_ui2d.reset();
            m_renderer.reset();
            m_post.reset();
        }

    private:
        using NoirRoom = noir::NoirRoom;

        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Noir Room";
            config.width = 1280;
            config.height = 720;
            if (const char* size = std::getenv("NOIR_ROOM_SIZE")) {
                int w = 0, h = 0;
                if (std::sscanf(size, "%dx%d", &w, &h) == 2 && w >= 320 && h >= 200) {
                    config.width = w;
                    config.height = h;
                }
            }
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
            actions.bind("Use", mge::Key::E);
            actions.bind("Use", mge::GamepadButton::South);
            actions.bind("Page", mge::Key::Tab);
            actions.bind("Page", mge::GamepadButton::North);
            actions.bind("Back", mge::Key::Escape);
            actions.bind("Back", mge::MouseButton::Right);
            actions.bind("Back", mge::GamepadButton::East);
        }

        void playCue(Cue cue) {
            if (!m_audio) return;
            switch (cue) {
            case Cue::Footstep: m_audio->play(m_sndStep, 0.6f); break;
            case Cue::Interact: m_audio->play(m_sndUse, 0.5f); break;
            case Cue::Clue: m_audio->play(m_sndClue, 0.6f); break;
            case Cue::Screw: m_audio->play(m_sndScrew, 0.5f); break;
            case Cue::Static: m_audio->play(m_sndStatic, 0.8f); break;
            case Cue::Page: m_audio->play(m_sndPage, 0.7f); break;
            case Cue::ScreenOn: m_audio->play(m_sndScreenOn, 0.5f); break;
            case Cue::ScreenOff: m_audio->play(m_sndScreenOff, 0.5f); break;
            case Cue::Thunder: m_audio->play(m_sndThunder, 0.9f, -0.3f); break;
            }
        }

        std::vector<mge::LocalLight> lights() const {
            const noir::RoomLayout& l = m_room.layout();
            std::vector<mge::LocalLight> list;
            const glm::vec3 bulb = l.lamp + glm::vec3(0.0f, 0.29f, 0.0f);
            // Tungsten: a shadowed cone onto the desk and a dim fill for the rest of the room
            mge::LocalLight lamp = mge::LocalLight::spot(bulb, {0.0f, -1.0f, 0.0f}, {1.0f, 0.66f, 0.34f},
                                                         5.5f, 5.0f, 50.0f, 80.0f);
            lamp.castsShadow = true;
            list.push_back(lamp);
            list.push_back(
                mge::LocalLight::point(bulb + glm::vec3(0.0f, 0.3f, 0.0f), {1.0f, 0.62f, 0.3f}, 1.2f, 7.0f));
            // A cool bounce from the ceiling, so the detective reads away from the desk
            list.push_back(mge::LocalLight::point({-0.3f, 2.8f, 0.9f}, {0.5f, 0.56f, 0.8f}, 1.1f, 6.0f));
            // Neon from the street, brighter in a lightning flash
            list.push_back(mge::LocalLight::point({l.window.x, 1.9f, -3.1f}, {0.6f, 0.35f, 1.0f},
                                                  2.6f + 8.0f * m_room.lightning(), 6.5f));
            if (m_room.screenOn()) {
                const float flicker =
                    0.9f + 0.1f * std::sin(m_room.time() * 23.0f) * std::sin(m_room.time() * 7.0f);
                list.push_back(mge::LocalLight::point(l.screen - glm::vec3(0.4f, 0.0f, 0.0f),
                                                      {0.35f, 0.75f, 1.0f}, 1.6f * flicker, 4.5f));
            }
            return list;
        }

        // lampCasts = false for the lamp's own shadow tile (its bulb would block the light it holds)
        void drawCasters(const std::function<void(const mge::GpuMesh&, const glm::mat4&)>& draw,
                         bool lampCasts = true) const {
            const noir::RoomLayout& l = m_room.layout();
            draw(m_roomMesh, glm::mat4(1.0f));
            if (lampCasts) draw(m_lamp, glm::translate(glm::mat4(1.0f), l.lamp));
            draw(m_notebook[0], notebookModel());
            const glm::vec3 p = m_room.playerPosition();
            draw(m_detective,
                 glm::rotate(glm::translate(glm::mat4(1.0f), p), -m_room.playerYaw(), glm::vec3(0, 1, 0)));
        }

        glm::mat4 notebookModel() const {
            return glm::rotate(
                glm::translate(glm::mat4(1.0f), m_room.layout().notebook + glm::vec3(0.0f, 0.015f, 0.0f)),
                -glm::half_pi<float>(), glm::vec3(1, 0, 0));
        }

        void renderScene(mge::CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                         std::uint32_t height, const glm::mat4& view, const glm::mat4& proj, float aspect,
                         const mge::narrative::ShotState& shot) {
            mge::Lighting light;
            light.sunDirection =
                glm::normalize(glm::vec3(0.35f, -0.55f, 0.75f)); // Moonlight through the window
            light.sunColor = glm::vec3(0.45f, 0.52f, 0.85f) * (1.0f + 3.0f * m_room.lightning());
            light.skyAmbient = glm::vec3(0.2f, 0.22f, 0.3f);
            light.groundAmbient = glm::vec3(0.08f, 0.065f, 0.05f);
            light.fog = true;
            light.fogColor = glm::vec3(0.02f, 0.025f, 0.05f);
            light.fogStart = 6.0f;
            light.fogEnd = 16.0f;
            m_renderer->setLighting(light);
            const std::vector<mge::LocalLight> local = lights();
            if (m_shadows) {
                const mge::ShadowCascades cascades = mge::computeShadowCascades(
                    view, shot.fovY, aspect, 0.05f, light.sunDirection, m_shadows->settings());
                m_shadows->render(
                    cmd, cascades,
                    [&](mge::ShadowPass& pass) {
                        drawCasters(
                            [&](const mge::GpuMesh& mesh, const glm::mat4& model) { pass.draw(mesh, model); },
                            !pass.spot());
                    },
                    local, shot.position);
                m_renderer->setShadows(m_shadows.get());
            }
            m_renderer->setLocalLights(local);
            if (!m_renderer->begin(cmd, target, width, height, glm::vec4(light.fogColor, 1.0f))) return;
            m_renderer->setCamera(proj * view, shot.position);
            drawCasters(
                [&](const mge::GpuMesh& mesh, const glm::mat4& model) { m_renderer->draw(mesh, model); });
            const noir::RoomLayout& l = m_room.layout();
            m_renderer->draw(m_screen[m_room.screenOn() ? 1 : 0], glm::translate(glm::mat4(1.0f), l.screen));
            const glm::mat4 inv = glm::inverse(view);
            m_particles->add(m_rain, shot.position, glm::vec3(inv[0]), glm::vec3(inv[1]));
            m_particles->flush(*m_renderer);
            m_renderer->end();
        }

        void renderInspect(mge::CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                           std::uint32_t height) {
            if (!m_inspect->begin(cmd, target, width, height, kInspectFov)) return;
            const mge::GpuMesh& mesh = m_room.inspectedProp() == Prop::Lamp
                                           ? m_lamp
                                           : m_notebook[m_room.inspect().page() > 0 ? 1 : 0];
            m_inspect->draw(mesh, m_room.inspect().modelMatrix());
            m_inspect->end();
        }

        void pickAt(const glm::vec2& pixel) {
            if (m_frameSize.x <= 0.0f || m_frameSize.y <= 0.0f) return;
            const glm::vec2 ndc(pixel.x / m_frameSize.x * 2.0f - 1.0f, 1.0f - pixel.y / m_frameSize.y * 2.0f);
            m_room.pick(
                mge::narrative::PropInspect::viewRay(ndc, kInspectFov, m_frameSize.x / m_frameSize.y));
        }

        void renderUi(mge::CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                      std::uint32_t height, const mge::narrative::ShotState& shot) {
            const glm::vec2 screen{float(width), float(height)};
            const Mode mode = m_room.mode();
            const bool dialogue = m_room.dialogue().running();
            m_ui.begin(screen,
                       dialogue && !m_demo ? mge::ui::uiInputFrom(m_platform->input()) : mge::ui::UiInput{});

            // Clue journal (top left)
            m_ui.beginPanel("journal", mge::ui::Rect{{16, 16}, {250, 0}});
            mge::ui::TextOptions muted;
            muted.muted = true;
            m_ui.label("CASE NOTES", muted);
            if (m_room.journal().discovered().empty()) m_ui.label("(nothing yet)", muted);
            for (const std::string& id : m_room.journal().discovered())
                if (const mge::narrative::ClueDesc* c = m_room.journal().clue(id))
                    m_ui.label("- " + c->title);
            for (const std::string& id : m_room.journal().deductions())
                if (const mge::narrative::DeductionDesc* d = m_room.journal().deduction(id))
                    m_ui.richLabel("{#ffcc55}> " + d->title + "{/}");
            m_ui.endPanel();

            if (mode == Mode::Explore) {
                if (auto id = m_room.focusedHotspot()) {
                    if (auto p = mge::narrative::projectToScreen(m_room.focusedAnchor(), m_viewProjection,
                                                                 screen, -8.0f)) {
                        const std::string text = "[E] " + m_room.focusedPrompt();
                        m_ui.beginPanel("prompt", mge::ui::Rect{{p->x - 130.0f, p->y - 40.0f}, {260, 0}});
                        mge::ui::TextOptions center;
                        center.align = mge::ui::Align::Center;
                        m_ui.label(text, center);
                        m_ui.endPanel();
                    }
                }
            } else if (mode == Mode::Inspect) {
                m_ui.beginPanel("inspect", mge::ui::Anchor::Bottom, {640, 0});
                mge::ui::TextOptions center;
                center.align = mge::ui::Align::Center;
                center.wrap = true;
                std::string hint = "Drag: turn   Click: examine   Esc: put down";
                if (m_room.inspectedProp() == Prop::Notebook)
                    hint += "   Tab: page " + std::to_string(m_room.inspect().page() + 1) + "/2";
                m_ui.label(hint, center);
                if (m_room.inspectedProp() == Prop::Lamp && !m_room.bugDead())
                    m_ui.progressBar(m_room.bugSuspicion(), m_room.screenOn() ? "NOISE (masked)" : "NOISE",
                                     {0.8f, 0.3f, 0.2f, 1.0f});
                m_ui.endPanel();
            }
            if (dialogue) {
                if (m_room.timedChoice()) {
                    m_ui.beginPanel("countdown", mge::ui::Anchor::Bottom, {720, 0}, mge::ui::Axis::Column,
                                    {0.0f, -190.0f});
                    m_ui.progressBar(m_room.choiceTimeRemaining() / m_room.settings().choiceTimeout, "",
                                     {0.85f, 0.75f, 0.5f, 1.0f});
                    m_ui.endPanel();
                }
                m_box.draw(m_ui, m_room.dialogue());
            } else if (mode == Mode::Solved) {
                m_ui.beginPanel("end", mge::ui::Anchor::Center, {420, 0});
                mge::ui::TextOptions center;
                center.align = mge::ui::Align::Center;
                m_ui.label("CASE CLOSED", center);
                m_ui.label("Ending: " + m_room.ending(), center);
                m_ui.label("Esc to leave", muted);
                m_ui.endPanel();
            }
            m_ui.end();

            m_ui2d->begin(width, height, 1);
            const float bars = mge::narrative::letterboxBars(shot.letterbox, screen.x / screen.y);
            if (bars > 0.0f) {
                m_ui2d->rect({0.0f, 0.0f}, {screen.x, screen.y * bars}, {0.0f, 0.0f, 0.0f, 1.0f});
                m_ui2d->rect({0.0f, screen.y * (1.0f - bars)}, {screen.x, screen.y * bars},
                             {0.0f, 0.0f, 0.0f, 1.0f});
            }
            mge::drawUi(*m_ui2d, m_ui.drawList());
            m_ui2d->flush(cmd, target);
        }

        // --- NOIR_ROOM_DEMO: plays the masked walkthrough by itself (the same route as the tests)
        noir::NoirInput demoInput(float dt) {
            noir::NoirInput input;
            m_demoTimer += dt;
            mge::DialogueRunner& runner = m_room.dialogue();
            if (runner.running()) {
                if (runner.step() == mge::DialogueRunner::Step::Line && m_demoTimer > 0.8f) {
                    m_room.advanceLine();
                    m_demoTimer = 0.0f;
                } else if (runner.step() == mge::DialogueRunner::Step::Options && m_demoTimer > 1.0f) {
                    m_room.choose(runner.currentNode() == "Deduction" ? 1 : 0);
                    m_demoTimer = 0.0f;
                }
                return input;
            }
            struct Stop {
                glm::vec2 at, look;
            };
            static const Stop kStops[] = {{{2.2f, 0.6f}, {2.94f, 0.6f}},
                                          {{1.45f, -0.95f}, {1.45f, -1.85f}},
                                          {{0.55f, -0.95f}, {0.55f, -1.55f}}};
            if (m_room.mode() == Mode::Inspect) {
                if (m_room.inspectedProp() == Prop::Lamp) {
                    if (m_room.inspect().pitchDegrees() > -74.0f)
                        input.rotate = {40.0f, -120.0f * dt * 2.0f};
                    else if (m_demoTimer > 1.2f)
                        pickLocal({0.0f, 0.0f, 0.0f});
                } else {
                    if (m_room.inspect().page() == 0 && m_demoTimer > 0.6f)
                        input.nextPage = true;
                    else if (m_room.inspect().page() == 1 && m_demoTimer > 1.2f)
                        pickLocal({0.11f, -0.06f, 0.007f});
                }
                return input;
            }
            if (m_room.mode() != Mode::Explore || m_demoStop >= 3) return input;
            m_demoTimer = 0.0f;
            const Stop& stop = kStops[m_demoStop];
            const glm::vec2 here(m_room.playerPosition().x, m_room.playerPosition().z);
            const glm::vec2 to = stop.at - here;
            if (glm::length(to) > 0.03f) {
                input.move = glm::length(to) > 0.1f ? glm::normalize(to) : to * 10.0f;
            } else if (m_room.focusedHotspot()) {
                input.interact = true;
                ++m_demoStop;
            } else {
                input.move = glm::normalize(stop.look - here) * 0.06f;
            }
            return input;
        }

        void pickLocal(const glm::vec3& local) {
            const glm::vec3 p = glm::vec3(m_room.inspect().modelMatrix() * glm::vec4(local, 1.0f));
            m_room.pick(mge::Ray(glm::vec3(0.0f), glm::normalize(p)));
            m_demoTimer = 0.0f;
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        NoirRoom m_room;
        noir::NoirInput m_pending;
        bool m_demo = false;
        float m_demoTimer = 0.0f;
        int m_demoStop = 0;
        float m_dragged = 0.0f;
        glm::vec2 m_frameSize{0.0f};
        glm::mat4 m_viewProjection{1.0f};

        std::unique_ptr<mge::PostProcess> m_post;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::ParticleRenderer> m_particles;
        std::unique_ptr<mge::MeshRenderer> m_inspectMeshes;
        std::unique_ptr<mge::InspectRenderer> m_inspect;
        std::unique_ptr<mge::Renderer2D> m_ui2d;
        std::unique_ptr<mge::ShadowMap> m_shadows;
        mge::PostSettings m_postSettings;
        mge::GpuMesh m_roomMesh, m_detective, m_lamp, m_notebook[2], m_screen[2];
        mge::ParticleEmitter m_rain;
        mge::ui::Context m_ui;
        mge::ui::DialogueBox m_box;

        mge::SampleId m_sndStep = 0, m_sndUse = 0, m_sndClue = 0, m_sndScrew = 0, m_sndStatic = 0,
                      m_sndPage = 0, m_sndScreenOn = 0, m_sndScreenOff = 0, m_sndThunder = 0;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new NoirRoomApp();
}
