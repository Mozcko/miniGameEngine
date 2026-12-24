#pragma once

#include <mge/core/Json.h>

#include <optional>
#include <string>
#include <vector>

namespace mge::narrative {

    // Per-chapter contract (#415), `*.chapter.json` with "format": "mge-chapter":
    //     {"format": "mge-chapter", "version": 1, "chapterId": "ch2", "order": 2, "protagonistId": "rivas",
    //      "entryRequires": ["met_david"], "exitProvides": ["found_badge"],
    //      "canonicalDefaults": {"met_david": true, "trust": 2}, "beats": ["precinct", "alley"],
    //      "yarnPath": "dialogue/ch2.yarn", "scenePath": "levels/ch2.scene.json"}
    // entryRequires / exitProvides are story flags. canonicalDefaults is the state a player has at the start
    // of the chapter on the canonical path: saves missing a flag get it from here.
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
