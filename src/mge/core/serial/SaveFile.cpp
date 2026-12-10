#include <mge/core/serial/SaveFile.h>

#include <array>
#include <cstring>
#include <fstream>
#include <system_error>

namespace mge {

    namespace {
        constexpr std::uint8_t kTagNull = 0, kTagFalse = 1, kTagTrue = 2, kTagNumber = 3, kTagString = 4,
                               kTagArray = 5, kTagObject = 6;
        constexpr std::array<char, 8> kMagic = {'M', 'G', 'E', 'S', 'A', 'V', 'E', 1};
        constexpr int kMaxDepth = 256;

        void putU32(std::vector<std::uint8_t>& out, std::uint32_t v) {
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
        }
        void putString(std::vector<std::uint8_t>& out, const std::string& s) {
            putU32(out, static_cast<std::uint32_t>(s.size()));
            out.insert(out.end(), s.begin(), s.end());
        }
        void encode(std::vector<std::uint8_t>& out, const json::Value& v) {
            switch (v.type()) {
            case json::Value::Type::Null: out.push_back(kTagNull); break;
            case json::Value::Type::Bool: out.push_back(v.asBool() ? kTagTrue : kTagFalse); break;
            case json::Value::Type::Number: {
                out.push_back(kTagNumber);
                const double d = v.asNumber();
                std::uint64_t bits = 0;
                std::memcpy(&bits, &d, sizeof bits);
                for (int i = 0; i < 8; ++i) out.push_back(static_cast<std::uint8_t>(bits >> (8 * i)));
                break;
            }
            case json::Value::Type::String:
                out.push_back(kTagString);
                putString(out, v.asString());
                break;
            case json::Value::Type::Array:
                out.push_back(kTagArray);
                putU32(out, static_cast<std::uint32_t>(v.size()));
                for (const json::Value& item : v.asArray()) encode(out, item);
                break;
            case json::Value::Type::Object:
                out.push_back(kTagObject);
                putU32(out, static_cast<std::uint32_t>(v.size()));
                for (const auto& [k, item] : v.asObject()) {
                    putString(out, k);
                    encode(out, item);
                }
                break;
            }
        }

        struct Reader {
            const std::uint8_t* data;
            std::size_t size;
            std::size_t pos = 0;
            bool u8(std::uint8_t& v) {
                if (pos >= size) return false;
                v = data[pos++];
                return true;
            }
            bool u32(std::uint32_t& v) {
                if (size - pos < 4) return false;
                v = std::uint32_t(data[pos]) | std::uint32_t(data[pos + 1]) << 8 |
                    std::uint32_t(data[pos + 2]) << 16 | std::uint32_t(data[pos + 3]) << 24;
                pos += 4;
                return true;
            }
            bool string(std::string& s) {
                std::uint32_t n = 0;
                if (!u32(n) || size - pos < n) return false;
                s.assign(reinterpret_cast<const char*>(data + pos), n);
                pos += n;
                return true;
            }
            bool value(json::Value& out, int depth) {
                std::uint8_t tag = 0;
                if (depth > kMaxDepth || !u8(tag)) return false;
                switch (tag) {
                case kTagNull: out = json::Value(); return true;
                case kTagFalse: out = false; return true;
                case kTagTrue: out = true; return true;
                case kTagNumber: {
                    if (size - pos < 8) return false;
                    std::uint64_t bits = 0;
                    for (int i = 7; i >= 0; --i) bits = (bits << 8) | data[pos + std::size_t(i)];
                    pos += 8;
                    double d = 0.0;
                    std::memcpy(&d, &bits, sizeof d);
                    out = d;
                    return true;
                }
                case kTagString: {
                    std::string s;
                    if (!string(s)) return false;
                    out = std::move(s);
                    return true;
                }
                case kTagArray: {
                    std::uint32_t n = 0;
                    if (!u32(n) || n > size - pos) return false; // Every item takes at least one byte
                    json::Value::Array a(n);
                    for (std::uint32_t i = 0; i < n; ++i)
                        if (!value(a[i], depth + 1)) return false;
                    out = std::move(a);
                    return true;
                }
                case kTagObject: {
                    std::uint32_t n = 0;
                    if (!u32(n) || n > size - pos) return false;
                    json::Value::Object o;
                    for (std::uint32_t i = 0; i < n; ++i) {
                        std::string k;
                        json::Value item;
                        if (!string(k) || !value(item, depth + 1)) return false;
                        o[std::move(k)] = std::move(item);
                    }
                    out = std::move(o);
                    return true;
                }
                default: return false;
                }
            }
        };

