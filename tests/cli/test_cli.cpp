#include <doctest/doctest.h>

#include "Colors.h"
#include "Commands.h"
#include "Crash.h"
#include "Doctor.h"
#include "Inspect.h"
#include "Process.h"
#include "Project.h"
#include "Replay.h"

#include <filesystem>
#include <mge/core/AssetPack.h>
#include <mge/core/Json.h>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace mge::cli;
namespace json = mge::json;

TEST_CASE("cli: project name validation") {
    std::string error;

    // Valid names
    CHECK(validateProjectName("space_shooter", error));
    CHECK(error.empty());
    CHECK(validateProjectName("pong", error));
    CHECK(validateProjectName("arcade_2d", error));
    CHECK(validateProjectName("game123", error));
    CHECK(validateProjectName("x", error));

    // Invalid names
    CHECK_FALSE(validateProjectName("", error));
    CHECK_FALSE(error.empty());

    CHECK_FALSE(validateProjectName("1game", error));
    CHECK_FALSE(validateProjectName("_game", error));
    CHECK_FALSE(validateProjectName("MyGame", error));
    CHECK_FALSE(validateProjectName("space-shooter", error));
    CHECK_FALSE(validateProjectName("game with space", error));
    CHECK_FALSE(validateProjectName("game$special", error));

    // Reserved names
    CHECK_FALSE(validateProjectName("sandbox", error));
    CHECK_FALSE(validateProjectName("run", error));
    CHECK_FALSE(validateProjectName("mge_core", error));
    CHECK_FALSE(validateProjectName("tools", error));
    CHECK_FALSE(validateProjectName("cmake", error));
}

TEST_CASE("cli: converting names to PascalCase and Title Case") {
    CHECK(toPascalCase("space_shooter") == "SpaceShooter");
    CHECK(toTitleCase("space_shooter") == "Space Shooter");

    CHECK(toPascalCase("pong") == "Pong");
    CHECK(toTitleCase("pong") == "Pong");

    CHECK(toPascalCase("arcade_plane_2d") == "ArcadePlane2d");
    CHECK(toTitleCase("arcade_plane_2d") == "Arcade Plane 2d");

    CHECK(toPascalCase("a_b_c") == "ABC");
    CHECK(toTitleCase("a_b_c") == "A B C");
}

TEST_CASE("cli: text template rendering") {
    std::string templateStr =
        "class @GAME_CLASS@ : public App {}; // @GAME_NAME@ - @GAME_TITLE@ (v@MGE_VERSION@)";
    std::string rendered = renderTemplateString(templateStr, "demo_game", "DemoGame", "Demo Game", "0.9.0");

    CHECK(rendered == "class DemoGame : public App {}; // demo_game - Demo Game (v0.9.0)");
}

TEST_CASE("cli: parseLanguage and languageToString") {
    ProjectLanguage lang = ProjectLanguage::Cpp;
    CHECK(parseLanguage("cpp", lang));
    CHECK(lang == ProjectLanguage::Cpp);
    CHECK(languageToString(lang) == "cpp");

    CHECK(parseLanguage("c++", lang));
    CHECK(lang == ProjectLanguage::Cpp);

    CHECK(parseLanguage("c", lang));
    CHECK(lang == ProjectLanguage::C);
    CHECK(languageToString(lang) == "c");

    CHECK(parseLanguage("C", lang));
    CHECK(lang == ProjectLanguage::C);

    CHECK(parseLanguage("python", lang));
    CHECK(lang == ProjectLanguage::Python);
    CHECK(languageToString(lang) == "python");

    CHECK(parseLanguage("py", lang));
    CHECK(lang == ProjectLanguage::Python);

    CHECK_FALSE(parseLanguage("rust", lang));
    CHECK_FALSE(parseLanguage("java", lang));
}

