#include <mge/narrative/AcousticStealth.h>

#include <algorithm>
#include <cmath>

namespace mge::narrative {

    namespace {
        float powerOf(float db) {
            return std::pow(10.0f, db / 10.0f);
        }
        float dbOf(float power) {
            return 10.0f * std::log10(std::max(power, 1e-12f));
        }
    } // namespace

    int AcousticStealth::addSensor(const AcousticSensor& sensor) {
        m_sensors.push_back(SensorState{sensor});
        return int(m_sensors.size()) - 1;
    }

    int AcousticStealth::addMasker(const MaskingSource& masker) {
        m_maskers.push_back(masker);
        return int(m_maskers.size()) - 1;
    }

    void AcousticStealth::emit(const glm::vec3& position, float level) {
        m_noises.push_back({position, level});
    }

    float AcousticStealth::levelAt(const glm::vec3& source, float level, const glm::vec3& listener) const {
        const float reference = std::max(m_settings.referenceDistance, 1e-3f);
        const float distance = std::max(glm::length(listener - source), reference);
        float result = level - 20.0f * std::log10(distance / reference);
        if (m_occlusion) result -= std::max(m_occlusion(source, listener), 0.0f);
        return result;
    }

    float AcousticStealth::maskingLevelAt(const glm::vec3& point) const {
        float power = 0.0f;
        for (const MaskingSource& m : m_maskers)
            if (m.enabled) power += powerOf(levelAt(m.position, m.level, point));
        return power > 0.0f ? dbOf(power) : -120.0f;
    }

    float AcousticStealth::thresholdFor(int sensor, const glm::vec3& position) const {
        const AcousticSensor& s = m_sensors[std::size_t(sensor)].desc;
        const float masking = dbOf(powerOf(maskingLevelAt(s.position)) + powerOf(s.ambientLevel));
        // Level at the sensor must stay ≤ masking + margin: undo the path loss from `position`
        const float loss = levelAt(position, 0.0f, s.position);
        return masking + s.margin - loss;
    }

    const std::vector<StealthEvent>& AcousticStealth::update(float dt) {
        m_events.clear();
        for (int i = 0; i < int(m_sensors.size()); ++i) {
            SensorState& state = m_sensors[std::size_t(i)];
            const AcousticSensor& s = state.desc;
            if (!s.enabled) continue;
            const float masking = dbOf(powerOf(maskingLevelAt(s.position)) + powerOf(s.ambientLevel));
            float strongest = 0.0f;
            for (const Noise& noise : m_noises) {
                const float excess = levelAt(noise.position, noise.level, s.position) - (masking + s.margin);
                if (excess <= 0.0f) continue;
                m_events.push_back({StealthEventType::Heard, i, noise.position, excess});
                strongest = std::max(strongest, excess);
            }
            if (strongest > 0.0f) {
                state.suspicion =
                    std::min(1.0f, state.suspicion + strongest * s.suspicionGain * std::max(dt, 1e-3f));
            } else {
                state.suspicion = std::max(0.0f, state.suspicion - s.suspicionDecay * dt);
            }
            if (!state.alerted && state.suspicion >= 1.0f) {
                state.alerted = true;
                m_events.push_back({StealthEventType::Alert, i, glm::vec3(0.0f), 0.0f});
            } else if (state.alerted && state.suspicion <= 0.0f) {
                state.alerted = false;
                m_events.push_back({StealthEventType::Calmed, i, glm::vec3(0.0f), 0.0f});
            }
        }
        m_noises.clear();
        return m_events;
    }

    void AcousticStealth::resetSuspicion() {
        for (SensorState& s : m_sensors) {
            s.suspicion = 0.0f;
            s.alerted = false;
        }
    }

} // namespace mge::narrative
