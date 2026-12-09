#pragma once

#include <mge/core/anim/Skeleton.h>

#include <string>
#include <vector>

#include <glm/glm.hpp>

// Keyframed joint animation (#201), the same model as glTF 2.0 animation channels.
namespace mge {

    enum class AnimationPath {
        Translation,
        Rotation, // values are quaternions stored (x, y, z, w) as in glTF
        Scale
    };

    enum class AnimationInterpolation {
        Step,
        Linear,     // Rotations use shortest-path slerp
        CubicSpline // Hermite: three values per key (in-tangent, value, out-tangent), as in glTF
    };

    struct AnimationChannel {
        int joint = -1;
        AnimationPath path = AnimationPath::Translation;
        AnimationInterpolation interpolation = AnimationInterpolation::Linear;
        std::vector<float> times;      // Seconds, increasing
        std::vector<glm::vec4> values; // One per key (three for CubicSpline); xyz for translation/scale
    };

    struct AnimationClip {
        std::string name;
        float duration = 0.0f; // Last key time over all channels (computeDuration)
        std::vector<AnimationChannel> channels;

        void computeDuration();
    };

    // Clip time for an absolute time: wrapped into [0, duration) when looping, clamped otherwise
    float clipTime(const AnimationClip& clip, float time, bool loop);

    // Value of one channel at clip time t (before the first key: first value; after the last: last value).
    // Exactly the stored value at key times; interpolated rotations are normalised.
    glm::vec4 sampleChannel(const AnimationChannel& channel, float t);

    // Writes the animated channels of the clip into pose (other joints keep their values).
    // Channels whose joint is outside the pose are ignored.
    void samplePose(const AnimationClip& clip, float time, bool loop, Pose& pose);
    // Root motion (#202): how far the joint's translation channel moved between two times (the clip's own
    // time, like samplePose). Looping clips add one full cycle (last key - first key) per wrap, so a walk
    // keeps going forward. Zero when the joint has no translation channel.
    glm::vec3 rootMotionDelta(const AnimationClip& clip, int joint, float from, float to, bool loop);

    // Rest pose of the skeleton with the clip applied
    Pose samplePose(const Skeleton& skeleton, const AnimationClip& clip, float time, bool loop);

} // namespace mge
