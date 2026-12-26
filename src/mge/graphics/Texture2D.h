#pragma once

#include <mge/gpu/GpuDevice.h>
#include <mge/procgen/Ktx2.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace mge {

    // RGBA8 pixels decoded from an image file (row 0 at top): the thread-safe half of Texture2D::fromFile,
    // for asynchronous loading (AssetManager, #219). Relative paths go through mge::assetPath.
    struct DecodedImage {
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::vector<std::uint8_t> rgba;
        // A KTX2 file (#385) is kept as is (rgba empty): Texture2D::fromMemory uploads its levels
        std::vector<std::uint8_t> ktx2;
    };
    std::optional<DecodedImage> decodeImageFile(const std::filesystem::path& path);
    // Level `level` of a KTX2 image as RGBA8, row 0 at top (BC7 decoded on the CPU; ASTC is not decoded:
    // nullopt)
    std::optional<DecodedImage> decodeKtx2Level(const Ktx2Image& image, std::size_t level = 0);

    // Upload options (#407). mipmaps: a full mip chain generated on the GPU from the pixels (RGBA8 paths;
    // KTX2 files keep their own levels). Sample it with a TextureSampler that has `mipmaps` on.
    struct TextureOptions {
        bool keepCpuCopy = false;
        bool mipmaps = false;
    };

    // 2D texture on the GPU. Two paths (ADR 0004): from a file (PNG, JPG... via stb_image, or KTX2) or
    // from procedurally generated pixels. Decoded images are RGBA8; KTX2 files (#385) keep their BC7 / ASTC
    // 4×4 blocks and mip chain when the GPU samples that format (else BC7 is decoded to RGBA8).
    //
    // Engine UV convention (same as the OpenGL renderer): (0, 0) is the BOTTOM-left corner of
    // the image and v grows upward (used by MeshData, primitives, and the mge_voxel atlas). To match this,
    // the image is stored vertically flipped on the GPU; pixel coordinates in this API are image coordinates
    // (row 0 at top), and the flip is internal.
    class Texture2D {
    public:
        Texture2D() = default;

        // rgba: width x height x 4 bytes, row 0 at top. keepCpuCopy keeps the original pixels
        // (for copyFromOriginal: tile animations)
        static Texture2D fromPixels(GpuDevice& device, std::uint32_t width, std::uint32_t height,
                                    const std::uint8_t* rgba, bool keepCpuCopy = false);
        static Texture2D fromPixels(GpuDevice& device, std::uint32_t width, std::uint32_t height,
                                    const std::uint8_t* rgba, const TextureOptions& options);
        // Invalid if the file could not be read (reason is logged). KTX2 files are recognized by their
        // content, whatever the extension (mge pack --compress-textures keeps the .png names).
        // path: relative to the assets root (resolved with mge::assetPath) or absolute.
        static Texture2D fromFile(GpuDevice& device, const std::filesystem::path& path,
                                  bool keepCpuCopy = false);
        static Texture2D fromFile(GpuDevice& device, const std::filesystem::path& path,
                                  const TextureOptions& options);
        // Decodes an encoded image (PNG, JPG, etc.) from memory via stb_image into an RGBA8 texture, or
        // uploads a KTX2 file.
        // Returns an invalid Texture2D on failure (reason is logged).
        static Texture2D fromMemory(GpuDevice& device, const std::uint8_t* bytes, std::size_t size,
                                    bool keepCpuCopy = false);
        static Texture2D fromMemory(GpuDevice& device, const std::uint8_t* bytes, std::size_t size,
                                    const TextureOptions& options);
        // Uploads what decodeImageFile read (main thread), KTX2 files included
        static Texture2D fromDecoded(GpuDevice& device, const DecodedImage& image,
                                     const TextureOptions& options);
        // KTX2 levels (#385). Compressed formats upload as is when the device samples them and the file is
        // stored bottom-up (KTXorientation "ru", as mge texture compress writes it); otherwise BC7 is decoded
        // to RGBA8 (and flipped). ASTC needs GPU support. keepCpuCopy keeps level 0 decoded (BC7 / RGBA8).
        static Texture2D fromKtx2(GpuDevice& device, const Ktx2Image& image, bool keepCpuCopy = false);
        // Black, to be drawn or blitted into by the GPU (RenderTexture, #528). mipmaps: room for them
        static Texture2D blank(GpuDevice& device, std::uint32_t width, std::uint32_t height,
                               SDL_GPUTextureFormat format, bool mipmaps = false);
        // 1x1 white: for drawing untextured meshes with the same shader
        static Texture2D white(GpuDevice& device);

        // Replaces a region (image coordinates, row 0 at top) with RGBA8 pixels (regenerates the mip chain)
        bool updateRegion(GpuDevice& device, std::uint32_t x, std::uint32_t y, std::uint32_t width,
                          std::uint32_t height, const std::uint8_t* rgba);
        // Copies a region from the ORIGINAL image (keepCpuCopy) to another location in the texture (animated
        // tiles)
        bool copyFromOriginal(GpuDevice& device, std::uint32_t srcX, std::uint32_t srcY, std::uint32_t width,
                              std::uint32_t height, std::uint32_t dstX, std::uint32_t dstY);

        const GpuTexture& gpu() const { return m_texture; }
        std::uint32_t width() const { return m_width; }
        std::uint32_t height() const { return m_height; }
        std::uint32_t levels() const { return m_levels; }
        // Mip levels in a full chain for this size: floor(log2(max(w, h))) + 1
        static std::uint32_t fullMipCount(std::uint32_t width, std::uint32_t height);
        SDL_GPUTextureFormat format() const { return m_format; }
        const std::vector<std::uint8_t>& originalPixels() const { return m_original; }
        explicit operator bool() const { return static_cast<bool>(m_texture); }

    private:
        GpuTexture m_texture;
        std::uint32_t m_width = 0;
        std::uint32_t m_height = 0;
        std::uint32_t m_levels = 1;
        bool m_generatedMips = false; // Mips made by generateMipmaps (refreshed on updateRegion)
        SDL_GPUTextureFormat m_format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        std::vector<std::uint8_t> m_original; // Row 0 at top (empty without keepCpuCopy)
    };
}
