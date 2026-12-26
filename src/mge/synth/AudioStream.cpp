#include <mge/synth/AudioStream.h>

#include <algorithm>

namespace mge {

    AudioStream::AudioStream(std::unique_ptr<StreamDecoder> decoder, std::size_t capacityFrames, bool loop)
        : m_decoder(std::move(decoder)), m_capacity(std::max<std::size_t>(capacityFrames, 64)), m_loop(loop) {
        m_ring.assign(m_capacity * 2, 0.0f);
        m_scratch.assign(m_capacity * 2, 0.0f);
    }

    std::size_t AudioStream::readDecoded(float* out, std::size_t frames) {
        std::size_t got = m_decoder->read(out, frames);
        if (got == 0 && m_loop && m_decoder->rewind()) got = m_decoder->read(out, frames);
        if (got == 0) m_ended.store(true, std::memory_order_release);
        return got;
    }

    std::size_t AudioStream::pump() {
        if (!m_decoder) return 0;
        const std::uint32_t requested = m_requested.load(std::memory_order_acquire);
        if (requested != m_epoch.load(std::memory_order_relaxed)) {
            m_decoder->rewind();
            m_hasPending = false;
            m_ended.store(false, std::memory_order_relaxed);
            m_epochStart.store(m_write.load(std::memory_order_relaxed), std::memory_order_relaxed);
            m_epoch.store(requested, std::memory_order_release);
        }

        const std::size_t channels = std::size_t(std::clamp(m_decoder->channels(), 1, 2));
        std::size_t total = 0;
        for (int guard = 0; guard < 64; ++guard) {
            if (m_ended.load(std::memory_order_relaxed) && !m_hasPending) break;
            const std::uint64_t write = m_write.load(std::memory_order_relaxed);
            const std::uint64_t read = m_read.load(std::memory_order_acquire);
            // The consumer may still be behind the restart point: only space after its position is free
            const std::size_t used = std::size_t(write - std::min(read, write));
            const std::size_t space = m_capacity - std::min(used, m_capacity);
            if (space == 0) {
                // Ring full: read one frame ahead, so the end of the data is known before the audio thread
                // drains the ring (otherwise the last partial read would count as an underrun)
                if (!m_hasPending && !m_ended.load(std::memory_order_relaxed))
                    m_hasPending = readDecoded(m_pending.data(), 1) == 1;
                break;
            }
            std::size_t got = 0;
            if (m_hasPending) {
                std::copy_n(m_pending.begin(), channels, m_scratch.begin());
                m_hasPending = false;
                got = 1;
            }
            if (got < space && !m_ended.load(std::memory_order_relaxed))
                got += readDecoded(m_scratch.data() + got * channels, space - got);
            if (got == 0) break;
            for (std::size_t i = 0; i < got; ++i) {
                const std::size_t slot = std::size_t((write + i) % m_capacity) * 2;
                const float l = m_scratch[i * channels];
                const float r = channels == 2 ? m_scratch[i * 2 + 1] : l;
                m_ring[slot] = l;
                m_ring[slot + 1] = r;
            }
            m_write.store(write + got, std::memory_order_release);
            total += got;
        }
        return total;
    }

    bool AudioStream::wantsData() const {
        if (m_epoch.load(std::memory_order_acquire) != m_requested.load(std::memory_order_acquire))
            return true;
        return !m_ended.load(std::memory_order_acquire) && buffered() < m_capacity / 2;
    }

    void AudioStream::restart() {
        m_requested.fetch_add(1, std::memory_order_acq_rel);
    }

    std::size_t AudioStream::buffered() const {
        const std::uint64_t write = m_write.load(std::memory_order_acquire);
        const std::uint64_t read = m_read.load(std::memory_order_acquire);
        return write > read ? std::size_t(write - read) : 0;
    }

    bool AudioStream::finished() const {
        return m_ended.load(std::memory_order_acquire) &&
               m_epoch.load(std::memory_order_acquire) == m_requested.load(std::memory_order_acquire) &&
               buffered() == 0;
    }

    std::uint64_t AudioStream::playedFrames() const {
        const std::uint32_t epoch = m_epoch.load(std::memory_order_acquire);
        if (epoch != m_requested.load(std::memory_order_acquire)) return 0;
        const std::uint64_t start = m_epochStart.load(std::memory_order_relaxed);
        const std::uint64_t read = m_read.load(std::memory_order_acquire);
        return read > start ? read - start : 0;
    }

    std::size_t AudioStream::read(float* out, std::size_t frames) {
        const std::uint32_t epoch = m_epoch.load(std::memory_order_acquire);
        std::uint64_t read = m_read.load(std::memory_order_relaxed);
        if (epoch != m_readEpoch) {
            // Skip what was buffered before the restart
            m_readEpoch = epoch;
            read = std::max(read, m_epochStart.load(std::memory_order_relaxed));
        }
        if (m_readEpoch != m_requested.load(std::memory_order_acquire)) {
            // Restart pending: play silence rather than stale audio
            m_read.store(read, std::memory_order_release);
            return 0;
        }
        const bool stopped = paused();
        const float to = stopped ? 0.0f : gain();
        const float from = m_heardGain < 0.0f ? to : m_heardGain;
        if (stopped && from <= 0.0f) {
            m_heardGain = 0.0f;
            m_read.store(read, std::memory_order_release);
            return 0;
        }
        const std::uint64_t write = m_write.load(std::memory_order_acquire);
        const std::size_t available = write > read ? std::size_t(write - read) : 0;
        const std::size_t n = std::min(frames, available);
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t slot = std::size_t((read + i) % m_capacity) * 2;
            const float level = from == to ? to : from + (to - from) * (float(i + 1) / float(n));
            out[i * 2] = m_ring[slot] * level;
            out[i * 2 + 1] = m_ring[slot + 1] * level;
        }
        if (n > 0 || stopped) m_heardGain = to;
        m_read.store(read + n, std::memory_order_release);
        if (n < frames && !m_ended.load(std::memory_order_acquire))
            m_underruns.fetch_add(1, std::memory_order_relaxed);
        return n;
    }

} // namespace mge