TEST_CASE("cli: template validation by language") {
    std::string err;
    // Cpp: 3d, 2d, headless, window
    CHECK(validateLanguageTemplate(ProjectLanguage::Cpp, "3d", err));
    CHECK(validateLanguageTemplate(ProjectLanguage::Cpp, "2d", err));
    CHECK(validateLanguageTemplate(ProjectLanguage::Cpp, "headless", err));
    CHECK(validateLanguageTemplate(ProjectLanguage::Cpp, "window", err));
    CHECK_FALSE(validateLanguageTemplate(ProjectLanguage::Cpp, "isometric", err));

    // C: 3d, headless
    CHECK(validateLanguageTemplate(ProjectLanguage::C, "3d", err));
    CHECK(validateLanguageTemplate(ProjectLanguage::C, "headless", err));
    CHECK_FALSE(validateLanguageTemplate(ProjectLanguage::C, "2d", err));
    CHECK(err.find("not valid for C") != std::string::npos);

    // Python: 3d, 2d
    CHECK(validateLanguageTemplate(ProjectLanguage::Python, "3d", err));
    CHECK(validateLanguageTemplate(ProjectLanguage::Python, "2d", err));
    CHECK_FALSE(validateLanguageTemplate(ProjectLanguage::Python, "headless", err));
    CHECK(err.find("not valid for Python") != std::string::npos);
}

TEST_CASE("cli: project detection") {
    std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "mge_test_proj_detect";
    std::filesystem::remove_all(tempDir);
    std::filesystem::create_directories(tempDir);
    // detectProject returns canonical paths (on macOS /var is a symlink to /private/var)
    tempDir = std::filesystem::canonical(tempDir);

    // Without a project file
    auto infoEmpty = detectProject(tempDir);
    CHECK(infoEmpty.type == ProjectType::None);

    // With an mge.project file
    {
        std::ofstream proj(tempDir / "mge.project");
        proj << "name=test_game\n";
        proj << "template=2d\n";
    }

    auto infoProj = detectProject(tempDir);
    CHECK(infoProj.type == ProjectType::GameProject);
    CHECK(infoProj.name == "test_game");
    CHECK(infoProj.templateType == "2d");
    CHECK(infoProj.rootDir == tempDir);
    CHECK(infoProj.language == ProjectLanguage::Cpp);

    // Search from a nested subdirectory
    std::filesystem::path subDir = tempDir / "src" / "deep";
    std::filesystem::create_directories(subDir);

    auto infoSub = detectProject(subDir);
    CHECK(infoSub.type == ProjectType::GameProject);
    CHECK(infoSub.name == "test_game");
    CHECK(infoSub.templateType == "2d");
    CHECK(infoSub.rootDir == tempDir);

    // With mge.project specifying language=python
    {
        std::ofstream proj(tempDir / "mge.project");
        proj << "name=py_game\n";
        proj << "template=2d\n";
        proj << "language=python\n";
    }
    auto infoPy = detectProject(tempDir);
    CHECK(infoPy.type == ProjectType::GameProject);
    CHECK(infoPy.language == ProjectLanguage::Python);

    // With mge.project specifying language=c
    {
        std::ofstream proj(tempDir / "mge.project");
        proj << "name=c_game\n";
        proj << "template=3d\n";
        proj << "language=c\n";
    }
    auto infoC = detectProject(tempDir);
    CHECK(infoC.type == ProjectType::GameProject);
    CHECK(infoC.language == ProjectLanguage::C);

    std::filesystem::remove_all(tempDir);
}

TEST_CASE("cli: doctor diagnostics") {
    auto items = runDoctorChecks();
    CHECK(items.size() == 7);

    bool foundCompiler = false;
    bool foundCmake = false;
    bool foundNinja = false;
    bool foundSdl3 = false;
    bool foundGlslang = false;
    bool foundVulkan = false;
    bool foundGlm = false;

    for (const auto& item : items) {
        if (item.name == "C++ Compiler") {
            foundCompiler = true;
            CHECK(item.required);
        } else if (item.name == "CMake") {
            foundCmake = true;
            CHECK(item.required);
        } else if (item.name == "Ninja") {
            foundNinja = true;
            CHECK_FALSE(item.required); // Ninja is optional
        } else if (item.name == "SDL3") {
            foundSdl3 = true;
            CHECK(item.required);
        } else if (item.name == "glslang") {
            foundGlslang = true;
            CHECK(item.required);
        } else if (item.name == "Vulkan Loader & ICD") {
            foundVulkan = true;
            CHECK(item.required);
        } else if (item.name == "GLM Headers") {
            foundGlm = true;
            CHECK(item.required);
        }
    }

    CHECK(foundCompiler);
    CHECK(foundCmake);
    CHECK(foundNinja);
    CHECK(foundSdl3);
    CHECK(foundGlslang);
    CHECK(foundVulkan);
    CHECK(foundGlm);
}

