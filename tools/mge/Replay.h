#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace mge::cli {

    // mge replay <file> [--record] [--show] [--info] [--preset p] [--binary exe] [-- game args] (#537)
    struct ReplayArgs {
        std::filesystem::path file;
        bool record = false; // Play the game and record it, instead of playing the file back
        bool show = false;   // In a window and in real time
        bool info = false;   // What the file says of itself, without running anything
        std::string preset = "dev";
        std::filesystem::path binary;
        std::vector<std::string> gameArgs;
        bool help = false;
    };
    // false with a message for the user on bad arguments
    bool parseReplayArgs(int argc, char* argv[], ReplayArgs& args, std::string& error);
    int cmdReplay(int argc, char* argv[]);

} // namespace mge::cli
