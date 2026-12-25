#include <doctest/doctest.h>

#include <mge/core/Allocations.h>
#include <mge/core/Profiler.h>
#include <mge/core/ScratchVector.h>

#include <cstdint>
#include <memory>
#include <new>
#include <thread>
#include <utility>
#include <vector>

using namespace mge;

namespace {
    // Escapes the compiler's view: it may remove a new/delete pair it can see through
    void keep(std::unique_ptr<int> value) {
        static std::vector<std::unique_ptr<int>> s_kept = [] {
            std::vector<std::unique_ptr<int>> kept;
            kept.reserve(1024);
            return kept;
        }();
        s_kept.push_back(std::move(value));
    }

    const Profiler::Entry& entry(const Profiler& profiler, const char* name) {
        for (const Profiler::Entry& e : profiler.entries())
            if (e.name == name) return e;
        FAIL("no scope named " << name);
        return profiler.entries().front();
    }
}

TEST_CASE("Allocations: counted per thread and in total, or always 0 (#494)") {
    keep(nullptr); // Its list allocates now
    const AllocationStats thread = threadAllocations(), total = totalAllocations();
    keep(std::make_unique<int>(1));
    const std::uint64_t expected = countsAllocations() ? 1 : 0;
    CHECK(threadAllocations().count - thread.count == expected);
    CHECK(threadAllocations().bytes - thread.bytes == expected * sizeof(int));
    CHECK(totalAllocations().count - total.count >= expected);

    const std::uint64_t mainBefore = threadAllocations().count, totalBefore = totalAllocations().count;
    std::uint64_t inWorker = 0;
    std::thread worker([&] {
        const std::uint64_t start = threadAllocations().count;
        for (int i = 0; i < 50; i++) keep(std::make_unique<int>(i));
        inWorker = threadAllocations().count - start;
    });
    worker.join();
    const std::uint64_t inMain = threadAllocations().count - mainBefore;
    CHECK(inWorker == 50 * expected);
    CHECK(inMain < 50); // Starting the thread, not what it allocated
    CHECK(totalAllocations().count - totalBefore >= inWorker + inMain);
}

TEST_CASE("Allocations: over-aligned types, arrays and nothrow") {
    struct alignas(64) Aligned {
        float values[16];
    };
    std::vector<Aligned> aligned(3);
    CHECK(reinterpret_cast<std::uintptr_t>(aligned.data()) % 64 == 0);
    const auto array = std::make_unique<Aligned[]>(2);
    CHECK(reinterpret_cast<std::uintptr_t>(array.get()) % 64 == 0);
    const std::unique_ptr<int[]> nothrow(new (std::nothrow) int[4]{1, 2, 3, 4});
    REQUIRE(nothrow);
    CHECK(nothrow[3] == 4);
}

TEST_CASE("Profiler: heap allocations per scope and per frame (#494)") {
    Profiler profiler;
    for (int frame = 0; frame < 3; frame++) { // The first frame also allocates the profiler's own entries
        profiler.beginFrame();
        {
            ScopedTimer outer(profiler, "outer");
            keep(std::make_unique<int>(1));
            {
                ScopedTimer inner(profiler, "inner");
                keep(std::make_unique<int>(2));
                keep(std::make_unique<int>(3));
            }
            ScopedTimer quiet(profiler, "quiet");
        }
        keep(std::make_unique<int>(4)); // Outside every scope
        profiler.endFrame();
    }
    const std::uint32_t one = countsAllocations() ? 1 : 0;
    CHECK(entry(profiler, "inner").allocations == 2 * one);
    CHECK(entry(profiler, "outer").allocations == 3 * one); // Scopes inside included
    CHECK(entry(profiler, "quiet").allocations == 0);
    CHECK(profiler.frameAllocations().count == 4 * one);
    CHECK(profiler.frameAllocations().bytes == 4 * one * sizeof(int));
}

TEST_CASE("ScratchVector: nested uses get different vectors, later ones reuse the memory (#494)") {
    const int* first = nullptr;
    {
        ScratchVector<int> a;
        a->assign(100, 1);
        first = a->data();
        ScratchVector<int> b;
        b->assign(50, 2);
        CHECK(b->data() != a->data());
        CHECK((*a)[99] == 1);
    }
    const std::uint64_t before = threadAllocations().count;
    {
        ScratchVector<int> a;
        CHECK(a->empty());
        a->resize(100);
        CHECK(a->data() == first); // Last returned, first taken
        ScratchVector<int> b;
        CHECK(b->empty());
        b->resize(50);
    }
    CHECK(threadAllocations().count == before);
}
