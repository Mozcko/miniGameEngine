#include <mge/narrative/StorySave.h>

#include <cstdio>

namespace mge::narrative {

    std::string contentHash(const std::vector<std::string>& parts) {
        std::uint64_t hash = 1469598103934665603ull;
        for (const std::string& part : parts) {
            for (const char c : part) {
                hash ^= static_cast<unsigned char>(c);
                hash *= 1099511628211ull;
            }
            hash ^= 0xffu; // Separator: ("ab", "c") ≠ ("a", "bc")
            hash *= 1099511628211ull;
        }
        char text[17];
        std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(hash));
        return text;
    }

    int backfillDefaults(ChapterState& state, const ChapterManifest& manifest) {
        int added = 0;
        for (const auto& [flag, value] : manifest.canonicalDefaults)
            if (state.flags.emplace(flag, value).second) ++added;
        if (state.protagonistId.empty()) state.protagonistId = manifest.protagonistId;
        return added;
    }

    json::Value chapterStateToJson(const ChapterState& state) {
        json::Value::Object o;
        o["chapterId"] = state.chapterId;
        o["beat"] = state.beat;
        o["protagonistId"] = state.protagonistId;
        o["flags"] = state.flags;
        if (!state.extra.isNull()) o["extra"] = state.extra;
        if (!state.choices.choices().empty()) o["choices"] = state.choices.toJson();
        return o;
    }

    std::optional<ChapterState> chapterStateFromJson(const json::Value& value) {
        if (!value.isObject() || value.string("chapterId").empty()) return std::nullopt;
        ChapterState state;
        state.chapterId = value.string("chapterId");
        state.beat = value.string("beat");
        state.protagonistId = value.string("protagonistId");
        if (value["flags"].isObject()) state.flags = value["flags"].asObject();
        state.extra = value["extra"];
        state.choices = ChoiceLog::fromJson(value["choices"]);
        state.choices.beginChapter(state.chapterId);
        return state;
    }

    bool StorySave::writeCheckpoint(const std::filesystem::path& path, const ChapterState& state,
                                    std::string* error) const {
        json::Value::Object o;
        o["format"] = "mge-story-save";
        o["kind"] = "checkpoint";
        o["checkpoint"] = chapterStateToJson(state);
        return writeSaveFile(path, json::Value(std::move(o)), kVersion, error);
    }

    bool StorySave::writeQuickSave(const std::filesystem::path& path, const QuickSave& save,
                                   std::string* error) const {
        json::Value::Object o;
        o["format"] = "mge-story-save";
        o["kind"] = "quick";
        o["checkpoint"] = chapterStateToJson(save.checkpoint);
        o["contentHash"] = save.contentHash;
        o["dialogue"] = save.dialogue;
        o["scene"] = save.scene;
        return writeSaveFile(path, json::Value(std::move(o)), kVersion, error);
    }

    StoryLoadResult StorySave::load(const std::filesystem::path& path,
                                    const std::vector<ChapterManifest>& chapters,
                                    const std::string& currentContentHash) const {
        StoryLoadResult result;
        SaveReadResult read = readSaveFile(path, kVersion, m_migrations);
        if (!read) {
            result.error = read.error;
            return result;
        }
        result.migrated = read.migrated;
        const json::Value& data = *read.data;
        if (data.string("format") != "mge-story-save") {
            result.error = "not a story save";
            return result;
        }
        std::optional<ChapterState> state = chapterStateFromJson(data["checkpoint"]);
        if (!state) {
            result.error = "the save has no valid checkpoint";
            return result;
        }
        // First what the player did, then what a player would have done
        for (const ChapterManifest& chapter : chapters)
            result.choicesBackfilled += backfillChoices(state->choices, chapter, state->flags);
        for (const ChapterManifest& chapter : chapters)
            if (chapter.chapterId == state->chapterId) result.backfilled = backfillDefaults(*state, chapter);
        if (data.string("kind") == "quick") {
            if (!currentContentHash.empty() && data.string("contentHash") == currentContentHash) {
                result.fromQuickSave = true;
                result.dialogue = data["dialogue"];
                result.scene = data["scene"];
            } else {
                result.fellBack = true; // Scripts or levels changed: resume at the beat checkpoint
            }
        }
        result.state = std::move(state);
        return result;
    }

} // namespace mge::narrative
