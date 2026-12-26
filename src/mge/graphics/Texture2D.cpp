#include <mge/graphics/Texture2D.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>

#include <algorithm>
#include <cstring>
#include <limits>

// stb_image with static functions: avoids collisions with another copy of stb_image in the same binary (e.g.
// tests)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image.h>

#include <bc7decomp.h>

namespace mge {

    namespace {
        // Flipped rows (the GPU stores the image upside down: see Texture2D.h)
        std::vector<std::uint8_t> flipRows(const std::uint8_t* rgba, std::uint32_t width,
                                           std::uint32_t height) {
            const std::size_t row = std::size_t(width) * 4;
            std::vector<std::uint8_t> flipped(row * height);
            for (std::uint32_t y = 0; y < height; y++)
                std::memcpy(&flipped[(height - 1 - y) * row], &rgba[y * row], row);
            return flipped;
        }

        SDL_GPUTextureFormat sdlFormat(Ktx2Format format) {
            switch (format) {
            case Ktx2Format::Rgba8: return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            case Ktx2Format::Rgba8Srgb: return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB;
            case Ktx2Format::Bc7: return SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM;
            case Ktx2Format::Bc7Srgb: return SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM_SRGB;
            case Ktx2Format::Astc4x4: return SDL_GPU_TEXTUREFORMAT_ASTC_4x4_UNORM;
            case Ktx2Format::Astc4x4Srgb: return SDL_GPU_TEXTUREFORMAT_ASTC_4x4_UNORM_SRGB;
            default: return SDL_GPU_TEXTUREFORMAT_INVALID;
            }
        }

        bool isAstc(Ktx2Format format) {
            return format == Ktx2Format::Astc4x4 || format == Ktx2Format::Astc4x4Srgb;
        }

        // RGBA8 rows of a level in the file's row order (BC7 blocks decoded, cropped to the level size)
        std::optional<std::vector<std::uint8_t>> levelRgba(const Ktx2Image& image, std::size_t level) {
            if (level >= image.levels.size()) return std::nullopt;
            const Ktx2Level& l = image.levels[level];
            if (!ktx2Compressed(image.format)) return l.data;
            if (isAstc(image.format)) return std::nullopt;
            const std::uint32_t blocksX = (l.width + 3) / 4, blocksY = (l.height + 3) / 4;
            std::vector<std::uint8_t> rgba(std::size_t(l.width) * l.height * 4);
            bc7decomp::color_rgba block[16];
            for (std::uint32_t by = 0; by < blocksY; ++by)
                for (std::uint32_t bx = 0; bx < blocksX; ++bx) {
                    if (!bc7decomp::unpack_bc7(&l.data[(std::size_t(by) * blocksX + bx) * 16], block))
                        std::fill(std::begin(block), std::end(block), bc7decomp::color_rgba(0, 0, 0, 0));
                    for (std::uint32_t y = 0; y < 4 && by * 4 + y < l.height; ++y)
                        for (std::uint32_t x = 0; x < 4 && bx * 4 + x < l.width; ++x)
                            std::memcpy(&rgba[((std::size_t(by) * 4 + y) * l.width + bx * 4 + x) * 4],
                                        &block[y * 4 + x], 4);
                }
            return rgba;
        }
    }

    std::optional<DecodedImage> decodeKtx2Level(const Ktx2Image& image, std::size_t level) {
        std::optional<std::vector<std::uint8_t>> rgba = levelRgba(image, level);
        if (!rgba) return std::nullopt;
        DecodedImage out;
        out.width = image.levels[level].width;
        out.height = image.levels[level].height;
        out.rgba = image.yUp ? flipRows(rgba->data(), out.width, out.height) : std::move(*rgba);
        return out;
    }

