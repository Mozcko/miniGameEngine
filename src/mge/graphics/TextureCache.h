#pragma once

#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/Texture2D.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

namespace mge {

    // Shares decoded textures between models: each image file (or embedded image) is decoded and uploaded
    // once, however many models use it. Pass one cache to every uploadModel() call that loads models with
    // common textures (character outfits, prop packs). Without it, each model uploads its own copy: every
    // texture costs a decode, an upload buffer and its GPU memory again, which can exhaust the driver's
    // allocations.
    //
    // The cached textures stay alive while the cache or any model holds them: clear() the cache (and release
    // the models) before the GpuDevice shuts down. Not thread-safe: use it from the thread that uploads.
    class TextureCache {
    public:
        // The texture of an image file (relative to the assets root or absolute); null if it can't be read
        // (the reason is logged, and the next call tries again).
        // mipmaps (#407): with a generated mip chain (cached apart from the plain texture)
        std::shared_ptr<const Texture2D> file(GpuDevice& device, const std::filesystem::path& path,
                                              bool mipmaps = false);
        // An encoded image in memory (e.g. embedded in a .glb), keyed by its size and a 64-bit hash of its
        // bytes; null if it can't be decoded.
        std::shared_ptr<const Texture2D> memory(GpuDevice& device, const std::uint8_t* bytes,
                                                std::size_t size, bool mipmaps = false);

        std::size_t size() const { return m_textures.size(); }
        void clear() { m_textures.clear(); }

    private:
        std::unordered_map<std::string, std::shared_ptr<const Texture2D>> m_textures;
    };

} // namespace mge
