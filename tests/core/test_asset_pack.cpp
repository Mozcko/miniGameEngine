// Asset packs (#219): archive round-trip, corrupt files, and readAssetFile through mounted packs
#include <doctest/doctest.h>
#include <mge/core/AssetManager.h>
#include <mge/core/AssetPack.h>
#include <mge/core/Assets.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

using namespace mge;

namespace {
    namespace fs = std::filesystem;

    fs::path makeTempDir() {
        static std::atomic<int> counter{0};
        const fs::path dir =
            fs::temp_directory_path() /
            ("mge_pack_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" +
             std::to_string(counter++));
        fs::create_directories(dir);
        return dir;
    }
    void writeFile(const fs::path& file, const std::string& text) {
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    }
    std::string text(const std::optional<std::vector<std::uint8_t>>& bytes) {
        return bytes ? std::string(bytes->begin(), bytes->end()) : std::string("<none>");
    }
} // namespace

TEST_CASE("AssetPack: write and read back every file, sorted, hidden files skipped") {
    const fs::path dir = makeTempDir();
    const fs::path assets = dir / "assets";
    writeFile(assets / "textures" / "crate.png", "PNG-ish bytes");
    writeFile(assets / "levels" / "one.txt", "level one");
    writeFile(assets / "empty.bin", "");
    writeFile(assets / ".git" / "config", "secret");
    writeFile(assets / ".DS_Store", "junk");
    std::string binary(300000, '\0');
    for (std::size_t i = 0; i < binary.size(); ++i) binary[i] = static_cast<char>(i * 7);
    writeFile(assets / "big.raw", binary);

    std::string error;
    AssetPackStats stats;
    REQUIRE_MESSAGE(writeAssetPack(assets, dir / "assets.pak", &error, &stats), error);
    CHECK(stats.files == 4);
    CHECK(stats.bytes == 13 + 9 + 0 + binary.size());
    CHECK_FALSE(fs::exists(dir / "assets.pak.tmp"));

    const std::unique_ptr<AssetPack> pack = AssetPack::open(dir / "assets.pak");
    REQUIRE(pack);
    CHECK(pack->paths() ==
          std::vector<std::string>{"big.raw", "empty.bin", "levels/one.txt", "textures/crate.png"});
    CHECK(text(pack->read("textures/crate.png")) == "PNG-ish bytes");
    CHECK(text(pack->read("levels/one.txt")) == "level one");
    CHECK(text(pack->read("empty.bin")).empty());
    CHECK(text(pack->read("big.raw")) == binary);
    CHECK_FALSE(pack->contains(".git/config"));
    CHECK_FALSE(pack->read("missing.txt"));

    // The output inside the source folder is not packed into itself
    REQUIRE(writeAssetPack(assets, assets / "self.pak", &error, &stats));
    CHECK(stats.files == 4);

    // Invalid packs: not a pack, truncated table, missing file
    writeFile(dir / "not.pak", "hello world, not a pack");
    CHECK_FALSE(AssetPack::open(dir / "not.pak"));
    {
        std::ifstream in(dir / "assets.pak", std::ios::binary);
        std::string head(30, '\0');
        in.read(head.data(), 30);
        writeFile(dir / "truncated.pak", head);
    }
    CHECK_FALSE(AssetPack::open(dir / "truncated.pak"));
    CHECK_FALSE(AssetPack::open(dir / "nope.pak"));
    CHECK_FALSE(writeAssetPack(dir / "no-such-dir", dir / "x.pak", &error));
    CHECK_FALSE(error.empty());
    fs::remove_all(dir);
}

TEST_CASE("readAssetFile: mounted packs take priority over loose files, by relative or absolute path") {
    const fs::path dir = makeTempDir();
    const fs::path root = dir / "assets";
    writeFile(root / "data" / "a.txt", "packed");
    writeFile(root / "data" / "only-in-pack.txt", "pack only");
    REQUIRE(writeAssetPack(root, dir / "game.pak"));
    writeFile(root / "data" / "a.txt", "loose");
    fs::remove(root / "data" / "only-in-pack.txt");
    writeFile(root / "data" / "loose-only.txt", "loose only");

    setAssetRoot(root);
    unmountAssetPacks();
    CHECK(text(readAssetFile("data/a.txt")) == "loose");
    CHECK_FALSE(assetExists("data/only-in-pack.txt"));

    REQUIRE(mountAssetPack(dir / "game.pak"));
    CHECK(text(readAssetFile("data/a.txt")) == "packed");
    CHECK(text(readAssetFile(assetPath("data/a.txt"))) == "packed"); // Absolute path under the root
    CHECK(text(readAssetFile("data/only-in-pack.txt")) == "pack only");
    CHECK(text(readAssetFile("data/loose-only.txt")) == "loose only"); // Falls back to disk
    CHECK(assetExists("data/only-in-pack.txt"));
    CHECK_FALSE(readAssetFile("data/nothing.txt"));

    // The asset manager reads through the packs too
    {
        AssetManager assets;
        registerTextAssetLoader(assets);
        Handle<TextAsset> packed = assets.loadNow<TextAsset>("data/only-in-pack.txt");
        REQUIRE(packed.ready());
        CHECK(packed->text == "pack only");
    }
    CHECK_FALSE(mountAssetPack(dir / "missing.pak"));

    unmountAssetPacks();
    CHECK(text(readAssetFile("data/a.txt")) == "loose");

    // What is nowhere else comes from the source, which on Android is the APK
    CHECK_FALSE(assetExists("data/inside.txt"));
    setAssetSource({[](const std::string& path) -> std::optional<std::vector<std::uint8_t>> {
                        if (path != "data/inside.txt" && path != "data/a.txt") return std::nullopt;
                        return std::vector<std::uint8_t>{'a', 'p', 'k'};
                    },
                    {}});
    CHECK(text(readAssetFile("data/inside.txt")) == "apk");
    CHECK(text(readAssetFile(assetPath("data/inside.txt"))) == "apk");
    CHECK(assetExists("data/inside.txt"));
    CHECK(text(readAssetFile("data/a.txt")) == "loose");
    CHECK_FALSE(assetExists("data/nothing.txt"));
    CHECK_FALSE(readAssetFile(dir / "elsewhere.txt")); // Not an asset
    setAssetSource({});
    CHECK_FALSE(assetExists("data/inside.txt"));

    setAssetRoot({});
    fs::remove_all(dir);
}
