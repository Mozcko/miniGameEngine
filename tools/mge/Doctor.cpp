#include "Doctor.h"

#include "Colors.h"
#include "Process.h"
#include "Project.h"

#include <mge/core/Json.h>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <regex>
#include <sstream>
#include <string_view>

namespace mge::cli {

    namespace {

        std::string trim(const std::string& str) {
            size_t start = 0;
            while (start < str.size() && std::isspace(static_cast<unsigned char>(str[start]))) {
                ++start;
            }
            size_t end = str.size();
            while (end > start && std::isspace(static_cast<unsigned char>(str[end - 1]))) {
                --end;
            }
            return str.substr(start, end - start);
        }

        std::string firstLine(const std::string& str) {
            std::stringstream ss(str);
            std::string line;
            if (std::getline(ss, line)) {
                return trim(line);
            }
            return trim(str);
        }

        std::string findSystemPython() {
#ifdef _WIN32
            if (commandExists("python")) {
                return "python";
            }
            if (commandExists("python3")) {
                return "python3";
            }
            return {};
#else
            if (commandExists("python3")) {
                return "python3";
            }
            if (commandExists("python")) {
                return "python";
            }
            return {};
#endif
        }

#ifdef _WIN32
        std::vector<std::filesystem::path> splitEnvPaths(const char* envName) {
            std::vector<std::filesystem::path> paths;
            const char* val = std::getenv(envName);
            if (val == nullptr || val[0] == '\0') {
                return paths;
            }
            std::stringstream ss(val);
            std::string entry;
            while (std::getline(ss, entry, ';')) {
                entry = trim(entry);
                if (!entry.empty()) {
                    paths.emplace_back(entry);
                }
            }
            return paths;
        }
#endif

        DoctorItem checkCompiler() {
            DoctorItem item;
            item.name = "C++ Compiler";
            item.required = true;

            std::string compiler;
            bool isMsvc = false;
            const char* cxxEnv = std::getenv("CXX");
            if (cxxEnv != nullptr && commandExists(cxxEnv)) {
                compiler = cxxEnv;
            }
            if (compiler.empty()) {
#ifdef _WIN32
                if (commandExists("cl")) {
                    compiler = "cl";
                    isMsvc = true;
                } else if (commandExists("clang-cl")) {
                    compiler = "clang-cl";
                } else if (commandExists("clang++")) {
                    compiler = "clang++";
                } else if (commandExists("g++")) {
                    compiler = "g++";
                }
#else
                if (commandExists("g++")) {
                    compiler = "g++";
                } else if (commandExists("clang++")) {
                    compiler = "clang++";
                } else if (commandExists("c++")) {
                    compiler = "c++";
                }
#endif
            }

            if (compiler.empty()) {
                item.ok = false;
                item.detail = "Not found";
#ifdef _WIN32
                item.hint = "Install Visual Studio (Desktop development with C++), LLVM/Clang, or MinGW-w64";
#else
                item.hint =
                    "Install a C++17 compiler (e.g., sudo apt install g++ / sudo dnf install gcc-c++)";
#endif
                return item;
            }

            if (!isMsvc) {
                std::filesystem::path compPath(compiler);
                std::string stem = compPath.stem().string();
                if (stem == "cl" || stem == "CL") {
                    isMsvc = true;
                }
            }

            std::string output;
            int rc = isMsvc ? runCommandCapture({compiler}, output)
                            : runCommandCapture({compiler, "--version"}, output);
            if (rc != 0 && output.empty()) {
                item.ok = false;
                item.detail = compiler + " (error querying version)";
                item.hint = "Verify that the compiler works properly";
                return item;
            }

            std::string line = firstLine(output);
            // Search version number with regex
            std::regex verRegex(R"((\d+)\.(\d+)(\.(\d+))?)");
            std::smatch match;
            if (std::regex_search(line, match, verRegex)) {
                int major = std::stoi(match[1].str());
                bool isClang =
                    line.find("clang") != std::string::npos || line.find("Clang") != std::string::npos;
                if (isMsvc) {
                    if (major >= 19) {
                        item.ok = true;
                    } else {
                        item.ok = false;
                        item.hint = "MSVC >= 19 (Visual Studio 2019+) is required for full C++17 support";
                    }
                } else if (isClang) {
                    if (major >= 14) {
                        item.ok = true;
                    } else {
                        item.ok = false;
                        item.hint = "Clang >= 14 is required for full C++17 support";
                    }
                } else {
                    // Default to assuming GCC / compatible
                    if (major >= 11) {
                        item.ok = true;
                    } else {
                        item.ok = false;
                        item.hint = "GCC >= 11 is required for full C++17 support";
                    }
                }
                item.detail = line;
            } else {
                // If exact version cannot be parsed but command exists
                item.ok = true;
                item.detail = line;
            }

            return item;
        }

