// The sounds that a voice makes, from its spectrum (#542)
#include <doctest/doctest.h>

#include <mge/synth/SpeechAnalysis.h>

#include "SpeechTone.h"

#include <cmath>
#include <string>
#include <vector>

using namespace mge;
using V = Viseme;

namespace {
    const std::vector<mge_test::Sound> kLine = {
        {V::Silence, 0.2f}, {V::Aa, 0.2f},      {V::Ss, 0.12f},    {V::Ih, 0.2f},  {V::Nn, 0.1f},
        {V::E, 0.2f},       {V::Silence, 0.3f}, {V::Oh, 0.2f},     {V::Ch, 0.12f}, {V::Ou, 0.2f},
        {V::Pp, 0.07f},     {V::Aa, 0.25f},     {V::Silence, 0.2f}};

    std::string describe(const VisemeTrack& track) {
        std::string out;
        for (const VisemeKey& key : track.keys)
            out += std::to_string(int(key.time * 1000.0f)) + visemeName(key.viseme) + " ";
        return out;
    }

    void compare(const VisemeTrack& track, const std::vector<mge_test::Sound>& truth) {
        INFO(describe(track));
        REQUIRE(track.keys.size() == truth.size());
        float time = 0.0f;
        for (std::size_t i = 0; i < truth.size(); ++i) {
            CHECK(visemeName(track.keys[i].viseme) == std::string(visemeName(truth[i].viseme)));
            CHECK(std::abs(track.keys[i].time - time) < 0.03f);
            time += truth[i].seconds;
        }
        CHECK(track.duration == doctest::Approx(time).epsilon(0.001));
    }
} // namespace

TEST_CASE("speech: the sounds of a line, without knowing what it says (#542)") {
    compare(analyseSpeech(mge_test::speak(kLine, 16000), 1, 16000), kLine);
    compare(analyseSpeech(mge_test::speak(kLine, 48000), 1, 48000), kLine);
    // A high voice, from a shorter throat
    compare(analyseSpeech(mge_test::speak(kLine, 22050, 200.0f, 1.13f), 1, 22050), kLine);
}

TEST_CASE("speech: with the text, in both ears (#542)") {
    const std::vector<float> mono = mge_test::speak(kLine, 44100, 210.0f, 1.17f);
    std::vector<float> stereo;
    for (const float x : mono) stereo.insert(stereo.end(), {x, x * 0.5f});
    compare(analyseSpeech(stereo, 2, 44100, {"Asine, ochupa", "es"}), kLine);
    // More than what is said: it doesn't stop it
    const VisemeTrack wrong =
        analyseSpeech(mono, 1, 44100, {std::string(5000, 'a') + " " + std::string(900, 'm')});
    CHECK(wrong.duration == doctest::Approx(2.36f).epsilon(0.001));
    std::string longer;
    for (int i = 0; i < 200; ++i) longer += "patata ";
    CHECK_FALSE(analyseSpeech(mono, 1, 44100, {longer, "es"}).keys.empty());
}

TEST_CASE("speech: silence, noise and nothing (#542)") {
    CHECK(analyseSpeech({}, 1, 48000).keys.empty());
    CHECK(analyseSpeech({0.0f}, 1, 0).keys.empty());
    const VisemeTrack quiet = analyseSpeech(std::vector<float>(16000, 0.0f), 1, 16000);
    REQUIRE(quiet.keys.size() == 1);
    CHECK(quiet.keys[0].viseme == V::Silence);
    CHECK(quiet.duration == doctest::Approx(1.0f));
    Pcg32 random(1);
    std::vector<float> noise(16000);
    for (float& x : noise) x = 1e-4f * (random.nextFloat01() - 0.5f);
    const VisemeTrack hum = analyseSpeech(noise, 1, 16000); // Of an empty room: the mouth stays closed
    for (const VisemeKey& key : hum.keys) CHECK(visemeOpening(key.viseme) < 0.1f);
    CHECK(analyseSpeech(std::vector<float>(100, 0.5f), 1, 16000).duration > 0.0f);
}
