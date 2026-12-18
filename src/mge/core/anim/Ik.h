#pragma once

#include <mge/core/anim/Skeleton.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

// Analytic two-bone inverse kinematics (#348): arms reaching for handles, legs planted on steps. Headless
// math; the first block of procedural IK (#372).
namespace mge {

    // Model-space delta rotations for a root → mid → end chain. Applying them moves the chain like this:
    //   mid' = root + rootRotation * (mid - root)
    //   end' = mid' + midRotation * (rootRotation * (end - mid))
    // so rootRotation turns the whole chain about the root and midRotation then bends the lower bone at mid'.
    struct TwoBoneIkResult {
        glm::quat rootRotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::quat midRotation{1.0f, 0.0f, 0.0f, 0.0f};
        bool reached =
            false; // false: the target is out of reach and the chain points at it (straight or folded)
    };

    // Law of cosines solver in model space. The bend plane contains the root → target line and the pole hint
    // (the elbow/knee bends towards it); a pole on that line keeps the current bend plane. Bone lengths are
    // preserved. A target farther than both bones stretches the chain straight towards it; one closer than
    // |upper - lower| folds it as far as it goes; both set reached = false.
    TwoBoneIkResult solveTwoBoneIk(glm::vec3 root, glm::vec3 mid, glm::vec3 end, glm::vec3 target,
                                   glm::vec3 poleHint);

    // Solves the chain rootJoint → midJoint → endJoint of pose (positions in the space of
    // computeGlobalMatrices, i.e. including skeleton.rootTransform) and writes the result into the local
    // rotations of rootJoint and midJoint, blended by weight (0 = pose untouched, 1 = fully solved). midJoint
    // must be a descendant of rootJoint and endJoint of midJoint. Returns false (pose untouched) for invalid
    // joints.
    bool applyTwoBoneIk(const Skeleton& skeleton, Pose& pose, int rootJoint, int midJoint, int endJoint,
                        glm::vec3 target, glm::vec3 pole, float weight);

    // Same, with midJoint = the first child of rootJoint and endJoint = the first child of midJoint (lowest
    // joint index), as in a plain upper arm → forearm → hand chain.
    bool applyTwoBoneIk(const Skeleton& skeleton, Pose& pose, int rootJoint, glm::vec3 target, glm::vec3 pole,
                        float weight);

} // namespace mge