TEST_CASE("cli: doctor --json prints one parseable object with the text-mode checks (#345)") {
    const auto items = runDoctorChecks();
    const json::ParseResult parsed = json::parse(doctorJson(items));
    REQUIRE(parsed);
    const json::Value& report = *parsed.value;
    CHECK(report["ok"].asBool() == doctorChecksPassed(items));
    REQUIRE(report["checks"].size() == items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        const json::Value& check = report["checks"][i];
        CHECK(check["name"].asString() == items[i].name);
        CHECK(check["ok"].asBool() == items[i].ok);
        CHECK(check["required"].asBool() == items[i].required);
        CHECK(check["detail"].asString() == items[i].detail);
        CHECK(check["hint"].asString() == items[i].hint);
    }

    // The command itself: stdout holds the JSON only, and "ok" matches the exit code
    std::ostringstream captured;
    std::streambuf* old = std::cout.rdbuf(captured.rdbuf());
    char doctor[] = "--json";
    char* argv[] = {doctor};
    const int rc = cmdDoctor(1, argv);
    std::cout.rdbuf(old);
    const json::ParseResult reparsed = json::parse(captured.str());
    REQUIRE(reparsed); // nothing but the JSON object (and its newline) on stdout
    const json::Value& printed = *reparsed.value;
    CHECK(printed["ok"].asBool() == (rc == 0));
    CHECK(printed["checks"].size() == items.size());
}

TEST_CASE("cli: doctorChecksPassed ignores optional failures") {
    std::vector<DoctorItem> items(2);
    items[0].ok = true;
    items[1].required = false;
    CHECK(doctorChecksPassed(items));
    items[1].required = true;
    CHECK_FALSE(doctorChecksPassed(items));
    const json::ParseResult parsed = json::parse(doctorJson(items));
    REQUIRE(parsed);
    CHECK_FALSE((*parsed.value)["ok"].asBool(true));
}

TEST_CASE("cli: process execution and output capture") {
    CHECK(commandExists("cmake"));
    CHECK_FALSE(commandExists("comando_que_definitivamente_no_existe_12345"));

    std::string out;
    int rc = runCommandCapture({"cmake", "-E", "echo", "mge_cli_test_output"}, out);
    CHECK(rc == 0);
    CHECK(out.find("mge_cli_test_output") != std::string::npos);

    // Arguments containing spaces are preserved without shell splitting
    std::string spacedOut;
    int spacedRc = runCommandCapture({"cmake", "-E", "echo", "hello world from mge"}, spacedOut);
    CHECK(spacedRc == 0);
    CHECK(spacedOut.find("hello world from mge") != std::string::npos);
}

TEST_CASE("cli: Python doctor diagnostics") {
    auto items = runPythonDoctorChecks();
    CHECK(items.size() == 4);
    CHECK(items[0].name.find("Python") != std::string::npos);
    CHECK(items[1].name == "pip");
    CHECK(items[2].name == "venv");
    CHECK(items[3].name.find("mge") != std::string::npos);
}

TEST_CASE("cli: minimum version validation by language") {
    std::string err;
    CHECK_FALSE(validateLanguageVersion(ProjectLanguage::C, "0.9.0", err));
    CHECK(err.find("1.0.0") != std::string::npos);
    CHECK_FALSE(validateLanguageVersion(ProjectLanguage::Python, "0.9.9", err));
    CHECK(err.find("1.0.0") != std::string::npos);

    CHECK(validateLanguageVersion(ProjectLanguage::C, "1.0.0", err));
    CHECK(validateLanguageVersion(ProjectLanguage::Python, "1.0.0", err));
    CHECK(validateLanguageVersion(ProjectLanguage::Python, "1.2.0", err));
    CHECK(validateLanguageVersion(ProjectLanguage::Cpp, "0.9.0", err));

    NewProjectOptions opts;
    opts.name = "bad_ver_c";
    opts.language = ProjectLanguage::C;
    opts.templateName = "3d";
    opts.targetDir = std::filesystem::temp_directory_path() / "mge_test_bad_ver_c";
    opts.noGit = true;
    opts.git = false;
    opts.vscode = false;
    opts.pinnedVersion = "0.9.0";
    std::filesystem::remove_all(opts.targetDir);

    std::string msg;
    CHECK(createNewProject(opts, "", msg) == 1);
    CHECK(msg.find("1.0.0") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(opts.targetDir));
}

