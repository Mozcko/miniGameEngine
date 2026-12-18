#include "Inspect.h"

#include "Commands.h"
#include "Process.h"
#include "Project.h"

#include <mge/core/Inspect.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string_view>
#include <vector>

namespace mge::cli {

    namespace {
        std::string formatMs(double ms) {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%.3f", ms);
            return buffer;
        }

        void printHelp() {
            std::cout
                << "Usage: mge inspect [options] [-- <game arguments...>]\n\n"
                << "Builds and runs the game with MGE_INSPECT, then summarizes the inspection file: "
                   "entities\n"
                << "and components, profiler scopes, and the sections the game and modules add (gpu, "
                   "render).\n\n"
                << "Options:\n"
                << "  --frame <n>    Frame after which the file is written (default: 120; 0 = end of run)\n"
                << "  --out <file>   Inspection file (default: <build dir>/inspect.json)\n"
                << "  --json         Print the file itself instead of the summary\n"
                << "  --preset <p>   Build preset (default: dev)\n"
                << "  --binary <exe> Run this executable instead of building the project\n"
                << "  -h, --help     Show this help message\n";
        }
    } // namespace

    std::string inspectSummary(const json::Value& root, std::size_t maxScopes) {
        std::ostringstream out;
        out << "Frame " << root["frame"].asInt();
        const json::Value& modules = root["modules"];
        if (modules.isArray() && modules.size() > 0) {
            out << " | modules:";
            for (std::size_t i = 0; i < modules.size(); ++i) out << ' ' << modules[i].asString();
        } else {
            out << " | headless (no modules)";
        }
        out << '\n';

        const json::Value& world = root["world"];
        out << "\nEntities: " << world["entityCount"].asInt();
        if (world["truncated"].asBool()) out << " (list truncated)";
        out << '\n';
        if (world["componentCounts"].isObject())
            for (const auto& [name, count] : world["componentCounts"].asObject())
                out << "  " << name << ": " << count.asInt() << '\n';

        const json::Value& profiler = root["profiler"];
        if (profiler.isArray() && profiler.size() > 0) {
            std::vector<const json::Value*> scopes;
            for (std::size_t i = 0; i < profiler.size(); ++i) scopes.push_back(&profiler[i]);
            std::stable_sort(scopes.begin(), scopes.end(), [](const json::Value* a, const json::Value* b) {
                return (*a)["meanMs"].asNumber() > (*b)["meanMs"].asNumber();
            });
            out << "\nProfiler (mean / max ms, calls in the last frame):\n";
            for (std::size_t i = 0; i < scopes.size() && i < maxScopes; ++i) {
                const json::Value& s = *scopes[i];
                out << "  " << s["name"].asString() << ": " << formatMs(s["meanMs"].asNumber()) << " / "
                    << formatMs(s["maxMs"].asNumber()) << ", " << s["calls"].asInt() << '\n';
            }
        }

        const json::Value& sections = root["sections"];
        if (sections.isObject() && sections.size() > 0) {
            out << "\nSections:\n";
            for (const auto& [name, value] : sections.asObject())
                out << "  " << name << ": " << json::write(value) << '\n';
        }
        return out.str();
    }

    int cmdInspect(int argc, char* argv[]) {
        std::string preset = "dev";
        std::string frame = "120";
        std::filesystem::path outFile;
        std::filesystem::path binary;
        bool printJson = false;
        std::vector<std::string> gameArgs;
        for (int i = 0; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--") {
                for (++i; i < argc; ++i) gameArgs.emplace_back(argv[i]);
                break;
            }
            const auto value = [&](const char* option) -> const char* {
                if (i + 1 < argc) return argv[++i];
                std::cerr << "Error: " << option << " requires a value.\n";
                return nullptr;
            };
            if (arg == "--help" || arg == "-h") {
                printHelp();
                return 0;
            } else if (arg == "--json") {
                printJson = true;
            } else if (arg == "--frame") {
                const char* v = value("--frame");
                if (!v) return 1;
                frame = v;
                if (frame.empty() || frame.find_first_not_of("0123456789") != std::string::npos) {
                    std::cerr << "Error: --frame expects a frame number.\n";
                    return 1;
                }
            } else if (arg == "--out") {
                const char* v = value("--out");
                if (!v) return 1;
                outFile = v;
            } else if (arg == "--preset") {
                const char* v = value("--preset");
                if (!v) return 1;
                preset = v;
            } else if (arg == "--binary") {
                const char* v = value("--binary");
                if (!v) return 1;
                binary = v;
            } else {
                std::cerr << "Error: unknown option '" << arg << "'. Use '--' for game arguments.\n";
                return 1;
            }
        }

