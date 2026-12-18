#pragma once

#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Morph.h>
#include <mge/core/anim/Skeleton.h>
#include <mge/gltf/GltfModel.h>

#include <optional>
#include <vector>

// glTF skins and animations → engine skeletons and clips (#201)
namespace mge {

    // Skeleton of skins[skinIndex]: joint i = skin.joints[i] (so the vertices' JOINTS_0 indices match),
    // rest pose = the nodes' TRS, parents = the closest ancestor in the skin. rootTransform = world matrix of
    // the node above the root joints (the armature). nullopt (logged) for a bad index or an empty skin.
    std::optional<Skeleton> buildSkeleton(const GltfModel& model, int skinIndex);

    // Clip from animations[animationIndex] keeping the channels that animate a joint of skins[skinIndex]
    // (morph-target weights are skipped). Duration = last key.
    AnimationClip buildAnimationClip(const GltfModel& model, int animationIndex, int skinIndex);
    // Every animation of the model for one skin, in file order
    std::vector<AnimationClip> buildAnimationClips(const GltfModel& model, int skinIndex);

    // Morph-target weight channels of animations[animationIndex] (#368), one MorphChannel per animated node
    // (MorphChannel::node = glTF node index). Duration = last key.
    MorphClip buildMorphClip(const GltfModel& model, int animationIndex);
    // Every animation's weights, in file order (same indices as buildAnimationClips)
    std::vector<MorphClip> buildMorphClips(const GltfModel& model);

} // namespace mge
