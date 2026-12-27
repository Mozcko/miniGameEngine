#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mge {

    // Asset path resolution, independent of the working directory.
    // The root is resolved lazily once (on the first call to assetPath() or assetRoot()):
    //   1. MGE_ASSET_DIR environment variable
    //   2. <executable directory>/assets       (packaged builds)
    //   3. <executable directory>/../assets    (current layout: build/sandbox -> assets/)
    //   4. source tree assets/ (absolute path fixed at CMake configure time, if
    //   MGE_SOURCE_ASSET_FALLBACK=ON)
    // If none exists, relative "assets" is used (silently; failure is reported when attempting to open a
    // file). ADR 0004: asset loading is a supported optional path; the engine is procedural-first.

    // Full path to an asset: assetPath("textures/atlas.png")
    std::filesystem::path assetPath(std::string_view relative);

    // Asset root currently in use (resolved on first call)
    const std::filesystem::path& assetRoot();

    // Manually set the root (takes priority over automatic lookup). Empty = resolve again.
    void setAssetRoot(const std::filesystem::path& root);

    // Directory of the current executable (empty if it could not be determined)
    std::filesystem::path executableDir();

    // --- Asset packs (#219) ---
    // Reads a whole asset: relative paths (and absolute ones under the asset root) are looked up in the
    // mounted packs first (last mounted wins), then on disk through assetPath. Thread-safe. Every engine
    // loader reads through this, so a shipped game can replace its assets/ folder with one pack. On first
    // use, MGE_ASSET_PACK (a file) or <executable directory>/assets.pak is mounted if it exists.
    std::optional<std::vector<std::uint8_t>> readAssetFile(const std::filesystem::path& path);
    // True if readAssetFile would find it
    bool assetExists(const std::filesystem::path& path);
    // Mounts a pack built with `mge pack` / writeAssetPack; false if it can't be opened
    bool mountAssetPack(const std::filesystem::path& file);
    void unmountAssetPacks();

    // Files that aren't on a disk, such as those inside the APK of an Android app (which PlatformModule
    // sets). Used by readAssetFile and assetExists for what is neither in a pack nor on disk. The functions
    // take the path from the asset root, with '/', and are called from any thread. {} = none.
    struct AssetSource {
        std::function<std::optional<std::vector<std::uint8_t>>(const std::string& path)> read;
        std::function<bool(const std::string& path)> exists;
    };
    void setAssetSource(AssetSource source);
}
