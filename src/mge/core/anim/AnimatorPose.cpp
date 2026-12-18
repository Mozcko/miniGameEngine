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
        const Pose base = count > 1 ? pose : Pose{};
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
            Pose other = base;
            samplePose(*clip, phase * clip->duration, false, other);
            accumulated += samples[i].weight;
            blendPoses(pose, other, samples[i].weight / accumulated, pose);
        }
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
