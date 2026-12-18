#include <mge/synth/Reverb.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        // Freeverb tunings at 44.1 kHz
        constexpr std::array<int, 8> kCombTuning = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
        constexpr std::array<int, 4> kAllpassTuning = {556, 441, 341, 225};
        constexpr int kStereoSpread = 23;
        constexpr float kFixedGain = 0.015f;
        constexpr float kScaleRoom = 0.28f;
        constexpr float kOffsetRoom = 0.7f;
        constexpr float kScaleDamp = 0.4f;
        constexpr float kScaleWet = 3.0f;
        constexpr float kAllpassFeedback = 0.5f;

        std::size_t scaled(int length, int sampleRate) {
            const double frames = static_cast<double>(length) * static_cast<double>(sampleRate) / 44100.0;
            return std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(frames)));
        }

        // Flushes denormals, which would slow the filters down as the tail fades
        float undenormalize(float x) {
            return std::abs(x) < 1e-20f ? 0.0f : x;
        }
    } // namespace

    float Reverb::Comb::process(float input, float feedback, float damp1, float damp2) {
        const float output = buffer[index];
        store = undenormalize(output * damp2 + store * damp1);
        buffer[index] = input + store * feedback;
        if (++index >= buffer.size()) index = 0;
        return output;
    }

    float Reverb::Allpass::process(float input) {
        const float buffered = buffer[index];
        const float output = buffered - input;
        buffer[index] = undenormalize(input + buffered * kAllpassFeedback);
        if (++index >= buffer.size()) index = 0;
        return output;
    }

    Reverb::Reverb(int sampleRate) {
        sampleRate = std::max(sampleRate, 1);
        for (std::size_t i = 0; i < kCombTuning.size(); ++i) {
            m_combL[i].buffer.assign(scaled(kCombTuning[i], sampleRate), 0.0f);
            m_combR[i].buffer.assign(scaled(kCombTuning[i] + kStereoSpread, sampleRate), 0.0f);
        }
        for (std::size_t i = 0; i < kAllpassTuning.size(); ++i) {
            m_allpassL[i].buffer.assign(scaled(kAllpassTuning[i], sampleRate), 0.0f);
            m_allpassR[i].buffer.assign(scaled(kAllpassTuning[i] + kStereoSpread, sampleRate), 0.0f);
        }
        setSettings(ReverbSettings{});
    }

    void Reverb::setSettings(const ReverbSettings& settings) {
        m_settings = settings;
        const float room = std::clamp(settings.roomSize, 0.0f, 1.0f);
        const float damping = std::clamp(settings.damping, 0.0f, 1.0f);
        const float width = std::clamp(settings.width, 0.0f, 1.0f);
        m_feedback = room * kScaleRoom + kOffsetRoom;
        m_damp1 = damping * kScaleDamp;
        m_damp2 = 1.0f - m_damp1;
        const float wet = std::max(settings.wet, 0.0f) * kScaleWet;
        m_wet1 = wet * (width / 2.0f + 0.5f);
        m_wet2 = wet * ((1.0f - width) / 2.0f);
    }

    void Reverb::process(float* stereo, std::size_t frames) {
        const float dry = m_settings.dry;
        for (std::size_t f = 0; f < frames; ++f) {
            float& left = stereo[2 * f];
            float& right = stereo[2 * f + 1];
            const float input = (left + right) * kFixedGain;
            float outL = 0.0f, outR = 0.0f;
            for (std::size_t i = 0; i < m_combL.size(); ++i) {
                outL += m_combL[i].process(input, m_feedback, m_damp1, m_damp2);
                outR += m_combR[i].process(input, m_feedback, m_damp1, m_damp2);
            }
            for (std::size_t i = 0; i < m_allpassL.size(); ++i) {
                outL = m_allpassL[i].process(outL);
                outR = m_allpassR[i].process(outR);
            }
            left = left * dry + outL * m_wet1 + outR * m_wet2;
            right = right * dry + outR * m_wet1 + outL * m_wet2;
        }
    }

    void Reverb::clear() {
        for (auto* combs : {&m_combL, &m_combR})
            for (Comb& comb : *combs) {
                std::fill(comb.buffer.begin(), comb.buffer.end(), 0.0f);
                comb.store = 0.0f;
            }
        for (auto* allpasses : {&m_allpassL, &m_allpassR})
            for (Allpass& allpass : *allpasses) std::fill(allpass.buffer.begin(), allpass.buffer.end(), 0.0f);
    }

} // namespace mge
