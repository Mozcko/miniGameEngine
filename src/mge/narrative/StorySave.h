#pragma once

#include <mge/core/Json.h>
#include <mge/core/serial/SaveFile.h>
#include <mge/narrative/ChapterManifest.h>
#include <mge/narrative/ChoiceLog.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace mge::narrative {

    // Semantic story state at a beat checkpoint (#415): survives script and level revisions, because it names
    // things (chapter, beat, flags) instead of storing instruction indices or entity dumps.
    struct ChapterState {
        std::string chapterId;
        std::string beat; // Checkpoint name (ChapterManifest::beats); empty = chapter start
        std::string protagonistId;
        json::Value::Object flags; // Story flags / Yarn variables
        json::Value extra;         // Game data (clue journal progress, inventory…), stored as is
        ChoiceLog choices{};       // Those of the earlier chapters, too (#549)
    };

    // A quicksave: the checkpoint plus exact mid-beat state that only makes sense with the same content
    struct QuickSave {
        ChapterState checkpoint;
        std::string contentHash; // contentHash() of the scripts/levels the snapshot belongs to
        json::Value dialogue;    // DialogueRunner::save()
        json::Value scene;       // saveScene() or any game snapshot
    };

    // FNV-1a 64 over every part, as 16 hex digits (scripts, scene files…)
    std::string contentHash(const std::vector<std::string>& parts);

    // Fills flags missing from `state` with the manifest's canonicalDefaults (flags added in a later build);
    // returns how many were added. Also fills protagonistId when empty.
    int backfillDefaults(ChapterState& state, const ChapterManifest& manifest);

    json::Value chapterStateToJson(const ChapterState& state);
    std::optional<ChapterState> chapterStateFromJson(const json::Value& value);

    struct StoryLoadResult {
        std::optional<ChapterState> state;
        json::Value dialogue; // Quicksaves only, when the content matches
        json::Value scene;
        bool fromQuickSave = false; // false: resume at state->beat
        bool fellBack = false;      // A quicksave whose content changed: back to its checkpoint
        bool migrated = false;      // SaveMigrations ran
        int backfilled = 0;         // Flags added from canonicalDefaults
        int choicesBackfilled = 0;  // Choices that the flags of the save told (ChoiceDef::Option::when)
        std::string error;
        explicit operator bool() const { return state.has_value(); }
    };

    // Story saves over SaveFile (binary JSON + CRC, temp + rename). Version 1 is the current layout; pass the
    // game's own SaveMigrations for later ones. Checkpoints and quicksaves share one format ("kind").
    class StorySave {
    public:
        static constexpr int kVersion = 1;

        explicit StorySave(std::vector<SaveMigration> migrations = {})
            : m_migrations(std::move(migrations)) {}

        bool writeCheckpoint(const std::filesystem::path& path, const ChapterState& state,
                             std::string* error = nullptr) const;
        bool writeQuickSave(const std::filesystem::path& path, const QuickSave& save,
                            std::string* error = nullptr) const;

        // Reads either kind. `chapters` supplies canonicalDefaults (matched by chapterId; a chapter not
        // listed only loses the backfill). A quicksave whose contentHash differs from `currentContentHash`
        // falls back to its checkpoint (dialogue and scene dropped).
        StoryLoadResult load(const std::filesystem::path& path, const std::vector<ChapterManifest>& chapters,
                             const std::string& currentContentHash = {}) const;

    private:
        std::vector<SaveMigration> m_migrations;
    };

} // namespace mge::narrative
