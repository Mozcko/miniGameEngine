#include <examples/last_train/Story.h>

#include <mge/core/Json.h>
#include <mge/core/Log.h>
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
    } // namespace

    Story::Story(mge::Registry& registry, const std::filesystem::path& folder)
        : m_registry(registry), m_runner(m_program), m_ana(actor(registry, {0.35f, 0.0f, -2.12f})),
          m_ben(actor(registry, {-12.0f, 0.0f, -1.35f})), m_train(actor(registry, {80.0f, 0.0f, 0.0f})),
          m_camera(actor(registry, {0.0f, 1.6f, 2.0f})) {
        registry.add<mge::Camera>(m_camera);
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
    }

    void Story::skip() {
        m_player.skip(m_registry);
        m_sounds.clear();
        handleEvents();
    }

    void Story::handleCommands() {
        while (m_runner.running() && m_runner.step() == mge::DialogueRunner::Step::Command) {
            if (!m_player.handleCommand(m_runner.command()))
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
