#pragma once

#include <mge/core/Json.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace mge::cli {

    // One entry of snapshots.json (#358): [{"name": "title", "frame": 60, "tolerance": 2,
    // "maxDifferentFraction": 0.001, "env": {"MY_GAME_START": "play"}}]
    struct SnapshotSpec {
        std::string name;                       // Golden = snapshots/<name>.png next to snapshots.json
        std::uint64_t frame = 0;                // 1-based frame, as in MGE_CAPTURE
        int tolerance = 2;                      // Per-channel difference (0-255) that still counts as equal
        double maxDifferentFraction = 0.001;    // Share of pixels allowed to differ
        std::map<std::string, std::string> env; // Extra environment; entries with equal env share one run
    };

    // false with a message on a malformed spec (not an array, missing/invalid fields, duplicate names)
    bool parseSnapshotSpecs(const json::Value& value, std::vector<SnapshotSpec>& result, std::string& error);

    // Compares captured frames (captureDir/frame_N.png) with goldens (goldenDir/<name>.png). Writes
    // outDir/<name>.png (the capture) and outDir/<name>.diff.png. `update` rewrites the goldens instead.
    // Returns the report: {"passed", "updated", "snapshots": [{name, frame, status, ...}]}; status is
    // passed, failed, missing-golden, missing-capture, size-mismatch or updated.
    json::Value compareSnapshots(const std::vector<SnapshotSpec>& specs,
                                 const std::filesystem::path& captureDir,
                                 const std::filesystem::path& goldenDir, const std::filesystem::path& outDir,
                                 bool update);

    // mge snapshot [--spec snapshots.json] [--update] [--out dir] [--preset p] [--binary exe] [-- game args]
    int cmdSnapshot(int argc, char* argv[]);

} // namespace mge::cli
