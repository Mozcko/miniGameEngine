#pragma once

#include <mge/core/ProfileSite.h>
#include <mge/gpu/CommandBuffer.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace mge {

    class GpuDevice;
    class Profiler;

    // Names what the rest of the block records: a debug group for RenderDoc and the like and, while the GPU
    // is being timed (MGE_GPU_TIMING=1, GpuModule::setTiming), a "gpu.<name>" line of the profiler. Not
    // inside of a render or compute pass: open it before the pass, and end the pass first. `name`: a literal.
    class GpuScope {
    public:
        // Whole: nothing inside is timed on its own, as one render pass covers it all
        enum class Kind {
            Parts,
            Whole
        };

        GpuScope(CommandBuffer& cmd, const char* name, Kind kind = Kind::Parts);
        ~GpuScope();
        GpuScope(const GpuScope&) = delete;
        GpuScope& operator=(const GpuScope&) = delete;

    private:
        CommandBuffer* m_cmd = nullptr;
    };

    // How long the GPU takes for each GpuScope (#530). SDL GPU has no timestamps, so at the borders of a
    // scope the work so far is submitted and waited for. The parts of a frame that would overlap are done one
    // after the other: they add up to more than an untimed frame takes, and the frame rate drops. Compare
    // them with each other, and with themselves after a change. GpuModule owns one while timing is on.
    class GpuTimer {
    public:
        explicit GpuTimer(GpuDevice& device);

        // From here to endFrame(), scopes of this command buffer are timed. "gpu.frame" is all of it.
        void beginFrame(CommandBuffer& cmd);
        // Submits what is left (cmd is empty afterwards) and hands the times to the profiler
        void endFrame(CommandBuffer& cmd, Profiler& profiler);

    private:
        friend class CommandBuffer;

        struct Entry {
            const char* scope = nullptr;
            std::string name; // In the profiler
            ProfileSite site;
            std::uint64_t ticks = 0; // This frame
            std::uint32_t calls = 0;
        };

        void begin(CommandBuffer& cmd, const char* name, bool whole);
        void end(CommandBuffer& cmd);
        void runBefore(CommandBuffer& cmd, const char* name); // CommandBuffer::submitBefore
        std::uint64_t run(CommandBuffer& cmd);                // Submits and waits
        void addToOpen(std::uint64_t ticks);
        void flush(CommandBuffer& cmd);
        std::size_t find(const char* name);

        GpuDevice& m_device;
        std::uint64_t m_overhead = 0; // Of submitting nothing and waiting for it
        std::deque<Entry> m_entries;  // In order of appearance
        std::vector<std::size_t> m_open;
        int m_untimed = 0; // Open scopes inside of a whole one, that one included
    };

} // namespace mge
