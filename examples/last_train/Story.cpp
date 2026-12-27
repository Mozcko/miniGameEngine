#include <examples/last_train/Story.h>

#include <mge/core/Json.h>
#include <mge/core/Log.h>
#include <mge/core/anim/Attention.h>
#include <mge/core/anim/BodyGesture.h>
#include <mge/core/anim/Face.h>
#include <mge/core/anim/SpringBones.h>
#include <mge/core/anim/Staging.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Transform.h>
#include <mge/gltf/GltfAnimation.h>
#include <examples/last_train/People.h>

#include <SceneData.h>

#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <utility>

namespace last_train {

    namespace {
        std::string read(const std::filesystem::path& folder, const char* name, const char* embedded) {
            if (folder.empty()) return embedded;
            std::ifstream file(folder / name, std::ios::binary);
            if (!file) MGE_LOG_WARN("LastTrain", "Can't read ", (folder / name).string());
            return {std::istreambuf_iterator<char>(file), {}};
        }
        mge::Entity actor(mge::Registry& registry, const glm::vec3& at) {
            const mge::Entity entity = registry.create();
            registry.add<mge::Transform>(entity).position = at;
            return entity;
        }
        // With the shapes that the faces of People.cpp have
        mge::FaceRig face() {
            using V = mge::Viseme;
            mge::FaceRig rig;
            mge::VisemeSet& set = rig.visemes;
            set.set("jawOpen", {{V::Aa, 0.75f},
                                {V::E, 0.45f},
                                {V::Oh, 0.55f},
                                {V::Ih, 0.25f},
                                {V::Ou, 0.25f},
                                {V::Rr, 0.25f},
                                {V::Th, 0.25f},
                                {V::Dd, 0.2f},
                                {V::Kk, 0.25f},
                                {V::Nn, 0.2f},
                                {V::Ch, 0.15f},
                                {V::Ss, 0.1f}});
            set.set("wide", {{V::E, 0.5f}, {V::Ih, 0.7f}, {V::Ss, 0.5f}, {V::Dd, 0.2f}, {V::Nn, 0.2f}});
            set.set("round", {{V::Ou, 0.9f}, {V::Oh, 0.6f}, {V::Ch, 0.5f}, {V::Rr, 0.35f}});
            rig.emotions["happy"] = {{{"smile", 0.9f}, {"squint", 0.3f}, {"browUp", 0.15f}}, {}};
            rig.emotions["sad"] = {{{"browSad", 1.0f}, {"frown", 0.6f}, {"squint", 0.15f}},
                                   {{"head", {7.0f, 0.0f, 0.0f}}}};
            rig.emotions["angry"] = {{{"browDown", 1.0f}, {"squint", 0.45f}, {"frown", 0.5f}},
                                     {{"head", {4.0f, 0.0f, 0.0f}}}};
            rig.emotions["surprised"] = {{{"browUp", 1.0f}, {"jawOpen", 0.15f}},
                                         {{"head", {-4.0f, 0.0f, 0.0f}}}};
            rig.blink = {"blink"};
            rig.eyes = {"eye_l", "eye_r"};
            return rig;
        }
        // With a hand: forwards, and back. `tilt`: out from the body
        mge::BodyGesture reach(const char* arm, float tilt, float from) {
            mge::BodyGesture gesture;
            const glm::vec3 out(-38.0f, 0.0f, tilt);
            gesture.turns.push_back(
                {arm, {{0.0f, glm::vec3(0.0f)}, {0.5f, out}, {from, out}, {from + 0.6f, glm::vec3(0.0f)}}});
            return gesture;
        }
        // Both have the same skeleton and clips
        std::shared_ptr<const mge::StageMoves> moves() {
            auto out = std::make_shared<mge::StageMoves>();
            out->idle = "idle";
            out->gaits["walk"] = {"walk", 1.5f};
            mge::StagePose sit;
            sit.loop = "sit";
            sit.exit = "stand_up"; // And backwards to sit down
            sit.approach = 0.4f;
            out->poses["sit"] = sit;
            const mge::GltfModel model = person({});
            if (const auto skeleton = mge::buildSkeleton(model, 0))
                out->useClips(mge::buildAnimationClips(model, 0), *skeleton);
            return out;
        }
    } // namespace