    Texture2D Texture2D::fromKtx2(GpuDevice& device, const Ktx2Image& image, bool keepCpuCopy) {
        if (image.levels.empty() || image.levels[0].width != image.width ||
            image.levels[0].height != image.height) {
            MGE_LOG_ERROR("Texture", "KTX2: no level 0");
            return {};
        }
        const bool compressed = ktx2Compressed(image.format);
        SDL_GPUTextureFormat format = sdlFormat(image.format);
        if (format == SDL_GPU_TEXTUREFORMAT_INVALID) {
            MGE_LOG_ERROR("Texture", "KTX2: unsupported format ", ktx2FormatName(image.format));
            return {};
        }
        // Compressed blocks can't be flipped: upload them only when they are already bottom-up
        const bool sampled = device.supportsSampledFormat(format);
        const bool decode = compressed && (!sampled || !image.yUp);
        if (decode && isAstc(image.format)) {
            MGE_LOG_ERROR("Texture",
                          "KTX2: ", sampled ? "top-down ASTC can't be flipped" : "this GPU can't sample ASTC",
                          " and there is no CPU decoder (use BC7 on desktop, or mge texture compress)");
            return {};
        }
        if (decode) {
            if (!sampled)
                MGE_LOG_INFO("Texture", "KTX2: the GPU can't sample ", ktx2FormatName(image.format),
                             ", decoding to RGBA8");
            else
                MGE_LOG_WARN("Texture", "KTX2: top-down BC7 is decoded to flip it (write it with mge texture "
                                        "compress, which stores it bottom-up)");
            format = ktx2Srgb(image.format) ? SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB
                                            : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        }

        Texture2D texture;
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = format;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = image.width;
        info.height = image.height;
        info.layer_count_or_depth = 1;
        info.num_levels = static_cast<std::uint32_t>(image.levels.size());
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        texture.m_texture = device.createTexture(info);
        if (!texture.m_texture) return {};
        texture.m_width = image.width;
        texture.m_height = image.height;
        texture.m_levels = info.num_levels;
        texture.m_format = format;

        for (std::size_t level = 0; level < image.levels.size(); ++level) {
            const Ktx2Level& l = image.levels[level];
            bool ok = false;
            if (compressed && !decode) {
                ok = device.uploadTextureLevel(texture.m_texture, static_cast<std::uint32_t>(level), l.width,
                                               l.height, l.data.data(), l.data.size());
            } else {
                std::optional<std::vector<std::uint8_t>> rgba = levelRgba(image, level);
                if (rgba && !image.yUp) *rgba = flipRows(rgba->data(), l.width, l.height);
                ok = rgba && device.uploadTextureLevel(texture.m_texture, static_cast<std::uint32_t>(level),
                                                       l.width, l.height, rgba->data(), rgba->size());
            }
            if (!ok) {
                MGE_LOG_ERROR("Texture", "KTX2: failed to upload level ", level);
                return {};
            }
        }
        if (keepCpuCopy) {
            if (std::optional<DecodedImage> pixels = decodeKtx2Level(image, 0))
                texture.m_original = std::move(pixels->rgba);
            else
                MGE_LOG_WARN("Texture", "KTX2: no CPU copy of an ASTC texture");
        }
        return texture;
    }

    std::uint32_t Texture2D::fullMipCount(std::uint32_t width, std::uint32_t height) {
        std::uint32_t levels = 1;
        for (std::uint32_t size = std::max(width, height); size > 1; size >>= 1) ++levels;
        return levels;
    }

    Texture2D Texture2D::fromPixels(GpuDevice& device, std::uint32_t width, std::uint32_t height,
                                    const std::uint8_t* rgba, bool keepCpuCopy) {
        return fromPixels(device, width, height, rgba, TextureOptions{keepCpuCopy, false});
    }

    Texture2D Texture2D::fromPixels(GpuDevice& device, std::uint32_t width, std::uint32_t height,
                                    const std::uint8_t* rgba, const TextureOptions& options) {
        const bool keepCpuCopy = options.keepCpuCopy;
        const bool mips = options.mipmaps && std::max(width, height) > 1;
        Texture2D texture;
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | (mips ? SDL_GPU_TEXTUREUSAGE_COLOR_TARGET : 0u);
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = mips ? fullMipCount(width, height) : 1;
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        texture.m_texture = device.createTexture(info);
        if (!texture.m_texture) return {};
        texture.m_width = width;
        texture.m_height = height;
        const std::vector<std::uint8_t> flipped = flipRows(rgba, width, height);
        if (!device.uploadToTexture(texture.m_texture, 0, 0, width, height, flipped.data())) return {};
        texture.m_levels = info.num_levels;
        if (mips) {
            if (!device.generateMipmaps(texture.m_texture)) return {};
            texture.m_generatedMips = true;
        }
        if (keepCpuCopy) texture.m_original.assign(rgba, rgba + std::size_t(width) * height * 4);
        return texture;
    }

