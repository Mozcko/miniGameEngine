#include <doctest/doctest.h>

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/synth/Offline.h>
#include <mge/synth/SpatialAudio.h>

#include <cmath>
#include <string>
#include <vector>

using namespace mge;

namespace {
    constexpr int kRate = 48000;

    Sample sine(float hz, float seconds, float amplitude = 0.5f) {
        Sample s;
        s.data.resize(std::size_t(seconds * float(kRate)));
        for (std::size_t i = 0; i < s.data.size(); ++i)
            s.data[i] = amplitude * std::sin(6.2831853f * hz * float(i) / float(kRate));
        return s;
    }

    Sample noise(float seconds, std::uint32_t seed = 7) {
        Sample s;
        s.data.resize(std::size_t(seconds * float(kRate)));
        std::uint32_t x = seed;
        for (float& v : s.data) {
            x = x * 1664525u + 1013904223u;
            v = (float(x >> 8) / 16777216.0f * 2.0f - 1.0f) * 0.5f;
        }
        return s;
    }

    float leftRms(Mixer& mixer, float seconds, std::size_t from = 0) {
        return analysis::rms(analysis::channel(renderOffline(mixer, seconds), 2, 0), from);
    }
} // namespace

TEST_CASE("Mixer bus graph: add, find, parents and limits (#373)") {
    Mixer mixer(kRate);
    CHECK(mixer.busCount() == kAudioBusCount);
    CHECK(mixer.findBus("effects") == AudioBus::Effects);
    CHECK(mixer.findBus("music") == AudioBus::Music);
    CHECK(mixer.findBus("voice") == AudioBus::Voice);
    CHECK(mixer.findBus("ui") == AudioBus::Ui);
    CHECK(mixer.findBus("nope") == kNoBus);
    CHECK(mixer.busParent(AudioBus::Effects) == kNoBus);

    const AudioBus footsteps = mixer.addBus("footsteps", AudioBus::Effects);
    REQUIRE(footsteps != kNoBus);
    CHECK(std::size_t(footsteps) == kAudioBusCount);
    CHECK(mixer.findBus("footsteps") == footsteps);
    CHECK(mixer.busParent(footsteps) == AudioBus::Effects);
    CHECK(mixer.busVolume(footsteps) == doctest::Approx(1.0f));
    CHECK(mixer.addBus("footsteps") == kNoBus);                         // Name taken
    CHECK(mixer.addBus("") == kNoBus);                                  // No name
    CHECK(mixer.addBus("orphan", static_cast<AudioBus>(12)) == kNoBus); // Unknown parent
    CHECK(mixer.addBus("ambience") != kNoBus);                          // Top level
    while (mixer.busCount() < Mixer::kMaxBuses)
        REQUIRE(mixer.addBus("bus" + std::to_string(mixer.busCount())) != kNoBus);
    CHECK(mixer.addBus("one-too-many") == kNoBus);
    // Unknown buses are ignored, not out of bounds
    mixer.setBusVolume(kNoBus, 0.5f);
    CHECK(mixer.busVolume(kNoBus) == 0.0f);
    CHECK_FALSE(mixer.setBusEffect(kNoBus, BusEffect{}));
}

TEST_CASE("Mixer buses: volumes multiply down the chain, mute silences a branch (#373)") {
    Mixer mixer(kRate);
    const SampleId tone = mixer.addSample(sine(440.0f, 0.1f));
    const AudioBus child = mixer.addBus("child", AudioBus::Effects);
    const AudioBus grandchild = mixer.addBus("grandchild", child);
    SampleVoiceDesc desc;
    desc.loop = true;
    desc.bus = grandchild;
    REQUIRE(mixer.playSampleVoice(tone, desc));
    const float full = leftRms(mixer, 0.2f, 512);
    CHECK(full > 0.2f);

    mixer.setBusVolume(child, 0.5f);
    mixer.setBusVolume(AudioBus::Effects, 0.5f);
    CHECK(leftRms(mixer, 0.2f, 512) == doctest::Approx(full * 0.25f).epsilon(0.02));
    mixer.setBusVolume(grandchild, 0.5f);
    CHECK(leftRms(mixer, 0.2f, 512) == doctest::Approx(full * 0.125f).epsilon(0.02));

    mixer.setBusMuted(child, true);
    CHECK(mixer.busMuted(child));
    CHECK(leftRms(mixer, 0.1f, 256) == 0.0f);
    mixer.setBusMuted(child, false);
    CHECK(leftRms(mixer, 0.2f, 512) == doctest::Approx(full * 0.125f).epsilon(0.02));

    // A sibling branch is unaffected by the child's volume
    mixer.stopAll();
    const AudioBus sibling = mixer.addBus("sibling", AudioBus::Effects);
    desc.bus = sibling;
    REQUIRE(mixer.playSampleVoice(tone, desc));
    CHECK(leftRms(mixer, 0.2f, 512) == doctest::Approx(full * 0.5f).epsilon(0.02));
}