        void setError(std::string* error, std::string text) {
            if (error) *error = std::move(text);
        }
    } // namespace

    std::vector<std::uint8_t> encodeBinary(const json::Value& value) {
        std::vector<std::uint8_t> out;
        encode(out, value);
        return out;
    }

    std::optional<json::Value> decodeBinary(const std::uint8_t* data, std::size_t size) {
        if (!data && size > 0) return std::nullopt;
        Reader reader{data, size};
        json::Value value;
        if (!reader.value(value, 0) || reader.pos != size) return std::nullopt;
        return value;
    }

    std::uint32_t crc32(const std::uint8_t* data, std::size_t size) {
        std::uint32_t crc = 0xFFFFFFFFu;
        for (std::size_t i = 0; i < size; ++i) {
            crc ^= data[i];
            for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
        return ~crc;
    }

    bool writeSaveFile(const std::filesystem::path& path, const json::Value& data, int version,
                       std::string* error) {
        const std::vector<std::uint8_t> payload = encodeBinary(data);
        std::vector<std::uint8_t> file(kMagic.begin(), kMagic.end());
        putU32(file, static_cast<std::uint32_t>(version));
        putU32(file, static_cast<std::uint32_t>(payload.size()));
        putU32(file, crc32(payload.data(), payload.size()));
        file.insert(file.end(), payload.begin(), payload.end());

        std::error_code ec;
        if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
        const std::filesystem::path temp = path.string() + ".tmp";
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
            out.flush();
            if (!out) {
                setError(error, "cannot write " + temp.generic_string());
                std::filesystem::remove(temp, ec);
                return false;
            }
        }
        std::filesystem::rename(temp, path, ec); // Atomic on the same file system
        if (ec) {
            setError(error, "cannot replace " + path.generic_string() + ": " + ec.message());
            std::filesystem::remove(temp, ec);
            return false;
        }
        return true;
    }

    SaveReadResult readSaveFile(const std::filesystem::path& path, int currentVersion,
                                const std::vector<SaveMigration>& migrations) {
        SaveReadResult result;
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            result.error = "cannot open " + path.generic_string();
            return result;
        }
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                              std::istreambuf_iterator<char>());
        Reader header{bytes.data(), bytes.size()};
        std::uint32_t version = 0, size = 0, checksum = 0;
        if (bytes.size() < kMagic.size() || std::memcmp(bytes.data(), kMagic.data(), kMagic.size()) != 0) {
            result.error = "not a save file";
            return result;
        }
        header.pos = kMagic.size();
        if (!header.u32(version) || !header.u32(size) || !header.u32(checksum) ||
            bytes.size() - header.pos != size) {
            result.error = "truncated save file";
            return result;
        }
        const std::uint8_t* payload = bytes.data() + header.pos;
        if (crc32(payload, size) != checksum) {
            result.error = "corrupt save file (checksum mismatch)";
            return result;
        }
        result.fileVersion = static_cast<int>(version);
        if (result.fileVersion > currentVersion) {
            result.error = "save version " + std::to_string(result.fileVersion) +
                           " is newer than this game (" + std::to_string(currentVersion) + ")";
            return result;
        }
        std::optional<json::Value> data = decodeBinary(payload, size);
        if (!data) {
            result.error = "corrupt save file (bad payload)";
            return result;
        }
        for (int v = result.fileVersion; v < currentVersion; ++v) {
            const SaveMigration* step = nullptr;
            for (const SaveMigration& m : migrations)
                if (m.fromVersion == v) step = &m;
            if (!step || !step->migrate) {
                result.error = "no migration from save version " + std::to_string(v);
                return result;
            }
            if (!step->migrate(*data)) {
                result.error = "migration from save version " + std::to_string(v) + " failed";
                return result;
            }
            result.migrated = true;
        }
        result.data = std::move(data);
        return result;
    }

} // namespace mge
