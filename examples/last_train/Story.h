#pragma once

#include <mge/core/dialogue/Dialogue.h>
#include <mge/core/ecs/Registry.h>
#include <mge/narrative/ChapterManifest.h>
#include <mge/narrative/ChoiceLog.h>
#include <mge/narrative/CutscenePlayer.h>
#include <mge/narrative/DialogueStage.h>
#include <mge/narrative/QuickTime.h>

#include <filesystem>
#include <string>
#include <utility>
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
        void skip();           // To the choice, to the quick time event, or to the end

        mge::Entity ana() const { return m_ana; }
        mge::Entity ben() const { return m_ben; }
        mge::Entity train() const { return m_train; }
        mge::Entity camera() const { return m_camera; }
        mge::narrative::CutscenePlayer& player() { return m_player; }
        const mge::narrative::CutscenePlayer& player() const { return m_player; }
        mge::DialogueRunner& dialogue() { return m_runner; }
        mge::narrative::QuickTime& quick() { return m_quick; } // The game updates it before this (#548)
        const std::string& ending() const { return m_ending; } // "leave" or "stay", at the end
        // Of the cutscene, since the last call
        std::vector<std::string> takeSounds() { return std::exchange(m_sounds, {}); }
        std::vector<mge::narrative::CutsceneEvent> takeLines() { return std::exchange(m_lines, {}); }
        mge::Entity suitcaseWith() const; // Who carries it. kNullEntity: it is by the bench
        mge::narrative::ChoiceLog& choices() { return m_choices; }
        // What was chosen, and what others did (#549)
        std::vector<mge::narrative::ChoiceSummary> summary() const {
            return mge::narrative::summarizeChapter(m_chapter, m_choices, &m_stats);
        }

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
        mge::narrative::QuickTime m_quick;
        mge::Entity m_ana, m_ben, m_train, m_camera;
        mge::narrative::ChapterManifest m_chapter;
        mge::narrative::ChoiceLog m_choices;
        mge::narrative::ChoiceStats m_stats; // Invented: a game would ask its server
        std::string m_ending;
        std::vector<std::string> m_sounds;
        std::vector<mge::narrative::CutsceneEvent> m_lines;
        bool m_valid = false;
    };

} // namespace last_train
