#pragma once

#include <mge/core/Json.h>

#include <cstddef>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// mge validate (#359): checks engine data files before anything runs and reports errors an agent can act on.
namespace mge {
    class Reflection;
}

namespace mge::cli {

    struct Diagnostic {
        std::string file;
        int line = 0;     // 1-based; 0 = unknown / whole file
        int column = 0;   // 1-based; 0 = unknown
        std::string path; // JSON pointer ("" = the document) or "" for non-JSON files
        std::string code; // Stable identifier, e.g. "scene.unknown-component"
        std::string message;
        std::string severity = "error"; // "error" or "warning"
    };

    // One JSON object per line: {"file", "line", "column", "path", "code", "message", "severity"}
    std::string diagnosticJson(const Diagnostic& diagnostic);
    // "file:line:column: severity: message [code] (at path)"
    std::string diagnosticText(const Diagnostic& diagnostic);

    // Line and column of every value in a JSON text, by JSON pointer (object members point at their key)
    std::map<std::string, std::pair<int, int>> locateJson(std::string_view text);
    std::string jsonPointerEscape(std::string_view key);

    // A JSON Schema (draft 2020-12) subset: type, const, enum, properties, required, additionalProperties,
    // items, prefixItems, minItems, maxItems, minimum, maximum, minLength, anyOf, $ref ("#/$defs/…").
    // Appends one diagnostic (code "schema.<keyword>", path = JSON pointer) per violation.
    void validateSchema(const json::Value& schema, const json::Value& value, std::vector<Diagnostic>& out,
                        const std::string& pointer = "");

    // Scene / prefab schema with a $defs entry for every reflected component (shapes from default values)
    json::Value sceneSchema(const Reflection& reflection);
    // Components the CLI knows: core + physics
    const Reflection& validationReflection();

    struct ValidateOptions {
        bool strict = false; // Unknown components are errors even when they look like game components
        std::set<std::string> extraComponents; // Game components to accept (--component Name)
    };

    enum class FileKind {
        Unknown,
        Scene,
        Dialogue,
        Localization,
        Pack,
        Visemes,     // VisemeTrack for LipSync (*.visemes.json / "mge-visemes", #542)
        Face,        // FaceRig for Face (*.face.json / "mge-face", #543)
        Gestures,    // GestureLibrary for BodyGestures (*.gestures.json / "mge-gestures", #544)
        Cutscene,    // Cutscene for narrative::CutscenePlayer (*.cutscene.json / "mge-cutscene", #541)
        Shots,       // Shot manifest for narrative::ShotDirector (*.shots.json / "mge-shots", #413)
        Chapter,     // narrative::ChapterManifest (*.chapter.json / "mge-chapter", #415)
        ChoiceStats, // narrative::ChoiceStats ("mge-choice-stats", #549)
        VoManifest,  // Voice-over lines (*.vo.json / "mge-vo": {"lines": {"line:id": "vo/file.ogg"}}, #415)
        Abilities,   // For mge::AbilitySystem (*.abilities.json / "mge-abilities", #514)
        Items,       // For mge::ItemSystem (*.items.json / "mge-items", #515)
        Quests       // For mge::QuestLog (*.quests.json / "mge-quests", #516)
    };
    FileKind detectFileKind(const std::filesystem::path& file, std::string_view text);

    std::vector<Diagnostic> validateSceneText(std::string_view text, const std::string& file,
                                              const ValidateOptions& options = {});
    std::vector<Diagnostic> validateDialogueText(std::string_view text, const std::string& file);
    std::vector<Diagnostic> validateLocalizationText(std::string_view text, const std::string& file);
    std::vector<Diagnostic> validatePackFile(const std::filesystem::path& file);
    std::vector<Diagnostic> validateShotsText(std::string_view text, const std::string& file);
    // `file` is also where the shots are that it takes from another one
    std::vector<Diagnostic> validateVisemesText(std::string_view text, const std::string& file);
    std::vector<Diagnostic> validateFaceText(std::string_view text, const std::string& file);
    std::vector<Diagnostic> validateGesturesText(std::string_view text, const std::string& file);
    std::vector<Diagnostic> validateCutsceneText(std::string_view text, const std::string& file);
    std::vector<Diagnostic> validateChapterText(std::string_view text, const std::string& file);
    std::vector<Diagnostic> validateChoiceStatsText(std::string_view text, const std::string& file);
    std::vector<Diagnostic> validateVoManifestText(std::string_view text, const std::string& file);
    // The data files of mge_gameplay: abilities, items, quests
    std::vector<Diagnostic> validateGameplayText(std::string_view text, const std::string& file,
                                                 FileKind kind);
    // Checks between the files of one run (#415): chapter continuity (every entryRequires flag provided by an
    // earlier chapter's exitProvides) and #line:id parity – each Yarn line id must be a key of every
    // localization CSV and voice-over manifest given.
    std::vector<Diagnostic> validateAcrossFiles(const std::vector<std::filesystem::path>& files);
    // Reads the file and dispatches by kind
    std::vector<Diagnostic> validateFile(const std::filesystem::path& file,
                                         const ValidateOptions& options = {});

    // mge validate [--human] [--strict] [--component Name]... [--print-schema <kind>] <files…>
    int cmdValidate(int argc, char* argv[]);

} // namespace mge::cli
