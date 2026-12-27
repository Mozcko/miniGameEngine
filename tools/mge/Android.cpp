#include "Android.h"

#include "Project.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>
#include <system_error>

namespace mge::cli {

    namespace fs = std::filesystem;

    namespace {
        bool isLetter(char c) {
            return std::isalpha(static_cast<unsigned char>(c)) != 0;
        }
        bool isWordCharacter(char c) {
            return c == '_' || std::isalnum(static_cast<unsigned char>(c)) != 0;
        }

        // Of a .properties file: other characters are written by their number
        std::string escapeProperty(std::string_view text) {
            constexpr std::string_view kDigits = "0123456789abcdef";
            std::string out;
            const auto unit = [&](unsigned value) {
                out += "\\u";
                for (int shift = 12; shift >= 0; shift -= 4) out += kDigits[(value >> shift) & 15u];
            };
            for (std::size_t i = 0; i < text.size();) {
                const unsigned first = static_cast<unsigned char>(text[i]);
                const std::size_t size = first < 0x80 ? 1 : first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
                if (size == 1) {
                    if (first == '\\') out += '\\';
                    out += text[i++];
                    continue;
                }
                unsigned code = first & (0xffu >> (size + 1));
                for (std::size_t k = 1; k < size && i + k < text.size(); ++k)
                    code = code << 6 | (static_cast<unsigned char>(text[i + k]) & 0x3fu);
                i += size;
                if (code < 0x10000) {
                    unit(code);
                } else {
                    unit(0xd800 + ((code - 0x10000) >> 10));
                    unit(0xdc00 + ((code - 0x10000) & 0x3ff));
                }
            }
            return out;
        }

        void replaceAll(std::string& text, std::string_view from, std::string_view to) {
            for (std::size_t at = 0; (at = text.find(from, at)) != std::string::npos; at += to.size())
                text.replace(at, from.size(), to);
        }

        std::string slashes(const fs::path& path) {
            return path.generic_string();
        }

        bool write(const fs::path& file, const std::string& text) {
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out << text;
            return bool(out.flush());
        }
    }

    bool validAndroidId(const std::string& id) {
        int parts = 0;
        std::size_t start = 0;
        while (start <= id.size()) {
            const std::size_t end = std::min(id.find('.', start), id.size());
            if (end == start || !isLetter(id[start])) return false;
            for (std::size_t i = start; i < end; ++i)
                if (!isWordCharacter(id[i])) return false;
            ++parts;
            start = end + 1;
        }
        return parts >= 2;
    }

    bool createAndroidProject(AndroidOptions& options, const fs::path& templatesDir, std::string& error) {
        const fs::path source = templatesDir / "android";
        std::error_code ec;
        if (templatesDir.empty() || !fs::is_directory(source, ec)) {
            error = "the templates of the engine weren't found (MGE_TEMPLATES_DIR says where they are)";
            return false;
        }
        if (!fs::is_regular_file(options.project / "CMakeLists.txt", ec)) {
            error = "there is no CMakeLists.txt in " + options.project.string();
            return false;
        }
        if (options.output.empty()) options.output = options.project / "android";
        if (options.id.empty()) options.id = "com.example." + options.target;
        if (options.title.empty()) options.title = toTitleCase(options.target);
        if (!validAndroidId(options.id)) {
            error = "'" + options.id +
                    "' can't be the id of an app: it has two or more words with dots between them, such as "
                    "com.example.game";
            return false;
        }
        if (fs::exists(options.output, ec) && !fs::is_empty(options.output, ec)) {
            error = options.output.string() + " already exists. What you may want to change is in its "
                                              "gradle.properties";
            return false;
        }

        // The project doesn't move with the folder of the computer it was made on
        const fs::path root = fs::weakly_canonical(options.project, ec);
        const fs::path relative = fs::weakly_canonical(options.output, ec).lexically_relative(root);
        std::string back = slashes(root);
        if (!relative.empty() && *relative.begin() != "..") {
            back.clear();
            for (auto part = relative.begin(); part != relative.end(); ++part)
                back += back.empty() ? ".." : "/..";
        }

        for (const auto& entry : fs::recursive_directory_iterator(source, ec)) {
            if (!entry.is_regular_file()) continue;
            fs::path target = options.output / fs::relative(entry.path(), source);
            fs::create_directories(target.parent_path(), ec);
            if (target.extension() != ".in") {
                if (fs::copy_file(entry.path(), target, ec)) continue; // With its permissions: gradlew runs
                error = "could not write " + target.string();
                return false;
            }
            target.replace_extension();
            std::ifstream in(entry.path(), std::ios::binary);
            std::string text((std::istreambuf_iterator<char>(in)), {});
            replaceAll(text, "mge.project=..", "mge.project=" + escapeProperty(back));
            replaceAll(text, "mge.id=com.example.@GAME_NAME@", "mge.id=" + options.id);
            replaceAll(text, "@GAME_NAME@", options.target);
            replaceAll(text, "@GAME_TITLE@", escapeProperty(options.title));
            if (!write(target, text)) {
                error = "could not write " + target.string();
                return false;
            }
        }
        if (ec) error = "could not copy the template: " + ec.message();
        return !ec;
    }

    int cmdAndroid(int argc, char* argv[], const fs::path& exePath) {
        AndroidOptions options;
        for (int i = 0; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                std::cout
                    << "Usage: mge android [--target <name>] [--id <com.example.game>] [--title <text>] [-o "
                       "<dir>]\n\n"
                    << "Writes the Gradle project that makes an Android app of the game, in "
                       "<project>/android.\n"
                    << "--target is the name in mge_add_game() (default: that of the project). Then:\n\n"
                    << "  cd android && ./gradlew installDebug    # On the phone connected by USB\n\n"
                    << "It needs the Android SDK and Java 17 (docs/MOBILE.md).\n";
                return 0;
            }
            if (arg == "--target" && i + 1 < argc) {
                options.target = argv[++i];
            } else if (arg == "--id" && i + 1 < argc) {
                options.id = argv[++i];
            } else if (arg == "--title" && i + 1 < argc) {
                options.title = argv[++i];
            } else if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
                options.output = argv[++i];
            } else {
                std::cerr << "Error: unexpected argument '" << arg << "'. See 'mge android --help'.\n";
                return 1;
            }
        }
        const ProjectInfo project = detectProject(fs::current_path());
        if (project.type == ProjectType::None) {
            std::cerr << "Error: this folder is not in an mge project (mge new makes one).\n";
            return 1;
        }
        if (project.language == ProjectLanguage::Python) {
            std::cerr << "Error: games in Python can't be Android apps.\n";
            return 1;
        }
        options.project = project.rootDir;
        if (options.target.empty())
            options.target = project.type == ProjectType::EngineRepo ? "sandbox" : project.name;
        std::string error;
        if (!createAndroidProject(options, findTemplatesDir(exePath), error)) {
            std::cerr << "Error: " << error << ".\n";
            return 1;
        }
        std::cout
            << "Android project of '" << options.target << "' (" << options.id << ") in "
            << options.output.string() << "\n\n"
            << "  cd " << fs::relative(options.output).string() << "\n"
            << "  ./gradlew installDebug     # On the phone connected by USB\n"
            << "  ./gradlew assembleDebug    # Only the file: app/build/outputs/apk/debug/app-debug.apk\n";
        return 0;
    }

} // namespace mge::cli
