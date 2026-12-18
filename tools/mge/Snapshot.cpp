#include "Snapshot.h"

#include "Inspect.h"
#include "Process.h"

#include <mge/procgen/Image.h>
#include <mge/procgen/ImageDiff.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <optional>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string_view>

namespace mge::cli {

    namespace {
        const json::Value* member(const json::Value& object, std::string_view key) {
            return object.contains(key) ? &object[key] : nullptr;
        }

        bool validName(const std::string& name) {
            if (name.empty() || name.size() > 100 || name.front() == '.') return false;
            return std::all_of(name.begin(), name.end(), [](char c) {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                       c == '_' || c == '-' || c == '.';
            });
        }

        void printHelp() {
            std::cout
                << "Usage: mge snapshot [options] [-- <game arguments...>]\n\n"
                << "Runs the game offscreen with frame capture, compares every frame listed in\n"
                << "snapshots.json with snapshots/<name>.png and prints a JSON report.\n"
                << "Exit code 1 if any snapshot differs or is missing.\n\n"
                << "snapshots.json: [{\"name\": \"title\", \"frame\": 60, \"tolerance\": 2,\n"
                << "                  \"maxDifferentFraction\": 0.001, \"env\": {\"KEY\": \"value\"}}]\n"
                << "Entries with the same \"env\" share one run of the game.\n\n"
                << "Options:\n"
                << "  --spec <file>   Spec file (default: snapshots.json in the project or current dir)\n"
                << "  --update        Write the captured frames as the new goldens (also "
                   "MGE_UPDATE_GOLDEN=1)\n"
                << "  --out <dir>     Captures and diff images (default: snapshots/out next to the spec)\n"
                << "  --preset <p>    Build preset (default: dev)\n"
                << "  --binary <exe>  Run this executable instead of building the project\n"
                << "  -h, --help      Show this help message\n";
        }
    }

    bool parseSnapshotSpecs(const json::Value& value, std::vector<SnapshotSpec>& result, std::string& error) {
        result.clear();
        std::vector<SnapshotSpec> specs;
        if (!value.isArray()) {
            error = "snapshots.json must be an array of {\"name\", \"frame\"} objects";
            return false;
        }
        std::set<std::string> names;
        for (std::size_t i = 0; i < value.asArray().size(); i++) {
            const json::Value& entry = value.asArray()[i];
            const std::string where = "entry " + std::to_string(i);
            if (!entry.isObject()) {
                error = where + ": expected an object";
                return false;
            }
            SnapshotSpec spec;
            const json::Value* name = member(entry, "name");
            if (!name || !name->isString() || !validName(name->asString())) {
                error = where + ": \"name\" must be a file-name-safe string (letters, digits, _ - .)";
                return false;
            }
            spec.name = name->asString();
            const json::Value* frame = member(entry, "frame");
            if (!frame || !frame->isNumber() || frame->asNumber() < 1 ||
                frame->asNumber() != double(std::uint64_t(frame->asNumber()))) {
                error = where + " (" + spec.name + "): \"frame\" must be an integer ≥ 1";
                return false;
            }
            spec.frame = std::uint64_t(frame->asNumber());
            if (const json::Value* tolerance = member(entry, "tolerance")) {
                if (!tolerance->isNumber() || tolerance->asNumber() < 0 || tolerance->asNumber() > 255) {
                    error = where + " (" + spec.name + "): \"tolerance\" must be in [0, 255]";
                    return false;
                }
                spec.tolerance = int(tolerance->asNumber());
            }
            if (const json::Value* fraction = member(entry, "maxDifferentFraction")) {
                if (!fraction->isNumber() || fraction->asNumber() < 0 || fraction->asNumber() > 1) {
                    error = where + " (" + spec.name + "): \"maxDifferentFraction\" must be in [0, 1]";
                    return false;
                }
                spec.maxDifferentFraction = fraction->asNumber();
            }
            if (const json::Value* env = member(entry, "env")) {
                if (!env->isObject()) {
                    error = where + " (" + spec.name + "): \"env\" must be an object of strings";
                    return false;
                }
                for (const auto& [key, envValue] : env->asObject()) {
                    if (!envValue.isString() || key.empty() || key.find('=') != std::string::npos) {
                        error = where + " (" + spec.name + "): \"env\" must be an object of strings";
                        return false;
                    }
                    spec.env[key] = envValue.asString();
                }
            }
            if (!names.insert(spec.name).second) {
                error = where + ": duplicate name \"" + spec.name + "\"";
                return false;
            }
            specs.push_back(std::move(spec));
        }
        if (specs.empty()) {
            error = "snapshots.json lists no snapshots";
            return false;
        }
        result = std::move(specs);
        return true;
    }