        DoctorItem checkCmake() {
            DoctorItem item;
            item.name = "CMake";
            item.required = true;

            if (!commandExists("cmake")) {
                item.ok = false;
                item.detail = "Not found";
                item.hint = "Install CMake >= 3.24 (https://cmake.org/download/ or package manager)";
                return item;
            }

            std::string output;
            if (runCommandCapture({"cmake", "--version"}, output) != 0) {
                item.ok = false;
                item.detail = "Error running cmake --version";
                item.hint = "Verify your CMake installation";
                return item;
            }

            std::string line = firstLine(output);
            std::regex verRegex(R"(version\s+(\d+)\.(\d+)(\.(\d+))?)");
            std::smatch match;
            if (std::regex_search(line, match, verRegex)) {
                int major = std::stoi(match[1].str());
                int minor = std::stoi(match[2].str());
                if (major > 3 || (major == 3 && minor >= 24)) {
                    item.ok = true;
                    item.detail = line;
                } else {
                    item.ok = false;
                    item.detail = line + " (requires >= 3.24)";
                    item.hint = "Update CMake to version >= 3.24";
                }
            } else {
                item.ok = true;
                item.detail = line;
            }

            return item;
        }

        DoctorItem checkNinja() {
            DoctorItem item;
            item.name = "Ninja";
            item.required = false;

            if (commandExists("ninja")) {
                std::string output;
                if (runCommandCapture({"ninja", "--version"}, output) == 0) {
                    item.ok = true;
                    item.detail = "version " + trim(output);
                    return item;
                }
            }

            item.ok = false;
            item.detail = "Not found (optional)";
#ifdef _WIN32
            item.hint = "Install Ninja for faster builds (winget install Ninja-build.Ninja)";
#else
            item.hint = "Install ninja-build for faster builds (sudo apt install ninja-build)";
#endif
            return item;
        }

        DoctorItem checkSdl3() {
            DoctorItem item;
            item.name = "SDL3";
            item.required = true;

            // 1. Try pkg-config
            std::string pkgTool =
                commandExists("pkg-config") ? "pkg-config" : (commandExists("pkgconf") ? "pkgconf" : "");
            if (!pkgTool.empty()) {
                std::string output;
                if (runCommandCapture({pkgTool, "--modversion", "sdl3"}, output) == 0 &&
                    !trim(output).empty()) {
                    item.ok = true;
                    item.detail = "version " + trim(output) + " (" + pkgTool + ")";
                    return item;
                }
            }

            // 2. Try standard headers or CMake directories
#ifdef _WIN32
            std::vector<std::filesystem::path> prefixes = splitEnvPaths("CMAKE_PREFIX_PATH");
            for (const auto& dir : splitEnvPaths("SDL3_DIR")) {
                prefixes.push_back(dir);
            }
            for (const auto& root : splitEnvPaths("VCPKG_ROOT")) {
                prefixes.push_back(root / "installed" / "x64-windows");
                prefixes.push_back(root / "installed" / "x64-windows-static");
            }
            for (const auto& prefix : prefixes) {
                const std::vector<std::filesystem::path> candidates = {
                    prefix / "SDL3Config.cmake",
                    prefix / "include" / "SDL3" / "SDL.h",
                    prefix / "lib" / "cmake" / "SDL3" / "SDL3Config.cmake",
                    prefix / "share" / "sdl3" / "SDL3Config.cmake",
                };
                for (const auto& candidate : candidates) {
                    if (std::filesystem::exists(candidate)) {
                        item.ok = true;
                        item.detail = "Found at " + candidate.string();
                        return item;
                    }
                }
            }

            item.ok = false;
            item.detail = "Not found";
            item.hint = "Install SDL3 via vcpkg (vcpkg install sdl3) or set CMAKE_PREFIX_PATH";
            return item;
#else
            const std::vector<std::string> searchPaths = {
                "/usr/include/SDL3/SDL.h", "/usr/local/include/SDL3/SDL.h",
                "/usr/lib64/cmake/SDL3",   "/usr/lib/x86_64-linux-gnu/cmake/SDL3",
                "/usr/lib/cmake/SDL3",     "/usr/share/cmake/SDL3"};

            for (const auto& pathStr : searchPaths) {
                if (std::filesystem::exists(pathStr)) {
                    item.ok = true;
                    item.detail = "System installation found at " + pathStr;
                    return item;
                }
            }

            item.ok = false;
            item.detail = "Not found";
            item.hint = "Install libsdl3-dev or SDL3-devel (or build from https://github.com/libsdl-org/SDL)";
            return item;
#endif
        }

