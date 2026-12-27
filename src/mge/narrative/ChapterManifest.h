#pragma once

#include <mge/core/Json.h>

#include <optional>
#include <string>
#include <vector>

namespace mge::narrative {

    // A choice of the player that matters later
    struct ChoiceDef {
        struct Option {
            std::string id{};
            std::string text{}; // May be a key of the Localization; empty: the id
            // The flags that saves have from before the choice was recorded, if this was the answer
            json::Value::Object when{};
        };
        std::string id{};
        std::string text{};
        std::vector<Option> options{};
    };

    // Per-chapter contract (#415), `*.chapter.json` with "format": "mge-chapter":
    //     {"format": "mge-chapter", "version": 1, "chapterId": "ch2", "order": 2, "protagonistId": "rivas",
    //      "entryRequires": ["met_david"], "exitProvides": ["found_badge"],
    //      "canonicalDefaults": {"met_david": true, "trust": 2}, "beats": ["precinct", "alley"],
    //      "yarnPath": "dialogue/ch2.yarn", "scenePath": "levels/ch2.scene.json",
    //      "choices": [{"id": "tell_ana", "text": "What did you tell Ana?",
    //                   "options": [{"id": "truth", "text": "The truth", "if": {"ana_knows": true}},
    //                               {"id": "lie", "text": "A lie"}]}]}
    // entryRequires / exitProvides are story flags. canonicalDefaults is the state a player has at the start
    // of the chapter on the canonical path: saves missing a flag get it from here. choices are those that the
    // end of the chapter tells (#549, ChoiceLog.h).
    struct ChapterManifest {
        std::string chapterId;
        int order = 0;
        std::string protagonistId;
        std::vector<std::string> entryRequires;
        std::vector<std::string> exitProvides;
        json::Value::Object canonicalDefaults;
        std::vector<std::string> beats; // Checkpoint names in play order
        std::string yarnPath;
        std::string scenePath;
        std::vector<ChoiceDef> choices; // In the order of the summary
    };

    // Parses a manifest; on error returns nothing and appends "path: message" lines to `errors`
    std::optional<ChapterManifest> parseChapterManifest(const json::Value& value,
                                                        std::vector<std::string>* errors = nullptr);
    json::Value chapterManifestToJson(const ChapterManifest& manifest);

    struct ContinuityError {
        std::string chapterId;
        std::string flag; // Required on entry, provided by no earlier chapter
        std::string message;
    };
    // Sorts by order, then checks that every entryRequires flag is provided by an earlier chapter's
    // exitProvides (accumulated: a flag set in chapter 1 still holds in chapter 3), and that ids and orders
    // are unique.
    std::vector<ContinuityError> checkContinuity(std::vector<ChapterManifest> chapters);

} // namespace mge::narrative
