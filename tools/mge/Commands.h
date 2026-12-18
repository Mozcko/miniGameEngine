#pragma once

#include "Project.h"

#include <filesystem>
#include <string>

namespace mge::cli {

    int cmdNew(int argc, char* argv[], const std::filesystem::path& exePath);
    int cmdBuild(int argc, char* argv[]);
    int cmdRun(int argc, char* argv[]);
    // Configures (if needed) and builds the project's game target with the preset; sets binary. 0 = success
    int buildProjectGame(const ProjectInfo& proj, const std::string& preset, std::filesystem::path& binary);
    std::filesystem::path presetBuildDir(const std::filesystem::path& rootDir, const std::string& preset);
    std::string pythonExecutable(const std::filesystem::path& rootDir); // For Python projects
    int cmdTest(int argc, char* argv[]);
    int cmdCheck(int argc, char* argv[]);
    int cmdClean(int argc, char* argv[]);
    // mge pack [<assets-dir>] [-o <file>] | mge pack --list <file> (#219)
    int cmdPack(int argc, char* argv[]);

    void printGeneralHelp();
    void printVersion();

} // namespace mge::cli