        DoctorItem checkGlslang() {
            DoctorItem item;
            item.name = "glslang";
            item.required = true;

            if (commandExists("glslang")) {
                std::string output;
                if (runCommandCapture({"glslang", "--version"}, output) == 0) {
                    item.ok = true;
                    item.detail = firstLine(output);
                    return item;
                }
            }

            if (commandExists("glslangValidator")) {
                std::string output;
                if (runCommandCapture({"glslangValidator", "-v"}, output) == 0) {
                    item.ok = true;
                    item.detail = firstLine(output);
                    return item;
                }
            }

#ifdef _WIN32
            const char* vulkanSdk = std::getenv("VULKAN_SDK");
            if (vulkanSdk != nullptr && vulkanSdk[0] != '\0') {
                std::filesystem::path sdkBin = std::filesystem::path(vulkanSdk) / "Bin";
                for (const char* exeName : {"glslang.exe", "glslangValidator.exe"}) {
                    std::filesystem::path candidate = sdkBin / exeName;
                    if (std::filesystem::is_regular_file(candidate)) {
                        item.ok = true;
                        item.detail = "Found in Vulkan SDK at " + candidate.string();
                        return item;
                    }
                }
            }
            item.ok = false;
            item.detail = "Not found";
            item.hint = "Install the Vulkan SDK (https://vulkan.lunarg.com/) which includes glslangValidator";
            return item;
#else
            item.ok = false;
            item.detail = "Not found";
            item.hint = "Install glslang (sudo apt install glslang-tools / sudo dnf install glslang)";
            return item;
#endif
        }