    Texture2D Texture2D::blank(GpuDevice& device, std::uint32_t width, std::uint32_t height,
                               SDL_GPUTextureFormat format, bool mipmaps) {
        Texture2D texture;
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = format;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = mipmaps ? fullMipCount(width, height) : 1;
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        texture.m_texture = device.createTexture(info);
        CommandBuffer cmd = device.acquireCommandBuffer();
        if (!texture.m_texture || !cmd) return {};
        ColorTarget target;
        target.texture = texture.m_texture.get();
        cmd.beginRenderPass(target); // Clears it
        if (info.num_levels > 1) SDL_GenerateMipmapsForGPUTexture(cmd.get(), texture.m_texture.get());
        if (!cmd.submit()) return {};
        texture.m_width = width;
        texture.m_height = height;
        texture.m_levels = info.num_levels;
        texture.m_format = format;
        return texture;
    }

    std::optional<DecodedImage> decodeImageFile(const std::filesystem::path& path) {
        const std::filesystem::path full = path.is_absolute() ? path : assetPath(path.generic_string());
        int width = 0, height = 0, channels = 0;
        std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        if (bytes && isKtx2(bytes->data(), bytes->size())) {
            std::string error;
            const std::optional<Ktx2Image> ktx2 = parseKtx2(bytes->data(), bytes->size(), &error);
            if (!ktx2) {
                MGE_LOG_ERROR("Texture", "Failed to read ", full.string(), ": ", error);
                return std::nullopt;
            }
            DecodedImage image;
            image.width = ktx2->width;
            image.height = ktx2->height;
            image.ktx2 = std::move(*bytes);
            return image;
        }
        stbi_uc* pixels = bytes && bytes->size() <= static_cast<std::size_t>(std::numeric_limits<int>::max())
                              ? stbi_load_from_memory(bytes->data(), static_cast<int>(bytes->size()), &width,
                                                      &height, &channels, 4) // Always RGBA
                              : nullptr;
        if (!pixels) {
            MGE_LOG_ERROR("Texture", "Failed to read ", full.string(), ": ",
                          bytes ? stbi_failure_reason() : "can't open");
            return std::nullopt;
        }
        DecodedImage image;
        image.width = static_cast<std::uint32_t>(width);
        image.height = static_cast<std::uint32_t>(height);
        image.rgba.assign(pixels, pixels + std::size_t(width) * std::size_t(height) * 4);
        stbi_image_free(pixels);
        return image;
    }

    Texture2D Texture2D::fromFile(GpuDevice& device, const std::filesystem::path& path, bool keepCpuCopy) {
        return fromFile(device, path, TextureOptions{keepCpuCopy, false});
    }

    Texture2D Texture2D::fromFile(GpuDevice& device, const std::filesystem::path& path,
                                  const TextureOptions& options) {
        const bool keepCpuCopy = options.keepCpuCopy;
        const std::filesystem::path full = path.is_absolute() ? path : assetPath(path.generic_string());
        int width = 0, height = 0, channels = 0;
        const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        if (bytes && isKtx2(bytes->data(), bytes->size())) {
            std::string error;
            const std::optional<Ktx2Image> ktx2 = parseKtx2(bytes->data(), bytes->size(), &error);
            if (!ktx2) {
                MGE_LOG_ERROR("Texture", "Failed to read ", full.string(), ": ", error);
                return {};
            }
            return fromKtx2(device, *ktx2, keepCpuCopy);
        }
        stbi_uc* pixels = bytes && bytes->size() <= static_cast<std::size_t>(std::numeric_limits<int>::max())
                              ? stbi_load_from_memory(bytes->data(), static_cast<int>(bytes->size()), &width,
                                                      &height, &channels, 4) // Always RGBA
                              : nullptr;
        if (!pixels) {
            MGE_LOG_ERROR("Texture", "Failed to read ", full.string(), ": ",
                          bytes ? stbi_failure_reason() : "can't open");
            return {};
        }
        Texture2D texture = fromPixels(device, static_cast<std::uint32_t>(width),
                                       static_cast<std::uint32_t>(height), pixels, options);
        stbi_image_free(pixels);
        if (texture) MGE_LOG_DEBUG("Texture", full.filename().string(), ": ", width, "x", height);
        return texture;
    }

