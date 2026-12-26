// For the C tests that look at a captured frame: the C API has nothing that reads pictures into memory
#include <mge/procgen/Image.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

extern "C" {
std::uint8_t* testReadPng(const char* path, int* width, int* height);
}

// RGBA, first row at the top; to be freed. NULL if it can't be read
std::uint8_t* testReadPng(const char* path, int* width, int* height) {
    const auto image = mge::readPng(path);
    if (!image) return nullptr;
    const std::size_t bytes = std::size_t(image->width()) * std::size_t(image->height()) * 4;
    auto* pixels = static_cast<std::uint8_t*>(std::malloc(bytes));
    if (!pixels) return nullptr;
    std::memcpy(pixels, image->data(), bytes);
    *width = static_cast<int>(image->width());
    *height = static_cast<int>(image->height());
    return pixels;
}
