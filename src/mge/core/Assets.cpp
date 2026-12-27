#include <mge/core/Assets.h>

#include <mge/core/AssetPack.h>
#include <mge/core/Log.h>

#include <cstdlib>
#include <fstream>
#include <memory>
#include <vector>
#include <mutex>
#include <system_error>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <vector>
#endif

namespace mge {

    namespace fs = std::filesystem;

    namespace {
        struct AssetState {
            std::mutex mutex;
            fs::path root;
            bool resolved = false;
        };

        AssetState& state() {
            static AssetState s;
            return s;
        }

        bool isDirectory(const fs::path& path) {
            std::error_code error;
            return !path.empty() && fs::is_directory(path, error);
        }

        fs::path normalized(const fs::path& path) {
            std::error_code error;
            fs::path canonical = fs::weakly_canonical(path, error);
            return error ? path : canonical;
        }

        fs::path resolveRoot() {
            if (const char* env = std::getenv("MGE_ASSET_DIR"); env && *env) {
                if (isDirectory(env)) {
                    MGE_LOG_INFO("Assets", "Asset root (MGE_ASSET_DIR): ", normalized(env).string());
                    return normalized(env);
                }
                MGE_LOG_WARN("Assets", "MGE_ASSET_DIR='", env, "' is not a directory; ignored");
            }

            const fs::path exeDir = executableDir();
            for (const fs::path& candidate : {exeDir / "assets", exeDir / ".." / "assets"}) {
                if (!exeDir.empty() && isDirectory(candidate)) {
                    MGE_LOG_INFO("Assets",
                                 "Asset root (next to executable): ", normalized(candidate).string());
                    return normalized(candidate);
                }
            }

#ifdef MGE_SOURCE_ASSET_DIR
            if (isDirectory(MGE_SOURCE_ASSET_DIR)) {
                MGE_LOG_INFO("Assets", "Asset root (source tree): ", MGE_SOURCE_ASSET_DIR);
                return fs::path(MGE_SOURCE_ASSET_DIR);
            }
#endif
            return fs::path("assets");
        }
    }

    fs::path executableDir() {
#if defined(_WIN32)
        wchar_t buffer[MAX_PATH];
        DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        if (length == 0 || length == MAX_PATH) return {};
        return fs::path(buffer).parent_path();
#elif defined(__APPLE__)
        uint32_t size = 0;
        _NSGetExecutablePath(nullptr, &size);
        std::vector<char> buffer(size);
        if (_NSGetExecutablePath(buffer.data(), &size) != 0) return {};
        return normalized(buffer.data()).parent_path();
#else
        std::error_code error;
        fs::path exe = fs::read_symlink("/proc/self/exe", error);
        return error ? fs::path() : exe.parent_path();
#endif
    }

    const fs::path& assetRoot() {
        AssetState& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        if (!s.resolved) {
            s.root = resolveRoot();
            s.resolved = true;
        }
        return s.root;
    }

    void setAssetRoot(const fs::path& root) {
        AssetState& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        s.root = root;
        s.resolved = !root.empty();
    }

    fs::path assetPath(std::string_view relative) {
        return assetRoot() / fs::path(relative);
    }

    namespace {
        struct PackState {
            std::mutex mutex;
            std::vector<std::shared_ptr<const AssetPack>> packs; // Last = highest priority
            std::once_flag defaults;
            std::shared_ptr<const AssetSource> source; // Last of all; null = none
        };
        PackState& packState() {
            static PackState s;
            return s;
        }

        bool mountPack(const fs::path& file) {
            std::unique_ptr<AssetPack> pack = AssetPack::open(file);
            if (!pack) return false;
            MGE_LOG_INFO("Assets", "Mounted asset pack ", file.generic_string(), " (", pack->size(),
                         " files)");
            PackState& s = packState();
            std::lock_guard<std::mutex> lock(s.mutex);
            s.packs.push_back(std::move(pack));
            return true;
        }

        void mountDefaultPack() {
            if (const char* env = std::getenv("MGE_ASSET_PACK"); env && *env) {
                if (!mountPack(env))
                    MGE_LOG_WARN("Assets", "MGE_ASSET_PACK='", env, "' could not be mounted");
                return;
            }
            const fs::path exeDir = executableDir();
            std::error_code error;
            if (!exeDir.empty() && fs::is_regular_file(exeDir / "assets.pak", error))
                mountPack(exeDir / "assets.pak");
        }

        std::vector<std::shared_ptr<const AssetPack>> mountedPacks() {
            PackState& s = packState();
            std::call_once(s.defaults, mountDefaultPack);
            std::lock_guard<std::mutex> lock(s.mutex);
            return s.packs;
        }

        std::shared_ptr<const AssetSource> assetSource() {
            PackState& s = packState();
            std::lock_guard<std::mutex> lock(s.mutex);
            return s.source;
        }

        // Key of a path inside the packs: the path relative to the asset root ('/' separators), or empty
        std::string packKey(const fs::path& path) {
            fs::path relative = path;
            if (path.is_absolute()) {
                relative = path.lexically_normal().lexically_relative(assetRoot().lexically_normal());
                if (relative.empty()) return {};
            }
            relative = relative.lexically_normal();
            const std::string key = relative.generic_string();
            if (key.empty() || key == "." || key.rfind("..", 0) == 0) return {};
            return key;
        }
    } // namespace

    bool mountAssetPack(const fs::path& file) {
        std::call_once(packState().defaults, mountDefaultPack); // Defaults first: packs mounted later win
        return mountPack(file);
    }

    void unmountAssetPacks() {
        PackState& s = packState();
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.packs.clear();
        }
        std::call_once(s.defaults, [] {}); // Don't mount the defaults afterwards
    }

    void setAssetSource(AssetSource source) {
        auto shared = source.read ? std::make_shared<const AssetSource>(std::move(source)) : nullptr;
        PackState& s = packState();
        std::lock_guard<std::mutex> lock(s.mutex);
        s.source = std::move(shared);
    }

    std::optional<std::vector<std::uint8_t>> readAssetFile(const fs::path& path) {
        const auto packs = mountedPacks();
        if (!packs.empty()) {
            if (const std::string key = packKey(path); !key.empty()) {
                for (auto it = packs.rbegin(); it != packs.rend(); ++it)
                    if (auto bytes = (*it)->read(key)) return bytes;
            }
        }
        const fs::path full = path.is_absolute() ? path : assetPath(path.generic_string());
        std::ifstream file(full, std::ios::binary | std::ios::ate);
        if (!file) {
            const auto source = assetSource();
            const std::string key = source ? packKey(path) : std::string();
            return key.empty() ? std::nullopt : source->read(key);
        }
        const std::streamoff size = file.tellg();
        if (size < 0) return std::nullopt;
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        file.seekg(0);
        if (size > 0 && !file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)))
            return std::nullopt;
        return bytes;
    }

    bool assetExists(const fs::path& path) {
        const auto packs = mountedPacks();
        const std::string key = packKey(path);
        if (!key.empty())
            for (const auto& pack : packs)
                if (pack->contains(key)) return true;
        std::error_code error;
        if (fs::is_regular_file(path.is_absolute() ? path : assetPath(path.generic_string()), error))
            return true;
        const auto source = key.empty() ? nullptr : assetSource();
        return source && (source->exists ? source->exists(key) : source->read(key).has_value());
    }
}
