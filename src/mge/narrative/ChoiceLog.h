#pragma once

#include <mge/core/Json.h>
#include <mge/core/Localization.h>
#include <mge/core/dialogue/Dialogue.h>
#include <mge/narrative/ChapterManifest.h>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The choices that matter (#549): what the player answered in each chapter, who will remember it, and what
// everybody else answered. In a dialogue:
//
//     -> Tell her the truth.
//         <<choice tell_ana truth>>
//         <<remember Ana>>                           // "Ana will remember that."
//         <<remember Ben "Ben won't forget this.">>
//
//     while (runner.step() == Step::Command) { runChoiceCommand(state.choices, runner) || …;
//     runner.advance(); }
//
// ChapterState::choices keeps them in the saves; ChoiceUi.h draws the notice and the end of the chapter.
namespace mge::narrative {

    struct Choice {
        std::string id{};
        std::string option{};
        std::string chapter{}; // Where it was made
    };

    // "Ana will remember that."
    struct ChoiceNotice {
        std::string who{};
        std::string text{}; // Empty: the usual one. May be a key of the Localization
    };
    // The key "choice.remembers", with {name}, says the usual one in other languages. Names may be keys, too
    std::string noticeText(const ChoiceNotice& notice, const Localization* localization = nullptr);

    class ChoiceLog {
    public:
        // The choices that follow are of this chapter
        void beginChapter(std::string id) { m_chapter = std::move(id); }
        const std::string& chapter() const { return m_chapter; }

        // Answering again changes the answer
        void record(std::string_view id, std::string_view option);
        const std::string& option(std::string_view id) const; // Empty: not made
        bool made(std::string_view id) const { return !option(id).empty(); }
        bool chose(std::string_view id, std::string_view what) const { return option(id) == what; }
        const std::vector<Choice>& choices() const { return m_choices; } // In the order they were made
        void forgetChapter(std::string_view id);                         // To play it again
        void clear();

        void remember(std::string_view who, std::string_view text = {});
        std::vector<ChoiceNotice> takeNotices(); // Since the last call; not in the saves

        // <<choice id option>> and <<remember who ["text"]>>. false: another command. skipped: from a
        // cutscene that was skipped; the choice counts, but nobody is told.
        bool handleCommand(const DialogueCommand& command, bool skipped = false);

        json::Value toJson() const;
        // What isn't a choice is left out
        static ChoiceLog fromJson(const json::Value& value);

    private:
        std::vector<Choice> m_choices;
        std::vector<ChoiceNotice> m_notices;
        std::string m_chapter;
    };

    // If the dialogue is at one of its commands: does it, and sets $choice_<id>. The game calls advance()
    bool runChoiceCommand(ChoiceLog& log, DialogueRunner& runner);
    // Every choice as $choice_<id>, for a dialogue of a later chapter or after loading
    void shareChoices(const ChoiceLog& log, DialogueRunner& runner);
    // For saves from before a choice was recorded: those of the manifest whose option has an "if" that the
    // flags meet, and that the log doesn't have. Returns how many
    int backfillChoices(ChoiceLog& log, const ChapterManifest& manifest, const json::Value::Object& flags);

    // How many players answered what:
    //     {"format": "mge-choice-stats", "players": 1200, "choices": {"tell_ana": {"truth": 780, "lie":
    //     420}}}
    // From a server, or a file that the game keeps
    class ChoiceStats {
    public:
        static std::optional<ChoiceStats> parse(const json::Value& value,
                                                std::vector<std::string>* errors = nullptr);
        // Relative to the asset root, also in packs. Nothing, and a log, if it can't be read
        static std::optional<ChoiceStats> load(const std::string& path);
        json::Value toJson() const;

        void add(const ChoiceLog& log); // One more player
        void add(const ChoiceStats& other);

        double players() const { return m_players; }
        double count(std::string_view id, std::string_view option) const;
        double answers(std::string_view id) const; // Of all its options
        // Of those who answered, 0–1. Nothing if nobody did
        std::optional<float> share(std::string_view id, std::string_view option) const;

    private:
        double m_players = 0.0;
        std::map<std::string, std::map<std::string, double, std::less<>>, std::less<>> m_counts;
    };

    // For the screen at the end of a chapter
    struct ChoiceSummary {
        struct Option {
            std::string id{};
            std::string text{};
            bool chosen = false;
            std::optional<float> share{}; // Of the players, 0–1
        };
        std::string id{};
        std::string text{};
        bool made = false;
        std::vector<Option> options{};
    };
    // The choices of the manifest, in its order
    std::vector<ChoiceSummary> summarizeChapter(const ChapterManifest& manifest, const ChoiceLog& log,
                                                const ChoiceStats* stats = nullptr);

} // namespace mge::narrative
