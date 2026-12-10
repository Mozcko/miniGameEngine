#include <mge/core/AssetPack.h>

#include <mge/core/Log.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <system_error>

namespace mge {

    namespace {
        namespace fs = std::filesystem;
        constexpr std::array<char, 8> kMagic = {'M', 'G', 'E', 'P', 'A', 'K', 1, 0};

        void putU32(std::ostream& out, std::uint32_t v) {
            for (int i = 0; i < 4; ++i) out.put(static_cast<char>((v >> (8 * i)) & 0xFF));
        }
        void putU64(std::ostream& out, std::uint64_t v) {
            for (int i = 0; i < 8; ++i) out.put(static_cast<char>((v >> (8 * i)) & 0xFF));
        }
        bool getU32(std::istream& in, std::uint32_t& v) {
            unsigned char b[4];
            if (!in.read(reinterpret_cast<char*>(b), 4)) return false;
            v = std::uint32_t(b[0]) | std::uint32_t(b[1]) << 8 | std::uint32_t(b[2]) << 16 |
                std::uint32_t(b[3]) << 24;
            return true;
        }
        bool getU64(std::istream& in, std::uint64_t& v) {
            unsigned char b[8];
            if (!in.read(reinterpret_cast<char*>(b), 8)) return false;
            v = 0;
            for (int i = 7; i >= 0; --i) v = (v << 8) | b[i];
            return true;
        }
        bool hidden(const fs::path& relative) {
            for (const fs::path& part : relative)
                if (!part.empty() && part.string()[0] == '.') return true;
            return false;
        }
        void setError(std::string* error, std::string text) {
            if (error) *error = std::move(text);
        }
    } // namespace

    std::unique_ptr<AssetPack> AssetPack::open(const fs::path& file) {
        std::ifstream in(file, std::ios::binary);
        if (!in) return nullptr;
        std::error_code error;
        const std::uintmax_t fileSize = fs::file_size(file, error);
        std::array<char, 8> magic{};
        std::uint32_t count = 0;
        if (error || !in.read(magic.data(), magic.size()) || magic != kMagic || !getU32(in, count)) {
            MGE_LOG_ERROR("Assets", "Not an asset pack: ", file.generic_string());
            return nullptr;
        }
        auto pack = std::unique_ptr<AssetPack>(new AssetPack());
        pack->m_file = file;
        pack->m_fileSize = fileSize;
        for (std::uint32_t i = 0; i < count; ++i) {
            std::uint32_t length = 0;
            Entry entry;
            if (!getU32(in, length) || length == 0 || length > 4096) break;
            std::string path(length, '\0');
            if (!in.read(path.data(), length) || !getU64(in, entry.offset) || !getU64(in, entry.size)) break;
            if (entry.offset > fileSize || entry.size > fileSize - entry.offset) break;
            pack->m_entries.emplace(std::move(path), entry);
            if (i + 1 == count) return pack;
        }
        if (count == 0) return pack;
        MGE_LOG_ERROR("Assets", "Corrupt asset pack (bad table): ", file.generic_string());
        return nullptr;
    }

    bool AssetPack::contains(std::string_view path) const {
        return m_entries.count(std::string(path)) != 0;
    }

    std::optional<std::vector<std::uint8_t>> AssetPack::read(std::string_view path) const {
        const auto it = m_entries.find(std::string(path));
        if (it == m_entries.end()) return std::nullopt;
        std::ifstream in(m_file, std::ios::binary);
        if (!in) return std::nullopt;
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(it->second.size));
        in.seekg(static_cast<std::streamoff>(it->second.offset));
        if (!bytes.empty() &&
            !in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
            return std::nullopt;
        return bytes;
    }

    std::vector<std::string> AssetPack::paths() const {
        std::vector<std::string> result;
        result.reserve(m_entries.size());
        for (const auto& [path, entry] : m_entries) result.push_back(path);
        std::sort(result.begin(), result.end());
        return result;
    }

    bool writeAssetPack(const fs::path& sourceDir, const fs::path& output, std::string* error,
                        AssetPackStats* stats) {
        std::error_code ec;
        if (!fs::is_directory(sourceDir, ec)) {
            setError(error, "not a directory: " + sourceDir.generic_string());
            return false;
        }
        const fs::path outputAbsolute = fs::weakly_canonical(output, ec);
        struct File {
            std::string path;
            fs::path source;
            std::uint64_t size = 0;
        };
        std::vector<File> files;
        for (auto it = fs::recursive_directory_iterator(sourceDir, ec);
             !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            const fs::path relative = it->path().lexically_relative(sourceDir);
            if (hidden(relative)) {
                if (it->is_directory(ec)) it.disable_recursion_pending();
                continue;
            }
            if (!it->is_regular_file(ec)) continue;
            std::error_code same;
            if (fs::weakly_canonical(it->path(), same) == outputAbsolute) continue;
            const std::string key = relative.generic_string();
            if (key.size() > 4096) {
                setError(error, "path too long: " + key);
                return false;
            }
            files.push_back({key, it->path(), static_cast<std::uint64_t>(it->file_size(ec))});
        }
        if (ec) {
            setError(error, "cannot list " + sourceDir.generic_string() + ": " + ec.message());
            return false;
        }
        std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.path < b.path; });

        std::uint64_t offset = kMagic.size() + 4;
        for (const File& f : files) offset += 4 + f.path.size() + 16;
        const fs::path temp = output.string() + ".tmp";
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            if (!out) {
                setError(error, "cannot write " + temp.generic_string());
                return false;
            }
            out.write(kMagic.data(), kMagic.size());
            putU32(out, static_cast<std::uint32_t>(files.size()));
            for (const File& f : files) {
                putU32(out, static_cast<std::uint32_t>(f.path.size()));
                out.write(f.path.data(), static_cast<std::streamsize>(f.path.size()));
                putU64(out, offset);
                putU64(out, f.size);
                offset += f.size;
            }
            std::vector<char> buffer(1 << 16);
            for (const File& f : files) {
                std::ifstream in(f.source, std::ios::binary);
                std::uint64_t remaining = f.size;
                while (in && remaining > 0) {
                    const std::size_t chunk =
                        static_cast<std::size_t>(std::min<std::uint64_t>(remaining, buffer.size()));
                    in.read(buffer.data(), static_cast<std::streamsize>(chunk));
                    out.write(buffer.data(), in.gcount());
                    remaining -= static_cast<std::uint64_t>(in.gcount());
                    if (in.gcount() == 0) break;
                }
                if (remaining != 0) {
                    setError(error, "cannot read " + f.source.generic_string());
                    out.close();
                    fs::remove(temp, ec);
                    return false;
                }
            }
            if (!out) {
                setError(error, "write failed: " + temp.generic_string());
                return false;
            }
        }
        fs::rename(temp, output, ec);
        if (ec) {
            setError(error, "cannot rename to " + output.generic_string() + ": " + ec.message());
            fs::remove(temp, ec);
            return false;
        }
        if (stats) {
            stats->files = files.size();
            stats->bytes = 0;
            for (const File& f : files) stats->bytes += f.size;
        }
        return true;
    }

} // namespace mge
