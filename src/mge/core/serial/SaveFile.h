#pragma once

#include <mge/core/Json.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// Save games (#208, ADR 0007): a JSON value (scene, game state…) stored compactly in a versioned, checksummed
// binary container, written atomically (temporary file + rename) so a crash never leaves a half-written save.
// Loading older versions runs the game's migrations one version at a time.
//
//     mge::writeSaveFile(slotPath, state, kSaveVersion);
//     mge::SaveReadResult r = mge::readSaveFile(slotPath, kSaveVersion, {{1, upgradeV1}, {2, upgradeV2}});
//     if (r) restore(*r.data); else showError(r.error);
namespace mge {

    // Compact binary encoding of a JSON value (type tags, little-endian lengths, f64 numbers): lossless
    std::vector<std::uint8_t> encodeBinary(const json::Value& value);
    // nullopt on malformed input (bounds-checked, depth-limited)
    std::optional<json::Value> decodeBinary(const std::uint8_t* data, std::size_t size);

    std::uint32_t crc32(const std::uint8_t* data, std::size_t size);

    struct SaveMigration {
        int fromVersion = 0;                       // Upgrades data from this version to fromVersion + 1
        std::function<bool(json::Value&)> migrate; // false = the save can't be upgraded
    };

    bool writeSaveFile(const std::filesystem::path& path, const json::Value& data, int version,
                       std::string* error = nullptr);

    struct SaveReadResult {
        std::optional<json::Value> data;
        int fileVersion = 0;   // As stored
        bool migrated = false; // Migrations ran (data is at currentVersion)
        std::string error;
        explicit operator bool() const { return data.has_value(); }
    };
    // Errors (missing file, bad magic, checksum mismatch, a version newer than currentVersion, a missing or
    // failed migration) leave data empty and describe the problem; nothing throws or crashes on corrupt
    // input.
    SaveReadResult readSaveFile(const std::filesystem::path& path, int currentVersion,
                                const std::vector<SaveMigration>& migrations = {});

} // namespace mge