        DoctorItem checkVulkan() {
            DoctorItem item;
            item.name = "Vulkan Loader & ICD";
            item.required = true;

            // Check with vulkaninfo
            if (commandExists("vulkaninfo")) {
                std::string output;
                if (runCommandCapture({"vulkaninfo", "--summary"}, output) == 0) {
                    if (output.find("GPU") != std::string::npos ||
                        output.find("Devices") != std::string::npos ||
                        output.find("Vulkan") != std::string::npos) {
                        item.ok = true;
                        item.detail = "vulkaninfo OK (loader and ICD driver active)";
                        return item;
                    }
                }
            }

#ifdef _WIN32
            const char* sysRootEnv = std::getenv("SystemRoot");
            std::filesystem::path sysRoot =
                (sysRootEnv != nullptr && sysRootEnv[0] != '\0') ? sysRootEnv : "C:\\Windows";
            std::filesystem::path loaderDll = sysRoot / "System32" / "vulkan-1.dll";
            if (std::filesystem::is_regular_file(loaderDll)) {
                item.ok = true;
                item.detail = "Vulkan loader found at " + loaderDll.string();
                return item;
            }
            item.ok = false;
            item.detail = "Not found";
            item.hint = "Install the Vulkan SDK (https://vulkan.lunarg.com/) and up-to-date GPU drivers";
            return item;
#else
            // Alternative loader check
            bool loaderFound = false;
            std::string pkgTool =
                commandExists("pkg-config") ? "pkg-config" : (commandExists("pkgconf") ? "pkgconf" : "");
            if (!pkgTool.empty()) {
                std::string output;
                if (runCommandCapture({pkgTool, "--modversion", "vulkan"}, output) == 0) {
                    loaderFound = true;
                    item.detail = "Vulkan Loader " + trim(output);
                }
            }

            if (!loaderFound) {
                const std::vector<std::string> loaderPaths = {
                    "/usr/lib64/libvulkan.so.1", "/usr/lib/x86_64-linux-gnu/libvulkan.so.1",
                    "/usr/lib/libvulkan.so.1", "/usr/lib64/libvulkan.so", "/usr/lib/libvulkan.so"};
                for (const auto& pathStr : loaderPaths) {
                    if (std::filesystem::exists(pathStr)) {
                        loaderFound = true;
                        item.detail = "Loader found at " + pathStr;
                        break;
                    }
                }
            }

            // Search for driver ICD manifests
            size_t icdCount = 0;
            const std::vector<std::string> icdDirs = {"/usr/share/vulkan/icd.d", "/etc/vulkan/icd.d"};

            for (const auto& dirStr : icdDirs) {
                if (std::filesystem::is_directory(dirStr)) {
                    for (const auto& entry : std::filesystem::directory_iterator(dirStr)) {
                        if (entry.is_regular_file() && entry.path().extension() == ".json") {
                            ++icdCount;
                        }
                    }
                }
            }

            const char* driverFiles = std::getenv("VK_DRIVER_FILES");
            if (driverFiles != nullptr && std::filesystem::exists(driverFiles)) {
                ++icdCount;
            }
            const char* icdFilenames = std::getenv("VK_ICD_FILENAMES");
            if (icdFilenames != nullptr && std::filesystem::exists(icdFilenames)) {
                ++icdCount;
            }

            if (loaderFound && icdCount > 0) {
                item.ok = true;
                item.detail += " (" + std::to_string(icdCount) + " ICD manifest(s) detected)";
                return item;
            }

            if (loaderFound) {
                item.ok = false;
                item.detail = "Vulkan loader present but no ICD drivers detected";
                item.hint = "Install Vulkan drivers (mesa-vulkan-drivers or NVIDIA/AMD driver)";
                return item;
            }

            item.ok = false;
            item.detail = "Not found";
            item.hint = "Install libvulkan-dev and mesa-vulkan-drivers (sudo apt install libvulkan-dev "
                        "mesa-vulkan-drivers)";
            return item;
#endif
        }

        DoctorItem checkGlm() {
            DoctorItem item;
            item.name = "GLM Headers";
            item.required = true;

#ifdef _WIN32
            std::vector<std::filesystem::path> prefixes = splitEnvPaths("CMAKE_PREFIX_PATH");
            for (const auto& dir : splitEnvPaths("GLM_DIR")) {
                prefixes.push_back(dir);
            }
            for (const auto& dir : splitEnvPaths("INCLUDE")) {
                prefixes.push_back(dir);
            }
            for (const auto& root : splitEnvPaths("VCPKG_ROOT")) {
                prefixes.push_back(root / "installed" / "x64-windows");
                prefixes.push_back(root / "installed" / "x64-windows-static");
            }
            for (const auto& prefix : prefixes) {
                const std::vector<std::filesystem::path> candidates = {
                    prefix / "glm" / "glm.hpp",
                    prefix / "include" / "glm" / "glm.hpp",
                };
                for (const auto& candidate : candidates) {
                    if (std::filesystem::exists(candidate)) {
                        item.ok = true;
                        item.detail = "Headers found at " + candidate.string();
                        return item;
                    }
                }
            }
#else
            const std::vector<std::string> glmPaths = {"/usr/include/glm/glm.hpp",
                                                       "/usr/local/include/glm/glm.hpp"};

            for (const auto& pathStr : glmPaths) {
                if (std::filesystem::exists(pathStr)) {
                    item.ok = true;
                    item.detail = "Headers found at " + pathStr;
                    return item;
                }
            }
#endif

            std::string pkgTool =
                commandExists("pkg-config") ? "pkg-config" : (commandExists("pkgconf") ? "pkgconf" : "");
            if (!pkgTool.empty()) {
                std::string output;
                if (runCommandCapture({pkgTool, "--modversion", "glm"}, output) == 0) {
                    item.ok = true;
                    item.detail = "GLM version " + trim(output) + " (" + pkgTool + ")";
                    return item;
                }
            }

            item.ok = false;
            item.detail = "Not found";
#ifdef _WIN32
            item.hint = "Install GLM via vcpkg (vcpkg install glm) or add glm to INCLUDE / CMAKE_PREFIX_PATH";
#else
            item.hint = "Install libglm-dev (sudo apt install libglm-dev / sudo dnf install glm-devel)";
#endif
            return item;
        }

    } // namespace

