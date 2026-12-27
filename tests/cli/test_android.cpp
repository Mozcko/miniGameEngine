// mge android (#387): the Gradle project of a game
#include <doctest/doctest.h>

#include "Android.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace mge::cli;
namespace fs = std::filesystem;

namespace {
    std::string readText(const fs::path& path) {
        std::ifstream in(path, std::ios::binary);
        std::string text{std::istreambuf_iterator<char>(in), {}};
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end()); // Git's, on Windows
        return text;
    }
    bool has(const std::string& text, const std::string& part) {
        return text.find(part) != std::string::npos;
    }
    // Between two texts: the value of a variable in a build file
    std::string between(const std::string& text, const std::string& before, const std::string& after) {
        const std::size_t start = text.find(before);
        if (start == std::string::npos) return {};
        const std::size_t from = start + before.size();
        return text.substr(from, text.find(after, from) - from);
    }

    const fs::path kTemplates = fs::path(MGE_SOURCE_DIR) / "templates";
}

TEST_CASE("cli: ids of Android apps") {
    CHECK(validAndroidId("com.example.game"));
    CHECK(validAndroidId("dev.Studio_7.x"));
    for (const char* wrong :
         {"", "game", "com.", ".com", "com..game", "com.7up", "com.my-game", "com.my game"}) {
        CAPTURE(wrong);
        CHECK_FALSE(validAndroidId(wrong));
    }
}

TEST_CASE("cli: mge android writes a Gradle project for the game") {
    const fs::path game = fs::temp_directory_path() / "mge_android_test";
    fs::remove_all(game);
    fs::create_directories(game);
    AndroidOptions options;
    options.project = game;
    options.target = "space_shooter";
    std::string error;

    CHECK_FALSE(createAndroidProject(options, kTemplates, error));
    CHECK(has(error, "CMakeLists.txt"));
    std::ofstream(game / "CMakeLists.txt") << "\n";
    CHECK_FALSE(createAndroidProject(options, game, error)); // There are no templates there
    CHECK(has(error, "templates"));

    options.title = "A\xc3\xb1o \\ 1";
    REQUIRE_MESSAGE(createAndroidProject(options, kTemplates, error), error);
    CHECK(options.output == game / "android");
    CHECK(options.id == "com.example.space_shooter");
    const std::string properties = readText(game / "android" / "gradle.properties");
    CHECK(has(properties, "\nmge.project=..\n"));
    CHECK(has(properties, "\nmge.target=space_shooter\n"));
    CHECK(has(properties, "\nmge.id=com.example.space_shooter\n"));
    CHECK(has(properties, "\nmge.title=A\\u00f1o \\\\ 1\n"));
    CHECK(has(readText(game / "android" / "settings.gradle"), "'space_shooter'"));
    CHECK(
        fs::exists(game / "android" / "app" / "src" / "main" / "java" / "org" / "mge" / "GameActivity.java"));
    CHECK(fs::exists(game / "android" / "gradle" / "wrapper" / "gradle-wrapper.jar"));
#ifndef _WIN32
    CHECK((fs::status(game / "android" / "gradlew").permissions() & fs::perms::owner_exec) !=
          fs::perms::none);
#endif
    for (const auto& entry : fs::recursive_directory_iterator(game / "android")) {
        CAPTURE(entry.path().string());
        CHECK(entry.path().extension() != ".in");
        if (entry.is_regular_file() && entry.path().extension() != ".jar")
            CHECK_FALSE(has(readText(entry.path()), "@GAME_"));
    }

    // It doesn't write over what may have been changed
    CHECK_FALSE(createAndroidProject(options, kTemplates, error));
    CHECK(has(error, "already exists"));

    AndroidOptions deeper;
    deeper.project = game;
    deeper.target = "other";
    deeper.id = "dev.studio.other";
    deeper.output = game / "ports" / "phone";
    REQUIRE_MESSAGE(createAndroidProject(deeper, kTemplates, error), error);
    const std::string moved = readText(game / "ports" / "phone" / "gradle.properties");
    CHECK(has(moved, "\nmge.project=../..\n"));
    CHECK(has(moved, "\nmge.id=dev.studio.other\n"));
    CHECK(has(moved, "\nmge.title=Other\n"));

    deeper.output = game / "wrong";
    deeper.id = "other";
    CHECK_FALSE(createAndroidProject(deeper, kTemplates, error));
    CHECK_FALSE(fs::exists(game / "wrong"));
    fs::remove_all(game);
}

TEST_CASE("cli: Android uses the SDL of the engine") {
    const std::string gradle = readText(kTemplates / "android" / "app" / "build.gradle");
    const std::string cmake = readText(kTemplates.parent_path() / "CMakeLists.txt");
    const std::string version = between(gradle, "def sdlVersion = '", "'");
    REQUIRE_FALSE(version.empty());
    const std::string engine = between(cmake, "FetchContent_Declare(SDL3", "DOWNLOAD_EXTRACT_TIMESTAMP");
    CHECK(has(engine, "release-" + version + ".tar.gz"));
    CHECK(has(engine, between(gradle, "def sdlHash = '", "'")));
}
