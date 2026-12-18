#pragma once

#include <mge/core/Json.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

// Runtime inspection for agents and tools (#360): what the F1 overlay shows, as JSON.
// MGE_INSPECT=<frame>:<file> makes Application::run write inspectApplication() to <file> after frame <frame>
// (0 = when the run ends); `mge inspect` runs a game with it and summarizes the file. Format (docs/CLI.md):
//   {"format": "mge-inspect", "version": 1, "frame": N, "time": {...}, "world": dumpWorld(...),
//    "profiler": [{"name", "depth", "lastMs", "meanMs", "maxMs", "calls"}], "modules": [names],
//    "sections": {name: game/module data, e.g. "gpu", "render"}}
namespace mge {

    class Application;
    class Reflection;

    struct InspectRequest {
        std::uint64_t frame = 0; // After this many frames; 0 = at the end of the run
        std::filesystem::path file;
    };
    // "<frame>:<file>"; nullopt when malformed. Windows paths with a drive letter work ("10:C:\out.json").
    std::optional<InspectRequest> parseInspectRequest(std::string_view spec);

    // Frame capture (#357, done by GpuModule): MGE_CAPTURE=<frame>[,<frame>…]:<dir> writes
    // <dir>/frame_<n>.png and .json after each listed frame (1-based, like MGE_INSPECT). Frames come back
    // sorted and unique; nullopt when malformed or empty.
    struct CaptureRequest {
        std::vector<std::uint64_t> frames;
        std::filesystem::path dir;
    };
    std::optional<CaptureRequest> parseCaptureRequest(std::string_view spec);
    // "1" in the environment variable (MGE_CAPTURE_EXIT, MGE_DETERMINISTIC)
    bool envFlag(const char* name);

    // The application's state now. Components are written with app.reflection() (or the core components when
    // the game registered none).
    json::Value inspectApplication(Application& app);
    // Writes inspectApplication(app) (indented); false with a logged error when the file can't be written
    bool writeInspectFile(Application& app, const std::filesystem::path& file);

} // namespace mge