    std::vector<DoctorItem> runDoctorChecks() {
        std::vector<DoctorItem> items;
        items.push_back(checkCompiler());
        items.push_back(checkCmake());
        items.push_back(checkNinja());
        items.push_back(checkSdl3());
        items.push_back(checkGlslang());
        items.push_back(checkVulkan());
        items.push_back(checkGlm());
        return items;
    }

    DoctorItem checkPythonVersion() {
        DoctorItem item;
        item.name = "Python 3";
        item.required = true;

        std::string py = findSystemPython();
        if (py.empty()) {
            item.ok = false;
            item.detail = "Not found";
#ifdef _WIN32
            item.hint = "Install Python >= 3.10 (https://www.python.org/downloads/ or winget install "
                        "Python.Python.3)";
#else
            item.hint = "Install Python >= 3.10 (sudo apt install python3)";
#endif
            return item;
        }

        std::string output;
        if (runCommandCapture({py, "--version"}, output) != 0) {
            item.ok = false;
            item.detail = "Error querying Python version";
            item.hint = "Verify that Python works properly";
            return item;
        }

        std::string line = firstLine(output);
        std::regex verRegex(R"(Python\s+(\d+)\.(\d+)(\.(\d+))?)");
        std::smatch match;
        if (std::regex_search(line, match, verRegex)) {
            int major = std::stoi(match[1].str());
            int minor = std::stoi(match[2].str());
            if (major == 3 && minor >= 10) {
                item.ok = true;
            } else {
                item.ok = false;
                item.hint = "Python >= 3.10 is required";
            }
            item.detail = line;
        } else {
            item.ok = true;
            item.detail = line;
        }
        return item;
    }

    DoctorItem checkPythonPip() {
        DoctorItem item;
        item.name = "pip";
        item.required = true;

        std::string py = findSystemPython();
        std::string output;
        if (!py.empty() && runCommandCapture({py, "-m", "pip", "--version"}, output) == 0) {
            item.ok = true;
            item.detail = firstLine(output);
        } else {
            item.ok = false;
            item.detail = "Not found";
            item.hint = "Install pip (python -m ensurepip or sudo apt install python3-pip)";
        }
        return item;
    }

    DoctorItem checkPythonVenv() {
        DoctorItem item;
        item.name = "venv";
        item.required = true;

        std::string py = findSystemPython();
        std::string output;
        if (!py.empty() && runCommandCapture({py, "-c", "import venv; print('OK')"}, output) == 0 &&
            output.find("OK") != std::string::npos) {
            item.ok = true;
            item.detail = "Standard venv module available";
        } else {
            item.ok = false;
            item.detail = "Not found";
            item.hint = "Install python3-venv package (sudo apt install python3-venv)";
        }
        return item;
    }

    DoctorItem checkPythonMge() {
        DoctorItem item;
        item.name = "mge (Python bindings)";
        item.required = true;

        std::string py = findSystemPython();
        std::string output;
        if (!py.empty() &&
            runCommandCapture({py, "-c", "import mge; print(getattr(mge, '__version__', 'installed'))"},
                              output) == 0) {
            std::string ver = firstLine(output);
            item.ok = true;
            item.detail = "mge v" + ver;
        } else {
            item.ok = false;
            item.detail = "Not found in Python environment";
            item.hint = "Install the mge package (pip install . or pip install mge)";
        }
        return item;
    }

