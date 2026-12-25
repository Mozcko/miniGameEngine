// The audio thread does not allocate memory (#47). Needs a build that counts allocations (#494)
#include <doctest/doctest.h>
#include <mge/core/Allocations.h>
#include <mge/synth/Mixer.h>
#include <mge/synth/Reverb.h>

#include <cstdint>
#include <utility>
#include <vector>

namespace {
    // Heap allocations of this thread while `run` runs
    template <typename Fn> std::uint64_t allocationsOf(Fn&& run) {
        const std::uint64_t before = mge::threadAllocations().count;
        run();
        return mge::threadAllocations().count - before;
    }
}

TEST_CASE("Mixer::render does not allocate memory (notes, samples, tones, delay, voice stealing, music)" *
          doctest::skip(!mge::countsAllocations())) {
    using namespace mge;
    Mixer mixer(48000);
    Sample s;
    s.data.assign(2000, 0.25f);
    const SampleId id = mixer.addSample(std::move(s));
    Instrument lead;
    lead.filter = FilterMode::LowPass;
    lead.vibratoDepth = 0.3f;
    lead.delaySend = 0.5f;
    mixer.setDelay({0.25f, 0.4f, 0.5f});
    for (int i = 0; i < 40; i++) mixer.playNote(lead, 200.0f + float(i) * 10.0f, 1.0f, 0.1f);
    mixer.playSample(id);
    mixer.playTone({500.0f, 0.2f});
    const SongId theme = mixer.addSong(songs::platformerTheme());
    const SongId ambient = mixer.addSong(songs::sandboxAmbient());
    mixer.playSong(theme);
    std::vector<float> out(4096 * 2);

    const auto render = [&](int blocks) {
        for (int i = 0; i < blocks; i++) mixer.render(out.data(), 4096);
    };
    CHECK(allocationsOf([&] { render(20); }) == 0);
    mixer.playSong(theme);                           // Restart from the beginning
    CHECK(allocationsOf([&] { render(100); }) == 0); // ~8.5 s: crosses the song's loop point
    mixer.playSong(ambient, 0.5f);                   // Crossfade
    CHECK(allocationsOf([&] { render(100); }) == 0);
}

TEST_CASE(
    "Mixer::render does not allocate with sample voices (loop, low-pass, live params, priorities) (#218)" *
    doctest::skip(!mge::countsAllocations())) {
    using namespace mge;
    Mixer mixer(48000);
    Sample s;
    s.data.assign(3000, 0.25f);
    const SampleId id = mixer.addSample(std::move(s));
    std::vector<VoiceHandle> voices;
    for (int i = 0; i < 40; i++) {
        SampleVoiceDesc desc;
        desc.loop = true;
        desc.priority = i % 3;
        desc.lowpassHz = i % 2 ? 1500.0f : 0.0f;
        desc.startFrame = std::size_t(i) * 100;
        voices.push_back(mixer.playSampleVoice(id, desc));
    }
    std::vector<float> out(4096 * 2);
    std::uint64_t allocations = 0;
    for (int frame = 0; frame < 50; frame++) {
        for (std::size_t v = 0; v < voices.size(); v++)
            mixer.setVoiceParams(voices[v], 0.5f, float(frame % 5) * 0.4f - 0.8f, float(frame * 50));
        allocations += allocationsOf([&] { mixer.render(out.data(), 1024); });
    }
    CHECK(allocations == 0);
}

TEST_CASE("Reverb::process does not allocate memory (#352)" * doctest::skip(!mge::countsAllocations())) {
    mge::Reverb reverb(48000);
    reverb.setSettings({0.8f, 0.3f, 0.5f, 1.0f, 0.7f});
    std::vector<float> block(1024, 0.0f);
    block[0] = 1.0f;
    CHECK(allocationsOf([&] {
              for (int i = 0; i < 100; i++) reverb.process(block.data(), block.size() / 2);
          }) == 0);
}

TEST_CASE("Mixer::render does not allocate with bus effects and pitched voices (#373)" *
          doctest::skip(!mge::countsAllocations())) {
    using namespace mge;
    Mixer mixer(48000);
    Sample s;
    s.data.assign(3000, 0.25f);
    const SampleId id = mixer.addSample(std::move(s));
    const AudioBus reverbBus = mixer.addBus("reverb", AudioBus::Effects);
    const AudioBus delayBus = mixer.addBus("delay", reverbBus);
    const AudioBus lowBus = mixer.addBus("low", AudioBus::Music);
    BusEffect reverb;
    reverb.type = BusEffectType::Reverb;
    BusEffect delay;
    delay.type = BusEffectType::Delay;
    delay.delay.mix = 0.5f;
    BusEffect low;
    low.type = BusEffectType::LowPass;
    mixer.setBusEffect(reverbBus, reverb); // Allocates the DSP here, on the game thread
    mixer.setBusEffect(delayBus, delay);
    mixer.setBusEffect(lowBus, low);
    std::vector<VoiceHandle> voices;
    const AudioBus buses[] = {reverbBus, delayBus, lowBus, AudioBus::Effects};
    for (int i = 0; i < 12; i++) {
        SampleVoiceDesc desc;
        desc.loop = true;
        desc.bus = buses[i % 4];
        desc.pitch = 0.5f + float(i) * 0.1f;
        voices.push_back(mixer.playSampleVoice(id, desc));
    }
    std::vector<float> out(4096 * 2);
    std::uint64_t allocations = 0;
    for (int frame = 0; frame < 50; frame++) {
        for (std::size_t v = 0; v < voices.size(); v++)
            mixer.setVoiceParams(voices[v], 0.5f, 0.0f, 0.0f, 0.8f + float(frame % 5) * 0.1f);
        reverb.reverb.roomSize = float(frame % 10) * 0.1f;
        mixer.setBusEffect(reverbBus, reverb);
        mixer.setBusMuted(lowBus, frame % 2 == 0);
        allocations += allocationsOf([&] { mixer.render(out.data(), 1024); });
    }
    CHECK(allocations == 0);
}