    json::Value compareSnapshots(const std::vector<SnapshotSpec>& specs,
                                 const std::filesystem::path& captureDir,
                                 const std::filesystem::path& goldenDir, const std::filesystem::path& outDir,
                                 bool update) {
        std::error_code ec;
        std::filesystem::create_directories(outDir, ec);
        if (update) std::filesystem::create_directories(goldenDir, ec);
        bool allPassed = true;
        json::Value::Array results;
        for (const SnapshotSpec& spec : specs) {
            json::Value::Object result;
            result["name"] = spec.name;
            result["frame"] = double(spec.frame);
            const std::filesystem::path golden = goldenDir / (spec.name + ".png");
            const std::filesystem::path actualPath = outDir / (spec.name + ".png");
            const std::filesystem::path diffPath = outDir / (spec.name + ".diff.png");
            result["golden"] = golden.string();
            std::filesystem::remove(diffPath, ec); // A stale diff must not describe this run

            std::string error;
            const std::optional<Image> actual =
                readPng(captureDir / ("frame_" + std::to_string(spec.frame) + ".png"), &error);
            if (!actual) {
                result["status"] = "missing-capture";
                result["message"] =
                    "frame " + std::to_string(spec.frame) + " was not captured (" + error + ")";
                allPassed = false;
                results.emplace_back(std::move(result));
                continue;
            }
            writePng(*actual, actualPath, PngCompression::Deflate);
            result["actual"] = actualPath.string();
            if (update) {
                const bool written = writePng(*actual, golden, PngCompression::Deflate);
                result["status"] = written ? "updated" : "failed";
                if (!written) {
                    result["message"] = "cannot write " + golden.string();
                    allPassed = false;
                }
                results.emplace_back(std::move(result));
                continue;
            }
            const std::optional<Image> expected = readPng(golden, &error);
            if (!expected) {
                result["status"] = "missing-golden";
                result["message"] = "no golden image (" + error + "); create it with mge snapshot --update";
                allPassed = false;
                results.emplace_back(std::move(result));
                continue;
            }
            ImageDiffOptions options;
            options.channelTolerance = spec.tolerance;
            options.maxDifferentFraction = float(spec.maxDifferentFraction);
            const ImageDiffResult diff = diffImages(*expected, *actual, options);
            if (!diff.sameSize) {
                result["status"] = "size-mismatch";
                result["message"] = "golden is " + std::to_string(expected->width()) + "x" +
                                    std::to_string(expected->height()) + ", capture is " +
                                    std::to_string(actual->width()) + "x" + std::to_string(actual->height());
                allPassed = false;
                results.emplace_back(std::move(result));
                continue;
            }
            writePng(diff.diff, diffPath, PngCompression::Deflate);
            result["diff"] = diffPath.string();
            result["status"] = diff.passed ? "passed" : "failed";
            result["differentPixels"] = double(diff.differentPixels);
            result["differentFraction"] = double(diff.differentFraction);
            result["maxChannelDelta"] = diff.maxChannelDelta;
            result["meanAbsoluteError"] = diff.meanAbsoluteError;
            result["tolerance"] = spec.tolerance;
            result["maxDifferentFraction"] = spec.maxDifferentFraction;
            allPassed = allPassed && diff.passed;
            results.emplace_back(std::move(result));
        }
        json::Value::Object report;
        report["passed"] = allPassed;
        report["updated"] = update;
        report["snapshots"] = std::move(results);
        return report;
    }

