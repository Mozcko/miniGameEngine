#pragma once

#include <mge/synth/Sample.h>

#include <array>
#include <cstddef>
#include <vector>

namespace mge {

    struct ReverbSettings {
        float roomSize = 0.5f; // 0..1: longer tail
        float damping = 0.5f;  // 0..1: high frequencies die faster
        float wet = 0.3f;      // Reverberated signal level
        float dry = 1.0f;      // Original signal level (1 and wet 0 = the input exactly)
        float width = 1.0f;    // 0 = mono tail, 1 = full stereo
    };

    // Freeverb-style stereo reverb (#352), after Jezar at Dreampoint's public-domain Freeverb: 8 parallel
    // low-pass-feedback comb filters and 4 series all-pass filters per channel, with the classic tunings
    // scaled from 44.1 kHz to the sample rate. Delay lines are allocated in the constructor (game thread);
    // process() never allocates, locks or logs, so it can run on the audio thread.
    class Reverb {
    public:
        explicit Reverb(int sampleRate = kDefaultSampleRate);

        void setSettings(const ReverbSettings& settings);
        const ReverbSettings& settings() const { return m_settings; }

        // Processes `frames` interleaved stereo frames in place: out = dry * in + wet * reverb(in)
        void process(float* stereo, std::size_t frames);
        // Silences the tail (e.g. when a level unloads)
        void clear();

    private:
        struct Comb {
            std::vector<float> buffer;
            std::size_t index = 0;
            float store = 0.0f;
            float process(float input, float feedback, float damp1, float damp2);
        };
        struct Allpass {
            std::vector<float> buffer;
            std::size_t index = 0;
            float process(float input);
        };

        std::array<Comb, 8> m_combL, m_combR;
        std::array<Allpass, 4> m_allpassL, m_allpassR;
        ReverbSettings m_settings;
        float m_feedback = 0.0f, m_damp1 = 0.0f, m_damp2 = 0.0f;
        float m_wet1 = 0.0f, m_wet2 = 0.0f;
    };

} // namespace mge
