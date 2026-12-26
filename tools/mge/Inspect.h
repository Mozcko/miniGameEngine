#pragma once

#include <mge/core/Json.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace mge::cli {

    // mge inspect [--frame N] [--out file] [--gpu] [--json] [--preset p] [--binary exe] [-- game args] (#360)
    int cmdInspect(int argc, char* argv[]);

    // mge capture [--frames 60,120] [--out dir] [--preset p] [--binary exe] [--realtime] [-- game args]
    // (#357)
    struct CaptureArgs {
        std::string frames = "90";
        std::filesystem::path out; // Default: <build dir>/capture (or ./capture with --binary)
        std::string preset = "dev";
        std::filesystem::path binary;
        bool deterministic = true; // --realtime turns MGE_DETERMINISTIC off
        std::vector<std::string> gameArgs;
        bool help = false;
    };
    // false with a message for the user on bad arguments
    bool parseCaptureArgs(int argc, char* argv[], CaptureArgs& args, std::string& error);
    int cmdCapture(int argc, char* argv[]);

    // How to start the game: the project's build (built first) or a given executable (#357, #358)
    struct GameRun {
        std::vector<std::string> args;
        std::filesystem::path workingDir;
        std::filesystem::path projectRoot;       // Empty with --binary
        std::filesystem::path defaultOutputBase; // Preset build dir, or the current dir with --binary
    };
    // 0 on success; otherwise an exit code, with the error already printed
    int prepareGameRun(const std::filesystem::path& binary, const std::string& preset,
                       const std::vector<std::string>& gameArgs, GameRun& run);

    struct CapturedFrame {
        std::uint64_t frame = 0;
        std::filesystem::path png;
        std::filesystem::path info;
        bool exists = false;
    };
    struct CaptureRun {
        int exitCode = 0;
        bool missing = false; // A requested frame was not written
        std::vector<CapturedFrame> frames;
    };
    // Runs the game once with MGE_CAPTURE=<frames>:<out> and MGE_CAPTURE_EXIT=1 (offscreen drivers unless
    // set)
    CaptureRun runCapture(const GameRun& run, const std::string& frames, const std::filesystem::path& out,
                          bool deterministic);

    // Human-readable summary of an inspection file (mge-inspect format): frame, modules, entity and component
    // counts, the slowest profiler scopes (top `maxScopes` by mean) and the extra sections
    std::string inspectSummary(const json::Value& inspection, std::size_t maxScopes = 10);

} // namespace mge::cli
