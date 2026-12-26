#include "Replay.h"

#include "Inspect.h"
#include "Process.h"

#include <mge/core/Replay.h>

#include <cstdlib>
#include <iostream>
#include <string_view>

namespace mge::cli {

    namespace {
        void printHelp() {
            std::cout << "Usage: mge replay <file> [options] [-- <game arguments...>]\n\n"
                      << "Plays a recorded run of the game again, offscreen and as fast as it goes, and "
                         "tells if every\n"
                      << "frame had the same state. Exit code 1: it didn't, with the first frame that was "
                         "different.\n"
                      << "Record one with --record, or with MGE_RECORD=<file> for any game.\n\n"
                      << "Options:\n"
                      << "  --record       Play the game now, and record it to the file\n"
                      << "  --show         In a window and in real time, to watch it\n"
                      << "  --info         Only what the file says: game, frames, seconds, values\n"
                      << "  --preset <p>   Build preset (default: dev)\n"
                      << "  --binary <exe> Run this executable instead of building the project\n"
                      << "  -h, --help     Show this help message\n";
        }
    } // namespace

    bool parseReplayArgs(int argc, char* argv[], ReplayArgs& args, std::string& error) {
        for (int i = 0; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--") {
                for (++i; i < argc; ++i) args.gameArgs.emplace_back(argv[i]);
                break;
            }
            if ((arg == "--preset" || arg == "--binary") && i + 1 >= argc) {
                error = std::string(arg) + " requires a value";
                return false;
            }
            if (arg == "--help" || arg == "-h") {
                args.help = true;
            } else if (arg == "--record") {
                args.record = true;
            } else if (arg == "--show") {
                args.show = true;
            } else if (arg == "--info") {
                args.info = true;
            } else if (arg == "--preset") {
                args.preset = argv[++i];
            } else if (arg == "--binary") {
                args.binary = argv[++i];
            } else if (arg.empty() || arg.front() == '-' || !args.file.empty()) {
                error = "unexpected argument '" + std::string(arg) + "' (use '--' for game arguments)";
                return false;
            } else {
                args.file = std::string(arg);
            }
        }
        if (args.file.empty() && !args.help) {
            error = "which file? mge replay <file>";
            return false;
        }
        return true;
    }

    int cmdReplay(int argc, char* argv[]) {
        ReplayArgs args;
        std::string error;
        if (!parseReplayArgs(argc, argv, args, error)) {
            std::cerr << "Error: " << error << ".\n";
            return 1;
        }
        if (args.help) {
            printHelp();
            return 0;
        }
        const std::filesystem::path file = std::filesystem::absolute(args.file).lexically_normal();
        if (!args.record) {
            ReplayInfo info;
            if (!readReplayInfo(file, info, &error)) {
                std::cerr << "Error: " << error << ".\n";
                return 1;
            }
            std::cout << info.application << ", miniGameEngine " << info.engine << ": " << info.frames
                      << " frames, " << info.seconds << " s, " << info.width << " x " << info.height
                      << (info.complete ? "" : " (cut: the game died there)") << "\n";
            if (args.info) {
                for (const auto& [name, value] : info.values)
                    std::cout << "  " << name << " = " << value << "\n";
                return 0;
            }
        }

        GameRun run;
        if (const int rc = prepareGameRun(args.binary, args.preset, args.gameArgs, run); rc != 0) return rc;
        setEnvironmentVariable(args.record ? "MGE_RECORD" : "MGE_REPLAY", file.string());
        unsetEnvironmentVariable(args.record ? "MGE_REPLAY" : "MGE_RECORD");
        if (!args.record && !args.show) {
            setEnvironmentVariable("MGE_REPLAY_FAST", "1");
            setEnvironmentVariable("MGE_VSYNC", "0");
            if (!std::getenv("SDL_VIDEODRIVER")) setEnvironmentVariable("SDL_VIDEODRIVER", "offscreen");
            if (!std::getenv("SDL_AUDIODRIVER")) setEnvironmentVariable("SDL_AUDIODRIVER", "dummy");
        }
        const int rc = runCommand(run.args, run.workingDir);
        if (args.record) {
            ReplayInfo info;
            if (!readReplayInfo(file, info, &error)) {
                std::cerr << "Error: nothing was recorded: " << error << ".\n";
                return rc != 0 ? rc : 1;
            }
            std::cout << "Recorded " << info.frames << " frames (" << info.seconds << " s): " << file.string()
                      << "\n";
        } else {
            std::cout << (rc == 0 ? "The same in every frame.\n"
                                  : "It wasn't the same: see the log above.\n");
        }
        return rc;
    }

} // namespace mge::cli