TEST_CASE("cli: mge pack writes an archive and lists it (#219)") {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "mge_test_pack";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "assets" / "sounds");
    std::ofstream(dir / "assets" / "sounds" / "jump.wav", std::ios::binary) << "RIFF";
    std::ofstream(dir / "assets" / "level.txt", std::ios::binary) << "####";
    const std::string source = (dir / "assets").string();
    const std::string output = (dir / "game.pak").string();
    {
        std::string a0 = source, a1 = "-o", a2 = output;
        char* argv[] = {a0.data(), a1.data(), a2.data()};
        CHECK(mge::cli::cmdPack(3, argv) == 0);
    }
    const std::unique_ptr<mge::AssetPack> pack = mge::AssetPack::open(dir / "game.pak");
    REQUIRE(pack);
    CHECK(pack->paths() == std::vector<std::string>{"level.txt", "sounds/jump.wav"});
    {
        std::string a0 = "--list", a1 = output;
        char* argv[] = {a0.data(), a1.data()};
        CHECK(mge::cli::cmdPack(2, argv) == 0);
    }
    {
        std::string a0 = (dir / "missing").string(), a1 = "-o", a2 = output;
        char* argv[] = {a0.data(), a1.data(), a2.data()};
        CHECK(mge::cli::cmdPack(3, argv) == 1);
    }
    {
        std::string a0 = "--bogus";
        char* argv[] = {a0.data()};
        CHECK(mge::cli::cmdPack(1, argv) == 1);
    }
    std::filesystem::remove_all(dir);
}

TEST_CASE("cli: frames of a crash report, and what addr2line says of them (#539)") {
    const auto frame = parseCrashFrame("  7 /home/a b/game +0x1a2b _ZN4game3runEv");
    REQUIRE(frame);
    CHECK(frame->index == 7);
    CHECK(frame->module == "/home/a b/game");
    CHECK(frame->offset == 0x1a2b);
    CHECK(frame->name == "_ZN4game3runEv");
    CHECK(parseCrashFrame(" 12 C:\\game.exe +0x10")->offset == 0x10);
    CHECK(!parseCrashFrame("  3 ? 0x1234"));
    CHECK(!parseCrashFrame("seed: 42"));
    CHECK(!parseCrashFrame(""));

    const auto places = parseAddr2line("0x0000000000001234: fly() at /src/Bird.cpp:10\n"
                                       " (inlined by) Game::update(float) at /src/Game.cpp:77\n"
                                       "0x0000000000005678: ?? ??:0\n0x0000000000009abc: _start at ??:?\n");
    REQUIRE(places.size() == 3);
    CHECK(places[2] == std::vector<std::string>{"_start"});
    CHECK(places[0] ==
          std::vector<std::string>{"fly() at /src/Bird.cpp:10", "Game::update(float) at /src/Game.cpp:77"});
    CHECK(places[1].empty());

    const std::string report =
        "Reason: signal 11\n\nStack:\n  0 /nowhere/game +0x12 main\n\nLast messages:\n[0.1] hi\n";
    CHECK(symbolizeCrashReport(report) == report); // As it is without the program
}

TEST_CASE("cli: arguments of mge replay (#537)") {
    const auto parse = [](std::vector<std::string> list, ReplayArgs& args, std::string& error) {
        std::vector<char*> argv;
        for (std::string& text : list) argv.push_back(text.data());
        return parseReplayArgs(int(argv.size()), argv.data(), args, error);
    };
    ReplayArgs args;
    std::string error;
    CHECK(parse({"bug.replay", "--show", "--binary", "build/game", "--", "--level", "3"}, args, error));
    CHECK(args.file == "bug.replay");
    CHECK(args.show);
    CHECK(!args.record);
    CHECK(args.binary == "build/game");
    CHECK(args.gameArgs == std::vector<std::string>{"--level", "3"});
    ReplayArgs other;
    CHECK(!parse({"--record"}, other, error));
    CHECK(!parse({"a.replay", "b.replay"}, other, error));
    CHECK(!parse({"a.replay", "--preset"}, other, error));
}

