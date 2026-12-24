#include <mge/procgen/Ktx2.h>

#include <algorithm>
#include <cstring>

namespace mge {

    namespace {

        constexpr std::uint8_t kIdentifier[12] = {0xAB, 'K',  'T',  'X',  ' ',  '2',
                                                  '0',  0xBB, '\r', '\n', 0x1A, '\n'};
        constexpr std::size_t kHeaderSize = 80; // Identifier + header + index
        constexpr std::size_t kLevelEntrySize = 24;

        // Khronos Data Format: colour models, channels, transfer functions
        constexpr std::uint8_t kModelRgbsda = 1, kModelBc7 = 134, kModelAstc = 162;
        constexpr std::uint8_t kPrimariesBt709 = 1;
        constexpr std::uint8_t kTransferLinear = 1, kTransferSrgb = 2;

        std::uint32_t getU32(const std::uint8_t* p) {
            return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) |
                   (std::uint32_t(p[3]) << 24);
        }

        std::uint64_t getU64(const std::uint8_t* p) {
            return std::uint64_t(getU32(p)) | (std::uint64_t(getU32(p + 4)) << 32);
        }

        void putU8(std::vector<std::uint8_t>& out, std::uint8_t v) {
            out.push_back(v);
        }

        void putU16(std::vector<std::uint8_t>& out, std::uint16_t v) {
            out.push_back(static_cast<std::uint8_t>(v));
            out.push_back(static_cast<std::uint8_t>(v >> 8));
        }

        void putU32(std::vector<std::uint8_t>& out, std::uint32_t v) {
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
        }

        void setU32(std::vector<std::uint8_t>& out, std::size_t at, std::uint32_t v) {
            for (int i = 0; i < 4; ++i) out[at + std::size_t(i)] = static_cast<std::uint8_t>(v >> (8 * i));
        }

        void setU64(std::vector<std::uint8_t>& out, std::size_t at, std::uint64_t v) {
            setU32(out, at, static_cast<std::uint32_t>(v));
            setU32(out, at + 4, static_cast<std::uint32_t>(v >> 32));
        }

        void pad(std::vector<std::uint8_t>& out, std::size_t alignment) {
            while (out.size() % alignment != 0) out.push_back(0);
        }

        std::optional<Ktx2Image> fail(std::string* error, const char* message) {
            if (error) *error = message;
            return std::nullopt;
        }

        std::size_t boundedLength(const char* text, std::size_t max) {
            const void* end = std::memchr(text, 0, max);
            return end ? static_cast<std::size_t>(static_cast<const char*>(end) - text) : max;
        }

        // The basic data format descriptor (KDF 1.3) of a format: one block, its samples
        std::vector<std::uint8_t> basicDfd(Ktx2Format format) {
            const bool compressed = ktx2Compressed(format);
            const std::uint16_t samples = compressed ? 1 : 4;
            const std::uint16_t blockSize = static_cast<std::uint16_t>(24 + 16 * samples);
            std::vector<std::uint8_t> out;
            putU32(out, 4u + blockSize); // dfdTotalSize
            putU32(out, 0);              // vendorId 0 (Khronos), descriptorType 0 (basic)
            putU16(out, 2);              // versionNumber (KDF 1.3)
            putU16(out, blockSize);
            const bool astc = format == Ktx2Format::Astc4x4 || format == Ktx2Format::Astc4x4Srgb;
            putU8(out, compressed ? (astc ? kModelAstc : kModelBc7) : kModelRgbsda);
            putU8(out, kPrimariesBt709);
            putU8(out, ktx2Srgb(format) ? kTransferSrgb : kTransferLinear);
            putU8(out, 0); // flags: straight alpha
            const std::uint8_t dim = compressed ? 3 : 0;
            putU8(out, dim); // texelBlockDimension0..3 (minus one)
            putU8(out, dim);
            putU8(out, 0);
            putU8(out, 0);
            putU8(out, compressed ? 16 : 4); // bytesPlane0
            for (int i = 1; i < 8; ++i) putU8(out, 0);
            if (compressed) {
                putU16(out, 0);   // bitOffset
                putU8(out, 127);  // bitLength - 1
                putU8(out, 0);    // channelType: BC7 colour / ASTC data
                putU32(out, 0);   // samplePosition0..3
                putU32(out, 0);   // sampleLower
                putU32(out, ~0u); // sampleUpper
            } else {
                const std::uint8_t channels[4] = {0, 1, 2, 15}; // R, G, B, A
                for (std::uint16_t c = 0; c < 4; ++c) {
                    putU16(out, static_cast<std::uint16_t>(c * 8));
                    putU8(out, 7);
                    // The alpha channel stays linear in sRGB textures (KHR_DF_SAMPLE_DATATYPE_LINEAR)
                    putU8(out,
                          static_cast<std::uint8_t>(channels[c] | (c == 3 && ktx2Srgb(format) ? 0x10 : 0)));
                    putU32(out, 0);
                    putU32(out, 0);
                    putU32(out, 255);
                }
            }
            return out;
        }