    std::vector<DoctorItem> runPythonDoctorChecks() {
        std::vector<DoctorItem> items;
        items.push_back(checkPythonVersion());
        items.push_back(checkPythonPip());
        items.push_back(checkPythonVenv());
        items.push_back(checkPythonMge());
        return items;
    }

    bool doctorChecksPassed(const std::vector<DoctorItem>& items) {
        for (const auto& item : items)
            if (item.required && !item.ok) return false;
        return true;
    }

    std::string doctorJson(const std::vector<DoctorItem>& items) {
        json::Value::Array checks;
        for (const auto& item : items) {
            json::Value::Object check;
            check["name"] = item.name;
            check["ok"] = item.ok;
            check["required"] = item.required;
            check["detail"] = item.detail;
            check["hint"] = item.hint;
            checks.emplace_back(std::move(check));
        }
        json::Value::Object report;
        report["ok"] = doctorChecksPassed(items);
        report["checks"] = std::move(checks);
        return json::write(report);
    }

    int cmdDoctor(int argc, char* argv[]) {
        bool isPython = false;
        bool asJson = false;
        for (int i = 0; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--lang" && i + 1 < argc) {
                std::string l = argv[++i];
                if (l == "python" || l == "py") {
                    isPython = true;
                }
            } else if (arg == "--json") {
                asJson = true;
            } else if (arg == "--help" || arg == "-h") {
                std::cout << "Usage: mge doctor [--lang <cpp|c|python>] [--json]\n\n"
                          << "Checks that system tools and dependencies are installed\n"
                          << "and meet miniGameEngine minimum requirements:\n"
                          << "  - C/C++: Compiler, CMake, Ninja, SDL3, glslang, Vulkan, GLM\n"
                          << "  - Python: python3 >= 3.10, pip, venv, import mge\n"
                          << "--json prints one JSON object {\"ok\", \"checks\": [...]} and nothing else\n";
                return 0;
            }
        }

        if (!isPython) {
            ProjectInfo proj = detectProject(std::filesystem::current_path());
            if (proj.language == ProjectLanguage::Python) {
                isPython = true;
            }
        }

        if (asJson) {
            const auto items = isPython ? runPythonDoctorChecks() : runDoctorChecks();
            std::cout << doctorJson(items) << "\n";
            return doctorChecksPassed(items) ? 0 : 1;
        }

        std::cout << colors::bold()
                  << (isPython ? "mge doctor - Checking Python development environment...\n"
                               : "mge doctor - Checking system dependencies...\n")
                  << colors::reset() << "\n";

        auto items = isPython ? runPythonDoctorChecks() : runDoctorChecks();
        bool anyRequiredFailed = false;

        for (const auto& item : items) {
            if (item.ok) {
                std::cout << colors::green() << "[✓] " << colors::reset() << colors::bold() << item.name
                          << colors::reset() << " - " << item.detail << "\n";
            } else if (!item.required) {
                std::cout << colors::yellow() << "[!] " << colors::reset() << colors::bold() << item.name
                          << colors::reset() << " - " << item.detail << "\n";
                if (!item.hint.empty()) {
                    std::cout << colors::yellow() << "    Hint: " << item.hint << colors::reset() << "\n";
                }
            } else {
                anyRequiredFailed = true;
                std::cout << colors::red() << "[✗] " << colors::reset() << colors::bold() << item.name
                          << colors::reset() << " - " << item.detail << "\n";
                if (!item.hint.empty()) {
                    std::cout << colors::yellow() << "    Hint: " << item.hint << colors::reset() << "\n";
                }
            }
        }

        std::cout << "\n";
        if (anyRequiredFailed) {
            std::cout << colors::red() << colors::bold()
                      << "Issues were found with required dependencies. See the hints above."
                      << colors::reset() << "\n";
            return 1;
        }

        std::cout << colors::green() << colors::bold() << "All required dependencies are properly installed."
                  << colors::reset() << "\n";
        return 0;
    }

} // namespace mge::cli
