#include <mge/core/anim/RootMotion.h>

#include <cmath>

#include <glm/gtc/quaternion.hpp>

namespace mge {

    namespace {
        const AnimationClip* clipOf(const RootMotion& rootMotion, const AnimatorState& state) {
            if (!rootMotion.clips || state.clip < 0 ||
                static_cast<std::size_t>(state.clip) >= rootMotion.clips->size())
                return nullptr;
            return &(*rootMotion.clips)[static_cast<std::size_t>(state.clip)];
        }

        // Root rotation at clip time t (identity when the joint has no rotation channel)
        glm::quat rootRotation(const AnimationClip& clip, int joint, float time, bool loop) {
            for (const AnimationChannel& channel : clip.channels) {
                if (channel.joint != joint || channel.path != AnimationPath::Rotation) continue;
                const glm::vec4 v = sampleChannel(channel, clipTime(clip, time, loop));
                return glm::normalize(glm::quat(v.w, v.x, v.y, v.z));
            }
            return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        }

        // Yaw (about +Y) turned between two clip times
        float yawDelta(const AnimationClip& clip, int joint, float from, float to, bool loop) {
            const glm::quat turn =
                rootRotation(clip, joint, to, loop) * glm::inverse(rootRotation(clip, joint, from, loop));
            const glm::vec3 forward = turn * glm::vec3(0.0f, 0.0f, 1.0f);
            return std::atan2(forward.x, forward.z);
        }

        void stateMotion(const RootMotion& rootMotion, const AnimatorState& state, float from, float to,
                         glm::vec3& delta, float& yaw) {
            delta = glm::vec3(0.0f);
            yaw = 0.0f;
            const AnimationClip* clip = clipOf(rootMotion, state);
            if (!clip || to <= from) return;
            // Clip time runs at the state's speed already (Animator::update scales time by speed)
            delta = rootMotionDelta(*clip, rootMotion.joint, from, to, state.loop);
            if (rootMotion.mode == RootMotionMode::TranslationAndRotation)
                yaw = yawDelta(*clip, rootMotion.joint, from, to, state.loop);
        }
    } // namespace

    void accumulateRootMotion(RootMotion& rootMotion, const Animator& animator) {
        rootMotion.delta = glm::vec3(0.0f);
        rootMotion.deltaYaw = 0.0f;
        if (!animator.valid() || animator.layerCount() == 0) return;
        const AnimatorLayerState& layer = animator.layer(0);
        const AnimatorLayer& desc = animator.controller().layers[0];
        if (layer.state < 0 || static_cast<std::size_t>(layer.state) >= desc.states.size()) return;

        if (rootMotion.mode != RootMotionMode::Off) {
            const bool sameState = layer.state == rootMotion.lastState;
            const float from = sameState ? rootMotion.lastTime : 0.0f;
            glm::vec3 delta;
            float yaw;
            stateMotion(rootMotion, desc.states[static_cast<std::size_t>(layer.state)], from, layer.time,
                        delta, yaw);
            float weight = layer.weight();
            if (layer.inTransition() && static_cast<std::size_t>(layer.previousState) < desc.states.size()) {
                // The fading-out state keeps moving the character by its share of the blend
                const AnimatorState& previous = desc.states[static_cast<std::size_t>(layer.previousState)];
                const float dt = layer.time - from;
                glm::vec3 previousDelta;
                float previousYaw;
                stateMotion(rootMotion, previous, layer.previousTime - dt, layer.previousTime, previousDelta,
                            previousYaw);
                delta = delta * weight + previousDelta * (1.0f - weight);
                yaw = yaw * weight + previousYaw * (1.0f - weight);
            }
            rootMotion.delta = delta * rootMotion.scale;
            rootMotion.deltaYaw = yaw;
        }
        rootMotion.lastState = layer.state;
        rootMotion.lastTime = layer.time;
    }

} // namespace mge
