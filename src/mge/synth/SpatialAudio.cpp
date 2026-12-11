#include <mge/synth/SpatialAudio.h>

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        constexpr float kOpenHz = 20000.0f;

        std::uint64_t key(Entity e) {
            return (std::uint64_t(e.index) << 32) | e.generation;
        }

        glm::vec3 worldPosition(Registry& registry, Entity e, const Transform& t) {
            if (const WorldTransform* w = registry.tryGet<WorldTransform>(e)) return glm::vec3(w->matrix[3]);
            return t.position;
        }

        ListenerPose listenerPose(Registry& registry, Entity e, const Transform& t) {
            ListenerPose pose;
            pose.position = worldPosition(registry, e, t);
            if (const WorldTransform* w = registry.tryGet<WorldTransform>(e)) {
                pose.right = glm::vec3(w->matrix[0]);
                pose.forward = -glm::vec3(w->matrix[2]);
            } else {
                pose.right = t.rotation * glm::vec3(1.0f, 0.0f, 0.0f);
                pose.forward = t.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
            }
            const float rl = glm::length(pose.right);
            const float fl = glm::length(pose.forward);
            pose.right = rl > 1e-6f ? pose.right / rl : glm::vec3(1.0f, 0.0f, 0.0f);
            pose.forward = fl > 1e-6f ? pose.forward / fl : glm::vec3(0.0f, 0.0f, -1.0f);
            return pose;
        }
    } // namespace

    float distanceGain(const AudioAttenuation& a, float distance) {
        const float minD = std::max(a.minDistance, 1e-4f);
        const float maxD = std::max(a.maxDistance, minD);
        const float d = std::clamp(distance, minD, maxD);
        switch (a.model) {
        case AttenuationModel::None: return 1.0f;
        case AttenuationModel::Inverse: return minD / (minD + std::max(a.rolloff, 0.0f) * (d - minD));
        case AttenuationModel::Linear:
            if (maxD <= minD) return distance <= minD ? 1.0f : 0.0f;
            return std::clamp(1.0f - std::max(a.rolloff, 0.0f) * (d - minD) / (maxD - minD), 0.0f, 1.0f);
        }
        return 1.0f;
    }

    SpatialParams spatialize(const ListenerPose& listener, const glm::vec3& source,
                             const AudioAttenuation& attenuation, float occlusion,
                             const SpatialSettings& settings) {
        SpatialParams p;
        const glm::vec3 offset = source - listener.position;
        const float distance = glm::length(offset);
        p.gain = distanceGain(attenuation, distance);
        float lowpass = kOpenHz;
        if (distance > 1e-4f) {
            const glm::vec3 dir = offset / distance;
            p.pan = std::clamp(glm::dot(dir, listener.right), -1.0f, 1.0f) * settings.panAmount;
            const float rear = std::max(0.0f, -glm::dot(dir, listener.forward));
            p.gain *= 1.0f + (settings.rearGain - 1.0f) * rear;
            if (rear > 0.0f) lowpass = kOpenHz + (settings.rearLowpassHz - kOpenHz) * rear;
        }
        occlusion = std::clamp(occlusion, 0.0f, 1.0f);
        if (occlusion > 0.0f) {
            p.gain *= 1.0f + (settings.occlusionGain - 1.0f) * occlusion;
            lowpass = std::min(lowpass, kOpenHz + (settings.occlusionLowpassHz - kOpenHz) * occlusion);
        }
        p.lowpassHz = lowpass < kOpenHz - 1.0f ? lowpass : 0.0f;
        return p;
    }

    float dopplerPitch(glm::vec3 listenerPos, glm::vec3 listenerVel, glm::vec3 sourcePos, glm::vec3 sourceVel,
                       float speedOfSound, float factor) {
        if (factor == 0.0f) return 1.0f;
        const glm::vec3 offset = listenerPos - sourcePos;
        const float distance = glm::length(offset);
        if (distance < 1e-4f) return 1.0f;             // Coincident: no axis, no shift (and no NaN)
        const glm::vec3 axis = offset / distance;      // Source -> listener
        const float vl = -glm::dot(listenerVel, axis); // Listener speed towards the source
        const float vs = glm::dot(sourceVel, axis);    // Source speed towards the listener
        const float c = std::max(speedOfSound, 1e-4f);
        const float denominator = c - vs;
        // At or above the speed of sound towards the listener the ratio diverges (and flips sign):
        // saturate at the top of the range instead of dividing by ~0.
        const float ratio = denominator > 1e-4f ? (c + vl) / denominator : 2.0f;
        return std::clamp(1.0f + (ratio - 1.0f) * factor, 0.5f, 2.0f);
    }

    void SpatialAudio::update(Registry& registry, Mixer& mixer, float dt) {
        // Listener: the first one in entity order (identity pose when there is none)
        ListenerPose listener;
        float listenerGain = 1.0f;
        std::uint64_t listenerKey = ~0ull;
        registry.each<Transform, AudioListener>([&](Entity e, Transform& t, AudioListener& l) {
            if (key(e) >= listenerKey) return;
            listenerKey = key(e);
            listener = listenerPose(registry, e, t);
            listenerGain = l.gain;
        });

        m_candidates.clear();
        m_stats = {};
        const double rate = double(mixer.sampleRate());
        registry.each<Transform, AudioSource>([&](Entity e, Transform& t, AudioSource& s) {
            const Sample* data = mixer.sample(s.sample);
            if (!s.playing || !data || data->frameCount() == 0) {
                if (s.voice) mixer.stopNote(s.voice);
                s.voice = {};
                if (!data) s.playing = false;
                return;
            }
            const double length = double(data->frameCount()) / rate;
            if (!s.loop && s.time >= length) {
                if (s.voice) mixer.stopNote(s.voice); // Already silent in the mixer
                s.voice = {};
                s.playing = false;
                return;
            }
            Candidate c{e, &s, {}, 0.0f};
            if (s.spatial) {
                const glm::vec3 position = worldPosition(registry, e, t);
                if (occlusion) s.occlusion = occlusion(listener.position, position);
                c.params = spatialize(listener, position, s.attenuation, s.occlusion, settings);
            }
            c.params.gain *= s.gain * listenerGain;
            c.audibility = c.params.gain * mixer.busVolume(s.bus);
            m_candidates.push_back(c);
        });

        // Most important first: priority, then loudness, then entity order (deterministic)
        std::sort(m_candidates.begin(), m_candidates.end(), [](const Candidate& a, const Candidate& b) {
            if (a.source->priority != b.source->priority) return a.source->priority > b.source->priority;
            if (a.audibility != b.audibility) return a.audibility > b.audibility;
            return key(a.entity) < key(b.entity);
        });

        int real = 0;
        for (Candidate& c : m_candidates) {
            AudioSource& s = *c.source;
            const bool wantsVoice = real < maxVoices && c.audibility > audibleThreshold;
            if (wantsVoice) {
                if (!s.voice) {
                    SampleVoiceDesc desc;
                    desc.gain = c.params.gain;
                    desc.pan = c.params.pan;
                    desc.bus = s.bus;
                    desc.loop = s.loop;
                    desc.priority = s.priority;
                    desc.lowpassHz = c.params.lowpassHz;
                    const std::size_t frames = mixer.sample(s.sample)->frameCount();
                    const std::size_t start = std::size_t(s.time * rate);
                    desc.startFrame = s.loop ? start % frames : start;
                    s.voice = mixer.playSampleVoice(s.sample, desc);
                    s.sent = c.params;
                } else if (std::abs(c.params.gain - s.sent.gain) > 1e-4f ||
                           std::abs(c.params.pan - s.sent.pan) > 1e-4f ||
                           std::abs(c.params.lowpassHz - s.sent.lowpassHz) > 1.0f) {
                    if (mixer.setVoiceParams(s.voice, c.params.gain, c.params.pan, c.params.lowpassHz))
                        s.sent = c.params;
                }
            } else if (s.voice) {
                mixer.stopNote(s.voice);
                s.voice = {};
            }
            if (s.voice) ++real;
            s.time += double(std::max(dt, 0.0f));
        }
        m_stats.sources = int(m_candidates.size());
        m_stats.real = real;
        m_stats.virtualized = m_stats.sources - real;
    }

    void SpatialAudio::stopAll(Registry& registry, Mixer& mixer) {
        registry.each<AudioSource>([&](Entity, AudioSource& s) {
            if (s.voice) mixer.stopNote(s.voice);
            s.voice = {};
        });
        m_stats = {};
    }

} // namespace mge
