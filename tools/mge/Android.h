#pragma once

#include <filesystem>
#include <string>

// `mge android` (#387): the Gradle project that makes an Android app of a game (docs/MOBILE.md)
namespace mge::cli {

    struct AndroidOptions {
        std::filesystem::path project; // Folder with the CMakeLists.txt of the game
        std::filesystem::path output;  // Empty = <project>/android
        std::string target;            // As in mge_add_game()
        std::string id;                // Empty = com.example.<target>
        std::string title;             // Empty = from the target: space_shooter → Space Shooter
    };

    // Whether Android takes it as the id of an app: two or more parts, each with a letter first
    bool validAndroidId(const std::string& id);

    // Fills in what is empty in options and writes the project. False, with the reason, if it can't
    bool createAndroidProject(AndroidOptions& options, const std::filesystem::path& templatesDir,
                              std::string& error);

    int cmdAndroid(int argc, char* argv[], const std::filesystem::path& exePath);

} // namespace mge::cli
