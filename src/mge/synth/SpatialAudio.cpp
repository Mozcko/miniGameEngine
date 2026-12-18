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

    float reverbZoneWeight(const ReverbZone& zone, const glm::vec3& center, const glm::vec3& position) {
        float outside = 0.0f; // Distance outside the shape
        if (zone.shape == ReverbZone::Shape::Sphere) {
            outside = glm::length(position - center) - std::max(zone.radius, 0.0f);
        } else {
            const glm::vec3 d = glm::max(
                glm::abs(position - center) - glm::max(zone.halfExtents, glm::vec3(0.0f)), glm::vec3(0.0f));
            outside = glm::length(d);
        }
        if (outside <= 0.0f) return 1.0f;
        if (zone.blendDistance <= 0.0f) return 0.0f;
        return std::clamp(1.0f - outside / zone.blendDistance, 0.0f, 1.0f);
    }

    ReverbSettings lerpReverb(const ReverbSettings& a, const ReverbSettings& b, float t) {
        auto mix = [t](float x, float y) { return x + (y - x) * t; };
        ReverbSettings r;
        r.roomSize = mix(a.roomSize, b.roomSize);
        r.damping = mix(a.damping, b.damping);
        r.wet = mix(a.wet, b.wet);
        r.dry = mix(a.dry, b.dry);
        r.width = mix(a.width, b.width);
        return r;
    }

    namespace reverbs {
        ReverbSettings none() {
            return {0.5f, 0.5f, 0.0f, 1.0f, 1.0f};
        }
        ReverbSettings room() {
            return {0.45f, 0.6f, 0.25f, 1.0f, 1.0f};
        }
        ReverbSettings hall() {
            return {0.8f, 0.4f, 0.35f, 0.9f, 1.0f};
        }
        ReverbSettings cave() {
            return {0.93f, 0.7f, 0.45f, 0.85f, 1.0f};
        }
        ReverbSettings outdoor() {
            return {0.2f, 0.8f, 0.08f, 1.0f, 1.0f};
        }
    } // namespace reverbs

    void SpatialAudio::updateReverb(Registry& registry, Mixer& mixer, const glm::vec3& listener, float dt) {
        if (reverbBus == kNoBus) return;
        // Weighted blend of the zones around the listener, filled up with outsideReverb
        ReverbSettings sum{0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
        float total = 0.0f;
        registry.each<Transform, ReverbZone>([&](Entity e, Transform& t, ReverbZone& zone) {
            const float w = reverbZoneWeight(zone, worldPosition(registry, e, t), listener);
            if (w <= 0.0f) return;
            sum.roomSize += zone.reverb.roomSize * w;
            sum.damping += zone.reverb.damping * w;
            sum.wet += zone.reverb.wet * w;
            sum.dry += zone.reverb.dry * w;
            sum.width += zone.reverb.width * w;
            total += w;
        });
        ReverbSettings target = outsideReverb;
        if (total > 0.0f) {
            const float scale = 1.0f / total;
            const ReverbSettings zones{sum.roomSize * scale, sum.damping * scale, sum.wet * scale,
                                       sum.dry * scale, sum.width * scale};
            target = lerpReverb(outsideReverb, zones, std::min(total, 1.0f));
        }
        if (!m_reverbStarted) {
            m_reverb = target;
        } else {
            const float k =
                reverbSmoothing > 0.0f ? 1.0f - std::exp(-std::max(dt, 0.0f) / reverbSmoothing) : 1.0f;
            m_reverb = lerpReverb(m_reverb, target, k);
        }
        const auto differs = [](const ReverbSettings& a, const ReverbSettings& b) {
            return std::abs(a.roomSize - b.roomSize) > 1e-3f || std::abs(a.damping - b.damping) > 1e-3f ||
                   std::abs(a.wet - b.wet) > 1e-3f || std::abs(a.dry - b.dry) > 1e-3f ||
                   std::abs(a.width - b.width) > 1e-3f;
        };
        if (!m_reverbStarted || differs(m_reverb, m_reverbSent)) {
            BusEffect effect;
            effect.type = BusEffectType::Reverb;
            effect.reverb = m_reverb;
            if (mixer.setBusEffect(reverbBus, effect)) {
                m_reverbSent = m_reverb;
                m_reverbStarted = true;
            }
        }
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
        const float step = std::max(dt, 0.0f);
        if (listenerKey != ~0ull) {
            if (m_listenerTracked && step > 0.0f)
                m_listenerVelocity = (listener.position - m_listenerLast) / step;
            m_listenerLast = listener.position;
            m_listenerTracked = true;
        }
        updateReverb(registry, mixer, listener.position, dt);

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
                if (s.tracked && step > 0.0f) s.velocity = (position - s.lastPosition) / step;
                s.lastPosition = position;
                s.tracked = true;
                if (occlusion) s.occlusion = occlusion(listener.position, position);
                c.params = spatialize(listener, position, s.attenuation, s.occlusion, settings);
                c.params.pitch = dopplerPitch(listener.position, m_listenerVelocity, position, s.velocity,
                                              settings.speedOfSound, settings.dopplerFactor);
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
                    desc.pitch = c.params.pitch;
                    const std::size_t frames = mixer.sample(s.sample)->frameCount();
                    const std::size_t start = std::size_t(s.time * rate);
                    desc.startFrame = s.loop ? start % frames : start;
                    s.voice = mixer.playSampleVoice(s.sample, desc);
                    s.sent = c.params;
                } else if (std::abs(c.params.gain - s.sent.gain) > 1e-4f ||
                           std::abs(c.params.pan - s.sent.pan) > 1e-4f ||
                           std::abs(c.params.lowpassHz - s.sent.lowpassHz) > 1.0f ||
                           std::abs(c.params.pitch - s.sent.pitch) > 1e-4f) {
                    if (mixer.setVoiceParams(s.voice, c.params.gain, c.params.pan, c.params.lowpassHz,
                                             c.params.pitch))
                        s.sent = c.params;
                }
            } else if (s.voice) {
                mixer.stopNote(s.voice);
                s.voice = {};
            }
            if (s.voice) ++real;
            s.time +=
                double(step) * double(c.params.pitch); // The voice reads the sample faster when pitched up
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
