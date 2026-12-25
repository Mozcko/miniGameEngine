#include <mge/core/Allocations.h>

#ifdef MGE_COUNT_ALLOCATIONS

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

#if defined(_WIN32)
#include <malloc.h>
#endif

namespace {
    std::atomic<std::uint64_t> sTotalCount{0};
    std::atomic<std::uint64_t> sTotalBytes{0};
    thread_local mge::AllocationStats sThread;

    void* tryAllocate(std::size_t size, std::size_t alignment) {
        if (alignment <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) return std::malloc(size);
#if defined(_WIN32)
        return _aligned_malloc(size, alignment);
#else
        void* memory = nullptr;
        return posix_memalign(&memory, alignment, size) == 0 ? memory : nullptr;
#endif
    }

    // What the standard asks of operator new: never null, retrying while there is a new_handler
    void* allocate(std::size_t size, std::size_t alignment) {
        if (size == 0) size = 1;
        void* memory = tryAllocate(size, alignment);
        while (!memory) {
            const std::new_handler handler = std::get_new_handler();
            if (!handler) throw std::bad_alloc();
            handler();
            memory = tryAllocate(size, alignment);
        }
        sTotalCount.fetch_add(1, std::memory_order_relaxed);
        sTotalBytes.fetch_add(size, std::memory_order_relaxed);
        sThread.count++;
        sThread.bytes += size;
        return memory;
    }

    void freeAligned(void* memory) {
#if defined(_WIN32)
        _aligned_free(memory);
#else
        std::free(memory);
#endif
    }
}

// The array and nothrow forms call these
void* operator new(std::size_t size) {
    return allocate(size, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
}
void* operator new(std::size_t size, std::align_val_t alignment) {
    return allocate(size, static_cast<std::size_t>(alignment));
}
void operator delete(void* memory) noexcept {
    std::free(memory);
}
void operator delete(void* memory, std::size_t) noexcept {
    std::free(memory);
}
void operator delete(void* memory, std::align_val_t) noexcept {
    freeAligned(memory);
}
void operator delete(void* memory, std::size_t, std::align_val_t) noexcept {
    freeAligned(memory);
}

namespace mge {
    AllocationStats totalAllocations() {
        return {sTotalCount.load(std::memory_order_relaxed), sTotalBytes.load(std::memory_order_relaxed)};
    }
    AllocationStats threadAllocations() {
        return sThread;
    }
}

#endif
