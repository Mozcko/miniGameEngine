#pragma once

#include <mge/core/Random.h>
#include <mge/core/anim/LipSync.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// A voice to test with: pulses or noise through the resonances of a mouth
namespace mge_test {

    struct Sound {
        mge::Viseme viseme;
        float seconds;
    };

    inline std::vector<float> speak(const std::vector<Sound>& sounds, int rate, float pitch = 120.0f,
                                    float throat = 1.0f) {
        using V = mge::Viseme;
        struct Resonator {
            float y1 = 0.0f, y2 = 0.0f;
            float run(float x, float hz, float width, float fs) {
                const float r = std::exp(-3.14159265f * width / fs);
                const float b = 2.0f * r * std::cos(6.2831853f * hz / fs), c = -r * r;
                const float y = (1.0f - b - c) * x + b * y1 + c * y2;
                y2 = y1;
                y1 = y;
                return y;
            }
        };
        const float fs = float(rate);
        std::vector<float> out;
        std::array<Resonator, 4> mouth;
        Resonator teeth;
        mge::Pcg32 random(542);
        float phase = 0.0f, glottis = 0.0f, last = 0.0f;
        for (const Sound& sound : sounds) {
            float f1 = 500.0f, f2 = 1500.0f, voice = 1.0f, noise = 0.0f, hiss = 5500.0f;
            float loud = 0.2f;
            switch (sound.viseme) {
            case V::Aa: f1 = 730.0f, f2 = 1200.0f; break;
            case V::E: f1 = 530.0f, f2 = 1840.0f; break;
            case V::Ih: f1 = 300.0f, f2 = 2250.0f; break;
            case V::Oh: f1 = 500.0f, f2 = 900.0f; break;
            case V::Ou: f1 = 320.0f, f2 = 780.0f; break;
            case V::Nn: f1 = 260.0f, f2 = 1100.0f, loud = 0.08f; break;
            case V::Ss: voice = 0.0f, noise = 1.0f, loud = 0.04f; break;
            case V::Ch: voice = 0.0f, noise = 1.0f, hiss = 3200.0f, loud = 0.05f; break;
            case V::Ff: voice = 0.0f, noise = 1.0f, hiss = 4500.0f, loud = 0.01f; break;
            default: voice = loud = 0.0f; break; // Closed, or nothing
            }
            const std::size_t from = out.size();
            const auto count = static_cast<int>(sound.seconds * fs);
            for (int i = 0; i < count; ++i) {
                const float edge = std::min(1.0f, float(std::min(i, count - i)) / (0.008f * fs));
                phase += pitch / fs;
                float pulse = 0.0f;
                if (phase >= 1.0f) {
                    phase -= 1.0f;
                    pulse = 1.0f;
                }
                glottis += (pulse - glottis) * 0.12f;
                float x = glottis * voice * edge;
                x = mouth[0].run(x, f1 * throat, 70.0f, fs);
                x = mouth[1].run(x * 4.0f, f2 * throat, 90.0f, fs);
                x = mouth[2].run(x * 3.0f, 2700.0f * throat, 150.0f, fs);
                const float white = random.nextFloat01() * 2.0f - 1.0f;
                const float s = teeth.run(white, hiss, 1200.0f, fs);
                out.push_back(x + (s - last) * noise * edge);
                last = s;
            }
            double power = 1e-12;
            for (std::size_t i = from; i < out.size(); ++i) power += double(out[i]) * double(out[i]);
            const float gain = loud / float(std::sqrt(power / double(std::max(count, 1))));
            for (std::size_t i = from; i < out.size(); ++i) out[i] *= gain;
        }
        return out;
    }

} // namespace mge_test
