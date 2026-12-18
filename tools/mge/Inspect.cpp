#include "Inspect.h"

#include "Commands.h"
#include "Process.h"
#include "Project.h"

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

} // namespace mge::cli
