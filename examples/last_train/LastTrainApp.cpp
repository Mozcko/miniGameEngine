// The last train (#541, #551): Ana waits at a station at night, and Ben comes to talk to her. A cutscene as
// data, last_train.cutscene.json, with cameras, animations, faces and events; a dialogue in the middle of it,
// with choices that say how it ends, one of them against the clock; and a quick time event. Characters,
// station and sounds are pure code. Space, Enter, click or South: go on and choose. Arrows, the stick, and E
// or West: when it says so. Tab / North: skip to the choice or the end. P / Start: pause. R: again. Esc:
// quit. LAST_TRAIN_DATA=<folder> reads the files from there and watches them; LAST_TRAIN_DEMO=<1 or 2> plays
// by itself with that choice.
#include <examples/last_train/People.h>
#include <examples/last_train/Station.h>
#include <examples/last_train/Story.h>

#include <mge/graphics/SceneViews.h>
#include <mge/mge.h>
#include <mge/narrative/ChoiceUi.h>
#include <mge/narrative/QteUi.h>
#include <mge/narrative/ShotLook.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

namespace {

    class LastTrainApp : public mge::Application {
    public:
        LastTrainApp() : mge::Application(makeConfig()) {
            m_platform = &addModule<mge::PlatformModule>();
            m_gpu = &addModule<mge::GpuModule>();
            m_audio = &addModule<mge::AudioModule>();
        }

    protected:
        bool onInit() override {
            bindControls();
            if (const char* folder = std::getenv("LAST_TRAIN_DATA")) m_folder = folder;
            if (const char* demo = std::getenv("LAST_TRAIN_DEMO")) m_demo = std::atoi(demo);

            mge::GpuDevice& device = m_gpu->device();
            const SDL_GPUTextureFormat format = mge::PostProcess::kSceneFormat;
            m_post = std::make_unique<mge::PostProcess>(device, m_gpu->swapchainFormat());
            m_renderer = std::make_unique<mge::MeshRenderer>(device, format);
            m_sky = std::make_unique<mge::SkyRenderer>(device, format, device.depthFormat());
            m_views = std::make_unique<mge::SceneViews>(device);
            m_palette = std::make_unique<mge::JointPalette>(device);
            m_ui2d = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());
            if (!m_post->valid() || !m_renderer->valid() || !m_ui2d->valid()) return false;
            m_views->shadows.enabled = true;
            m_views->shadows.maxDistance = 30.0f;
            m_views->shadows.localLights = 3;
            m_views->shadows.atlasTiles = 2;
            m_look.tonemap = mge::Tonemap::Aces;
            m_look.exposure = 1.25f;
            m_look.bloom = true;
            m_look.bloomThreshold = 1.3f;
            m_look.bloomIntensity = 0.3f;
            m_look.colorGrading = true;
            m_look.vignette = 0.4f;
            m_look.antialiasing = mge::Antialiasing::Smaa;

            const last_train::Station station = last_train::station();
            const last_train::Train train = last_train::train();
            m_stationSolid = device.uploadMesh(station.solid);
            m_stationMetal = device.uploadMesh(station.metal);
            m_stationGlow = device.uploadMesh(station.glow);
            m_suitcase = device.uploadMesh(last_train::suitcase());
            m_trainBody = device.uploadMesh(train.body);
            m_trainGlow = device.uploadMesh(train.glow);

            last_train::PersonDesc ana;
            ana.skin = {0.78f, 0.52f, 0.4f};
            ana.hair = {0.14f, 0.05f, 0.03f};
            ana.eyes = {0.16f, 0.3f, 0.2f};
            ana.lips = {0.62f, 0.2f, 0.2f};
            ana.top = {0.4f, 0.13f, 0.11f};
            ana.collar = {0.75f, 0.68f, 0.52f};
            ana.shoulders = 0.9f;
            ana.ponytail = true;
            ana.longCoat = true;
            last_train::PersonDesc ben;
            ben.skin = {0.72f, 0.48f, 0.36f};
            ben.hair = {0.05f, 0.04f, 0.04f};
            ben.eyes = {0.16f, 0.24f, 0.36f};
            ben.top = {0.14f, 0.19f, 0.26f};
            ben.collar = {0.42f, 0.42f, 0.4f};
            ben.trousers = {0.16f, 0.13f, 0.1f};
            ben.shoulders = 1.12f;
            m_ana = mge::uploadModel(device, last_train::person(ana));
            m_ben = mge::uploadModel(device, last_train::person(ben));

