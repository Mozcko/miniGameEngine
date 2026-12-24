#pragma once

#include <mge/procgen/Image.h>
#include <mge/procgen/Ktx2.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// mge texture (#385): PNG → KTX2 with BC7 (desktop) or ASTC 4×4 (mobile) blocks and a mip chain
namespace mge::cli {

    enum class TextureEncoding {
        Bc7,
        Astc,
        Rgba
    };

    struct TextureCompressOptions {
        TextureEncoding encoding = TextureEncoding::Bc7;
        bool srgb = false;
        bool mips = true;
        bool fast = false; // Lower encoder quality, much quicker
    };

    // Box-filtered mip chain from `image` (top row first): level 0 is the image itself, down to 1×1
    std::vector<Image> buildMipChain(const Image& image);

    // Encodes every level, stored bottom-up (KTXorientation "ru") so the engine uploads blocks as is
    std::optional<Ktx2Image> compressTexture(const Image& image, const TextureCompressOptions& options,
                                             std::string* error = nullptr);

    // Decodes level `level` of an ASTC 4×4 image to RGBA8 in the file's row order (for tests and `info`)
    std::optional<std::vector<std::uint8_t>> decodeAstcLevel(const Ktx2Image& image, std::size_t level);

    // mge pack --compress-textures: copies `source` to `staging`, replacing each PNG whose relative path
    // starts with one of `prefixes` (all PNGs when empty) by KTX2 content under the same name, so asset paths
    // stay valid (Texture2D recognizes KTX2 by its bytes). Returns false with `error` set on the first
    // failure.
    bool stageCompressedTextures(const std::filesystem::path& source, const std::filesystem::path& staging,
                                 const TextureCompressOptions& options,
                                 const std::vector<std::string>& prefixes, int* compressed,
                                 std::string* error);

    std::optional<TextureEncoding> parseTextureEncoding(std::string_view name); // bc7 | astc | rgba | auto

    int cmdTexture(int argc, char* argv[]);

} // namespace mge::cli
