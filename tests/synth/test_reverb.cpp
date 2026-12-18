#include <doctest/doctest.h>
#include <mge/core/Random.h>
#include <mge/synth/Offline.h>
#include <mge/synth/Reverb.h>

#include <cmath>
#include <vector>

using namespace mge;

namespace {
    constexpr int kRate = 48000;
    constexpr std::size_t kWindow = kRate / 10; // 100 ms

    // Left channel of the response to a unit impulse, `seconds` long
    std::vector<float> impulseResponse(const ReverbSettings& settings, float seconds) {
        Reverb reverb(kRate);
        ReverbSettings wetOnly = settings;
        wetOnly.dry = 0.0f;
        reverb.setSettings(wetOnly);
        std::vector<float> buffer(static_cast<std::size_t>(seconds * kRate) * 2, 0.0f);
        buffer[0] = buffer[1] = 1.0f;
        reverb.process(buffer.data(), buffer.size() / 2);
        return analysis::channel(buffer, 2, 0);
    }

    // Time until the tail falls below `level` RMS in 100 ms windows
    std::size_t tailLength(const std::vector<float>& mono, float level) {
        std::size_t end = 0;
        for (std::size_t from = 0; from + kWindow <= mono.size(); from += kWindow)
            if (analysis::rms(mono, from, from + kWindow) > level) end = from + kWindow;
        return end;
    }
} // namespace

TEST_CASE("Reverb: an impulse produces a decaying tail") {
    const std::vector<float> response = impulseResponse(ReverbSettings{}, 2.0f);
    // The comb delays (25–37 ms) delay the onset; from the second window on, each is quieter than the last
    CHECK(analysis::rms(response, 0, kWindow) > 0.0f);
    float previous = analysis::rms(response, kWindow, 2 * kWindow);
    CHECK(previous > 0.0f);
    for (std::size_t from = 2 * kWindow; from + kWindow <= response.size(); from += kWindow) {
        const float level = analysis::rms(response, from, from + kWindow);
        CHECK(level < previous);
        previous = level;
    }
}

TEST_CASE("Reverb: a larger room gives a longer tail") {
    ReverbSettings small;
    small.roomSize = 0.2f;
    ReverbSettings large;
    large.roomSize = 0.9f;
    const std::size_t smallTail = tailLength(impulseResponse(small, 6.0f), 1e-4f);
    const std::size_t largeTail = tailLength(impulseResponse(large, 6.0f), 1e-4f);
    CHECK(smallTail > 0);
    CHECK(largeTail > smallTail * 2);
}

TEST_CASE("Reverb: wet = 0 returns the dry input exactly") {
    Reverb reverb(kRate);
    ReverbSettings settings;
    settings.wet = 0.0f;
    settings.dry = 1.0f;
    reverb.setSettings(settings);
    Pcg32 rng(7, 1);
    std::vector<float> input(kRate * 2);
    for (float& s : input) s = rng.nextFloat01() * 2.0f - 1.0f;
    std::vector<float> output = input;
    reverb.process(output.data(), output.size() / 2);
    CHECK(output == input);
}

TEST_CASE("Reverb: stays finite and bounded for 10 s of white noise; width 0 gives a mono tail") {
    Reverb reverb(kRate);
    ReverbSettings settings;
    settings.roomSize = 1.0f;
    settings.damping = 0.0f;
    settings.width = 0.0f;
    settings.dry = 0.0f;
    reverb.setSettings(settings);
    Pcg32 rng(42, 3);
    std::vector<float> block(kRate / 100 * 2);
    float peak = 0.0f;
    bool finite = true, mono = true;
    for (int i = 0; i < 1000; ++i) {
        for (float& s : block) s = rng.nextFloat01() * 2.0f - 1.0f;
        reverb.process(block.data(), block.size() / 2);
        for (std::size_t f = 0; f < block.size() / 2; ++f) {
            finite = finite && std::isfinite(block[2 * f]) && std::isfinite(block[2 * f + 1]);
            mono = mono && std::abs(block[2 * f] - block[2 * f + 1]) < 1e-5f;
            peak = std::max(peak, std::abs(block[2 * f]));
        }
    }
    CHECK(finite);
    CHECK(mono);
    CHECK(peak < 10.0f);

    reverb.clear();
    std::vector<float> silence(2000, 0.0f);
    reverb.process(silence.data(), silence.size() / 2);
    CHECK(analysis::peak(analysis::channel(silence, 2, 0)) == 0.0f);
}