    Story::Story(mge::Registry& registry, const std::filesystem::path& folder)
        : m_registry(registry), m_runner(m_program), m_ana(actor(registry, {0.35f, 0.0f, -2.12f})),
          m_ben(actor(registry, {-12.0f, 0.0f, -1.35f})), m_train(actor(registry, {80.0f, 0.0f, 0.0f})),
          m_camera(actor(registry, {0.0f, 1.6f, 2.0f})) {
        registry.add<mge::Camera>(m_camera);
        for (const mge::Entity person : {m_ana, m_ben}) {
            mge::Face& own = registry.add<mge::Face>(person);
            own.rig = face();
            own.seed = person == m_ana ? 1 : 2;
            mge::GestureLibrary& gestures = registry.add<mge::BodyGestures>(person).library;
            gestures = mge::GestureLibrary::basic("head", "shoulder_l", "shoulder_r");
            gestures.gestures["give"] = reach("arm_r", 0.0f, 0.7f);
            gestures.gestures["take"] = reach("arm_l", 0.0f, 0.6f);
            registry.add<mge::Attention>(person); // LastTrainApp says with which joints
            registry.add<mge::LipSync>(person).shapes = own.rig.visemes;
        }
        // Her ponytail (#550), over her neck and her back
        mge::SpringBones& hair = registry.add<mge::SpringBones>(m_ana);
        mge::SpringChain ponytail;
        ponytail.joint = "hair1";
        ponytail.radius = 0.03f;
        hair.chains.push_back(ponytail);
        hair.colliders.push_back({"neck", {0.0f, 0.0f, 0.0f}, {0.0f, 0.08f, 0.005f}, 0.06f});
        hair.colliders.push_back({"chest", {0.0f, -0.05f, 0.0f}, {0.0f, 0.16f, -0.01f}, 0.1f});
        setTheStage();
        m_stage.bind("Ana", m_ana);
        m_stage.bind("Ben", m_ben);
        m_player.bind("Ana", m_ana);
        m_player.bind("Ben", m_ben);
        m_player.bind("Train", m_train);
        m_player.setCamera(m_camera);
        m_player.setDialogue(&m_runner);
        m_player.setQuickTime(&m_quick);
        m_player.dialogueCamera.player = "Ben";  // The answers are his
        m_player.dialogueCamera.opening = false; // Both have just been in a shot
        m_valid = load(folder);
    }

    // Where they go (#546). The bench looks to the rails
    void Story::setTheStage() {
        auto stage = std::make_shared<mge::StageSet>();
        stage->marks["bench"] = {{0.35f, 0.0f, -2.12f}, mge::facing(0.0f), "sit"};
        stage->marks["by_the_bench"] = {{-0.85f, 0.0f, -1.35f}, mge::facing(90.0f), {}};
        stage->marks["far_end"] = {{-12.2f, 0.0f, -1.35f}, mge::facing(90.0f), {}};
        stage->marks["suitcase"] = {{0.42f, 0.0f, -1.35f}, mge::facing(130.0f), {}};
        stage->marks["halfway"] = {{-0.35f, 0.0f, -0.75f}, mge::facing(25.0f), {}};
        stage->marks["at_the_train"] = {{0.2f, 0.0f, 0.68f}, mge::facing(12.0f), {}};
        stage->marks["goodbye"] = {{-0.85f, 0.0f, -1.35f}, mge::facing(25.0f), {}};
        stage->marks["train_door"] = {{0.35f, 0.0f, 1.45f}, mge::facing(-160.0f), {}};
        const std::shared_ptr<const mge::StageMoves> known = moves();
        for (const mge::Entity person : {m_ana, m_ben}) m_registry.add<mge::Staging>(person).moves = known;
        m_player.setStage(stage);
        m_stage.place = stage;
    }

