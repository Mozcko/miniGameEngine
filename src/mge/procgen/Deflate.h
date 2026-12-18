#pragma once

#include <cstdint>
#include <optional>
#include <vector>

// Dependency-free deflate (RFC 1951) and zlib (RFC 1950) streams, for PNG files (#358).
namespace mge::deflate {

    // Raw deflate: greedy LZ77 (32 KiB window, hash chains) with the fixed Huffman code. Small and
    // deterministic, not as tight as zlib, but rendered frames shrink 5-20x.
    std::vector<std::uint8_t> compress(const std::uint8_t* data, std::size_t size);
    // Raw deflate with stored, fixed and dynamic Huffman blocks. nullopt on malformed input or when the
    // output would exceed maxSize
    std::optional<std::vector<std::uint8_t>> decompress(const std::uint8_t* data, std::size_t size,
                                                        std::size_t maxSize = std::size_t(1) << 30);

    std::uint32_t adler32(const std::uint8_t* data, std::size_t size);
    // zlib wrapper: 2-byte header + deflate + Adler-32. `compressed` = false writes stored blocks
    std::vector<std::uint8_t> zlibCompress(const std::uint8_t* data, std::size_t size,
                                           bool compressed = true);
    // Checks the header and the Adler-32
    std::optional<std::vector<std::uint8_t>> zlibDecompress(const std::uint8_t* data, std::size_t size,
                                                            std::size_t maxSize = std::size_t(1) << 30);

} // namespace mge::deflate
