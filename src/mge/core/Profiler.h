#pragma once

#include <mge/core/Allocations.h>
#include <mge/core/CpuTicks.h>
#include <mge/core/Log.h>
#include <mge/core/ProfileSite.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifndef MGE_PROFILING
#define MGE_PROFILING 1
#endif

#if defined(TRACY_ENABLE)
#include <tracy/Tracy.hpp>
#endif

namespace mge {

    // CPU timings by name, aggregated per frame. One Profiler per Application (no singletons).
    // Main thread only (MGE_ASSERT if used from another thread).
    class Profiler {
    public:
        struct Entry {
            std::string name;
            float lastMs = 0.0f;     // Total from the last completed frame
            float averageMs = 0.0f;  // Exponential moving average (alpha 0.1)
            float maxMs = 0.0f;      // Maximum over the last ~2 s (or kWindowFrames frames)
            std::uint32_t calls = 0; // Calls in the last frame
            int depth = 0;           // Nesting depth (for indentation in the overlay)
            // Heap allocations in the last frame, scopes inside included (0 unless countsAllocations())
            std::uint32_t allocations = 0;
        };

        Profiler();
        ~Profiler() = default;

        Profiler(const Profiler&) = delete;
        Profiler& operator=(const Profiler&) = delete;
        Profiler(Profiler&&) = delete;
        Profiler& operator=(Profiler&&) = delete;

        void beginFrame();
        void endFrame(); // Closes the frame: moves accumulators into lastMs/averageMs
        // Prefer MGE_PROFILE_SCOPE. `site` saves looking the name up every time
        void begin(std::string_view name, ProfileSite* site = nullptr);
        void end();
        // Something measured on another thread or on the GPU, as if it had run here: `ticks` of
        // detail::cpuTicks()
        void add(std::string_view name, ProfileSite& site, std::uint64_t ticks, std::uint64_t allocations,
                 std::uint32_t calls = 1);
        const std::vector<Entry>& entries() const; // In order of first appearance (stable across frames)
        // Heap allocations of every thread in the last frame (0 unless countsAllocations())
        const AllocationStats& frameAllocations() const { return m_frameAllocations; }
        void setEnabled(bool enabled);
        bool enabled() const { return m_enabled; } // Disabled = begin/end are no-ops (~0 cost)

    private:
        friend class ScopedTimer;

        static constexpr std::size_t kWindowFrames = 120; // ~2 s at 60 FPS

        struct OpenScope {
            std::size_t entryIndex = 0;
            std::uint64_t startAllocations = 0;
            std::uint64_t startTicks = 0;
        };

        struct Accumulator {
            std::uint64_t ticks = 0; // endFrame() turns them into ms
            std::uint32_t calls = 0;
            std::uint32_t allocations = 0;
        };

        struct EntryHistory {
            std::vector<float> samples;
            std::size_t head = 0;
            std::size_t count = 0;
        };

        // Inline, and with as little as possible around the two clock reads: a scope may run thousands of
        // times per frame
        OpenScope open(std::string_view name, ProfileSite* site) {
            MGE_ASSERT(std::this_thread::get_id() == m_mainThreadId,
                       "Profiler must only be used from the main thread");
            const std::uint64_t known = site ? site->m_entry.load(std::memory_order_relaxed) : 0;
            OpenScope scope;
            scope.entryIndex =
                known >> 32 == m_id ? static_cast<std::uint32_t>(known) : findEntry(name, site);
            m_depth++;
            scope.startAllocations = threadAllocations().count;
            scope.startTicks = detail::cpuTicks();
            return scope;
        }
        void close(const OpenScope& scope) {
            const std::uint64_t now = detail::cpuTicks();
            Accumulator& accumulator = m_accumulators[scope.entryIndex];
            accumulator.ticks += now - scope.startTicks;
            accumulator.calls++;
            accumulator.allocations +=
                static_cast<std::uint32_t>(threadAllocations().count - scope.startAllocations);
            m_depth--;
        }
        std::size_t findEntry(std::string_view name, ProfileSite* site); // Adds it if it is new

        std::uint32_t m_id; // Never reused, so a ProfileSite can tell profilers apart
        std::thread::id m_mainThreadId;
        bool m_enabled = true;

        std::vector<Entry> m_entries;
        std::vector<Accumulator> m_accumulators;
        std::vector<EntryHistory> m_history;
        std::vector<OpenScope> m_openStack; // Of begin(); a ScopedTimer keeps its own
        int m_depth = 0;                    // Open scopes
        std::chrono::steady_clock::time_point m_frameStart;
        std::uint64_t m_frameStartTicks = 0;
        AllocationStats m_allocationsBefore; // All threads, when the last frame ended
        AllocationStats m_frameAllocations;
    };

    class ScopedTimer {
    public:
        ScopedTimer(Profiler& profiler, std::string_view name, ProfileSite* site = nullptr)
            : ScopedTimer(&profiler, name, site) {}

        ScopedTimer(Profiler* profiler, std::string_view name, ProfileSite* site = nullptr)
            : m_profiler(profiler && profiler->enabled() ? profiler : nullptr) {
            if (m_profiler) m_scope = m_profiler->open(name, site);
        }

        ~ScopedTimer() {
            if (m_profiler) m_profiler->close(m_scope);
        }

        ScopedTimer(const ScopedTimer&) = delete;
        ScopedTimer& operator=(const ScopedTimer&) = delete;
        ScopedTimer(ScopedTimer&&) = delete;
        ScopedTimer& operator=(ScopedTimer&&) = delete;

    private:
        Profiler* m_profiler = nullptr;
        Profiler::OpenScope m_scope;
    };

} // namespace mge

#define MGE_CONCAT_INNER(a, b) a##b
#define MGE_CONCAT(a, b) MGE_CONCAT_INNER(a, b)

#if defined(MGE_PROFILING) && MGE_PROFILING
#if defined(TRACY_ENABLE)
#define MGE_TRACY_ZONE(name) ZoneScopedN(name)
#define MGE_TRACY_ZONE_AT(name)                                                                              \
    ZoneScoped;                                                                                              \
    ZoneName(std::string_view(name).data(), std::string_view(name).size())
#else
#define MGE_TRACY_ZONE(name) ((void)0)
#define MGE_TRACY_ZONE_AT(name) ((void)0)
#endif
// Times the rest of the block. `name` should be a string literal: Tracy needs one, and it is looked up only
// once
#define MGE_PROFILE_SCOPE(profiler, name)                                                                    \
    MGE_TRACY_ZONE(name);                                                                                    \
    static ::mge::ProfileSite MGE_CONCAT(mgeProfileSite, __LINE__);                                          \
    ::mge::ScopedTimer MGE_CONCAT(mgeProfileScope, __LINE__)(                                                \
        (profiler), (name),                                                                                  \
        ::mge::kIsProfileLiteral<decltype((name))> ? &MGE_CONCAT(mgeProfileSite, __LINE__) : nullptr)
// The same for a name built at run time, with the ProfileSite that is kept with it
#define MGE_PROFILE_SCOPE_AT(profiler, name, site)                                                           \
    MGE_TRACY_ZONE_AT(name);                                                                                 \
    ::mge::ScopedTimer MGE_CONCAT(mgeProfileScope, __LINE__)((profiler), (name), &(site))
#else
#define MGE_PROFILE_SCOPE(profiler, name) ((void)0)
#define MGE_PROFILE_SCOPE_AT(profiler, name, site) ((void)0)
#endif