    Texture2D Texture2D::fromDecoded(GpuDevice& device, const DecodedImage& image,
                                     const TextureOptions& options) {
        if (!image.ktx2.empty()) return fromMemory(device, image.ktx2.data(), image.ktx2.size(), options);
        return fromPixels(device, image.width, image.height, image.rgba.data(), options);
    }

    Texture2D Texture2D::fromMemory(GpuDevice& device, const std::uint8_t* bytes, std::size_t size,
                                    bool keepCpuCopy) {
        return fromMemory(device, bytes, size, TextureOptions{keepCpuCopy, false});
    }

    Texture2D Texture2D::fromMemory(GpuDevice& device, const std::uint8_t* bytes, std::size_t size,
                                    const TextureOptions& options) {
        const bool keepCpuCopy = options.keepCpuCopy;
        if (!bytes || size == 0 || size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            MGE_LOG_ERROR("Texture", "fromMemory: invalid input buffer");
            return {};
        }
        if (isKtx2(bytes, size)) {
            std::string error;
            const std::optional<Ktx2Image> ktx2 = parseKtx2(bytes, size, &error);
            if (!ktx2) {
                MGE_LOG_ERROR("Texture", "Failed to read KTX2 from memory: ", error);
                return {};
            }
            return fromKtx2(device, *ktx2, keepCpuCopy);
        }
        int width = 0, height = 0, channels = 0;
        stbi_uc* pixels = stbi_load_from_memory(bytes, static_cast<int>(size), &width, &height, &channels, 4);
        if (!pixels) {
            MGE_LOG_ERROR("Texture", "Failed to decode image from memory: ", stbi_failure_reason());
            return {};
        }
        Texture2D texture = fromPixels(device, static_cast<std::uint32_t>(width),
                                       static_cast<std::uint32_t>(height), pixels, options);
        stbi_image_free(pixels);
        return texture;
    }

    Texture2D Texture2D::white(GpuDevice& device) {
        const std::uint8_t pixel[4] = {255, 255, 255, 255};
        return fromPixels(device, 1, 1, pixel);
    }

    bool Texture2D::updateRegion(GpuDevice& device, std::uint32_t x, std::uint32_t y, std::uint32_t width,
                                 std::uint32_t height, const std::uint8_t* rgba) {
        if (!m_texture || x + width > m_width || y + height > m_height) return false;
        if (m_format != SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) return false; // Compressed / sRGB KTX2
        const std::vector<std::uint8_t> flipped = flipRows(rgba, width, height);
        // On the GPU the region is flipped vertically
        if (!device.uploadToTexture(m_texture, x, m_height - y - height, width, height, flipped.data()))
            return false;
        return !m_generatedMips || device.generateMipmaps(m_texture);
    }

    bool Texture2D::copyFromOriginal(GpuDevice& device, std::uint32_t srcX, std::uint32_t srcY,
                                     std::uint32_t width, std::uint32_t height, std::uint32_t dstX,
                                     std::uint32_t dstY) {
        if (m_original.empty() || srcX + width > m_width || srcY + height > m_height) return false;
        std::vector<std::uint8_t> region(std::size_t(width) * height * 4);
        for (std::uint32_t row = 0; row < height; row++)
            std::memcpy(&region[std::size_t(row) * width * 4],
                        &m_original[((srcY + row) * m_width + srcX) * 4], std::size_t(width) * 4);
        return updateRegion(device, dstX, dstY, width, height, region.data());
    }
}