    int cmdSnapshot(int argc, char* argv[]) {
        std::filesystem::path specPath, out, binary;
        std::string preset = "dev";
        bool update = false;
        std::vector<std::string> gameArgs;
        for (int i = 0; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--") {
                for (++i; i < argc; ++i) gameArgs.emplace_back(argv[i]);
                break;
            }
            const bool takesValue =
                arg == "--spec" || arg == "--out" || arg == "--preset" || arg == "--binary";
            if (takesValue && i + 1 >= argc) {
                std::cerr << "Error: " << arg << " requires a value.\n";
                return 2;
            }
            if (arg == "--help" || arg == "-h") {
                printHelp();
                return 0;
            } else if (arg == "--update") {
                update = true;
            } else if (arg == "--spec") {
                specPath = argv[++i];
            } else if (arg == "--out") {
                out = argv[++i];
            } else if (arg == "--preset") {
                preset = argv[++i];
            } else if (arg == "--binary") {
                binary = argv[++i];
            } else {
                std::cerr << "Error: unknown option '" << arg << "' (use '--' for game arguments).\n";
                return 2;
            }
        }

        if (const char* env = std::getenv("MGE_UPDATE_GOLDEN"); env && std::string_view(env) == "1")
            update = true;
        GameRun run;
        if (const int rc = prepareGameRun(binary, preset, gameArgs, run); rc != 0) return rc;
        if (specPath.empty())
            specPath = (run.projectRoot.empty() ? std::filesystem::current_path() : run.projectRoot) /
                       "snapshots.json";
        specPath = std::filesystem::absolute(specPath);
        std::ifstream in(specPath, std::ios::binary);
        if (!in) {
            std::cerr << "Error: cannot read " << specPath.string() << ".\n";
            return 2;
        }
        std::stringstream text;
        text << in.rdbuf();
        const json::ParseResult parsed = json::parse(text.str());
        std::vector<SnapshotSpec> specs;
        std::string error;
        if (!parsed) {
            std::cerr << "Error: " << specPath.string() << ": " << parsed.error << '\n';
            return 2;
        }
        if (!parseSnapshotSpecs(*parsed.value, specs, error)) {
            std::cerr << "Error: " << specPath.string() << ": " << error << ".\n";
            return 2;
        }

        const std::filesystem::path goldenDir = specPath.parent_path() / "snapshots";
        if (out.empty()) out = goldenDir / "out";
        out = std::filesystem::absolute(out).lexically_normal();
        // One game run per distinct environment, in spec order
        std::vector<std::vector<SnapshotSpec>> groups;
        for (const SnapshotSpec& spec : specs) {
            auto group = std::find_if(groups.begin(), groups.end(), [&](const std::vector<SnapshotSpec>& g) {
                return g.front().env == spec.env;
            });
            if (group == groups.end())
                groups.emplace_back(1, spec);
            else
                group->push_back(spec);
        }
        json::Value::Array results;
        bool passed = true;
        int exitCode = 0;
        for (std::size_t g = 0; g < groups.size(); g++) {
            std::set<std::uint64_t> frameSet;
            for (const SnapshotSpec& spec : groups[g]) frameSet.insert(spec.frame);
            std::string frames;
            for (const std::uint64_t frame : frameSet)
                frames += (frames.empty() ? "" : ",") + std::to_string(frame);
            std::map<std::string, std::optional<std::string>> saved;
            for (const auto& [key, value] : groups[g].front().env) {
                const char* previous = std::getenv(key.c_str());
                saved[key] = previous ? std::optional<std::string>(previous) : std::nullopt;
                setEnvironmentVariable(key, value);
            }
            const std::filesystem::path captureDir = out / "capture" / std::to_string(g);
            const CaptureRun capture = runCapture(run, frames, captureDir, true);
            for (const auto& [key, previous] : saved) {
                if (previous)
                    setEnvironmentVariable(key, *previous);
                else
                    unsetEnvironmentVariable(key);
            }
            if (capture.exitCode != 0 && exitCode == 0) exitCode = capture.exitCode;
            const json::Value report = compareSnapshots(groups[g], captureDir, goldenDir, out, update);
            passed = passed && report.boolean("passed");
            for (const json::Value& entry : report["snapshots"].asArray()) results.push_back(entry);
        }
        json::Value::Object report;
        report["passed"] = passed && exitCode == 0;
        report["updated"] = update;
        report["exitCode"] = exitCode;
        report["snapshots"] = std::move(results);
        std::cout << json::write(report, 2) << '\n';
        if (exitCode != 0) {
            std::cerr << "Error: the game exited with code " << exitCode << ".\n";
            return 1;
        }
        return passed ? 0 : 1;
    }

} // namespace mge::cli
