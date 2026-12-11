#include <doctest/doctest.h>

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/synth/Offline.h>
#include <mge/synth/Sfx.h>
#include <mge/synth/SpatialAudio.h>

#include <cmath>
#include <vector>

using namespace mge;

namespace {
    constexpr int kRate = 48000;

    // Mono noise burst: broadband, so a low-pass changes its spectral centroid
    Sample noise(float seconds, std::uint32_t seed = 1) {
        Sample s;
        s.data.resize(std::size_t(seconds * float(kRate)));
        std::uint32_t x = seed;
        for (float& v : s.data) {
            x = x * 1664525u + 1013904223u;
            v = (float(x >> 8) / 16777216.0f * 2.0f - 1.0f) * 0.5f;
        }
        return s;
    }

    Sample sine(float hz, float seconds) {
        Sample s;
        s.data.resize(std::size_t(seconds * float(kRate)));
        for (std::size_t i = 0; i < s.data.size(); ++i)
            s.data[i] = 0.5f * std::sin(6.2831853f * hz * float(i) / float(kRate));
        return s;
    }

    std::size_t longestZeroRun(const std::vector<float>& mono, std::size_t from) {
        std::size_t best = 0, run = 0;
        for (std::size_t i = from; i < mono.size(); ++i) {
            run = mono[i] == 0.0f ? run + 1 : 0;
            best = std::max(best, run);
        }
        return best;
    }
} // namespace

TEST_CASE("Spatial audio: distance attenuation curves (#218)") {
    AudioAttenuation inv;
    inv.minDistance = 2.0f;
    inv.maxDistance = 40.0f;
    CHECK(distanceGain(inv, 0.5f) == doctest::Approx(1.0f));
    CHECK(distanceGain(inv, 2.0f) == doctest::Approx(1.0f));
    CHECK(distanceGain(inv, 4.0f) == doctest::Approx(0.5f));
    CHECK(distanceGain(inv, 8.0f) == doctest::Approx(0.25f));
    CHECK(distanceGain(inv, 100.0f) == doctest::Approx(distanceGain(inv, 40.0f))); // Clamped at max
    float previous = 2.0f;
    for (float d = 0.0f; d < 60.0f; d += 0.5f) {
        const float g = distanceGain(inv, d);
        CHECK(g <= previous + 1e-6f); // Never louder further away
        previous = g;
    }
    AudioAttenuation lin;
    lin.model = AttenuationModel::Linear;
    lin.minDistance = 1.0f;
    lin.maxDistance = 11.0f;
    CHECK(distanceGain(lin, 6.0f) == doctest::Approx(0.5f));
    CHECK(distanceGain(lin, 11.0f) == doctest::Approx(0.0f));
    CHECK(distanceGain(lin, 30.0f) == 0.0f);
    AudioAttenuation none;
    none.model = AttenuationModel::None;
    CHECK(distanceGain(none, 1000.0f) == 1.0f);
}

TEST_CASE("Spatial audio: pan sign, rear and occlusion (#218)") {
    ListenerPose listener; // At the origin looking down −Z, right = +X
    AudioAttenuation a;
    const SpatialParams right = spatialize(listener, {3.0f, 0.0f, 0.0f}, a);
    const SpatialParams left = spatialize(listener, {-3.0f, 0.0f, 0.0f}, a);
    const SpatialParams front = spatialize(listener, {0.0f, 0.0f, -3.0f}, a);
    const SpatialParams behind = spatialize(listener, {0.0f, 0.0f, 3.0f}, a);
    CHECK(right.pan > 0.5f);
    CHECK(left.pan < -0.5f);
    CHECK(right.pan == doctest::Approx(-left.pan));
    CHECK(front.pan == doctest::Approx(0.0f));
    CHECK(front.lowpassHz == 0.0f); // No filter in front
    CHECK(behind.gain < front.gain);
    CHECK(behind.lowpassHz > 0.0f);
    const SpatialParams occluded = spatialize(listener, {0.0f, 0.0f, -3.0f}, a, 1.0f);
    CHECK(occluded.gain < front.gain);
    CHECK(occluded.lowpassHz > 0.0f);
    CHECK(occluded.lowpassHz < behind.lowpassHz);
    // A turned listener: rotate 90° to the left, the source at +X is now behind
    Registry registry;
    const Entity ear = registry.create();
    registry.add<Transform>(ear).rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0));
    registry.add<AudioListener>(ear);
    // (checked end-to-end below with the system)
}

