#pragma once

#include <cstdint>

namespace mge {

    // Heap allocations through operator new (std containers, make_unique…; not malloc in C libraries), since
    // the program or the thread started (#494). Counted only in builds with -DMGE_COUNT_ALLOCATIONS=ON (dev
    // and ci presets), which replace the global operator new. Elsewhere everything is 0 and costs nothing.
    // Profiler reports them per frame and per scope.
    struct AllocationStats {
        std::uint64_t count = 0;
        std::uint64_t bytes = 0;
    };

#ifdef MGE_COUNT_ALLOCATIONS
    constexpr bool countsAllocations() {
        return true;
    }
    AllocationStats totalAllocations();  // All threads
    AllocationStats threadAllocations(); // The calling thread
#else
    constexpr bool countsAllocations() {
        return false;
    }
    constexpr AllocationStats totalAllocations() {
        return {};
    }
    constexpr AllocationStats threadAllocations() {
        return {};
    }
#endif
}