            m_story = std::make_unique<last_train::Story>(world().registry(), m_folder);
            if (!m_story->valid()) return false;
            place(m_ana, m_story->ana());
            place(m_ben, m_story->ben());
            for (const mge::Entity person : {m_story->ana(), m_story->ben()}) {
                mge::Registry& registry = world().registry();
                registry.get<mge::Attention>(person) =
                    mge::Attention::forSkeleton(*mge::skeletonBelow(registry, person));
            }
            m_box.width = 760.0f;
            m_box.keepLineWithOptions = true;
            m_choiceUi.margin = {32.0f, 72.0f}; // Under the letterbox
            m_story->quick().settings.automatic = m_demo > 0;
            if (m_demo > 0) m_box.charactersPerSecond = 0.0f;
            makeSounds();
            m_story->start();
            if (const char* from = std::getenv("LAST_TRAIN_START")) startAt(from);
            return true;
        }

        void onUpdate(float dt) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Pause")) m_paused = !m_paused;
            if (m_platform->wasActionPressed("Again")) restart();
            if (m_platform->wasActionPressed("Skip")) {
                m_story->skip();
                m_subtitles.clear();
                m_audio->mixer().stopAll();
            }
            watchFiles(dt);
            if (m_paused) return;
            if (m_demo > 0) playDemo(dt);
            m_box.update(dt);
            m_story->quick().update(dt, m_platform->actions(), m_platform->input());
            m_story->update(dt);
            m_subtitles.update(dt);
            for (const mge::narrative::CutsceneEvent& line : m_story->takeLines())
                m_subtitles.say(line.speaker, line.text, {line.duration});
            m_choiceUi.update(dt, m_story->choices());
            for (const std::string& sound : m_story->takeSounds()) play(sound);
            mge::Registry& registry = world().registry();
            mge::TransformSystem::update(registry);
            mge::updateSkinnedModels(registry, dt, &jobs());
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            mge::Registry& registry = world().registry();
            const mge::narrative::ShotState& view = m_story->player().view();
            mge::narrative::applyShot(view, m_look);
            m_post->setSettings(m_look);

            const mge::SkySettings sky = night();
            mge::SceneFrame scene;
            scene.cmd = frame->cmd;
            scene.lighting = moonlight();
            scene.skyRenderer = m_sky.get();
            scene.sky = &sky;
            scene.localLights = lights();
            scene.target = m_post->beginScene(frame->width, frame->height);
            if (!scene.target) return;
            scene.width = m_post->sceneWidth();
            scene.height = m_post->sceneHeight();
            scene.post = m_post.get();
            mge::prepareSkinnedModels(registry, *m_palette);

