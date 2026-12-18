#pragma once

#include <mge/core/Json.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace mge::cli {

    // mge inspect [--frame N] [--out file] [--json] [--preset p] [--binary exe] [-- game args] (#360)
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

    // Human-readable summary of an inspection file (mge-inspect format): frame, modules, entity and component
    // counts, the slowest profiler scopes (top `maxScopes` by mean) and the extra sections
    std::string inspectSummary(const json::Value& inspection, std::size_t maxScopes = 10);

} // namespace mge::cli
