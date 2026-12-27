#include <examples/last_train/Story.h>

#include <mge/core/Json.h>
#include <mge/core/Log.h>
#include <mge/core/anim/Attention.h>
#include <mge/core/anim/BodyGesture.h>
#include <mge/core/anim/Face.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Transform.h>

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
            registry.add<mge::BodyGestures>(person).library =
                mge::GestureLibrary::basic("head", "shoulder_l", "shoulder_r");
            registry.add<mge::Attention>(person); // LastTrainApp says with which joints
            registry.add<mge::LipSync>(person).shapes = own.rig.visemes;
        }
        m_stage.bind("Ana", m_ana);
        m_stage.bind("Ben", m_ben);
        m_player.bind("Ana", m_ana);
        m_player.bind("Ben", m_ben);
        m_player.bind("Train", m_train);
        m_player.setCamera(m_camera);
        m_player.setDialogue(&m_runner);
        m_valid = load(folder);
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
        m_runner = mge::DialogueRunner(m_program);
        m_registry.get<mge::Transform>(m_train).position = {80.0f, 0.0f, 0.0f};
        m_player.play();
    }

    void Story::update(float dt) {
        handleCommands();
        m_player.update(m_registry, dt);
        handleEvents();
        m_stage.update(m_registry, m_runner);
        mge::updateAttention(m_registry, dt);
        mge::updateFaces(m_registry, dt);
        mge::updateBodyGestures(m_registry, dt);
        mge::updateLipSync(m_registry, dt);
    }

    void Story::skip() {
        m_player.skip(m_registry);
        m_sounds.clear();
        handleEvents();
    }

    void Story::handleCommands() {
        while (m_runner.running() && m_runner.step() == mge::DialogueRunner::Step::Command) {
            if (!m_player.handleCommand(m_runner.command()) &&
                !m_stage.handleCommand(m_registry, m_runner.command()))
                MGE_LOG_WARN("LastTrain", "Unknown command: ", m_runner.command().name);
            m_runner.advance();
        }
    }

    void Story::handleEvents() {
        using Type = mge::narrative::CutsceneEvent::Type;
        for (const mge::narrative::CutsceneEvent& event : m_player.takeEvents()) {
            if (event.type == Type::Sound) m_sounds.push_back(event.id);
            if (event.type == Type::Event && event.id == "ending" && !event.args.empty())
                m_ending = event.args[0];
        }
    }

    std::vector<std::string> Story::takeSounds() {
        return std::exchange(m_sounds, {});
    }

} // namespace last_train
