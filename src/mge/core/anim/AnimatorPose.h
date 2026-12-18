#pragma once

#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Animator.h>
#include <mge/core/anim/Skeleton.h>

#include <vector>

// Turns an Animator's states into skeletal poses (#349): clips or blend spaces per state, crossfades blended.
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

} // namespace mge
