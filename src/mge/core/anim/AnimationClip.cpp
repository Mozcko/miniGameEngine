#include <mge/core/anim/AnimationClip.h>

#include <algorithm>
#include <cmath>

#include <glm/gtc/quaternion.hpp>

namespace mge {

    namespace {
        glm::quat toQuat(const glm::vec4& v) {
            return glm::quat(v.w, v.x, v.y, v.z);
        }
        glm::vec4 fromQuat(const glm::quat& q) {
            return {q.x, q.y, q.z, q.w};
        }

        // Value of key k (the middle of the three CubicSpline values)
        const glm::vec4& keyValue(const AnimationChannel& c, std::size_t k) {
            return c.interpolation == AnimationInterpolation::CubicSpline ? c.values[k * 3 + 1] : c.values[k];
        }

        glm::vec4 normalizedIfRotation(const AnimationChannel& c, const glm::vec4& v) {
            if (c.path != AnimationPath::Rotation) return v;
            const float len = glm::length(v);
            return len > 0.0f ? v / len : glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        }
    } // namespace

    void AnimationClip::computeDuration() {
        duration = 0.0f;
        for (const AnimationChannel& c : channels)
            if (!c.times.empty()) duration = std::max(duration, c.times.back());
    }

    float clipTime(const AnimationClip& clip, float time, bool loop) {
        if (clip.duration <= 0.0f) return 0.0f;
        if (!loop) return std::clamp(time, 0.0f, clip.duration);
        float t = std::fmod(time, clip.duration);
        if (t < 0.0f) t += clip.duration;
        return t;
    }

    glm::vec4 sampleChannel(const AnimationChannel& c, float t) {
        const std::size_t keys = c.times.size();
        const std::size_t perKey = c.interpolation == AnimationInterpolation::CubicSpline ? 3 : 1;
        if (keys == 0 || c.values.size() < keys * perKey) return glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        if (t <= c.times.front()) return keyValue(c, 0);
        if (t >= c.times.back()) return keyValue(c, keys - 1);

        // Segment [k0, k1] with times[k0] <= t < times[k1]
        const std::size_t k1 =
            std::size_t(std::upper_bound(c.times.begin(), c.times.end(), t) - c.times.begin());
        const std::size_t k0 = k1 - 1;
        const float t0 = c.times[k0];
        const float dt = c.times[k1] - t0;
        const float s = dt > 0.0f ? (t - t0) / dt : 0.0f;
        if (s <= 0.0f || c.interpolation == AnimationInterpolation::Step) return keyValue(c, k0);

        if (c.interpolation == AnimationInterpolation::CubicSpline) {
            const glm::vec4& v0 = c.values[k0 * 3 + 1];
            const glm::vec4& out0 = c.values[k0 * 3 + 2];
            const glm::vec4& in1 = c.values[k1 * 3 + 0];
            const glm::vec4& v1 = c.values[k1 * 3 + 1];
            const float s2 = s * s;
            const float s3 = s2 * s;
            const glm::vec4 v = (2.0f * s3 - 3.0f * s2 + 1.0f) * v0 + (s3 - 2.0f * s2 + s) * dt * out0 +
                                (-2.0f * s3 + 3.0f * s2) * v1 + (s3 - s2) * dt * in1;
            return normalizedIfRotation(c, v);
        }
        const glm::vec4& a = c.values[k0];
        const glm::vec4& b = c.values[k1];
        if (c.path != AnimationPath::Rotation) return glm::mix(a, b, s);
        const glm::quat qa = glm::normalize(toQuat(a));
        glm::quat qb = glm::normalize(toQuat(b));
        if (glm::dot(qa, qb) < 0.0f) qb = -qb;
        return fromQuat(glm::normalize(glm::slerp(qa, qb, s)));
    }

    void samplePose(const AnimationClip& clip, float time, bool loop, Pose& pose) {
        const float t = clipTime(clip, time, loop);
        for (const AnimationChannel& c : clip.channels) {
            if (c.joint < 0 || std::size_t(c.joint) >= pose.local.size()) continue;
            Transform& joint = pose.local[std::size_t(c.joint)];
            const glm::vec4 v = sampleChannel(c, t);
            switch (c.path) {
            case AnimationPath::Translation: joint.position = glm::vec3(v); break;
            case AnimationPath::Rotation: joint.rotation = toQuat(v); break;
            case AnimationPath::Scale: joint.scale = glm::vec3(v); break;
            }
        }
    }

    glm::vec3 rootMotionDelta(const AnimationClip& clip, int joint, float from, float to, bool loop) {
        const AnimationChannel* channel = nullptr;
        for (const AnimationChannel& c : clip.channels)
            if (c.joint == joint && c.path == AnimationPath::Translation) channel = &c;
        if (!channel || clip.duration <= 0.0f) return glm::vec3(0.0f);
        const auto at = [&](float t) { return glm::vec3(sampleChannel(*channel, t)); };
        if (!loop) return at(clipTime(clip, to, false)) - at(clipTime(clip, from, false));
        const float d = clip.duration;
        const float wraps = std::floor(to / d) - std::floor(from / d);
        return at(clipTime(clip, to, true)) - at(clipTime(clip, from, true)) + wraps * (at(d) - at(0.0f));
    }

    Pose samplePose(const Skeleton& skeleton, const AnimationClip& clip, float time, bool loop) {
        Pose pose = skeleton.restPose();
        samplePose(clip, time, loop, pose);
        return pose;
    }

} // namespace mge