TEST_CASE("Mixer sample voices: loop without gaps, start offset, live pan, low-pass, priority (#218)") {
    Mixer mixer(kRate);
    const SampleId tone = mixer.addSample(sine(440.0f, 0.1f)); // 4800 frames, loops many times
    SampleVoiceDesc desc;
    desc.loop = true;
    const VoiceHandle v = mixer.playSampleVoice(tone, desc);
    REQUIRE(v);
    std::vector<float> out = renderOffline(mixer, 1.0f);
    const std::vector<float> left = analysis::channel(out, 2, 0);
    CHECK(longestZeroRun(left, 10) < 4); // Sine crossings only: no gaps at loop points
    CHECK(analysis::zeroCrossingHz(left, kRate) == doctest::Approx(440.0f).epsilon(0.02));
    // Pan hard right while playing
    mixer.setVoiceParams(v, 1.0f, 1.0f);
    out = renderOffline(mixer, 0.2f);
    const float l = analysis::rms(analysis::channel(out, 2, 0), 1024);
    const float r = analysis::rms(analysis::channel(out, 2, 1), 1024);
    CHECK(r > 0.2f);
    CHECK(l < 0.01f);
    mixer.stopNote(v);
    out = renderOffline(mixer, 0.05f);
    CHECK(analysis::peak(analysis::channel(out, 2, 0)) == 0.0f);

    // Start offset: a one-shot started 1 s into a 2 s noise burst lasts about 1 s
    const SampleId burst = mixer.addSample(noise(2.0f));
    SampleVoiceDesc late;
    late.startFrame = kRate;
    REQUIRE(mixer.playSampleVoice(burst, late));
    out = renderOffline(mixer, 2.0f);
    const std::size_t end = analysis::lastAbove(analysis::channel(out, 2, 0), 1e-4f);
    CHECK(double(end) / kRate == doctest::Approx(1.0).epsilon(0.02));

    // Low-pass darkens the sound
    SampleVoiceDesc open;
    REQUIRE(mixer.playSampleVoice(burst, open));
    const float bright =
        analysis::spectralCentroid(analysis::channel(renderOffline(mixer, 0.2f), 2, 0), kRate, 2048);
    mixer.stopAll();
    renderOffline(mixer, 0.01f);
    SampleVoiceDesc dull;
    dull.lowpassHz = 800.0f;
    REQUIRE(mixer.playSampleVoice(burst, dull));
    const float dark =
        analysis::spectralCentroid(analysis::channel(renderOffline(mixer, 0.2f), 2, 0), kRate, 2048);
    CHECK(dark < bright * 0.5f);
    mixer.stopAll();
    renderOffline(mixer, 0.01f);

    // Priority: 32 important voices; a low-priority one is dropped, a higher one steals
    SampleVoiceDesc important;
    important.loop = true;
    important.priority = 5;
    for (std::size_t i = 0; i < Mixer::kMaxVoices; ++i) REQUIRE(mixer.playSampleVoice(tone, important));
    renderOffline(mixer, 0.01f);
    const MixerStats before = mixer.stats();
    CHECK(before.activeVoices == Mixer::kMaxVoices);
    SampleVoiceDesc minor;
    minor.priority = 1;
    mixer.playSampleVoice(tone, minor);
    renderOffline(mixer, 0.01f);
    CHECK(mixer.stats().droppedVoices == before.droppedVoices + 1);
    SampleVoiceDesc urgent;
    urgent.priority = 9;
    mixer.playSampleVoice(tone, urgent);
    renderOffline(mixer, 0.01f);
    CHECK(mixer.stats().stolenVoices == before.stolenVoices + 1);
    // Tones and notes (priority 0) can't steal these either
    mixer.playTone({300.0f, 0.2f});
    renderOffline(mixer, 0.01f);
    CHECK(mixer.stats().stolenVoices == before.stolenVoices + 1);
}

TEST_CASE("Mixer buses: voice and UI volumes (#218)") {
    Mixer mixer(kRate);
    const SampleId id = mixer.addSample(sine(300.0f, 0.5f));
    mixer.setBusVolume(AudioBus::Voice, 0.5f);
    mixer.setBusVolume(AudioBus::Ui, 0.0f);
    SampleVoiceDesc voice;
    voice.bus = AudioBus::Voice;
    mixer.playSampleVoice(id, voice);
    const float half = analysis::rms(analysis::channel(renderOffline(mixer, 0.2f), 2, 0), 1024);
    mixer.stopAll();
    renderOffline(mixer, 0.01f);
    mixer.setBusVolume(AudioBus::Voice, 1.0f);
    mixer.playSampleVoice(id, voice);
    const float full = analysis::rms(analysis::channel(renderOffline(mixer, 0.2f), 2, 0), 1024);
    CHECK(half == doctest::Approx(full * 0.5f).epsilon(0.05));
    mixer.stopAll();
    renderOffline(mixer, 0.01f);
    SampleVoiceDesc ui;
    ui.bus = AudioBus::Ui;
    mixer.playSampleVoice(id, ui);
    CHECK(analysis::peak(analysis::channel(renderOffline(mixer, 0.2f), 2, 0)) == 0.0f);
}

