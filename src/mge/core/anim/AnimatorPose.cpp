#include <mge/core/anim/AnimatorPose.h>

#include <mge/core/ScratchVector.h>

#include <algorithm>

#include <glm/gtc/quaternion.hpp>

namespace mge {

    namespace {
        // A temporary Pose whose memory is reused (#497)
        class ScratchPose {
        public:
            ScratchPose() { m_pose.local.swap(*m_memory); }
            ~ScratchPose() { m_pose.local.swap(*m_memory); }
            ScratchPose(const ScratchPose&) = delete;
            ScratchPose& operator=(const ScratchPose&) = delete;
            Pose& operator*() { return m_pose; }
            Pose* operator->() { return &m_pose; }

        private:
            ScratchVector<Transform> m_memory;
            Pose m_pose;
        };

        void blendTransform(Transform& base, const Transform& over, float weight) {
            if (weight <= 0.0f) return;
            if (weight >= 1.0f) {
                base = over;
                return;
            }
            base.position = glm::mix(base.position, over.position, weight);
            base.scale = glm::mix(base.scale, over.scale, weight);
            const glm::quat target =
                glm::dot(base.rotation, over.rotation) < 0.0f ? -over.rotation : over.rotation;
            base.rotation = glm::normalize(glm::slerp(base.rotation, target, weight));
        }

        const AnimationClip* clipAt(const std::vector<AnimationClip>& clips, int index) {
            if (index < 0 || static_cast<std::size_t>(index) >= clips.size()) return nullptr;
            return &clips[static_cast<std::size_t>(index)];
        }
    } // namespace

    void sampleAnimatorState(const Animator& animator, const AnimatorState& state, float time,
                             const Skeleton&, const std::vector<AnimationClip>& clips, Pose& pose) {
        BlendSpaceSample samples[3];
        int count = 0;
        if (!state.blendSpace2D.empty()) {
            count = blendSpaceSamples(state.blendSpace2D, animator.getFloat(state.blendSpace2D.parameterX),
                                      animator.getFloat(state.blendSpace2D.parameterY), samples);
        } else if (!state.blendSpace.empty()) {
            count =
                blendSpaceSamples(state.blendSpace, animator.getFloat(state.blendSpace.parameter), samples);
        } else {
            if (const AnimationClip* clip = clipAt(clips, state.clip))
                samplePose(*clip, time, state.loop, pose);
            return;
        }
        // Phase matching: every clip at the same normalised time of the state's cycle
        const float phase = animatorNormalizedTime(state, time);
        ScratchPose base, other;
        if (count > 1) base->local = pose.local;
        float accumulated = 0.0f;
        for (int i = 0; i < count; ++i) {
            const AnimationClip* clip = clipAt(clips, samples[i].clip);
            if (!clip) continue;
            if (accumulated <= 0.0f) {
                samplePose(*clip, phase * clip->duration, false, pose);
                accumulated = samples[i].weight;
                continue;
            }
            // Running weighted average: blend the next clip in by its share of the weight so far
            other->local = base->local;
            samplePose(*clip, phase * clip->duration, false, *other);
            accumulated += samples[i].weight;
            blendPoses(pose, *other, samples[i].weight / accumulated, pose);
        }
    }

    void evaluateAnimatorLayer(const Animator& animator, int layer, const Skeleton& skeleton,
                               const std::vector<AnimationClip>& clips, Pose& pose) {
        skeleton.restPose(pose);
        if (!animator.valid() || layer < 0 || layer >= animator.layerCount()) return;
        const AnimatorLayerState& state = animator.layer(layer);
        const AnimatorLayer& desc = animator.controller().layers[static_cast<std::size_t>(layer)];
        if (state.state < 0 || static_cast<std::size_t>(state.state) >= desc.states.size()) return;
        sampleAnimatorState(animator, desc.states[static_cast<std::size_t>(state.state)], state.time,
                            skeleton, clips, pose);
        if (state.inTransition() && static_cast<std::size_t>(state.previousState) < desc.states.size()) {
            ScratchPose from;
            skeleton.restPose(*from);
            sampleAnimatorState(animator, desc.states[static_cast<std::size_t>(state.previousState)],
                                state.previousTime, skeleton, clips, *from);
            blendPoses(*from, pose, state.weight(), pose);
        }
    }

    std::vector<float> maskFromJoint(const Skeleton& skeleton, int joint) {
        std::vector<float> mask(static_cast<std::size_t>(skeleton.jointCount()), 0.0f);
        if (joint < 0 || joint >= skeleton.jointCount()) return mask;
        // order() lists parents before children, so one pass marks every descendant
        mask[static_cast<std::size_t>(joint)] = 1.0f;
        for (const int j : skeleton.order()) {
            const int parent = skeleton.joint(j).parent;
            if (parent >= 0 && mask[static_cast<std::size_t>(parent)] > 0.0f)
                mask[static_cast<std::size_t>(j)] = 1.0f;
        }
        return mask;
    }

    void evaluateAnimator(const Animator& animator, const Skeleton& skeleton,
                          const std::vector<AnimationClip>& clips, Pose& pose) {
        evaluateAnimatorLayer(animator, 0, skeleton, clips, pose);
        if (!animator.valid()) return;
        ScratchPose layerPose;
        for (int layer = 1; layer < animator.layerCount(); ++layer) {
            const AnimatorLayer& desc = animator.controller().layers[static_cast<std::size_t>(layer)];
            if (desc.weight <= 0.0f) continue;
            evaluateAnimatorLayer(animator, layer, skeleton, clips, *layerPose);
            const std::size_t count = std::min(pose.local.size(), layerPose->local.size());
            for (std::size_t j = 0; j < count; ++j) {
                const float jointWeight = desc.jointWeights.empty()
                                              ? 1.0f
                                              : (j < desc.jointWeights.size() ? desc.jointWeights[j] : 0.0f);
                blendTransform(pose.local[j], layerPose->local[j], desc.weight * jointWeight);
            }
        }
    }

} // namespace mge
