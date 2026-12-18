#pragma once

#include <mge/core/ecs/Entity.h>
#include <mge/synth/Mixer.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <vector>

// Positional audio (#218), headless: an AudioListener (usually on the camera entity) hears AudioSource
// components placed with Transform / WorldTransform. Distance attenuation, stereo pan from the direction,
// quieter and duller sounds behind the listener, occlusion (a game hook, e.g. a raycast), and voice priority
// with virtualization: when more sources play than voices are available, the least important are tracked
// silently and resume at the right position once they matter again.
namespace mge {

    class Registry;

    enum class AttenuationModel : std::uint8_t {
        None,    // Same volume at any distance
        Inverse, // minDistance / (minDistance + rolloff × (d − minDistance)), clamped at maxDistance
        Linear,  // 1 → 0 between minDistance and maxDistance
    };

    struct AudioAttenuation {
        AttenuationModel model = AttenuationModel::Inverse;
        float minDistance = 1.0f; // Full volume inside this radius
        float maxDistance = 50.0f;
        float rolloff = 1.0f;
    };

    // Gain 0..1 at distance d
    float distanceGain(const AudioAttenuation& attenuation, float distance);

    struct SpatialSettings {
        float rearGain = 0.7f;         // Gain directly behind the listener
        float rearLowpassHz = 5000.0f; // Low-pass directly behind (sounds behind are duller)
        float occlusionGain = 0.35f;   // Gain when fully occluded
        float occlusionLowpassHz = 900.0f;
        float panAmount = 0.9f; // 1 = a source at the side plays in one ear only
        // Doppler (#373): sources and the listener moving towards each other play higher. Velocities come
        // from how far their world positions moved since the last update (dt > 0). 0 = off
        float dopplerFactor = 1.0f;
        float speedOfSound = 343.0f; // World units per second
    };

    struct SpatialParams {
        float gain = 1.0f;
        float pan = 0.0f;       // -1 left .. 1 right
        float lowpassHz = 0.0f; // 0 = off
        float pitch = 1.0f;     // Doppler playback rate
    };

    struct ListenerPose {
        glm::vec3 position{0.0f};
        glm::vec3 right{1.0f, 0.0f, 0.0f};
        glm::vec3 forward{0.0f, 0.0f, -1.0f};
    };

    // Gain, pan and low-pass of a source heard by the listener; occlusion 0 (clear) .. 1 (fully blocked)
    SpatialParams spatialize(const ListenerPose& listener, const glm::vec3& source,
                             const AudioAttenuation& attenuation, float occlusion = 0.0f,
                             const SpatialSettings& settings = {});

    // Doppler pitch shift of a source heard by a moving listener: (c + vl) / (c - vs) along the
    // source -> listener axis, where vl is the listener speed towards the source and vs the source
    // speed towards the listener. factor scales the shift (0 = off, returns 1) and the result is
    // clamped to [0.5, 2.0] so it can't explode near the speed of sound. SpatialAudio applies it to every
    // voice (SpatialSettings::dopplerFactor). Returns 1 when listener and source coincide.
    float dopplerPitch(glm::vec3 listenerPos, glm::vec3 listenerVel, glm::vec3 sourcePos, glm::vec3 sourceVel,
                       float speedOfSound = 343.0f, float factor = 1.0f);

    // Component on the entity that hears (its Transform: position, rotation; −Z forward, +X right)
    struct AudioListener {
        float gain = 1.0f;
    };

    // Component on an entity that emits a sample. SpatialAudio starts, moves and stops its voice.
    struct AudioSource {
        SampleId sample = kInvalidSample;
        AudioBus bus = AudioBus::Effects;
        float gain = 1.0f;
        bool loop = false;
        bool playing = true; // Set to false to stop; one-shots turn it off when they end
        int priority = 0;    // Higher keeps its voice when there are too many sources
        bool spatial = true; // false: plays centred with no attenuation (UI, music stingers)
        AudioAttenuation attenuation;
        float occlusion = 0.0f; // 0..1; written by the game, or by SpatialAudio::occlusion when set

