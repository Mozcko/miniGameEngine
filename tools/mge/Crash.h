#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace mge::cli {

    // mge crash <report | folder> [--binary exe] (#539)
    int cmdCrash(int argc, char* argv[]);

    // A line of the stack of a report: "  3 /path/of/the/program +0x1234 name"
    struct CrashFrame {
        int index = 0;
        std::string module;
        std::uint64_t offset = 0;
        std::string name; // As the linker knows it; often empty
    };
    std::optional<CrashFrame> parseCrashFrame(const std::string& line);

    // What `addr2line -Cfipa` said, by address: "function at file:line" for each, the innermost inlined one
    // first
    std::vector<std::vector<std::string>> parseAddr2line(const std::string& output);

    // The report with functions and lines in its stack, where the program or library is there and has them.
    // binary: read instead of the program, for one that was shipped without debug information.
    std::string symbolizeCrashReport(const std::string& report, const std::filesystem::path& binary = {});

} // namespace mge::cli
