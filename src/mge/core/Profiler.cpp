#include <mge/core/Profiler.h>

#include <mge/core/Log.h>

#include <algorithm>
#include <atomic>

namespace mge {

    namespace {
        std::uint32_t nextProfilerId() {
            static std::atomic<std::uint32_t> last{0};
            return last.fetch_add(1, std::memory_order_relaxed) + 1;
        }
    }

    Profiler::Profiler()
        : m_id(nextProfilerId()), m_mainThreadId(std::this_thread::get_id()),
          m_allocationsBefore(totalAllocations()) {}

    void Profiler::setEnabled(bool enabled) {
        m_enabled = enabled;
    }

    const std::vector<Profiler::Entry>& Profiler::entries() const {
        return m_entries;
    }

    void Profiler::beginFrame() {
        if (!m_enabled) {
            return;
        }
        MGE_ASSERT(std::this_thread::get_id() == m_mainThreadId,
                   "Profiler must only be used from the main thread");
        m_depth -= static_cast<int>(m_openStack.size());
        m_openStack.clear();
        for (auto& acc : m_accumulators) {
            acc = {};
        }
        m_frameStart = std::chrono::steady_clock::now();
        m_frameStartTicks = detail::cpuTicks();
    }

    void Profiler::endFrame() {
        if (!m_enabled) {
            return;
        }
        MGE_ASSERT(std::this_thread::get_id() == m_mainThreadId,
                   "Profiler must only be used from the main thread");
        MGE_ASSERT(m_depth == 0, "Profiler: unclosed scopes remaining at end of frame");

        // The length of a tick, measured over this very frame
        const float frameMs =
            std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - m_frameStart).count();
        const std::uint64_t frameTicks = detail::cpuTicks() - m_frameStartTicks;
        const float msPerTick = frameTicks > 0 ? frameMs / static_cast<float>(frameTicks) : 0.0f;

        for (std::size_t i = 0; i < m_entries.size(); ++i) {
            auto& entry = m_entries[i];
            auto& acc = m_accumulators[i];
            auto& hist = m_history[i];

            const float lastMs = static_cast<float>(acc.ticks) * msPerTick;
            entry.lastMs = lastMs;
            entry.calls = acc.calls;
            entry.allocations = acc.allocations;

            if (hist.count == 0) {
                entry.averageMs = lastMs;
            } else {
                constexpr float kAlpha = 0.1f;
                entry.averageMs = entry.averageMs + kAlpha * (lastMs - entry.averageMs);
            }

            hist.samples[hist.head] = lastMs;
            hist.head = (hist.head + 1) % kWindowFrames;
            if (hist.count < kWindowFrames) {
                hist.count++;
            }

            float maxVal = 0.0f;
            for (std::size_t s = 0; s < hist.count; ++s) {
                maxVal = std::max(maxVal, hist.samples[s]);
            }
            entry.maxMs = maxVal;

            acc = {};
        }
        const AllocationStats now = totalAllocations();
        m_frameAllocations = {now.count - m_allocationsBefore.count, now.bytes - m_allocationsBefore.bytes};
        m_allocationsBefore = now;

#if defined(TRACY_ENABLE)
        FrameMark;
#endif
    }

    std::size_t Profiler::findEntry(std::string_view name, ProfileSite* site) {
        std::size_t index = 0;
        while (index < m_entries.size() && m_entries[index].name != name) index++;
        if (index == m_entries.size()) {
            Entry entry;
            entry.name = std::string(name);
            entry.depth = m_depth;
            m_entries.push_back(std::move(entry));
            m_accumulators.push_back(Accumulator{});
            EntryHistory hist;
            hist.samples.resize(kWindowFrames, 0.0f);
            m_history.push_back(std::move(hist));
        }
        if (site) site->m_entry.store(std::uint64_t(m_id) << 32 | index, std::memory_order_relaxed);
        return index;
    }

    void Profiler::begin(std::string_view name, ProfileSite* site) {
        if (!m_enabled) {
            return;
        }
        m_openStack.emplace_back(); // First, because it may allocate
        m_openStack.back() = open(name, site);
    }

    void Profiler::add(std::string_view name, ProfileSite& site, std::uint64_t ticks,
                       std::uint64_t allocations, std::uint32_t calls) {
        if (!m_enabled) return;
        const OpenScope scope = open(name, &site);
        m_depth--;
        Accumulator& accumulator = m_accumulators[scope.entryIndex];
        accumulator.ticks += ticks;
        accumulator.calls += calls;
        accumulator.allocations += static_cast<std::uint32_t>(allocations);
    }

    void Profiler::end() {
        if (!m_enabled) {
            return;
        }
        MGE_ASSERT(std::this_thread::get_id() == m_mainThreadId,
                   "Profiler must only be used from the main thread");
        if (m_openStack.empty()) {
            MGE_ASSERT(false, "Profiler::end() called without begin()");
            return;
        }
        close(m_openStack.back());
        m_openStack.pop_back();
    }

} // namespace mge
