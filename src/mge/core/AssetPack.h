#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Asset packs (#219): one uncompressed archive with every asset of a shipped game, read through the same
// paths as loose files (mge::readAssetFile, see Assets.h). Built with `mge pack` or writeAssetPack.
//
// Format (little-endian): "MGEPAK" 0x01 0x00 · u32 count · count × {u32 pathLength, path (UTF-8,
// '/'-separated, relative to the asset root), u64 offset, u64 size} · data. Entries are sorted by path.
namespace mge {

    class AssetPack {
    public:
        // nullptr if the file is missing or not a valid pack (reason logged)
        static std::unique_ptr<AssetPack> open(const std::filesystem::path& file);

        const std::filesystem::path& file() const { return m_file; }
        bool contains(std::string_view path) const;
        // Thread-safe: every read opens its own stream
        std::optional<std::vector<std::uint8_t>> read(std::string_view path) const;
        std::vector<std::string> paths() const; // Sorted
        std::size_t size() const { return m_entries.size(); }

    private:
        struct Entry {
            std::uint64_t offset = 0;
            std::uint64_t size = 0;
        };
        std::filesystem::path m_file;
        std::uintmax_t m_fileSize = 0;
        std::unordered_map<std::string, Entry> m_entries;
    };

    struct AssetPackStats {
        std::size_t files = 0;
        std::uint64_t bytes = 0; // Payload
    };

    // Packs every regular file under sourceDir (recursively; hidden files and directories – names starting
    // with
    // '.' – are skipped, as is `output` itself). Returns false and sets `error` on failure.
    bool writeAssetPack(const std::filesystem::path& sourceDir, const std::filesystem::path& output,
                        std::string* error = nullptr, AssetPackStats* stats = nullptr);

} // namespace mge
