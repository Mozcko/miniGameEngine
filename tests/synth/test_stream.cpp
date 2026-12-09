// Streamed music (#218): AudioStream ring buffer + Mixer::playStream, checked sample by sample
#include <doctest/doctest.h>

#include <mge/synth/AudioStream.h>
#include <mge/synth/Mixer.h>
#include <mge/synth/Music.h>
#include <mge/synth/Offline.h>

#include <atomic>
#include <cmath>
#include <thread>
#include <vector>

using namespace mge;

namespace {
    constexpr int kRate = 48000;

    // Deterministic signal: value of frame n, different on each channel so swaps would show
    float signal(std::uint64_t n, int channel) {
        const double t = double(n) / kRate;
        return float(0.25 * std::sin(6.283185307 * (channel == 0 ? 330.0 : 523.0) * t) +
                     0.01 * double(n % 7));
    }

    // Plays `length` frames of signal() (then ends; loops by rewinding), in odd block sizes
    class TestDecoder final : public StreamDecoder {
    public:
        explicit TestDecoder(std::uint64_t length) : m_length(length) {}
        int channels() const override { return 2; }
        std::size_t read(float* out, std::size_t frames) override {
            frames = std::min<std::size_t>(frames, 997); // Never aligned with the ring or the mixer blocks
            std::size_t n = 0;
            for (; n < frames && m_pos < m_length; ++n, ++m_pos) {
                out[n * 2] = signal(m_pos, 0);
                out[n * 2 + 1] = signal(m_pos, 1);
            }
            return n;
        }
        bool rewind() override {
            m_pos = 0;
            ++rewinds;
            return true;
        }
        int rewinds = 0;

    private:
        std::uint64_t m_length;
        std::uint64_t m_pos = 0;
    };

    // Max difference between the mixer's output and the expected looping signal
    float maxError(const std::vector<float>& out, std::uint64_t firstFrame, std::uint64_t length) {
        float worst = 0.0f;
        for (std::size_t i = 0; i < out.size() / 2; ++i) {
            const std::uint64_t n = (firstFrame + i) % length;
            for (int c = 0; c < 2; ++c) {
                const float expected = signal(n, c);
                // Soft clip is linear below 0.8 and the signal stays below it
                worst = std::max(worst, std::abs(out[i * 2 + std::size_t(c)] - expected));
            }
        }
        return worst;
    }
} // namespace

TEST_CASE("AudioStream: streamed music plays sample-exact across ring, block and loop boundaries (#218)") {
    const std::uint64_t length = 30011; // Prime: the loop point never lines up with anything
    auto decoder = std::make_unique<TestDecoder>(length);
    TestDecoder* raw = decoder.get();
    AudioStream stream(std::move(decoder), 4096, true);
    Mixer mixer(kRate);
    const StreamId id = mixer.addStream(&stream);
    REQUIRE(id != kInvalidStream);
    stream.pump();
    CHECK(stream.buffered() == 4096);
    REQUIRE(mixer.playStream(id));
    std::uint64_t played = 0;
    float worst = 0.0f;
    for (int chunk = 0; chunk < 200; ++chunk) {
        const std::size_t frames = 300 + std::size_t(chunk % 7) * 211; // Irregular consumer
        const std::vector<float> out = renderOffline(mixer, frames);
        worst = std::max(worst, maxError(out, played, length));
        played += frames;
        stream.pump();
    }
    CHECK(worst < 1e-5f);
    CHECK(stream.underruns() == 0);
    CHECK(raw->rewinds >= 5); // Looped several times
    CHECK(mixer.musicStep() == -1);
}

TEST_CASE("AudioStream: a worker thread keeps a 5-minute stream fed with no gaps (#218)") {
    const std::uint64_t length = std::uint64_t(kRate) * 300; // 5 minutes
    AudioStream stream(std::make_unique<TestDecoder>(length), std::size_t(kRate) / 2, false);
    Mixer mixer(kRate);
    const StreamId id = mixer.addStream(&stream);
    stream.pump();
    REQUIRE(mixer.playStream(id));
    std::atomic<bool> stop{false};
    std::thread worker([&] {
        while (!stop.load()) {
            if (stream.pump() == 0) std::this_thread::yield();
        }
    });
    std::uint64_t played = 0;
    float worst = 0.0f;
    std::size_t silentRuns = 0;
    const std::size_t chunk = 4800; // 100 ms
    while (played + chunk <= length) {
        // The "audio thread" here is faster than real time: wait for the worker instead of underrunning
        while (stream.buffered() < chunk && !stream.finished()) std::this_thread::yield();
        const std::vector<float> out = renderOffline(mixer, chunk);
        worst = std::max(worst, maxError(out, played, length));
        std::size_t run = 0;
        for (std::size_t i = 0; i < out.size(); i += 2) {
            run = out[i] == 0.0f && out[i + 1] == 0.0f ? run + 1 : 0;
            silentRuns = std::max(silentRuns, run);
        }
        played += chunk;
    }
    // Non-looping: it ends and the player stops
    while (!stream.finished()) {
        renderOffline(mixer, std::size_t(256));
        std::this_thread::yield();
    }
    stop.store(true);
    worker.join();
    CHECK(worst < 1e-5f);
    CHECK(silentRuns < 2);
    CHECK(stream.underruns() == 0);
    renderOffline(mixer, std::size_t(512));
    const std::vector<float> after = renderOffline(mixer, std::size_t(512));
    CHECK(analysis::peak(analysis::channel(after, 2, 0)) == 0.0f);
}