    bool Story::load(const std::filesystem::path& folder) {
        std::string error;
        mge::DialogueProgram program;
        if (!program.parse(read(folder, "last_train.yarn", kScript), &error)) {
            MGE_LOG_ERROR("LastTrain", "last_train.yarn: ", error);
            return false;
        }
        const mge::json::ParseResult json =
            mge::json::parse(read(folder, "last_train.cutscene.json", kCutscene));
        std::vector<std::string> errors;
        std::optional<mge::narrative::Cutscene> cutscene;
        if (json)
            cutscene = mge::narrative::parseCutscene(*json.value, &errors);
        else
            errors.push_back(json.error);
        for (const std::string& line : errors) MGE_LOG_ERROR("LastTrain", "last_train.cutscene.json: ", line);
        if (!cutscene) return false;
        const mge::json::ParseResult about =
            mge::json::parse(read(folder, "last_train.chapter.json", kChapter));
        const std::optional<mge::narrative::ChapterManifest> chapter =
            mge::narrative::parseChapterManifest(about.value.value_or(nullptr));
        const mge::json::ParseResult others = mge::json::parse(read(folder, "last_train.stats.json", kStats));
        const std::optional<mge::narrative::ChoiceStats> stats =
            mge::narrative::ChoiceStats::parse(others.value.value_or(nullptr));
        if (!chapter || !stats) {
            MGE_LOG_ERROR("LastTrain", "last_train.chapter.json or last_train.stats.json: see mge validate");
            return false;
        }
        m_chapter = *chapter;
        m_stats = *stats;
        m_program = std::move(program);
        m_player.stop(m_registry);
        m_player.setCutscene(std::make_shared<const mge::narrative::Cutscene>(std::move(*cutscene)));
        return true;
    }

    bool Story::reload(const std::filesystem::path& folder) {
        if (!load(folder)) return false;
        start();
        return true;
    }

    void Story::start() {
        m_ending.clear();
        m_quick.cancel();
        m_choices.forgetChapter(m_chapter.chapterId);
        m_choices.beginChapter(m_chapter.chapterId);
        m_runner = mge::DialogueRunner(m_program);
        m_registry.get<mge::Transform>(m_train).position = {80.0f, 0.0f, 0.0f};
        m_player.play();
    }

    void Story::update(float dt) {
        handleCommands();
        m_player.update(m_registry, dt);
        handleEvents();
        m_stage.update(m_registry, m_runner);
        mge::updateStaging(m_registry, dt);
        mge::updateAttention(m_registry, dt);
        mge::updateFaces(m_registry, dt);
        mge::updateBodyGestures(m_registry, dt);
        mge::updateLipSync(m_registry, dt);
    }

    void Story::skip() {
        m_player.skip(m_registry);
        m_sounds.clear();
        m_lines.clear();
        handleEvents();
    }

    // Of the section and its time, as everything else, so that it is right after skipping, too
    mge::Entity Story::suitcaseWith() const {
        if (m_choices.option("suitcase") != "saved") return mge::kNullEntity;
        if (m_player.section() != "saved") return m_ana; // She leaves with it
        const float who = m_player.value("suitcase");
        return who > 1.5f ? m_ana : who > 0.5f ? m_ben : mge::kNullEntity;
    }

    void Story::handleCommands() {
        while (m_runner.running() && m_runner.step() == mge::DialogueRunner::Step::Command &&
               !m_stage.waiting(m_registry)) {
            if (!mge::narrative::runChoiceCommand(m_choices, m_runner) &&
                !m_player.handleCommand(m_runner.command()) &&
                !m_stage.handleCommand(m_registry, m_runner.command()))
                MGE_LOG_WARN("LastTrain", "Unknown command: ", m_runner.command().name);
            if (m_stage.waiting(m_registry)) break;
            m_runner.advance();
        }
    }

    void Story::handleEvents() {
        using Type = mge::narrative::CutsceneEvent::Type;
        for (const mge::narrative::CutsceneEvent& event : m_player.takeEvents()) {
            if (event.type == Type::Sound) m_sounds.push_back(event.id);
            if (event.type == Type::Line && !event.skipped) m_lines.push_back(event);
            if (event.type == Type::QteOver) { // She remembers who ran, and nothing of who didn't
                m_choices.record(event.id, event.won ? "saved" : "forgotten");
                if (event.won) m_choices.remember("Ana");
            }
            if (event.type == Type::Event && event.id == "ending" && !event.args.empty())
                m_ending = event.args[0];
            else if (event.type == Type::Event && event.skipped && // A command of the dialogue, maybe
                     !m_choices.handleCommand({event.id, event.args}, true))
                m_stage.handleCommand(m_registry, {event.id, event.args}, true);
        }
    }

} // namespace last_train
