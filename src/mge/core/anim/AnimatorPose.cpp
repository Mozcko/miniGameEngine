#include <mge/core/anim/AnimatorPose.h>

namespace mge {

    namespace {
        const AnimationClip* clipAt(const std::vector<AnimationClip>& clips, int index) {
            if (index < 0 || static_cast<std::size_t>(index) >= clips.size()) return nullptr;
            return &clips[static_cast<std::size_t>(index)];
        }
    } // namespace

    void sampleAnimatorState(const Animator& animator, const AnimatorState& state, float time,
                             const Skeleton&, const std::vector<AnimationClip>& clips, Pose& pose) {
        if (state.blendSpace.empty()) {
            if (const AnimationClip* clip = clipAt(clips, state.clip))
                samplePose(*clip, time, state.loop, pose);
            return;
        }
        BlendSpaceSample samples[2];
        const int count =
            blendSpaceSamples(state.blendSpace, animator.getFloat(state.blendSpace.parameter), samples);
        // Phase matching: every clip at the same normalised time of the state's cycle
        const float phase = animatorNormalizedTime(state, time);
        const Pose base = count > 1 ? pose : Pose{};
        if (const AnimationClip* first = clipAt(clips, samples[0].clip))
            samplePose(*first, phase * first->duration, false, pose);
        if (count < 2) return;
        const AnimationClip* second = clipAt(clips, samples[1].clip);
        if (!second) return;
        Pose other = base;
        samplePose(*second, phase * second->duration, false, other);
        blendPoses(pose, other, samples[1].weight, pose);
    }

    void evaluateAnimatorLayer(const Animator& animator, int layer, const Skeleton& skeleton,
                               const std::vector<AnimationClip>& clips, Pose& pose) {
        pose = skeleton.restPose();
        if (!animator.valid() || layer < 0 || layer >= animator.layerCount()) return;
        const AnimatorLayerState& state = animator.layer(layer);
        const AnimatorLayer& desc = animator.controller().layers[static_cast<std::size_t>(layer)];
        if (state.state < 0 || static_cast<std::size_t>(state.state) >= desc.states.size()) return;
        sampleAnimatorState(animator, desc.states[static_cast<std::size_t>(state.state)], state.time,
                            skeleton, clips, pose);
        if (state.inTransition() && static_cast<std::size_t>(state.previousState) < desc.states.size()) {
            Pose from = skeleton.restPose();
            sampleAnimatorState(animator, desc.states[static_cast<std::size_t>(state.previousState)],
                                state.previousTime, skeleton, clips, from);
            blendPoses(from, pose, state.weight(), pose);
        }
    }

} // namespace mge
