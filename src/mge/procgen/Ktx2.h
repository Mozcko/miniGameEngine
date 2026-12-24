#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// KTX2 textures (#385), headless: the container only (no supercompression). Texture2D uploads them (BC7 and
// ASTC payloads where the GPU supports them, decoded otherwise); `mge texture compress` writes them.
namespace mge {

    // The VkFormat values KTX2 stores, for the formats the engine reads
    enum class Ktx2Format : std::uint32_t {
        Undefined = 0,
        Rgba8 = 37,       // VK_FORMAT_R8G8B8A8_UNORM
        Rgba8Srgb = 43,   // VK_FORMAT_R8G8B8A8_SRGB
        Bc7 = 145,        // VK_FORMAT_BC7_UNORM_BLOCK
        Bc7Srgb = 146,    // VK_FORMAT_BC7_SRGB_BLOCK
        Astc4x4 = 157,    // VK_FORMAT_ASTC_4x4_UNORM_BLOCK
        Astc4x4Srgb = 158 // VK_FORMAT_ASTC_4x4_SRGB_BLOCK
    };

    bool ktx2Compressed(Ktx2Format format); // BC7 / ASTC: 4×4 blocks of 16 bytes
    bool ktx2Srgb(Ktx2Format format);
    bool ktx2Supported(Ktx2Format format); // One of the formats above
    // Bytes of one mip level: whole 4×4 blocks for compressed formats
    std::size_t ktx2LevelSize(Ktx2Format format, std::uint32_t width, std::uint32_t height);
    const char* ktx2FormatName(Ktx2Format format); // "bc7", "bc7-srgb", "astc4x4", "rgba8", …

    struct Ktx2Level {
        std::uint32_t width = 0, height = 0;
        std::vector<std::uint8_t> data; // ktx2LevelSize bytes
    };

    struct Ktx2Image {
        Ktx2Format format = Ktx2Format::Undefined;
        std::uint32_t width = 0, height = 0;
        // KTXorientation "ru": the first row in the data is the bottom of the image (the engine's GPU layout,
        // so the payload uploads as is). false = "rd", top row first (the KTX2 default)
        bool yUp = false;
        std::vector<Ktx2Level> levels; // Level 0 = full size, then halving (at least 1×1)
    };

    bool isKtx2(const std::uint8_t* bytes, std::size_t size); // The 12-byte KTX2 identifier

    // 2D textures without supercompression; error says why a file is refused
    std::optional<Ktx2Image> parseKtx2(const std::uint8_t* bytes, std::size_t size,
                                       std::string* error = nullptr);
    // Writes a basic data format descriptor and KTXorientation / KTXwriter metadata
    std::vector<std::uint8_t> writeKtx2(const Ktx2Image& image, const std::string& writer = "miniGameEngine");

} // namespace mge