TEST_CASE("cli: inspect summary of an inspection file (#360)") {
    const mge::json::ParseResult parsed = mge::json::parse(R"({
        "format": "mge-inspect", "version": 1, "frame": 120,
        "world": {"entityCount": 4, "truncated": false, "componentCounts": {"Transform": 4, "Camera": 1}},
        "profiler": [
            {"name": "frame", "depth": 0, "lastMs": 2, "meanMs": 2.5, "maxMs": 4, "calls": 1},
            {"name": "update", "depth": 1, "lastMs": 1, "meanMs": 1.25, "maxMs": 2, "calls": 1},
            {"name": "render", "depth": 1, "lastMs": 0.5, "meanMs": 0.75, "maxMs": 1, "calls": 1}],
        "modules": ["Platform", "Gpu"],
        "sections": {"render": {"drawCalls": 12}}})");
    REQUIRE(parsed);
    const std::string summary = inspectSummary(*parsed.value, 2);
    CHECK(summary.find("Frame 120 | modules: Platform Gpu") != std::string::npos);
    CHECK(summary.find("Entities: 4") != std::string::npos);
    CHECK(summary.find("  Camera: 1") != std::string::npos);
    CHECK(summary.find("  frame: 2.500 / 4.000, 1") != std::string::npos);
    CHECK(summary.find("  update: 1.250") != std::string::npos);
    CHECK(summary.find("render: 0.750") == std::string::npos); // Only the top 2 scopes
    CHECK(summary.find("alloc") == std::string::npos);         // The build doesn't count them (#494)
    CHECK(summary.find("  render: {\"drawCalls\":12}") != std::string::npos);

    const mge::json::ParseResult counted = mge::json::parse(R"({
        "frame": 120, "frameAllocations": {"count": 7, "bytes": 512},
        "profiler": [{"name": "frame", "meanMs": 2.5, "maxMs": 4, "calls": 1, "allocations": 5}]})");
    REQUIRE(counted);
    const std::string withAllocations = inspectSummary(*counted.value);
    CHECK(withAllocations.find("  frame: 2.500 / 4.000, 1, 5 allocs") != std::string::npos);
    CHECK(withAllocations.find("  All threads: 7 allocations, 512 bytes") != std::string::npos);

    const mge::json::ParseResult headless = mge::json::parse(R"({"frame": 3, "modules": [], "world": {}})");
    REQUIRE(headless);
    CHECK(inspectSummary(*headless.value).find("Frame 3 | headless (no modules)") != std::string::npos);
}

TEST_CASE("cli: mge capture arguments (#357)") {
    auto parse = [](std::vector<std::string> words, CaptureArgs& args, std::string& error) {
        std::vector<char*> argv;
        for (std::string& w : words) argv.push_back(w.data());
        return parseCaptureArgs(int(argv.size()), argv.data(), args, error);
    };
    CaptureArgs args;
    std::string error;
    REQUIRE(parse({"--frames", "60,120", "--out", "shots", "--realtime", "--", "--level", "2"}, args, error));
    CHECK(args.frames == "60,120");
    CHECK(args.out == std::filesystem::path("shots"));
    CHECK_FALSE(args.deterministic);
    CHECK(args.gameArgs == std::vector<std::string>{"--level", "2"});

    CaptureArgs defaults;
    REQUIRE(parse({}, defaults, error));
    CHECK(defaults.frames == "90");
    CHECK(defaults.deterministic);
    CHECK(defaults.preset == "dev");

    CaptureArgs bad;
    CHECK_FALSE(parse({"--frames", "0"}, bad, error));
    CHECK(error.find("--frames") != std::string::npos);
    CHECK_FALSE(parse({"--frames"}, bad, error));
    CHECK_FALSE(parse({"--bogus"}, bad, error));
    CHECK(error.find("--bogus") != std::string::npos);
}
