// Streamed music (#218): AudioStream ring buffer + Mixer::playStream, checked sample by sample
#include "../Threads.h"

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

TEST_CASE("AudioStream: a worker thread keeps a 5-minute stream fed with no gaps (#218)" *
          mge::test::needsThreads()) {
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

namespace {
    // A finite voice line: a 200 Hz tone at amplitude 0.5 for `length` frames (mono duplicated to stereo)
    class LineDecoder final : public StreamDecoder {
    public:
        explicit LineDecoder(std::uint64_t length, float amplitude = 0.5f)
            : m_length(length), m_amp(amplitude) {}
        int channels() const override { return 2; }
        std::size_t read(float* out, std::size_t frames) override {
            std::size_t n = 0;
            for (; n < frames && m_pos < m_length; ++n, ++m_pos) {
                const float v = m_amp * float(std::sin(6.283185307 * 200.0 * double(m_pos) / kRate));
                out[n * 2] = v;
                out[n * 2 + 1] = v;
            }
            return n;
        }
        bool rewind() override {
            m_pos = 0;
            return true;
        }

    private:
        std::uint64_t m_length, m_pos = 0;
        float m_amp;
    };

    std::vector<float> renderFrames(Mixer& mixer, std::size_t frames, std::vector<AudioStream*> pump = {}) {
        std::vector<float> out(frames * 2);
        for (std::size_t done = 0; done < frames; done += 480) { // 10 ms chunks, pumping in between
            for (AudioStream* s : pump) s->pump();
            mixer.render(out.data() + done * 2, std::min<std::size_t>(480, frames - done));
        }
        return out;
    }
} // namespace

TEST_CASE("Voice stream: lines play on the Voice bus next to streamed music, replacing each other (#409)") {
    auto music = std::make_unique<TestDecoder>(30011);
    AudioStream musicStream(std::move(music), 8192, true);
    AudioStream lineA(std::make_unique<LineDecoder>(kRate / 4), 8192, false);
    AudioStream lineB(std::make_unique<LineDecoder>(kRate / 4, 0.25f), 8192, false);
    Mixer mixer(kRate);
    const StreamId id = mixer.addStream(&musicStream);
    musicStream.pump();
    REQUIRE(mixer.playStream(id));
    const MixerStats before = mixer.stats();

    lineA.pump();
    REQUIRE(mixer.playVoiceStream(&lineA));
    renderFrames(mixer, 4800, {&musicStream, &lineA});
    CHECK(mixer.voiceStreamInUse() == &lineA);
    CHECK(mixer.voiceStreamCommandsApplied() == 1);
    CHECK(mixer.voiceStreamLevel() == doctest::Approx(0.5f / std::sqrt(2.0f)).epsilon(0.05)); // Sine RMS
    CHECK(mixer.busLevel(AudioBus::Voice) > 0.3f);
    CHECK(mixer.busLevel(AudioBus::Music) > 0.1f); // Music keeps playing

    // The next line replaces the first at once; the music players are untouched
    lineB.pump();
    REQUIRE(mixer.playVoiceStream(&lineB));
    renderFrames(mixer, 4800, {&musicStream, &lineB});
    CHECK(mixer.voiceStreamInUse() == &lineB);
    CHECK(mixer.voiceStreamLevel() == doctest::Approx(0.25f / std::sqrt(2.0f)).epsilon(0.05));
    CHECK(mixer.musicStep() == -1);
    CHECK(mixer.busLevel(AudioBus::Music) > 0.1f);

    // Lines end on their own; stop clears the slot
    renderFrames(mixer, kRate / 2, {&musicStream, &lineB});
    CHECK(lineB.finished());
    CHECK(mixer.voiceStreamLevel() == doctest::Approx(0.0f).epsilon(1e-6));
    REQUIRE(mixer.stopVoiceStream());
    renderFrames(mixer, 480, {&musicStream});
    CHECK(mixer.voiceStreamInUse() == nullptr);
    CHECK(mixer.voiceStreamCommandsApplied() == 3);
    CHECK(mixer.stats().droppedCommands == before.droppedCommands);
}

TEST_CASE(
    "Voice stream: music ducks under voices and recovers smoothly, without changing its volume (#409)") {
    AudioStream line(std::make_unique<LineDecoder>(kRate / 2), 16384, false);
    Mixer mixer(kRate);
    // Music: a held note on the Music bus
    Song song(120.0f, 4);
    Instrument pad;
    pad.wave = Waveform::Sine;
    pad.envelope = {0.001f, 0.0f, 1.0f, 0.01f};
    const int inst = song.addInstrument(pad);
    song.addTrack(inst, {song.pattern("C4 - - - - - - - - - - - - - - -")});
    REQUIRE(mixer.playSong(mixer.addSong(song)));
    mixer.setBusVolume(AudioBus::Music, 0.8f);
    DuckingSettings ducking;
    ducking.enabled = true;
    ducking.gain = 0.25f;
    ducking.attackSeconds = 0.05f;
    ducking.releaseSeconds = 0.3f;
    REQUIRE(mixer.setDucking(ducking));
    renderFrames(mixer, 4800);
    CHECK(mixer.duckingGain() == doctest::Approx(1.0f));
    const float musicLevel = mixer.busLevel(AudioBus::Music);
    REQUIRE(musicLevel > 0.01f);

    line.pump();
    REQUIRE(mixer.playVoiceStream(&line));
    renderFrames(mixer, kRate / 4, {&line}); // 0.25 s of voice: fully ducked
    CHECK(mixer.duckingGain() == doctest::Approx(0.25f).epsilon(0.02));
    CHECK(mixer.busVolume(AudioBus::Music) == doctest::Approx(0.8f)); // The user's volume is unchanged

    // Voice ends: the gain recovers over the release time, never jumping
    renderFrames(mixer, kRate / 4 + 960, {&line});
    float last = mixer.duckingGain();
    bool monotonic = true;
    for (int i = 0; i < 100; ++i) { // 1 s: over three release time constants
        renderFrames(mixer, 480);
        monotonic = monotonic && mixer.duckingGain() >= last - 1e-6f && mixer.duckingGain() - last < 0.2f;
        last = mixer.duckingGain();
    }
    CHECK(monotonic);
    CHECK(mixer.duckingGain() > 0.9f);

    ducking.enabled = false;
    REQUIRE(mixer.setDucking(ducking));
    renderFrames(mixer, 480);
    CHECK(mixer.duckingGain() == 1.0f);
}

TEST_CASE("Attached streams: play next to the rest until they are closed, with volume and pause (#532)") {
    Mixer mixer(kRate);
    const auto make = [](float amplitude) {
        auto stream =
            std::make_shared<AudioStream>(std::make_unique<LineDecoder>(kRate, amplitude), 8192, true);
        stream->pump();
        return stream;
    };
    const auto stream = make(0.4f);
    CHECK(stream->playedFrames() == 0);
    CHECK_FALSE(stream->wantsData());
    REQUIRE(mixer.attachStream(stream, AudioBus::Voice));
    CHECK_FALSE(mixer.attachStream(nullptr));
    CHECK(mixer.attachedStreams() == 1);
    renderFrames(mixer, 4800, {stream.get()});
    CHECK(stream->playedFrames() == 4800);
    const float full = mixer.busLevel(AudioBus::Voice);
    CHECK(full == doctest::Approx(0.4f / std::sqrt(2.0f)).epsilon(0.05));

    stream->setGain(0.5f);
    renderFrames(mixer, 4800, {stream.get()});
    CHECK(mixer.busLevel(AudioBus::Voice) == doctest::Approx(full * 0.5f).epsilon(0.05));

    // Paused it stays in place, once the ramp is over
    stream->setPaused(true);
    renderFrames(mixer, 4800, {stream.get()});
    const std::uint64_t place = stream->playedFrames();
    renderFrames(mixer, 4800, {stream.get()});
    CHECK(mixer.busLevel(AudioBus::Voice) == 0.0f);
    CHECK(stream->playedFrames() == place);
    stream->setPaused(false);
    renderFrames(mixer, 480, {stream.get()});
    CHECK(stream->playedFrames() == place + 480);

    // It is the mixer that keeps the others alive; no more than there is room for
    for (std::size_t i = 1; i < Mixer::kMaxAttachedStreams; ++i) CHECK(mixer.attachStream(make(0.01f)));
    CHECK_FALSE(mixer.attachStream(make(0.01f)));
    renderFrames(mixer, 480, {stream.get()});
    stream->close();
    renderFrames(mixer, 480, {});
    CHECK(mixer.attachedStreams() == Mixer::kMaxAttachedStreams - 1);
    CHECK(stream.use_count() == 1);
    CHECK(mixer.attachStream(make(0.01f)));
}

TEST_CASE("analysis::amplitudeEnvelope: one RMS value per window for lip sync (#409)") {
    std::vector<float> stereo(kRate * 2, 0.0f); // 1 s: silent, then 0.5 s of a 0.5-amplitude square wave
    for (std::size_t f = kRate / 2; f < std::size_t(kRate); ++f)
        stereo[f * 2] = stereo[f * 2 + 1] = (f / 50) % 2 ? 0.5f : -0.5f;
    const std::vector<float> env = analysis::amplitudeEnvelope(stereo, 2, kRate, 0.1f);
    REQUIRE(env.size() == 10);
    CHECK(env[0] == doctest::Approx(0.0f));
    CHECK(env[4] == doctest::Approx(0.0f));
    CHECK(env[6] == doctest::Approx(0.5f));
    CHECK(analysis::amplitudeEnvelope(stereo, 0, kRate).empty());
}
