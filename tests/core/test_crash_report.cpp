#include <doctest/doctest.h>
#include <mge/core/CrashReport.h>
#include <mge/core/Log.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace mge;
namespace fs = std::filesystem;

namespace {
    struct Folder {
        fs::path path = fs::temp_directory_path() /
                        ("mge-crash-" + std::to_string(reinterpret_cast<std::uintptr_t>(this) >> 4) + "-" +
                         std::to_string(std::rand())); // NOLINT(cert-msc50-cpp)
        Folder() { fs::remove_all(path); }
        ~Folder() {
            std::error_code error;
            fs::remove_all(path, error);
        }
    };

    std::string readText(const fs::path& path) {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    }

    bool has(const std::string& text, const std::string& part) {
        return text.find(part) != std::string::npos;
    }

    // Of a child that dies like that. Its reports, the newest first.
    std::vector<fs::path> crash(const Folder& folder, const std::string& how, int& exitCode) {
#ifdef _WIN32
        const std::string quiet = " 2>NUL\"";
        const std::string start = "\"";
#else
        const std::string quiet = " 2>/dev/null";
        const std::string start;
#endif
        const std::string command = start + "\"" MGE_CRASH_CHILD "\" \"" +
                                    (folder.path / "a" / "crashes").string() + "\" " + how + quiet;
        exitCode = std::system(command.c_str());
        return findCrashReports(folder.path / "a" / "crashes");
    }
} // namespace

TEST_CASE("crash reports: a program that dies leaves the reason, the stack, notes and messages (#539)") {
    struct Death {
        const char* how;
        const char* reason;
    };
#ifdef _WIN32
    const Death deaths[] = {{"memory", "invalid memory access"}, {"abort", "abort()"},
                            {"throw", "the bridge is out"},      {"stack", "stack overflow"},
                            {"thread", "invalid memory access"}, {"fatal", "fatal error: no more disk"}};
#else
    const Death deaths[] = {{"memory", "invalid memory access"},
                            {"abort", "SIGABRT"},
                            {"throw", "exception that nobody caught: the bridge is out"},
                            {"stack", "invalid memory access"},
                            {"thread", "invalid memory access"},
                            {"fatal", "fatal error: no more disk"}};
#endif
    for (const Death& death : deaths) {
        CAPTURE(death.how);
        const Folder folder;
        int exitCode = 0;
        const auto reports = crash(folder, death.how, exitCode);
        CHECK(exitCode != 0); // It still dies
        REQUIRE(reports.size() == 1);
        const std::string text = readText(reports.front());
        CAPTURE(text);
        CHECK(has(text, "Crash report of Child 1.0"));
        CHECK(has(text, death.reason));
        CHECK(has(text, "Build: miniGameEngine "));
        CHECK(has(text, "level: The Cave\n"));
        CHECK(!has(text, "level: first"));
        CHECK(has(text, "seed: 42\n"));
        CHECK(has(text, "[INFO] [Child] message 99\n"));
        CHECK(has(text, "message 50\n"));
        CHECK(!has(text, "message 20\n")); // Only the last ones
#if defined(__GLIBC__) || defined(__APPLE__) || defined(_WIN32)
        CHECK(has(text, "mge_crash_child")); // The stack has the program
        CHECK(has(text, " +0x"));
#endif
    }
}

TEST_CASE("crash reports: nothing is written, not even the folder, if nothing happens or they were removed") {
    int exitCode = 0;
    const Folder folder;
    CHECK(crash(folder, "nothing", exitCode).empty());
    CHECK(exitCode == 0);
    CHECK(crash(folder, "removed", exitCode).empty());
    CHECK(exitCode != 0);
    CHECK(!fs::exists(folder.path));
}

TEST_CASE("crash reports: written by the game, and only the newest are kept") {
    const Folder folder;
    CHECK(!installCrashReports({}));
    CHECK(writeCrashReport("not installed").empty());
    fs::create_directories(folder.path);
    for (const char* name : {"crash-20200101-000000-1-00.txt", "crash-20210101-000000-1-00.txt", "notes.txt"})
        std::ofstream(folder.path / name) << "old";

    CrashReportSettings settings{folder.path, "Test", 1};
    settings.signals = false; // Those of doctest stay
    REQUIRE(installCrashReports(settings));
    CHECK(crashReportsInstalled());
    CHECK(!fs::exists(folder.path / "crash-20200101-000000-1-00.txt"));
    CHECK(fs::exists(folder.path / "crash-20210101-000000-1-00.txt"));
    CHECK(fs::exists(folder.path / "notes.txt"));

    setCrashNote("test", "a\nb");
    const fs::path report = writeCrashReport("first line\nsecond line");
    setCrashNote("test", "");
    const fs::path second = writeCrashReport("again");
    REQUIRE(!report.empty());
    CHECK(has(readText(report), "Reason: first line\nsecond line\n"));
    CHECK(has(readText(report), "test: a b\n"));
    CHECK(!has(readText(second), "test: "));
    CHECK(findCrashReports(folder.path).size() == 3);
    CHECK(findCrashReports(folder.path).front().filename() == second.filename());
    removeCrashReports();
    CHECK(!crashReportsInstalled());
    CHECK(findCrashReports(folder.path / "none").empty());
}