TEST_CASE("Mixer bus effects: low-pass darkens, delay echoes, reverb adds a tail (#373)") {
    Mixer mixer(kRate);
    const SampleId burst = mixer.addSample(noise(0.3f));
    const AudioBus bus = mixer.addBus("fx", AudioBus::Effects);
    SampleVoiceDesc desc;
    desc.bus = bus;

    REQUIRE(mixer.playSampleVoice(burst, desc));
    const float bright =
        analysis::spectralCentroid(analysis::channel(renderOffline(mixer, 0.25f), 2, 0), kRate, 2048);
    BusEffect lowpass;
    lowpass.type = BusEffectType::LowPass;
    lowpass.lowpassHz = 800.0f;
    REQUIRE(mixer.setBusEffect(bus, lowpass));
    REQUIRE(mixer.playSampleVoice(burst, desc));
    const float dark =
        analysis::spectralCentroid(analysis::channel(renderOffline(mixer, 0.25f), 2, 0), kRate, 2048);
    CHECK(dark < bright * 0.5f);

    // Delay: a short click comes back after the delay time
    renderOffline(mixer, 0.2f);
    BusEffect delay;
    delay.type = BusEffectType::Delay;
    delay.delay.time = 0.25f;
    delay.delay.feedback = 0.0f;
    delay.delay.mix = 0.5f;
    REQUIRE(mixer.setBusEffect(bus, delay));
    Sample click;
    click.data.assign(240, 0.5f);
    const SampleId clickId = mixer.addSample(std::move(click));
    REQUIRE(mixer.playSampleVoice(clickId, desc));
    std::vector<float> left = analysis::channel(renderOffline(mixer, 0.5f), 2, 0);
    CHECK(analysis::rms(left, 1000, 11000) < 1e-4f); // Silence between the click and its echo
    CHECK(analysis::rms(left, 12000, 12240) > 0.1f); // The echo at 0.25 s

    // Reverb: the tail after the burst is far louder than with no effect
    REQUIRE(mixer.setBusEffect(bus, BusEffect{}));
    renderOffline(mixer, 0.6f);
    REQUIRE(mixer.playSampleVoice(burst, desc));
    const float dryTail = analysis::rms(analysis::channel(renderOffline(mixer, 0.8f), 2, 0), 19200);
    BusEffect reverb;
    reverb.type = BusEffectType::Reverb;
    reverb.reverb = reverbs::hall();
    REQUIRE(mixer.setBusEffect(bus, reverb));
    REQUIRE(mixer.playSampleVoice(burst, desc));
    const float wetTail = analysis::rms(analysis::channel(renderOffline(mixer, 0.8f), 2, 0), 19200);
    CHECK(dryTail < 1e-5f);
    CHECK(wetTail > 0.01f);
}

TEST_CASE("Mixer sample voice pitch: rate and length scale, live changes (#373)") {
    Mixer mixer(kRate);
    const SampleId tone = mixer.addSample(sine(440.0f, 0.1f));
    SampleVoiceDesc desc;
    desc.loop = true;
    desc.pitch = 2.0f;
    const VoiceHandle v = mixer.playSampleVoice(tone, desc);
    REQUIRE(v);
    CHECK(analysis::zeroCrossingHz(analysis::channel(renderOffline(mixer, 0.5f), 2, 0), kRate) ==
          doctest::Approx(880.0f).epsilon(0.02));
    mixer.setVoiceParams(v, 1.0f, 0.0f, 0.0f, 0.75f);
    CHECK(analysis::zeroCrossingHz(analysis::channel(renderOffline(mixer, 0.5f), 2, 0), kRate, 1024) ==
          doctest::Approx(330.0f).epsilon(0.02));
    mixer.stopNote(v);

    // A one-shot at pitch 2 ends in half the time
    const SampleId burst = mixer.addSample(noise(1.0f));
    SampleVoiceDesc fast;
    fast.pitch = 2.0f;
    REQUIRE(mixer.playSampleVoice(burst, fast));
    const std::size_t end = analysis::lastAbove(analysis::channel(renderOffline(mixer, 1.0f), 2, 0), 1e-4f);
    CHECK(double(end) / kRate == doctest::Approx(0.5).epsilon(0.02));
}

namespace {
    // Moves a looping 440 Hz source along -Z at `speed` (positive = towards the listener at the origin) and
    // returns the frequency heard over the last half second
    float dopplerHeard(float speed, float factor = 1.0f) {
        Mixer mixer(kRate);
        Registry registry;
        const Entity ear = registry.create();
        registry.add<Transform>(ear);
        registry.add<AudioListener>(ear);
        const Entity car = registry.create();
        Transform& carTransform = registry.add<Transform>(car);
        carTransform.position = {0.0f, 0.0f, -100.0f};
        AudioSource& source = registry.add<AudioSource>(car);
        source.sample = mixer.addSample(sine(440.0f, 0.1f));
        source.loop = true;
        source.attenuation.model = AttenuationModel::None;
        SpatialAudio audio;
        audio.settings.dopplerFactor = factor;
        audio.settings.rearGain = 1.0f;
        audio.settings.rearLowpassHz = 20000.0f;
        constexpr float kDt = 0.01f;
        std::vector<float> heard;
        for (int i = 0; i < 100; i++) {
            registry.get<Transform>(car).position.z += speed * kDt;
            audio.update(registry, mixer, kDt);
            const std::vector<float> block = renderOffline(mixer, std::size_t(kRate / 100));
            if (i >= 50) heard.insert(heard.end(), block.begin(), block.end());
        }
        return analysis::zeroCrossingHz(analysis::channel(heard, 2, 0), kRate);
    }
} // namespace

