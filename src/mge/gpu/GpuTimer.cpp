#include <mge/gpu/GpuTimer.h>

#include <mge/core/CpuTicks.h>
#include <mge/core/Profiler.h>
#include <mge/gpu/GpuDevice.h>

#include <algorithm>
#include <cstring>

namespace mge {

    GpuScope::GpuScope(CommandBuffer& cmd, const char* name, Kind kind) : m_cmd(cmd ? &cmd : nullptr) {
        if (m_cmd) m_cmd->beginScope(name, kind == Kind::Whole);
    }

    GpuScope::~GpuScope() {
        if (m_cmd) m_cmd->endScope();
    }

    GpuTimer::GpuTimer(GpuDevice& device) : m_device(device) {
        m_device.waitIdle();
        for (int i = 0; i < 8; i++) {
            CommandBuffer empty = m_device.acquireCommandBuffer();
            const std::uint64_t ticks = run(empty);
            m_overhead = i == 0 ? ticks : std::min(m_overhead, ticks);
        }
    }

    void GpuTimer::beginFrame(CommandBuffer& cmd) {
        m_open.clear();
        m_untimed = 0;
        for (Entry& entry : m_entries) {
            entry.ticks = 0;
            entry.calls = 0;
        }
        m_device.waitIdle(); // The uploads before the frame aren't part of it
        cmd.m_timer = this;
        cmd.beginScope("frame", false);
    }

    void GpuTimer::endFrame(CommandBuffer& cmd, Profiler& profiler) {
        while (!m_open.empty()) cmd.endScope();
        cmd.m_timer = nullptr;
        cmd.cancel(); // Empty since the last scope ended
        for (Entry& entry : m_entries) {
            if (entry.calls > 0) profiler.add(entry.name, entry.site, entry.ticks, 0, entry.calls);
        }
    }

    void GpuTimer::begin(CommandBuffer& cmd, const char* name, bool whole) {
        if (m_untimed > 0) {
            m_untimed++;
            return;
        }
        flush(cmd); // For the scopes around it
        const std::size_t index = find(name);
        m_entries[index].calls++;
        m_open.push_back(index);
        if (whole) m_untimed = 1;
    }

    void GpuTimer::end(CommandBuffer& cmd) {
        if (m_untimed > 1) {
            m_untimed--;
            return;
        }
        m_untimed = 0;
        if (m_open.empty()) return;
        flush(cmd);
        m_open.pop_back();
    }

    void GpuTimer::flush(CommandBuffer& cmd) {
        if (m_open.empty()) return;
        addToOpen(run(cmd));
        cmd.m_cmd = m_device.acquireCommandBuffer().release();
    }

    void GpuTimer::runBefore(CommandBuffer& cmd, const char* name) {
        const std::uint64_t ticks = run(cmd);
        addToOpen(ticks);
        Entry& entry = m_entries[find(name)];
        entry.ticks += ticks;
        entry.calls++;
    }

    void GpuTimer::addToOpen(std::uint64_t ticks) {
        for (std::size_t i = 0; i < m_open.size(); i++) {
            // Once for a scope inside of another one with the same name
            const auto first = std::find(m_open.begin(), m_open.end(), m_open[i]);
            if (static_cast<std::size_t>(first - m_open.begin()) == i) m_entries[m_open[i]].ticks += ticks;
        }
    }

    std::uint64_t GpuTimer::run(CommandBuffer& cmd) {
        const std::uint64_t start = detail::cpuTicks();
        cmd.submitAndWait();
        const std::uint64_t ticks = detail::cpuTicks() - start;
        return ticks > m_overhead ? ticks - m_overhead : 0;
    }

    std::size_t GpuTimer::find(const char* name) {
        std::size_t index = 0;
        while (index < m_entries.size() && std::strcmp(m_entries[index].scope, name) != 0) index++;
        if (index == m_entries.size()) {
            Entry& entry = m_entries.emplace_back();
            entry.scope = name;
            entry.name = std::string("gpu.") + name;
        }
        return index;
    }

} // namespace mge