            const glm::mat4 here(1.0f);
            const glm::mat4 train = registry.get<mge::WorldTransform>(m_story->train()).matrix;
            const glm::mat4 suitcase = suitcasePlace();
            const auto draw = [&](mge::MeshRenderer& renderer, const mge::SceneView&) {
                const mge::MeshPass opaque = mge::MeshPass::Opaque;
                mge::MeshMaterial rough = mge::MeshMaterial::pbr(0.0f, 0.8f);
                rough.detailScale = 4.0f;
                rough.detailStrength = 0.3f;
                const glm::vec3 warm(1.0f, 0.62f, 0.3f);
                renderer.draw(m_stationSolid, here, nullptr, opaque, rough);
                renderer.draw(m_suitcase, suitcase, nullptr, opaque, mge::MeshMaterial::pbr(0.0f, 0.6f));
                renderer.draw(m_stationMetal, here, nullptr, opaque, mge::MeshMaterial::pbr(0.6f, 0.5f));
                renderer.draw(m_stationGlow, here, nullptr, opaque,
                              mge::MeshMaterial::pbr(0.0f, 1.0f, warm * 2.6f));
                renderer.draw(m_trainBody, train, nullptr, opaque, mge::MeshMaterial::pbr(0.1f, 0.45f));
                renderer.draw(m_trainGlow, train, nullptr, opaque,
                              mge::MeshMaterial::pbr(0.0f, 1.0f, warm * 5.0f));
                mge::drawSkinnedModels(registry, renderer, *m_palette);
            };
            const auto castShadows = [&](mge::ShadowPass& pass, const mge::SceneView&) {
                pass.draw(m_stationSolid, here);
                pass.draw(m_trainBody, train);
                pass.draw(m_suitcase, suitcase);
                mge::drawSkinnedModels(registry, pass, *m_palette);
            };
            mge::SceneView camera;
            if (const auto matrices =
                    mge::viewCamera(registry, m_story->camera(), {scene.width, scene.height}))
                camera.camera = *matrices;
            m_views->render(*m_renderer, scene, {camera}, draw, castShadows);
            m_post->apply(*frame->cmd, frame->swapchain, float(time().elapsed()));
            drawUi(*frame, view);
        }

        void onShutdown() override {
            for (mge::GpuMesh* mesh :
                 {&m_stationSolid, &m_stationMetal, &m_stationGlow, &m_suitcase, &m_trainBody, &m_trainGlow})
                *mesh = {};
            m_ana.clear();
            m_ben.clear();
            m_palette.reset();
            m_ui2d.reset();
            m_views.reset();
            m_sky.reset();
            m_renderer.reset();
            m_post.reset();
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - The last train";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        void bindControls() {
            mge::ActionMap& actions = m_platform->actions();
            actions.bind("Quit", mge::Key::Escape);
            actions.bind("Pause", mge::Key::P);
            actions.bind("Pause", mge::GamepadButton::Start);
            actions.bind("Skip", mge::Key::Tab);
            actions.bind("Skip", mge::GamepadButton::North);
            actions.bind("Again", mge::Key::R);
            actions.bind("Use", mge::Key::E);
            actions.bind("Use", mge::GamepadButton::West);
            mge::narrative::QuickTime::bindDirections(actions);
        }

        // The model moves with the actor
        void place(const mge::GpuModel& model, mge::Entity actor) {
            mge::Registry& registry = world().registry();
            for (const mge::Entity root : mge::instantiateModel(registry, model).rootEntities)
                registry.add<mge::Parent>(root, mge::Parent{actor});
        }

        // By the bench, or in somebody's hand: the skeleton says where that is (#550)
        glm::mat4 suitcasePlace() {
            mge::Registry& registry = world().registry();
            const mge::Entity who = m_story->suitcaseWith();
            if (who == mge::kNullEntity) return glm::translate(glm::mat4(1.0f), last_train::kSuitcasePlace);
            const bool hers = who == m_story->ana();
            const auto hand = mge::jointPlace(registry, who, hers ? "hand_l" : "hand_r");
            const mge::Transform& body = registry.get<mge::Transform>(who);
            const glm::vec3 out = body.rotation * glm::vec3(hers ? 0.07f : -0.07f, 0.0f, 0.0f);
            const glm::vec3 at = (hand ? hand->position : body.position + glm::vec3(0, 0.8f, 0)) + out;
            mge::Transform place;
            place.position = at - glm::vec3(0.0f, last_train::kSuitcaseHandle + 0.07f, 0.0f);
            place.rotation = body.rotation;
            return place.localMatrix();
        }

        void restart() {
            m_audio->mixer().stopAll();
            m_choiceUi.clear();
            m_subtitles.clear();
            m_story->start();
        }

        // "leave" or "leave:7.5", a section and its seconds; or "choice:2", the second one of the dialogue
        void startAt(const std::string& where) {
            const std::size_t colon = where.find(':');
            const std::string section = where.substr(0, colon);
            const float seconds =
                colon == std::string::npos ? 0.0f : std::strtof(where.c_str() + colon + 1, nullptr);
            mge::narrative::CutscenePlayer& player = m_story->player();
            if (section == "choice") {
                for (int left = int(seconds); left > 0; --left) {
                    m_story->skip();
                    if (left == 1 || !m_story->dialogue().running()) break;
                    m_story->dialogue().choose(std::size_t(std::max(m_demo, 1) - 1));
                    m_story->dialogue().advance();
                    m_story->update(0.0f);
                }
                return;
            }
            std::vector<const char*> before = {"arrival"}; // The actors come from there
            if (section == "saved" || section == "forgotten" || section == "depart")
                before.push_back("leave");
            if (section == "depart") before.push_back("saved");
            for (const char* one : before)
                if (player.play(one)) player.seek(world().registry(), player.duration());
            if (!player.play(section)) return;
            player.seek(world().registry(), seconds);
            if (section == "arrival" || section == "talk") return;
            mge::narrative::ChoiceLog& choices = m_story->choices(); // As if those had been the answers
            choices.record("letter", "truth");
            choices.record("last_word", section == "stay" ? "stay" : "go");
            if (section == "saved" || section == "depart") choices.record("suitcase", "saved");
            if (section == "forgotten") choices.record("suitcase", "forgotten");
            choices.remember("Ana");
            m_choiceUi.update(seconds, choices);
        }

        // LAST_TRAIN_DATA: from the start again when one of the files changes
        void watchFiles(float dt) {
            m_sinceLook += dt;
            if (m_folder.empty() || m_sinceLook < 0.5f) return;
            m_sinceLook = 0.0f;
            std::filesystem::file_time_type newest = std::filesystem::file_time_type::min();
            for (const char* name : {"last_train.cutscene.json", "last_train.yarn", "last_train.chapter.json",
                                     "last_train.stats.json"}) {
                std::error_code error;
                const auto when = std::filesystem::last_write_time(m_folder / name, error);
                if (!error) newest = std::max(newest, when);
            }
            const bool changed = m_newest != std::filesystem::file_time_type::min() && newest > m_newest;
            m_newest = newest;
            if (changed) m_story->reload(m_folder);
        }

        void playDemo(float dt) {
            mge::DialogueRunner& runner = m_story->dialogue();
            m_sinceStep = runner.running() ? m_sinceStep + dt : 0.0f;
            if (m_sinceStep < 2.0f) return;
            m_sinceStep = 0.0f;
            if (runner.step() == mge::DialogueRunner::Step::Options) runner.choose(std::size_t(m_demo - 1));
            runner.advance();
        }

        static mge::Lighting moonlight() {
            mge::Lighting light;
            light.sunDirection = glm::normalize(glm::vec3(-0.35f, -0.7f, -0.6f));
            light.sunColor = glm::vec3(0.3f, 0.42f, 0.75f) * 0.9f;
            light.skyAmbient = {0.12f, 0.14f, 0.2f};
            light.groundAmbient = {0.11f, 0.09f, 0.08f};
            light.fog = true;
            light.fogColor = {0.02f, 0.03f, 0.055f};
            light.fogStart = 8.0f;
            light.fogEnd = 60.0f;
            return light;
        }
        static mge::SkySettings night() {
            mge::SkySettings sky;
            sky.sunDirection = moonlight().sunDirection;
            sky.zenithColor = {0.006f, 0.01f, 0.03f};
            sky.horizonColor = {0.03f, 0.045f, 0.085f};
            sky.groundColor = {0.01f, 0.012f, 0.02f};
            sky.sunColor = {0.3f, 0.35f, 0.45f};
            sky.starsIntensity = 0.7f;
            return sky;
        }

        std::vector<mge::LocalLight> lights() {
            std::vector<mge::LocalLight> list;
            const glm::vec3 warm(1.0f, 0.76f, 0.52f);
            std::uint32_t id = 1;
            for (const glm::vec3& at : last_train::kLamps) {
                mge::LocalLight lamp = mge::LocalLight::spot(at - glm::vec3(0, 0.05f, 0), {0.0f, -1.0f, 0.0f},
                                                             warm, 3.4f, 8.0f, 50.0f, 78.0f);
                lamp.castsShadow = true;
                lamp.id = id++;
                list.push_back(lamp);
                list.push_back(mge::LocalLight::point(at - glm::vec3(0, 0.4f, 0), warm, 0.16f, 5.0f));
            }
            // From the front, for the faces
            list.push_back(mge::LocalLight::point({-0.3f, 2.1f, 1.0f}, {0.75f, 0.8f, 1.0f}, 1.1f, 5.0f));
            const glm::vec3 train = world().registry().get<mge::Transform>(m_story->train()).position;
            list.push_back(mge::LocalLight::spot(train + glm::vec3(-4.2f, 0.7f, 2.9f),
                                                 {-1.0f, -0.03f, -0.06f}, {1.0f, 0.9f, 0.7f}, 30.0f, 34.0f,
                                                 10.0f, 30.0f));
            for (int i = 0; i < 5; ++i) // Its windows and the door
                list.push_back(mge::LocalLight::point(train + glm::vec3(float(i) * 4.2f - 1.0f, 1.8f, 1.75f),
                                                      warm, 2.2f, 4.5f));
            return list;
        }

        void drawUi(const mge::GpuFrame& frame, const mge::narrative::ShotState& view) {
            const glm::vec2 screen{float(frame.width), float(frame.height)};
            const bool talking = m_story->player().waiting() && m_story->dialogue().running();
            m_ui.begin(screen, m_demo > 0 || m_paused ? mge::ui::UiInput{}
                                                      : mge::ui::uiInputFrom(m_platform->input()));
            mge::ui::TextOptions center;
            center.align = mge::ui::Align::Center;
            if (talking) m_box.draw(m_ui, m_story->dialogue());
            m_choiceUi.draw(m_ui);
            m_subtitles.draw(m_ui, 60.0f);
            m_qteUi.draw(m_ui, m_story->quick(), m_platform->actions(), m_platform->input(), screen);
            if (m_paused) {
                m_ui.beginPanel("paused", mge::ui::Anchor::Center, {360, 0});
                m_ui.label("PAUSED", center);
                m_ui.endPanel();
            } else if (!m_story->player().playing()) {
                const char* title = m_story->ending() != "leave" ? "There will be other trains."
                                    : m_story->choices().option("suitcase") == "saved"
                                        ? "She took the last train."
                                        : "She took the last train. You have her suitcase.";
                if (m_choiceUi.drawSummary(m_ui, title, m_story->summary(), "Again")) restart();
            }
            m_ui.end();

            m_ui2d->begin(frame.width, frame.height, std::max(1, int(std::lround(frame.displayScale))));
            mge::narrative::drawLetterbox(*m_ui2d, view, screen);
            mge::drawUi(*m_ui2d, m_ui.drawList());
            m_ui2d->flush(*frame.cmd, frame.swapchain);
        }

        void makeSounds() {
            const auto noise = [&](float hz, float sustain, float decay, float lowpass, float gain) {
                mge::SfxParams p;
                p.wave = mge::Waveform::Noise;
                p.baseFrequency = hz;
                p.attack = 0.4f;
                p.sustain = sustain;
                p.decay = decay;
                p.lowPassCutoff = lowpass;
                p.gain = gain;
                return m_audio->addSfx(p);
            };
            m_night = noise(300.0f, 3.0f, 0.0f, 500.0f, 0.25f);
            m_rumble = noise(90.0f, 5.0f, 3.5f, 420.0f, 0.9f);
            m_doors = noise(1800.0f, 0.3f, 0.5f, 4000.0f, 0.4f);
            mge::SfxParams whistle;
            whistle.wave = mge::Waveform::Square;
            whistle.baseFrequency = 2350.0f;
            whistle.attack = 0.02f;
            whistle.sustain = 0.45f;
            whistle.decay = 0.15f;
            whistle.vibratoDepth = 0.6f;
            whistle.vibratoSpeed = 28.0f;
            whistle.lowPassCutoff = 5000.0f;
            whistle.gain = 0.2f;
            m_whistle = m_audio->addSfx(whistle);
        }
        void play(const std::string& sound) {
            if (sound == "night") {
                mge::SampleVoiceDesc loop;
                loop.gain = 0.3f;
                loop.loop = true;
                m_audio->mixer().playSampleVoice(m_night, loop);
            } else if (sound == "train") {
                m_audio->play(m_rumble, 0.8f, 0.3f);
            } else if (sound == "doors") {
                m_audio->play(m_doors, 0.6f);
            } else if (sound == "whistle") {
                m_audio->play(m_whistle, 0.35f, 0.4f);
            }
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        std::filesystem::path m_folder;
        std::filesystem::file_time_type m_newest = std::filesystem::file_time_type::min();
        std::unique_ptr<last_train::Story> m_story;
        std::unique_ptr<mge::PostProcess> m_post;
        std::unique_ptr<mge::MeshRenderer> m_renderer;
        std::unique_ptr<mge::SkyRenderer> m_sky;
        std::unique_ptr<mge::SceneViews> m_views;
        std::unique_ptr<mge::JointPalette> m_palette;
        std::unique_ptr<mge::Renderer2D> m_ui2d;
        mge::PostSettings m_look;
        mge::GpuMesh m_stationSolid;
        mge::GpuMesh m_stationMetal;
        mge::GpuMesh m_stationGlow;
        mge::GpuMesh m_suitcase;
        mge::GpuMesh m_trainBody;
        mge::GpuMesh m_trainGlow;
        mge::GpuModel m_ana;
        mge::GpuModel m_ben;
        mge::ui::Context m_ui;
        mge::ui::DialogueBox m_box;
        mge::ui::Subtitles m_subtitles; // Of what they say outside the dialogue
        mge::narrative::ChoiceUi m_choiceUi;
        mge::narrative::QteUi m_qteUi;
        mge::SampleId m_night = 0;
        mge::SampleId m_rumble = 0;
        mge::SampleId m_doors = 0;
        mge::SampleId m_whistle = 0;
        int m_demo = 0;
        float m_sinceStep = 0.0f;
        float m_sinceLook = 0.0f;
        bool m_paused = false;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new LastTrainApp();
}