TEST_CASE("Spatial audio: Doppler shifts the pitch of moving sources (#373)") {
    // 34.3 m/s at c = 343: approaching (343 / 308.7) and receding (343 / 377.3)
    CHECK(dopplerHeard(34.3f) == doctest::Approx(440.0f * 343.0f / 308.7f).epsilon(0.01));
    CHECK(dopplerHeard(-34.3f) == doctest::Approx(440.0f * 343.0f / 377.3f).epsilon(0.01));
    CHECK(dopplerHeard(0.0f) == doctest::Approx(440.0f).epsilon(0.01));
    CHECK(dopplerHeard(34.3f, 0.0f) == doctest::Approx(440.0f).epsilon(0.01)); // Off
}

TEST_CASE("Spatial audio: reverb zones weight and blend (#373)") {
    ReverbZone sphere;
    sphere.radius = 5.0f;
    sphere.blendDistance = 2.0f;
    CHECK(reverbZoneWeight(sphere, glm::vec3(0.0f), glm::vec3(3.0f, 0.0f, 0.0f)) == 1.0f);
    CHECK(reverbZoneWeight(sphere, glm::vec3(0.0f), glm::vec3(6.0f, 0.0f, 0.0f)) == doctest::Approx(0.5f));
    CHECK(reverbZoneWeight(sphere, glm::vec3(0.0f), glm::vec3(8.0f, 0.0f, 0.0f)) == 0.0f);
    ReverbZone box;
    box.shape = ReverbZone::Shape::Box;
    box.halfExtents = {2.0f, 1.0f, 2.0f};
    box.blendDistance = 0.0f;
    CHECK(reverbZoneWeight(box, glm::vec3(10.0f, 0.0f, 0.0f), glm::vec3(11.5f, 0.5f, -1.5f)) == 1.0f);
    CHECK(reverbZoneWeight(box, glm::vec3(10.0f, 0.0f, 0.0f), glm::vec3(11.5f, 1.5f, 0.0f)) == 0.0f);

    const ReverbSettings mid = lerpReverb(reverbs::none(), reverbs::hall(), 0.5f);
    CHECK(mid.wet == doctest::Approx((reverbs::none().wet + reverbs::hall().wet) * 0.5f));
}

TEST_CASE("Spatial audio: entering a reverb zone lengthens the tail, smoothly (#373)") {
    Mixer mixer(kRate);
    Registry registry;
    const Entity ear = registry.create();
    registry.add<Transform>(ear);
    registry.add<AudioListener>(ear);
    const Entity cave = registry.create();
    registry.add<Transform>(cave).position = {100.0f, 0.0f, 0.0f};
    ReverbZone& zone = registry.add<ReverbZone>(cave);
    zone.radius = 10.0f;
    zone.reverb = reverbs::cave();

    SpatialAudio audio;
    audio.reverbBus = mixer.addBus("world", AudioBus::Effects);
    audio.reverbSmoothing = 0.1f;
    const SampleId burst = mixer.addSample(noise(0.1f));

    // A one-shot right in front of the listener; returns the tail level after the burst
    auto tail = [&] {
        const Entity e = registry.create();
        registry.add<Transform>(e).position = registry.get<Transform>(ear).position + glm::vec3(0, 0, -1);
        AudioSource& s = registry.add<AudioSource>(e);
        s.sample = burst;
        s.bus = audio.reverbBus;
        audio.update(registry, mixer, 0.0f);
        const float level = analysis::rms(analysis::channel(renderOffline(mixer, 0.6f), 2, 0), 9600);
        registry.destroy(e);
        return level;
    };

    const float outside = tail();
    CHECK(audio.currentReverb().wet == doctest::Approx(0.0f));
    CHECK(outside < 1e-5f);

    // Walk into the cave: the reverb approaches the zone's settings over a few smoothing times
    registry.get<Transform>(ear).position = {100.0f, 0.0f, 0.0f};
    audio.update(registry, mixer, 0.05f);
    const float halfway = audio.currentReverb().wet;
    CHECK(halfway > 0.05f);
    CHECK(halfway < reverbs::cave().wet - 0.05f);
    for (int i = 0; i < 20; i++) audio.update(registry, mixer, 0.05f);
    CHECK(audio.currentReverb().wet == doctest::Approx(reverbs::cave().wet).epsilon(0.01));
    renderOffline(mixer, 0.6f); // Let the old tail die out
    const float inside = tail();
    CHECK(inside > 0.01f);
}
