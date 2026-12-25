#include <mge/graphics/TextureCache.h>

#include <mge/core/Assets.h>

#include <system_error>

namespace mge {

    namespace {

        std::uint64_t fnv1a(const std::uint8_t* bytes, std::size_t size) {
            std::uint64_t hash = 0xcbf29ce484222325ull;
            for (std::size_t i = 0; i < size; ++i) {
                hash ^= bytes[i];
                hash *= 0x100000001b3ull;
            }
            return hash;
        }

        std::shared_ptr<const Texture2D> share(Texture2D texture) {
            if (!texture) return nullptr;
            return std::make_shared<const Texture2D>(std::move(texture));
        }

    } // namespace

    std::shared_ptr<const Texture2D> TextureCache::file(GpuDevice& device, const std::filesystem::path& path,
                                                        bool mipmaps) {
        const std::filesystem::path full = path.is_absolute() ? path : assetPath(path.generic_string());
        std::error_code error;
        std::filesystem::path canonical = std::filesystem::weakly_canonical(full, error);
        if (error) canonical = full.lexically_normal();
        const std::string key = (mipmaps ? "file-mips:" : "file:") + canonical.generic_string();
        if (auto found = m_textures.find(key); found != m_textures.end()) return found->second;
        std::shared_ptr<const Texture2D> texture =
            share(Texture2D::fromFile(device, path, TextureOptions{false, mipmaps}));
        if (texture) m_textures.emplace(key, texture);
        return texture;
    }

    std::shared_ptr<const Texture2D> TextureCache::memory(GpuDevice& device, const std::uint8_t* bytes,
                                                          std::size_t size, bool mipmaps) {
        if (!bytes || size == 0) return share(Texture2D::fromMemory(device, bytes, size)); // Logs the error
        const std::string key = (mipmaps ? "memory-mips:" : "memory:") + std::to_string(size) + ":" +
                                std::to_string(fnv1a(bytes, size));
        if (auto found = m_textures.find(key); found != m_textures.end()) return found->second;
        std::shared_ptr<const Texture2D> texture =
            share(Texture2D::fromMemory(device, bytes, size, TextureOptions{false, mipmaps}));
        if (texture) m_textures.emplace(key, texture);
        return texture;
    }

} // namespace mge
