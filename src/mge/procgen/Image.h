#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace mge {

    // RGBA8 CPU image (row 0 at the top), for procedural textures (#34). Uploaded to the GPU via
    // Texture2D::fromPixels(device, w, h, image.data()). Headless: no dependencies.
    class Image {
    public:
        Image() = default;
        Image(std::uint32_t width, std::uint32_t height, const glm::vec4& fill = glm::vec4(0.0f));
        // Takes RGBA8 rows, top row first; an empty image if the size does not match width × height × 4
        static Image fromPixels(std::uint32_t width, std::uint32_t height, std::vector<std::uint8_t> rgba);

        std::uint32_t width() const { return m_width; }
        std::uint32_t height() const { return m_height; }
        bool empty() const { return m_pixels.empty(); }
        const std::uint8_t* data() const { return m_pixels.data(); }
        const std::vector<std::uint8_t>& pixels() const { return m_pixels; }

        // Color in [0, 1] (clamped). Out of bounds: get = transparent, set = ignored
        glm::vec4 get(int x, int y) const;
        void set(int x, int y, const glm::vec4& color);
        void fill(const glm::vec4& color);

    private:
        std::uint32_t m_width = 0;
        std::uint32_t m_height = 0;
        std::vector<std::uint8_t> m_pixels;
    };

    // Stored = uncompressed deflate blocks (fast, large); Deflate = adaptive row filters + LZ77 (#358)
    enum class PngCompression {
        Stored,
        Deflate
    };

    // Dependency-free PNG writer (RGBA8), valid in any viewer. For inspecting generated textures, captures
    // and snapshot goldens. Returns false if writing failed.
    std::vector<std::uint8_t> encodePng(const Image& image,
                                        PngCompression compression = PngCompression::Stored);
    bool writePng(const Image& image, const std::filesystem::path& path,
                  PngCompression compression = PngCompression::Stored);

    // Dependency-free PNG reader (#358): 8-bit greyscale, grey+alpha, RGB, RGBA and palette images (with
    // tRNS), 16-bit channels (truncated to 8), any filter, Adam7 interlacing. Returns RGBA8 or nullopt with a
    // reason in `error`. CRCs are checked.
    std::optional<Image> decodePng(const std::uint8_t* data, std::size_t size, std::string* error = nullptr);
    std::optional<Image> readPng(const std::filesystem::path& path, std::string* error = nullptr);
}