        std::filesystem::path workingDir = std::filesystem::current_path();
        std::vector<std::string> runArgs;
        if (binary.empty()) {
            const ProjectInfo proj = detectProject(std::filesystem::current_path());
            if (proj.type == ProjectType::None) {
                std::cerr << "Error: no miniGameEngine project detected (or pass --binary <exe>).\n";
                return 1;
            }
            workingDir = proj.rootDir;
            if (proj.language == ProjectLanguage::Python) {
                std::filesystem::path mainPy = proj.rootDir / "main.py";
                if (!std::filesystem::is_regular_file(mainPy)) mainPy = proj.rootDir / "src" / "main.py";
                runArgs = {pythonExecutable(proj.rootDir), mainPy.string()};
            } else {
                if (const int rc = buildProjectGame(proj, preset, binary); rc != 0) return rc;
                runArgs = {binary.string()};
            }
            if (outFile.empty()) outFile = presetBuildDir(proj.rootDir, preset) / "inspect.json";
        } else {
            runArgs = {binary.string()};
            if (outFile.empty()) outFile = std::filesystem::current_path() / "inspect.json";
        }
        runArgs.insert(runArgs.end(), gameArgs.begin(), gameArgs.end());
        outFile = std::filesystem::absolute(outFile);

        std::error_code error;
        std::filesystem::remove(outFile, error); // A stale file must not pass for this run's
        setEnvironmentVariable("MGE_INSPECT", frame + ":" + outFile.string());
        // Stop right after the inspected frame unless the caller already caps the run
        if (frame != "0" && !std::getenv("MGE_MAX_FRAMES"))
            setEnvironmentVariable("MGE_MAX_FRAMES", std::to_string(std::stoull(frame)));
        const int rc = runCommand(runArgs, workingDir);