        // Runtime state (SpatialAudio)
        double time = 0.0;        // Seconds played, also while virtual
        glm::vec3 velocity{0.0f}; // World units per second, from position changes
        glm::vec3 lastPosition{0.0f};
        bool tracked = false; // lastPosition is valid
        VoiceHandle voice;
        SpatialParams sent; // Last parameters sent to the voice (unchanged ones aren't sent again)
        bool isVirtual() const { return playing && !voice; }
    };

    // Environmental reverb by area (#373): while the listener is inside, SpatialAudio sets this zone's reverb
    // on its reverbBus. Centred on the entity's world position; boxes are axis-aligned. Outside, the zone
    // still counts, fading linearly to nothing over blendDistance; overlapping zones blend by weight.
    struct ReverbZone {
        enum class Shape : std::uint8_t {
            Sphere,
            Box
        };
        Shape shape = Shape::Sphere;
        float radius = 10.0f;        // Sphere
        glm::vec3 halfExtents{5.0f}; // Box
        ReverbSettings reverb;       // Preset (reverbs::)
        float blendDistance = 2.0f;
    };

    // Weight 0..1 of a zone centred at `center` for a listener at `position`
    float reverbZoneWeight(const ReverbZone& zone, const glm::vec3& center, const glm::vec3& position);
    // Linear mix of two settings (t = 0 → a, 1 → b)
    ReverbSettings lerpReverb(const ReverbSettings& a, const ReverbSettings& b, float t);

    namespace reverbs {
        ReverbSettings none();    // Dry signal only (outside every zone)
        ReverbSettings room();    // Small room
        ReverbSettings hall();    // Large hall
        ReverbSettings cave();    // Long, dark tail
        ReverbSettings outdoor(); // Short, faint
    }

    struct SpatialAudioStats {
        int sources = 0;     // Playing sources
        int real = 0;        // With a mixer voice
        int virtualized = 0; // Tracked silently
    };

    class SpatialAudio {
    public:
        SpatialSettings settings;
        int maxVoices = 24;             // Mixer voices spatial sources may use (the mixer has 32)
        float audibleThreshold = 1e-3f; // Quieter sources are virtualized
        // Optional: occlusion 0..1 between the listener and a source (e.g. raycast through walls)
        std::function<float(const glm::vec3& listener, const glm::vec3& source)> occlusion;
        // Reverb zones (#373): the bus whose reverb follows the listener's ReverbZones (kNoBus = off). Route
        // the sources that should echo to it (or to a child of it). Settings move towards the zones' blend
        // with a time constant of reverbSmoothing seconds; outsideReverb applies outside every zone.
        AudioBus reverbBus = kNoBus;
        float reverbSmoothing = 0.25f;
        ReverbSettings outsideReverb = reverbs::none();

        // Once per frame (or fixed step), after TransformSystem: positions every source's voice
        void update(Registry& registry, Mixer& mixer, float dt);
        // Stops every voice this system started (e.g. before unloading a level)
        void stopAll(Registry& registry, Mixer& mixer);

        const SpatialAudioStats& stats() const { return m_stats; }
        const glm::vec3& listenerVelocity() const { return m_listenerVelocity; }
        // Reverb currently sent to reverbBus
        const ReverbSettings& currentReverb() const { return m_reverb; }

    private:
        struct Candidate {
            Entity entity;
            AudioSource* source;
            SpatialParams params;
            float audibility;
        };
        void updateReverb(Registry& registry, Mixer& mixer, const glm::vec3& listener, float dt);

        std::vector<Candidate> m_candidates;
        SpatialAudioStats m_stats;
        glm::vec3 m_listenerLast{0.0f};
        glm::vec3 m_listenerVelocity{0.0f};
        bool m_listenerTracked = false;
        ReverbSettings m_reverb = reverbs::none();
        ReverbSettings m_reverbSent{};
        bool m_reverbStarted = false;
    };

} // namespace mge