        void putKeyValue(std::vector<std::uint8_t>& out, const std::string& key, const std::string& value) {
            putU32(out, static_cast<std::uint32_t>(key.size() + 1 + value.size() + 1));
            out.insert(out.end(), key.begin(), key.end());
            out.push_back(0);
            out.insert(out.end(), value.begin(), value.end());
            out.push_back(0);
            pad(out, 4);
        }

    } // namespace

    bool ktx2Compressed(Ktx2Format format) {
        return format == Ktx2Format::Bc7 || format == Ktx2Format::Bc7Srgb || format == Ktx2Format::Astc4x4 ||
               format == Ktx2Format::Astc4x4Srgb;
    }

    bool ktx2Srgb(Ktx2Format format) {
        return format == Ktx2Format::Rgba8Srgb || format == Ktx2Format::Bc7Srgb ||
               format == Ktx2Format::Astc4x4Srgb;
    }

    bool ktx2Supported(Ktx2Format format) {
        return ktx2Compressed(format) || format == Ktx2Format::Rgba8 || format == Ktx2Format::Rgba8Srgb;
    }

    std::size_t ktx2LevelSize(Ktx2Format format, std::uint32_t width, std::uint32_t height) {
        if (ktx2Compressed(format)) return std::size_t((width + 3) / 4) * ((height + 3) / 4) * 16;
        if (ktx2Supported(format)) return std::size_t(width) * height * 4;
        return 0;
    }

    const char* ktx2FormatName(Ktx2Format format) {
        switch (format) {
        case Ktx2Format::Rgba8: return "rgba8";
        case Ktx2Format::Rgba8Srgb: return "rgba8-srgb";
        case Ktx2Format::Bc7: return "bc7";
        case Ktx2Format::Bc7Srgb: return "bc7-srgb";
        case Ktx2Format::Astc4x4: return "astc4x4";
        case Ktx2Format::Astc4x4Srgb: return "astc4x4-srgb";
        default: return "unknown";
        }
    }

    bool isKtx2(const std::uint8_t* bytes, std::size_t size) {
        return bytes && size >= sizeof(kIdentifier) &&
               std::memcmp(bytes, kIdentifier, sizeof(kIdentifier)) == 0;
    }

    std::optional<Ktx2Image> parseKtx2(const std::uint8_t* bytes, std::size_t size, std::string* error) {
        if (!isKtx2(bytes, size)) return fail(error, "not a KTX2 file");
        if (size < kHeaderSize) return fail(error, "truncated KTX2 header");
        const std::uint8_t* h = bytes + 12;
        Ktx2Image image;
        image.format = static_cast<Ktx2Format>(getU32(h));
        image.width = getU32(h + 8);
        image.height = getU32(h + 12);
        const std::uint32_t depth = getU32(h + 16), layers = getU32(h + 20), faces = getU32(h + 24);
        const std::uint32_t levelCount = std::max(getU32(h + 28), 1u);
        const std::uint32_t supercompression = getU32(h + 32);
        const std::uint32_t kvdOffset = getU32(h + 44), kvdLength = getU32(h + 48);
        if (!ktx2Supported(image.format))
            return fail(error, "unsupported KTX2 format (only RGBA8, BC7 and ASTC 4x4)");
        if (supercompression != 0)
            return fail(error, "supercompressed KTX2 (BasisLZ / zstd) is not supported");
        if (image.width == 0 || image.height == 0 || depth > 1 || layers > 1 || faces != 1)
            return fail(error, "only 2D KTX2 textures are supported (no arrays, cubes or volumes)");
        if (levelCount > 32 || (std::max(image.width, image.height) >> (levelCount - 1)) == 0)
            return fail(error, "invalid KTX2 level count");
        if (kHeaderSize + std::size_t(levelCount) * kLevelEntrySize > size)
            return fail(error, "truncated KTX2 level index");

        for (std::uint32_t level = 0; level < levelCount; ++level) {
            const std::uint8_t* entry = bytes + kHeaderSize + std::size_t(level) * kLevelEntrySize;
            const std::uint64_t offset = getU64(entry), length = getU64(entry + 8);
            Ktx2Level out;
            out.width = std::max(image.width >> level, 1u);
            out.height = std::max(image.height >> level, 1u);
            const std::size_t expected = ktx2LevelSize(image.format, out.width, out.height);
            if (length != expected) return fail(error, "KTX2 level has the wrong size");
            if (offset > size || length > size - offset) return fail(error, "KTX2 level outside the file");
            out.data.assign(bytes + offset, bytes + offset + length);
            image.levels.push_back(std::move(out));
        }

        // Key/value data: KTXorientation
        if (kvdLength > 0 && std::size_t(kvdOffset) + kvdLength <= size) {
            std::size_t at = kvdOffset;
            const std::size_t end = std::size_t(kvdOffset) + kvdLength;
            while (at + 4 <= end) {
                const std::uint32_t length = getU32(bytes + at);
                at += 4;
                if (length == 0 || at + length > end) break;
                const char* entry = reinterpret_cast<const char*>(bytes + at);
                const std::size_t keyLength = boundedLength(entry, length);
                if (keyLength < length && std::strcmp(entry, "KTXorientation") == 0) {
                    const std::string value(entry + keyLength + 1,
                                            boundedLength(entry + keyLength + 1, length - keyLength - 1));
                    image.yUp = value.size() >= 2 && value[1] == 'u';
                }
                at += (length + 3) / 4 * 4;
            }
        }
        return image;
    }

    std::vector<std::uint8_t> writeKtx2(const Ktx2Image& image, const std::string& writer) {
        std::vector<std::uint8_t> out(kIdentifier, kIdentifier + sizeof(kIdentifier));
        const auto levelCount = static_cast<std::uint32_t>(image.levels.size());
        putU32(out, static_cast<std::uint32_t>(image.format));
        putU32(out, 1); // typeSize: 8-bit components / block formats
        putU32(out, image.width);
        putU32(out, image.height);
        putU32(out, 0); // pixelDepth
        putU32(out, 0); // layerCount
        putU32(out, 1); // faceCount
        putU32(out, levelCount);
        putU32(out, 0); // supercompressionScheme
        const std::size_t index = out.size();
        out.resize(kHeaderSize + std::size_t(levelCount) * kLevelEntrySize, 0); // Index + level index, below

        const std::size_t dfdOffset = out.size();
        const std::vector<std::uint8_t> dfd = basicDfd(image.format);
        out.insert(out.end(), dfd.begin(), dfd.end());
        const std::size_t kvdOffset = out.size();
        putKeyValue(out, "KTXorientation", image.yUp ? "ru" : "rd");
        putKeyValue(out, "KTXwriter", writer);
        const std::size_t kvdLength = out.size() - kvdOffset;

        setU32(out, index, static_cast<std::uint32_t>(dfdOffset));
        setU32(out, index + 4, static_cast<std::uint32_t>(dfd.size()));
        setU32(out, index + 8, static_cast<std::uint32_t>(kvdOffset));
        setU32(out, index + 12, static_cast<std::uint32_t>(kvdLength));
        setU64(out, index + 16, 0); // sgdByteOffset
        setU64(out, index + 24, 0); // sgdByteLength

        // Level data, smallest level first as the specification recommends; aligned to lcm(block size, 4)
        const std::size_t alignment = ktx2Compressed(image.format) ? 16 : 4;
        for (std::uint32_t level = levelCount; level-- > 0;) {
            pad(out, alignment);
            const std::vector<std::uint8_t>& data = image.levels[level].data;
            const std::size_t entry = kHeaderSize + std::size_t(level) * kLevelEntrySize;
            setU64(out, entry, out.size());
            setU64(out, entry + 8, data.size());
            setU64(out, entry + 16, data.size()); // uncompressedByteLength
            out.insert(out.end(), data.begin(), data.end());
        }
        return out;
    }

} // namespace mge