        std::ifstream in(outFile, std::ios::binary);
        if (!in) {
            std::cerr << "Error: the game did not write " << outFile.string() << " (exit code " << rc
                      << ").\n";
            return rc != 0 ? rc : 1;
        }
        std::stringstream text;
        text << in.rdbuf();
        if (printJson) {
            std::cout << text.str();
            return rc;
        }
        json::ParseResult parsed = json::parse(text.str());
        if (!parsed) {
            std::cerr << "Error: " << outFile.string() << ": " << parsed.error << '\n';
            return 1;
        }
        std::cout << inspectSummary(*parsed.value) << "\nFull data: " << outFile.string() << '\n';
        return rc;
    }

    bool parseCaptureArgs(int argc, char* argv[], CaptureArgs& args, std::string& error) {
        for (int i = 0; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--") {
                for (++i; i < argc; ++i) args.gameArgs.emplace_back(argv[i]);
                break;
            }
            const bool takesValue =
                arg == "--frames" || arg == "--out" || arg == "--preset" || arg == "--binary";
            if (takesValue && i + 1 >= argc) {
                error = std::string(arg) + " requires a value";
                return false;
            }
            if (arg == "--help" || arg == "-h") {
                args.help = true;
            } else if (arg == "--realtime") {
                args.deterministic = false;
            } else if (arg == "--frames") {
                args.frames = argv[++i];
                if (!parseCaptureRequest(args.frames + ":x")) {
                    error = "--frames expects frame numbers ≥ 1 separated by commas, e.g. 60,120";
                    return false;
                }
            } else if (arg == "--out") {
                args.out = argv[++i];
            } else if (arg == "--preset") {
                args.preset = argv[++i];
            } else if (arg == "--binary") {
                args.binary = argv[++i];
            } else {
                error = "unknown option '" + std::string(arg) + "' (use '--' for game arguments)";
                return false;
            }
        }
        return true;
    }

    int cmdCapture(int argc, char* argv[]) {
        CaptureArgs args;
        std::string error;
        if (!parseCaptureArgs(argc, argv, args, error)) {
            std::cerr << "Error: " << error << ".\n";
            return 1;
        }
        if (args.help) {
            std::cout
                << "Usage: mge capture [options] [-- <game arguments...>]\n\n"
                << "Builds the game, runs it offscreen and saves the requested frames as PNG + JSON\n"
                << "(MGE_CAPTURE). Prints the produced files as JSON.\n\n"
                << "Options:\n"
                << "  --frames <list>  Frames to capture, e.g. 60,120 (default: 90)\n"
                << "  --out <dir>      Output directory (default: <build dir>/capture)\n"
                << "  --realtime       Real clock instead of MGE_DETERMINISTIC=1 (fixed 1/60 s frames)\n"
                << "  --preset <p>     Build preset (default: dev)\n"
                << "  --binary <exe>   Run this executable instead of building the project\n"
                << "  -h, --help       Show this help message\n";
            return 0;
        }
        std::filesystem::path workingDir = std::filesystem::current_path();
        std::vector<std::string> runArgs;
        if (args.binary.empty()) {
            const ProjectInfo proj = detectProject(std::filesystem::current_path());
            if (proj.type == ProjectType::None) {
                std::cerr << "Error: no miniGameEngine project detected (or pass --binary <exe>).\n";
                return 1;
            }
            workingDir = proj.rootDir;
            if (proj.language == ProjectLanguage::Python) {
                std::filesystem::path mainPy = proj.rootDir / "main.py";
                if (!std::filesystem::is_regular_file(mainPy)) mainPy = proj.rootDir / "src" / "main.py";
                runArgs = {pythonExecutable(proj.rootDir), mainPy.string()};
            } else {
                std::filesystem::path binary;
                if (const int rc = buildProjectGame(proj, args.preset, binary); rc != 0) return rc;
                runArgs = {binary.string()};
            }
            if (args.out.empty()) args.out = presetBuildDir(proj.rootDir, args.preset) / "capture";
        } else {
            runArgs = {args.binary.string()};
            if (args.out.empty()) args.out = std::filesystem::current_path() / "capture";
        }
        runArgs.insert(runArgs.end(), args.gameArgs.begin(), args.gameArgs.end());
        const std::filesystem::path out = std::filesystem::absolute(args.out);
        const std::optional<CaptureRequest> request = parseCaptureRequest(args.frames + ":" + out.string());

        std::error_code ec;
        for (const std::uint64_t frame : request->frames) { // Stale files must not pass for this run's
            std::filesystem::remove(out / ("frame_" + std::to_string(frame) + ".png"), ec);
            std::filesystem::remove(out / ("frame_" + std::to_string(frame) + ".json"), ec);
        }
        setEnvironmentVariable("MGE_CAPTURE", args.frames + ":" + out.string());
        setEnvironmentVariable("MGE_CAPTURE_EXIT", "1");
        if (args.deterministic) setEnvironmentVariable("MGE_DETERMINISTIC", "1");
        if (!std::getenv("SDL_VIDEODRIVER")) setEnvironmentVariable("SDL_VIDEODRIVER", "offscreen");
        if (!std::getenv("SDL_AUDIODRIVER")) setEnvironmentVariable("SDL_AUDIODRIVER", "dummy");
        const int rc = runCommand(runArgs, workingDir);

        json::Value::Array files;
        bool missing = false;
        for (const std::uint64_t frame : request->frames) {
            const std::filesystem::path png = out / ("frame_" + std::to_string(frame) + ".png");
            const std::filesystem::path info = out / ("frame_" + std::to_string(frame) + ".json");
            json::Value::Object entry;
            entry["frame"] = double(frame);
            const bool exists = std::filesystem::exists(png) && std::filesystem::exists(info);
            entry["png"] = exists ? json::Value(png.string()) : json::Value();
            entry["json"] = exists ? json::Value(info.string()) : json::Value();
            missing = missing || !exists;
            files.emplace_back(std::move(entry));
        }
        json::Value::Object report;
        report["files"] = std::move(files);
        report["exitCode"] = rc;
        std::cout << json::write(report, 2) << '\n';
        if (missing) {
            std::cerr << "Error: some frames were not captured (did the game stop earlier, or does it lack "
                         "GpuModule?).\n";
            return rc != 0 ? rc : 1;
        }
        return rc;
    }

} // namespace mge::cli
