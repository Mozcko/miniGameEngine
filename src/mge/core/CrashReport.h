#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Crash reports (#539): when the program dies, or at the first MGE_LOG_FATAL, a text file with the reason,
// the stack, the last log messages, the build and the notes of the game. Off until installCrashReports().
// `mge crash <file>` (Linux) turns the addresses of the stack into functions and lines.
namespace mge {

    struct CrashReportSettings {
        // Created when there is something to write. Usually userDataPath("Studio", "Game") / "crashes".
        std::filesystem::path directory;
        std::string application; // "Name 1.2", at the top of the report
        int maxReports = 10;     // The oldest ones are deleted at the start. 0: all are kept
        // Signals (invalid memory, division by zero, abort…) and, on Windows, unhandled exceptions of the
        // system. Off: C++ exceptions that nobody catches and fatal messages only, for a host with handlers
        // of its own.
        bool signals = true;
    };

    // As early as possible, on the main thread. Again: with other settings. The handlers that were there
    // before are called after the report, so debuggers, sanitizers and core dumps go on working. False if
    // directory is empty. MGE_CRASH_DIR=<dir> does it for any game (Application), and wins over `directory`.
    bool installCrashReports(const CrashReportSettings& settings);
    void removeCrashReports();
    bool crashReportsInstalled();

    // A line of the report, for what helps to understand it: the level, the seed, the graphics card. Up to 32
    // keys; an empty value removes one. Works before installing too.
    void setCrashNote(std::string_view key, std::string_view value);

    // Writes a report now, for errors that the game catches itself. Empty path: not installed, or it failed.
    std::filesystem::path writeCrashReport(std::string_view reason);

    // Those in a directory, the newest first: to tell the player that the game crashed and where the file is
    std::vector<std::filesystem::path> findCrashReports(const std::filesystem::path& directory);

} // namespace mge