TEST_CASE("SpatialAudio: footsteps behind are quieter and duller, and fade with distance (#218)") {
    Mixer mixer(kRate);
    const SampleId steps = mixer.addSample(noise(0.5f, 7));
    auto heard = [&](glm::vec3 where, float& rmsOut, float& centroidOut, float& panOut) {
        Registry registry;
        const Entity ear = registry.create();
        registry.add<Transform>(ear);
        registry.add<AudioListener>(ear);
        const Entity enemy = registry.create();
        registry.add<Transform>(enemy).position = where;
        AudioSource& src = registry.add<AudioSource>(enemy);
        src.sample = steps;
        src.loop = true;
        SpatialAudio audio;
        audio.update(registry, mixer, 0.0f);
        const std::vector<float> out = renderOffline(mixer, 0.3f);
        const std::vector<float> l = analysis::channel(out, 2, 0);
        const std::vector<float> r = analysis::channel(out, 2, 1);
        std::vector<float> mono(l.size());
        for (std::size_t i = 0; i < l.size(); ++i) mono[i] = l[i] + r[i];
        rmsOut = analysis::rms(mono, 2048);
        centroidOut = analysis::spectralCentroid(mono, kRate, 4096);
        const float rl = analysis::rms(l, 2048), rr = analysis::rms(r, 2048);
        panOut = (rr - rl) / (rr + rl);
        audio.stopAll(registry, mixer);
        renderOffline(mixer, 0.01f);
    };
    float frontRms, frontCentroid, frontPan;
    float behindRms, behindCentroid, behindPan;
    float farRms, farCentroid, farPan;
    float rightRms, rightCentroid, rightPan;
    heard({0.0f, 0.0f, -3.0f}, frontRms, frontCentroid, frontPan);
    heard({0.0f, 0.0f, 3.0f}, behindRms, behindCentroid, behindPan);
    heard({0.0f, 0.0f, 12.0f}, farRms, farCentroid, farPan);
    heard({4.0f, 0.0f, 0.0f}, rightRms, rightCentroid, rightPan);
    CHECK(behindRms < frontRms * 0.9f);
    CHECK(behindCentroid < frontCentroid * 0.8f);
    CHECK(farRms < behindRms * 0.5f);
    CHECK(rightPan > 0.5f);
    CHECK(std::abs(frontPan) < 0.05f);
}

TEST_CASE("SpatialAudio: voices are virtualized by priority and loudness, and resume in place (#218)") {
    Mixer mixer(kRate);
    const SampleId loop = mixer.addSample(noise(1.0f, 3));
    Registry registry;
    const Entity ear = registry.create();
    registry.add<Transform>(ear);
    registry.add<AudioListener>(ear);
    std::vector<Entity> sources;
    for (int i = 0; i < 40; ++i) {
        const Entity e = registry.create();
        registry.add<Transform>(e).position = {float(i % 8) - 4.0f, 0.0f,
                                               -2.0f - float(i)}; // Farther each time
        AudioSource& s = registry.add<AudioSource>(e);
        s.sample = loop;
        s.loop = true;
        s.priority = i == 39 ? 10 : 0; // The farthest one is the most important
        sources.push_back(e);
    }
    SpatialAudio audio;
    audio.maxVoices = 24;
    audio.update(registry, mixer, 1.0f / 60.0f);
    renderOffline(mixer, 0.02f);
    CHECK(audio.stats().sources == 40);
    CHECK(audio.stats().real == 24);
    CHECK(audio.stats().virtualized == 16);
    CHECK(mixer.stats().activeVoices == 24);
    CHECK(registry.get<AudioSource>(sources[39]).voice);       // Priority wins over distance
    CHECK(registry.get<AudioSource>(sources[0]).voice);        // Nearest
    CHECK_FALSE(registry.get<AudioSource>(sources[30]).voice); // Far and unimportant: virtual
    CHECK(registry.get<AudioSource>(sources[30]).isVirtual());

    // Virtual sources keep time; moving one next to the listener gives it a voice again, in place
    for (int i = 0; i < 30; ++i) {
        audio.update(registry, mixer, 1.0f / 60.0f);
        renderOffline(mixer, 1.0f / 60.0f);
    }
    AudioSource& moved = registry.get<AudioSource>(sources[30]);
    CHECK(moved.time == doctest::Approx(31.0 / 60.0).epsilon(1e-6));
    registry.get<Transform>(sources[30]).position = {0.0f, 0.0f, -0.5f};
    audio.update(registry, mixer, 1.0f / 60.0f);
    CHECK(moved.voice);
    CHECK(audio.stats().real == 24);

    // One-shots end by themselves and turn playing off
    const Entity shot = registry.create();
    registry.add<Transform>(shot);
    AudioSource& s = registry.add<AudioSource>(shot);
    s.sample = mixer.addSample(noise(0.05f));
    s.priority = 20;
    for (int i = 0; i < 10; ++i) {
        audio.update(registry, mixer, 1.0f / 60.0f);
        renderOffline(mixer, 1.0f / 60.0f);
    }
    CHECK_FALSE(registry.get<AudioSource>(shot).playing);
    CHECK_FALSE(registry.get<AudioSource>(shot).voice);
    audio.stopAll(registry, mixer);
    renderOffline(mixer, 0.01f);
    CHECK(mixer.stats().activeVoices == 0);
}

