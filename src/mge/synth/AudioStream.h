#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// Streamed audio (#218), headless: a decoder fills a lock-free ring buffer on a worker thread, and the
// mixer's audio thread only reads from it (no decoding, allocation or locking there). For music that is too
// long to keep decoded (OGG via mge_audio's VorbisStreamDecoder) or generated on the fly.
namespace mge {

    // Produces audio at the mixer's sample rate. Used only by the thread that calls AudioStream::pump().
    class StreamDecoder {
    public:
        virtual ~StreamDecoder() = default;
        virtual int channels() const = 0; // 1 or 2
        // Up to `frames` interleaved frames into out; fewer (0) at the end of the data
        virtual std::size_t read(float* out, std::size_t frames) = 0;
        // Back to the start; false if impossible
        virtual bool rewind() = 0;
    };

    // Single producer (pump) / single consumer (read) stereo ring buffer around a decoder.
    // - Worker thread: pump() decodes until the ring is full (call it every few milliseconds).
    // - Game thread: restart() asks for playback from the start (the worker rewinds, stale audio is skipped).
    // - Audio thread: read() (the Mixer calls it for playStream).
    class AudioStream {
    public:
        // capacityFrames: ring size (e.g. 0.5–1 s); loop: rewind at the end instead of finishing
        AudioStream(std::unique_ptr<StreamDecoder> decoder, std::size_t capacityFrames, bool loop = true);
        AudioStream(const AudioStream&) = delete;
        AudioStream& operator=(const AudioStream&) = delete;

        // --- Worker thread ---
        // Decodes into the ring until it is full or the data ends. Returns the frames written.
        std::size_t pump();
        // Whether pump() has something to do: a restart, or less than half of the ring is left. From any
        // thread
        bool wantsData() const;

        // --- Game thread ---
        void restart();
        std::size_t capacity() const { return m_capacity; }
        std::size_t buffered() const; // Frames ready to play
        bool finished() const;        // Non-looping stream fully played
        // Frames played since the start or the last restart(): a clock for what goes with the sound (video,
        // #532). 0 until a restart has taken effect.
        std::uint64_t playedFrames() const;
        // Silent and in place while it is paused. This and the volume are ramped (no clicks)
        void setPaused(bool paused) { m_paused.store(paused, std::memory_order_relaxed); }
        bool paused() const { return m_paused.load(std::memory_order_relaxed); }
        void setGain(float gain) { m_gain.store(gain, std::memory_order_relaxed); }
        float gain() const { return m_gain.load(std::memory_order_relaxed); }
        // For those given to Mixer::attachStream: the mixer lets go of it
        void close() { m_closed.store(true, std::memory_order_release); }
        bool closed() const { return m_closed.load(std::memory_order_acquire); }
        std::uint64_t underruns() const { return m_underruns.load(std::memory_order_relaxed); }

        // --- Audio thread ---
        // Up to `frames` stereo frames into out; returns how many (the rest is left untouched). Counts an
        // underrun when the ring runs dry before the end of the data.
        std::size_t read(float* out, std::size_t frames);

    private:
        std::unique_ptr<StreamDecoder> m_decoder;
        std::size_t readDecoded(float* out,
                                std::size_t frames); // Rewinds when looping; sets m_ended at the end
        std::array<float, 2> m_pending{}; // One frame read ahead when the ring was full (producer only)
        bool m_hasPending = false;
        std::vector<float> m_ring; // capacity × 2 (stereo)
        std::vector<float> m_scratch;
        std::size_t m_capacity;
        bool m_loop;

        // Monotonic frame counters (index = counter % capacity)
        std::atomic<std::uint64_t> m_write{0}; // Producer
        std::atomic<std::uint64_t> m_read{0};  // Consumer
        // Restarts: the game bumps m_requested; the producer rewinds, records where the new data starts and
        // publishes m_epoch; the consumer then jumps to m_epochStart.
        std::atomic<std::uint32_t> m_requested{0};
        std::atomic<std::uint32_t> m_epoch{0};
        std::atomic<std::uint64_t> m_epochStart{0};
        std::uint32_t m_readEpoch = 0;    // Consumer
        std::atomic<bool> m_ended{false}; // Producer reached the end of non-looping data
        std::atomic<std::uint64_t> m_underruns{0};
        std::atomic<bool> m_paused{false};
        std::atomic<bool> m_closed{false};
        std::atomic<float> m_gain{1.0f};
        float m_heardGain = -1.0f; // Consumer: that of its last frame. < 0: none yet
    };

} // namespace mge
