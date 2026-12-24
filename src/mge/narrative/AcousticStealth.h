#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace mge::narrative {

    // Levels are in decibels. Sound drops 20·log10(distance / referenceDistance) dB (inverse square), minus
    // occlusion. Masking sources (a TV, rain, a radio) add up by power at each sensor; a noise is heard when
    // it exceeds the masking level there by the sensor's margin.
    struct MaskingSource {
        glm::vec3 position{0.0f};
        float level = 60.0f; // dB at referenceDistance
        bool enabled = true;
    };

    struct AcousticSensor {
        std::string name;
        glm::vec3 position{0.0f};
        float ambientLevel = 25.0f;  // dB always present at the sensor (room tone)
        float margin = 3.0f;         // dB above masking for a noise to be heard
        float suspicionGain = 0.25f; // Suspicion per second per dB of excess
        float suspicionDecay = 0.2f; // Per second when nothing is heard
        bool enabled = true;
    };

    enum class StealthEventType : std::uint8_t {
        Heard, // A noise crossed the sensor's threshold (once per noise per sensor)
        Alert, // Suspicion reached 1
        Calmed // Suspicion fell back to 0 after an alert
    };

    struct StealthEvent {
        StealthEventType type = StealthEventType::Heard;
        int sensor = -1;
        glm::vec3 position{0.0f}; // Heard: where the noise came from
        float excess = 0.0f;      // Heard: dB above the threshold
    };

    struct AcousticSettings {
        float referenceDistance = 1.0f;
    };

    // Noise vs masking against sensors (#412): footsteps and tools are emitted each frame; TVs and ambience
    // mask them. Deterministic, headless; no audio playback involved.
    class AcousticStealth {
    public:
        // dB lost between two points (walls, doors); default none
        using Occlusion = std::function<float(const glm::vec3& from, const glm::vec3& to)>;

        explicit AcousticStealth(AcousticSettings settings = {}) : m_settings(settings) {}

        int addSensor(const AcousticSensor& sensor);
        int addMasker(const MaskingSource& masker);
        AcousticSensor& sensor(int id) { return m_sensors[std::size_t(id)].desc; }
        MaskingSource& masker(int id) { return m_maskers[std::size_t(id)]; }
        int sensorCount() const { return int(m_sensors.size()); }
        void setOcclusion(Occlusion occlusion) { m_occlusion = std::move(occlusion); }

        // Queues a noise for the next update (footstep, dropped tool…)
        void emit(const glm::vec3& position, float level);

        // Level of everything masking at a point (ambient of a sensor not included), in dB
        float maskingLevelAt(const glm::vec3& point) const;
        // Level at `listener` of a sound of `level` dB at `source`, after distance and occlusion
        float levelAt(const glm::vec3& source, float level, const glm::vec3& listener) const;
        // dB a noise at `position` may have before `sensor` hears it (UI meters, puzzle hints)
        float thresholdFor(int sensor, const glm::vec3& position) const;

        // Evaluates the queued noises against every sensor and advances suspicion; returns this step's events
        const std::vector<StealthEvent>& update(float dt);
        const std::vector<StealthEvent>& events() const { return m_events; }
        float suspicion(int sensor) const { return m_sensors[std::size_t(sensor)].suspicion; }
        bool alerted(int sensor) const { return m_sensors[std::size_t(sensor)].alerted; }
        void resetSuspicion();

    private:
        struct SensorState {
            AcousticSensor desc;
            float suspicion = 0.0f;
            bool alerted = false;
        };
        struct Noise {
            glm::vec3 position;
            float level;
        };

        AcousticSettings m_settings;
        std::vector<SensorState> m_sensors;
        std::vector<MaskingSource> m_maskers;
        std::vector<Noise> m_noises;
        std::vector<StealthEvent> m_events;
        Occlusion m_occlusion;
    };

} // namespace mge::narrative
