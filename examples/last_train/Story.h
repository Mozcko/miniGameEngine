#pragma once

#include <mge/core/dialogue/Dialogue.h>
#include <mge/core/ecs/Registry.h>
#include <mge/narrative/CutscenePlayer.h>
#include <mge/narrative/DialogueStage.h>

#include <filesystem>
#include <string>
#include <vector>

// What happens at the station, without a window: the cutscene, its dialogue and the actors
namespace last_train {

    class Story {
    public:
        // folder: from where to read the cutscene and the script, instead of the embedded ones
        explicit Story(mge::Registry& registry, const std::filesystem::path& folder = {});
        bool valid() const { return m_valid; }
        bool
        reload(const std::filesystem::path& folder); // And starts; false: errors in the log, nothing changes

        void start();
        void update(float dt); // Before updateSkinnedModels
        void skip();           // To the choice, or to the end

        mge::Entity ana() const { return m_ana; }
        mge::Entity ben() const { return m_ben; }
        mge::Entity train() const { return m_train; }
        mge::Entity camera() const { return m_camera; }
        mge::narrative::CutscenePlayer& player() { return m_player; }
        const mge::narrative::CutscenePlayer& player() const { return m_player; }
        mge::DialogueRunner& dialogue() { return m_runner; }
        const std::string& ending() const { return m_ending; } // "leave" or "stay", at the end
        std::vector<std::string> takeSounds();                 // Of the cutscene, since the last call

    private:
        bool load(const std::filesystem::path& folder);
        void setTheStage();
        void handleCommands();
        void handleEvents();

        mge::Registry& m_registry;
        mge::DialogueProgram m_program;
        mge::DialogueRunner m_runner;
        mge::narrative::CutscenePlayer m_player;
        mge::narrative::DialogueStage m_stage; // What they do during the dialogue
        mge::Entity m_ana, m_ben, m_train, m_camera;
        std::string m_ending;
        std::vector<std::string> m_sounds;
        bool m_valid = false;
    };

} // namespace last_train
