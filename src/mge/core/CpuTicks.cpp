#include <mge/core/CpuTicks.h>

#if defined(__x86_64__)
#include <cpuid.h>
#endif

namespace mge::detail {
    namespace {
        bool hasConstantCpuTicks() {
#if defined(__aarch64__)
            return true;
#elif defined(__x86_64__) || defined(_M_X64)
            // "Invariant TSC", which virtual machines may hide
            constexpr unsigned kLeaf = 0x80000007u, kInvariantTsc = 1u << 8;
#if defined(__x86_64__)
            unsigned a = 0, b = 0, c = 0, d = 0;
            return __get_cpuid(kLeaf, &a, &b, &c, &d) != 0 && (d & kInvariantTsc) != 0;
#else
            int registers[4] = {};
            __cpuid(registers, int(0x80000000u)); // The last leaf
            if (unsigned(registers[0]) < kLeaf) return false;
            __cpuid(registers, int(kLeaf));
            return (unsigned(registers[3]) & kInvariantTsc) != 0;
#endif
#else
            return false;
#endif
        }
    }

    const bool kConstantCpuTicks = hasConstantCpuTicks();
}
