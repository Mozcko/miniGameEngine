#include "Crash.h"

#include "Process.h"

#include <mge/core/CrashReport.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>

namespace mge::cli {

    namespace {
        void printHelp() {
            std::cout
                << "Usage: mge crash <report | folder> [options]\n\n"
                << "Prints a crash report (installCrashReports, or MGE_CRASH_DIR=<folder>) with the "
                   "functions "
                   "and\n"
                << "lines of its stack. Of a folder, the newest one. It needs addr2line (binutils) and the "
                   "program\n"
                << "that crashed, built with debug information (-g; the dev preset has it).\n\n"
                << "Options:\n"
                << "  --binary <exe> The same build with debug information, if the game was shipped without\n"
                << "  -h, --help     Show this help message\n";
        }

        std::string hex(std::uint64_t value) {
            std::ostringstream text;
            text << "0x" << std::hex << value;
            return text.str();
        }

        // The report's own functions, on top of those of the game
        bool isReporter(const std::string& place) {
            return place.find("CrashReport.cpp") != std::string::npos ||
                   place.rfind("__GI___sigaction", 0) == 0 ||
                   place.rfind("__restore_rt", 0) == 0; // How Linux calls it
        }
    } // namespace

    std::optional<CrashFrame> parseCrashFrame(const std::string& line) {
        const std::size_t start = line.find_first_not_of(' ');
        if (start == std::string::npos || start == 0 ||
            !std::isdigit(static_cast<unsigned char>(line[start])))
            return std::nullopt;
        const std::size_t space = line.find(' ', start);
        const std::size_t plus = line.rfind(" +0x"); // The path may have spaces
        if (space == std::string::npos || plus == std::string::npos || plus <= space) return std::nullopt;
        CrashFrame frame;
        const std::string offset = line.substr(plus + 4, line.find(' ', plus + 4) - plus - 4);
        if (offset.empty() || offset.size() > 16 ||
            !std::all_of(offset.begin(), offset.end(), [](unsigned char c) { return std::isxdigit(c) != 0; }))
            return std::nullopt;
        frame.index = std::atoi(line.c_str() + start);
        frame.module = line.substr(space + 1, plus - space - 1);
        frame.offset = std::stoull(offset, nullptr, 16);
        if (const std::size_t name = plus + 4 + offset.size() + 1; name < line.size())
            frame.name = line.substr(name);
        return frame;
    }

    std::vector<std::vector<std::string>> parseAddr2line(const std::string& output) {
        std::vector<std::vector<std::string>> places;
        std::istringstream lines(output);
        for (std::string line; std::getline(lines, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            constexpr std::string_view kInlined = " (inlined by) ";
            if (line.rfind("0x", 0) == 0) {
                places.emplace_back();
                const std::size_t colon = line.find(": ");
                if (colon != std::string::npos) places.back().push_back(line.substr(colon + 2));
            } else if (!places.empty() && line.rfind(kInlined, 0) == 0) {
                places.back().push_back(line.substr(kInlined.size()));
            }
        }
        for (auto& place : places)
            for (std::string& text : place)
                for (const std::string_view unknown :
                     {" at ??:?", " at :?"}) // The name is known, but not the line
                    if (text.size() > unknown.size() &&
                        text.compare(text.size() - unknown.size(), unknown.size(), unknown) == 0)
                        text.resize(text.size() - unknown.size());
        for (auto& place : places)
            place.erase(std::remove_if(place.begin(), place.end(),
                                       [](const std::string& text) { return text.rfind("??", 0) == 0; }),
                        place.end());
        return places;
    }

    std::string symbolizeCrashReport(const std::string& report, const std::filesystem::path& binary) {
        std::vector<std::string> lines;
        std::istringstream text(report);
        for (std::string line; std::getline(text, line);) lines.push_back(line);

        // Only the lines after "Stack:" up to the next empty one
        const auto stack = std::find(lines.begin(), lines.end(), "Stack:");
        const auto end = std::find(stack, lines.end(), "");
        std::map<std::string, std::vector<CrashFrame>> modules;
        std::string program; // Where main is: the last frame that isn't of a library
        for (auto line = stack; line != end; ++line) {
            if (auto frame = parseCrashFrame(*line)) {
                if (frame->module.find(".so") == std::string::npos) program = frame->module;
                modules[frame->module].push_back(*frame);
            }
        }

        std::map<int, std::vector<std::string>> places;
        for (const auto& [module, frames] : modules) {
            const bool isProgram = module == program;
            const std::filesystem::path file =
                isProgram && !binary.empty() ? binary : std::filesystem::path(module);
            std::error_code error;
            if (!std::filesystem::is_regular_file(file, error)) continue;
            std::vector<std::string> command{"addr2line", "-Cfipa", "-e", file.string()};
            // They are return addresses: the call is before them
            for (const CrashFrame& frame : frames)
                command.push_back(hex(frame.offset > 0 ? frame.offset - 1 : 0));
            std::string output;
            if (runCommandCapture(command, output) != 0) continue;
            const auto parsed = parseAddr2line(output);
            for (std::size_t i = 0; i < std::min(parsed.size(), frames.size()); i++)
                places[frames[i].index] = parsed[i];
        }

        std::string out;
        for (auto line = lines.begin(); line != lines.end(); ++line) {
            const auto frame = line > stack && line < end ? parseCrashFrame(*line) : std::nullopt;
            const auto place = frame ? places.find(frame->index) : places.end();
            if (place == places.end() || place->second.empty()) {
                out += *line + "\n";
                continue;
            }
            if (isReporter(place->second.front())) continue;
            std::string number = std::to_string(frame->index);
            if (number.size() < 3) number.insert(0, 3 - number.size(), ' ');
            out += number + " " + place->second.front() + "\n";
            for (std::size_t i = 1; i < place->second.size(); i++)
                out += "      in " + place->second[i] + "\n";
        }
        return out;
    }

    int cmdCrash(int argc, char* argv[]) {
        std::filesystem::path report;
        std::filesystem::path binary;
        for (int i = 0; i < argc; i++) {
            const std::string arg = argv[i];
            if (arg == "-h" || arg == "--help") {
                printHelp();
                return 0;
            }
            if (arg == "--binary") {
                if (i + 1 >= argc) {
                    std::cerr << "Error: --binary requires a value.\n";
                    return 1;
                }
                binary = argv[++i];
            } else if (arg.rfind('-', 0) == 0 || !report.empty()) {
                std::cerr << "Error: unexpected argument '" << arg << "'.\n";
                return 1;
            } else {
                report = arg;
            }
        }
        if (report.empty()) {
            printHelp();
            return 1;
        }
        std::error_code error;
        if (!binary.empty() && !std::filesystem::is_regular_file(binary, error)) {
            std::cerr << "Error: there is no " << binary.string() << ".\n";
            return 1;
        }
        if (std::filesystem::is_directory(report, error)) {
            const auto reports = findCrashReports(report);
            if (reports.empty()) {
                std::cout << "No crash reports in " << report.string() << ".\n";
                return 0;
            }
            report = reports.front();
            std::cout << report.string() << "\n\n";
        }
        std::ifstream in(report, std::ios::binary);
        if (!in) {
            std::cerr << "Error: can't read " << report.string() << ".\n";
            return 1;
        }
        std::ostringstream text;
        text << in.rdbuf();
        const bool canSymbolize = commandExists("addr2line");
        if (!canSymbolize)
            std::cerr << "Note: addr2line isn't installed (binutils): the stack stays as addresses.\n";
        std::cout << (canSymbolize ? symbolizeCrashReport(text.str(), binary) : text.str());
        return 0;
    }

} // namespace mge::cli
