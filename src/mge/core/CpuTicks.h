#pragma once

#include <chrono>
#include <cstdint>

#if defined(_M_X64)
#include <intrin.h>
#endif

namespace mge::detail {
    // Whether the CPU's counter runs at a constant rate, also while the CPU sleeps
    extern const bool kConstantCpuTicks;

    // A clock with a constant rate, in ticks of unknown length (#500): the CPU's counter where it can be
    // used, which takes about half as long to read as steady_clock
    inline std::uint64_t cpuTicks() {
#if defined(__aarch64__)
        std::uint64_t ticks = 0;
        __asm__ volatile("mrs %0, cntvct_el0" : "=r"(ticks));
        return ticks;
#else
#if defined(__x86_64__)
        if (kConstantCpuTicks) return __builtin_ia32_rdtsc();
#elif defined(_M_X64)
        if (kConstantCpuTicks) return __rdtsc();
#endif
        return static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
#endif
    }
}
