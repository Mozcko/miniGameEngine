#pragma once

#include <cstdint>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

// Bit scans for code that handles 64 cells at a time (#498). C++20 has them in <bit>.
namespace mge {

    // Position (0–63) of the lowest set bit. `bits` must not be 0.
    inline int lowestBit(std::uint64_t bits) {
#if defined(_MSC_VER) && !defined(__clang__)
        unsigned long position = 0;
        _BitScanForward64(&position, bits);
        return static_cast<int>(position);
#else
        return __builtin_ctzll(bits);
#endif
    }

    // Position (0–63) of the highest set bit. `bits` must not be 0.
    inline int highestBit(std::uint64_t bits) {
#if defined(_MSC_VER) && !defined(__clang__)
        unsigned long position = 0;
        _BitScanReverse64(&position, bits);
        return static_cast<int>(position);
#else
        return 63 - __builtin_clzll(bits);
#endif
    }

} // namespace mge