TEST_CASE("SpatialAudio: the listener's rotation and an occlusion hook (#218)") {
    Mixer mixer(kRate);
    const SampleId id = mixer.addSample(noise(0.5f, 11));
    Registry registry;
    const Entity ear = registry.create();
    // Turned 90° left (counter-clockwise around +Y): its right is now −Z... so a source at −Z is on the right
    registry.add<Transform>(ear).rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0));
    registry.add<AudioListener>(ear);
    const Entity src = registry.create();
    registry.add<Transform>(src).position = {0.0f, 0.0f, -3.0f};
    AudioSource& s = registry.add<AudioSource>(src);
    s.sample = id;
    s.loop = true;
    SpatialAudio audio;
    bool asked = false;
    audio.occlusion = [&](const glm::vec3&, const glm::vec3&) {
        asked = true;
        return 1.0f;
    };
    audio.update(registry, mixer, 0.0f);
    CHECK(asked);
    CHECK(registry.get<AudioSource>(src).occlusion == 1.0f);
    const std::vector<float> out = renderOffline(mixer, 0.3f);
    const float l = analysis::rms(analysis::channel(out, 2, 0), 2048);
    const float r = analysis::rms(analysis::channel(out, 2, 1), 2048);
    CHECK(r > l * 2.0f);
}

TEST_CASE("Spatial audio: Doppler pitch shift (#351)") {
    const glm::vec3 listener{0.0f, 0.0f, 0.0f};
    const glm::vec3 still{0.0f, 0.0f, 0.0f};
    const glm::vec3 source{10.0f, 0.0f, 0.0f};
    // Source approaching at 34.3 m/s (10% of the speed of sound): 343 / (343 - 34.3) = 1.111...
    CHECK(dopplerPitch(listener, still, source, {-34.3f, 0.0f, 0.0f}) ==
          doctest::Approx(1.111f).epsilon(0.001));
    // Receding at the same speed: 343 / (343 + 34.3) = 0.909...
    CHECK(dopplerPitch(listener, still, source, {34.3f, 0.0f, 0.0f}) ==
          doctest::Approx(0.909f).epsilon(0.001));
    // Motion perpendicular to the source-listener axis: no shift
    CHECK(dopplerPitch(listener, still, source, {0.0f, 34.3f, 0.0f}) == doctest::Approx(1.0f));
    // Listener and source moving together: no relative motion, no shift
    CHECK(dopplerPitch(listener, {10.0f, 0.0f, 0.0f}, source, {10.0f, 0.0f, 0.0f}) == doctest::Approx(1.0f));
    // Listener approaching at 34.3 m/s: (343 + 34.3) / 343 = 1.1
    CHECK(dopplerPitch(listener, {34.3f, 0.0f, 0.0f}, source, still) == doctest::Approx(1.1f).epsilon(0.001));
    // factor = 0 disables the shift entirely
    CHECK(dopplerPitch(listener, still, source, {-34.3f, 0.0f, 0.0f}, 343.0f, 0.0f) == doctest::Approx(1.0f));
    // Supersonic source: clamped at both ends, never explodes or goes negative
    CHECK(dopplerPitch(listener, still, source, {-400.0f, 0.0f, 0.0f}) == doctest::Approx(2.0f));
    CHECK(dopplerPitch(listener, still, source, {400.0f, 0.0f, 0.0f}) == doctest::Approx(0.5f));
    CHECK(dopplerPitch(listener, still, source, {-343.0f, 0.0f, 0.0f}) == doctest::Approx(2.0f));
    // Listener and source at the same position: no axis, no shift, no NaN
    const float same = dopplerPitch(listener, still, listener, {34.3f, 0.0f, 0.0f});
    CHECK(same == doctest::Approx(1.0f));
    CHECK_FALSE(std::isnan(same));
}
