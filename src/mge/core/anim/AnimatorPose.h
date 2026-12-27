#pragma once

#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Animator.h>
#include <mge/core/anim/Skeleton.h>

#include <vector>

// Turns an Animator's states into skeletal poses (#349): clips or blend spaces per state, crossfades blended,
// layers combined through joint masks (#350).
// Headless; updateSkinnedModels (mge_graphics) uses it for glTF models.
namespace mge {

    // Pose of one state at `time` (seconds in the state) on top of `pose`: its blend space (neighbour clips
    // phase-matched, weights from the animator's parameter) or its single clip. Unknown clip indices are
    // skipped; joints no clip animates keep their values in `pose`.
    void sampleAnimatorState(const Animator& animator, const AnimatorState& state, float time,
                             const Skeleton& skeleton, const std::vector<AnimationClip>& clips, Pose& pose);

    // Pose of one layer: its current state, blended with the fading-out state during a crossfade. Starts from
    // the skeleton's rest pose.
    void evaluateAnimatorLayer(const Animator& animator, int layer, const Skeleton& skeleton,
                               const std::vector<AnimationClip>& clips, Pose& pose);

    // Layer mask (#350): 1 for `joint` and every descendant, 0 elsewhere (e.g. the spine for an upper-body
    // layer). An invalid joint gives all zeros.
    std::vector<float> maskFromJoint(const Skeleton& skeleton, int joint);

    // Full pose of the animator: layer 0, then every further layer blended over it with layer.weight times
    // its joint mask (AnimatorLayer::jointWeights), or added to it (AnimatorLayer::blend, #544). Joints a
    // layer doesn't cover keep the layers below bit for bit.
    void evaluateAnimator(const Animator& animator, const Skeleton& skeleton,
                          const std::vector<AnimationClip>& clips, Pose& pose);

} // namespace mge