TEST_CASE("AudioStream: underruns are counted, restart plays from the start (#218)") {
    const std::uint64_t length = 20000;
    AudioStream stream(std::make_unique<TestDecoder>(length), 2048, true);
    Mixer mixer(kRate);
    const StreamId id = mixer.addStream(&stream);
    stream.pump();
    mixer.playStream(id);
    renderOffline(mixer, std::size_t(4096)); // More than the ring holds, no pump: dry
    CHECK(stream.underruns() > 0);
    // Restart: stale audio is skipped; after a pump the output begins at frame 0 again
    stream.pump();
    renderOffline(mixer, std::size_t(700));
    stream.restart();
    const std::vector<float> pending = renderOffline(mixer, std::size_t(256)); // Not pumped yet: silence
    CHECK(analysis::peak(analysis::channel(pending, 2, 0)) == 0.0f);
    // Stale frames stay in the ring until the audio thread skips them, so the worker needs a second pass
    // (it pumps every few milliseconds) before the ring is full of new audio
    stream.pump();
    std::vector<float> fresh = renderOffline(mixer, std::size_t(500));
    stream.pump();
    const std::vector<float> more = renderOffline(mixer, std::size_t(1500));
    fresh.insert(fresh.end(), more.begin(), more.end());
    CHECK(maxError(fresh, 0, length) < 1e-5f);
}

TEST_CASE("AudioStream: songs and streams crossfade through the same music players (#218)") {
    AudioStream stream(std::make_unique<TestDecoder>(48000), 8192, true);
    Mixer mixer(kRate);
    const StreamId id = mixer.addStream(&stream);
    const SongId song = mixer.addSong(songs::platformerTheme());
    stream.pump();
    mixer.playSong(song);
    renderOffline(mixer, 0.5f);
    CHECK(mixer.musicStep() >= 0);
    mixer.playStream(id, 0.5f); // Song fades out while the stream fades in
    std::vector<float> fade;
    for (int i = 0; i < 10; ++i) {
        const std::vector<float> part = renderOffline(mixer, std::size_t(4800));
        fade.insert(fade.end(), part.begin(), part.end());
        stream.pump();
    }
    CHECK(stream.underruns() == 0);
    const std::vector<float> left = analysis::channel(fade, 2, 0);
    CHECK(analysis::rms(left, 0, 2400) > 0.0f); // Never silent during the crossfade
    // After the fade only the stream plays (the song's player stopped)
    CHECK(mixer.musicStep() == -1);
    const std::vector<float> after = renderOffline(mixer, std::size_t(2048));
    CHECK(analysis::toneAmplitude(analysis::channel(after, 2, 0), 330.0f, kRate) > 0.1f);
    // Back to the song with a cut
    mixer.playSong(song);
    renderOffline(mixer, std::size_t(512));
    CHECK(mixer.musicStep() >= 0);
}

TEST_CASE("AudioStream: the end of a stream that exactly fills the ring is not an underrun (#218)") {
    // 1000 frames, ring of 1000: one pump fills it without the decoder reporting the end yet
    AudioStream stream(std::make_unique<TestDecoder>(1000), 1000, false);
    Mixer mixer(kRate);
    const StreamId id = mixer.addStream(&stream);
    stream.pump();
    REQUIRE(mixer.playStream(id));
    const std::vector<float> out = renderOffline(mixer, std::size_t(1024)); // Asks for more than is left
    CHECK(maxError(std::vector<float>(out.begin(), out.begin() + 2000), 0, 1000) < 1e-5f);
    CHECK(stream.underruns() == 0);
    stream.pump();
    CHECK(stream.finished());
}
