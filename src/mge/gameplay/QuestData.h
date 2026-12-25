#pragma once

#include <mge/core/Json.h>
#include <mge/core/dialogue/Dialogue.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Quests as data (#516): *.quests.json files that `mge validate` checks and the game can reload while it
// runs. QuestLog (Quests.h) keeps how far the player is.
//
//   {"format": "mge-quests", "version": 1,
//    "quests": {
//      "wolves": {
//        "title": "Wolves at the gate",
//        "objectives": [
//          {"name": "hunt", "title": "Kill the wolves",
//           "count": {"event": "killed", "of": "wolf", "times": 3},
//           "failWhen": [{"variable": "shepherd_dead"}]},
//          {"name": "reward", "title": "Talk to the shepherd", "after": ["hunt"]},
//          {"name": "revenge", "title": "Find who let them in", "afterFailed": ["hunt"]}]}}}
namespace mge {

    class AssetManager;

    // About a variable of the QuestLog. One that nobody has set is false, 0 and ""
    struct QuestCondition {
        enum class Test : std::uint8_t {
            True,
            Is,
            IsNot,
            AtLeast,
            AtMost
        };
        std::string variable;
        Test test = Test::True;
        DialogueValue value{};

        bool holds(const std::map<std::string, DialogueValue, std::less<>>& variables) const;
    };

    // So many times QuestLog::report(event, subject)
    struct QuestCount {
        std::string event;
        std::string of; // The subject, or a kind of it ("wolf" with "wolf.white"); "" = anything
        int times = 1;

        bool matches(std::string_view reported, std::string_view subject) const;
    };

    // It becomes active when what is in `after` is done and what is in `afterFailed` has failed (one of them,
    // if `any`), and it's skipped when that can't be any more. It's done when it has counted enough and all
    // of `when` holds. With neither, QuestLog::complete does it.
    struct ObjectiveDef {
        std::string name;
        std::string title; // For the player. The name if the file has none
        std::string description;
        std::vector<std::string> after;       // Of the same quest
        std::vector<std::string> afterFailed; // Failing one of these doesn't fail the quest
        bool any = false;
        std::optional<QuestCount> count;
        std::vector<QuestCondition> when;
        std::optional<QuestCount> failCount;
        std::vector<QuestCondition> failWhen; // One of them is enough
        float timeLimit = 0.0f;               // Seconds from when it becomes active until it fails. 0 = none
        std::vector<std::string> cancels;     // Skipped once this is done: the other ways
        bool optional = false;                // The quest ends without it, too
        json::Value data;                     // The game's own: a marker on the map…
    };

    struct QuestDef {
        std::string name; // In the file
        std::string title;
        std::string description;
        std::vector<std::string> after;       // Quests that must be done before
        std::vector<QuestCondition> when;     // And what must hold for it to start
        bool automatic = false;               // It starts by itself then
        std::vector<QuestCondition> failWhen; // One of them is enough
        std::vector<ObjectiveDef> objectives; // In the order for the player
        json::Value data;                     // The game's own: rewards, who gives it…

        const ObjectiveDef* objective(std::string_view objective) const;
    };

    struct QuestLibrary {
        std::map<std::string, QuestDef, std::less<>> quests;

        const QuestDef* quest(std::string_view name) const;
        void merge(const QuestLibrary& other); // Adds what `other` has, and replaces what both have
    };

    // With an error it returns nothing and appends "path: message" lines to `errors` (if given)
    std::optional<QuestLibrary> parseQuests(const json::Value& value,
                                            std::vector<std::string>* errors = nullptr);
    std::optional<QuestLibrary> parseQuestText(std::string_view text,
                                               std::vector<std::string>* errors = nullptr);
    json::Value questSchema(); // The JSON Schema of the format (`mge validate --print-schema quests`)

    // As an asset, with hot reload: QuestLog::use(assets.load<QuestLibrary>("game.quests.json")).
    // A file with errors is logged and doesn't replace the one before.
    void registerQuestLoader(AssetManager& assets);

} // namespace mge
