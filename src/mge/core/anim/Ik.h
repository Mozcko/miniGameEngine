#pragma once

#include <mge/core/anim/Skeleton.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <functional>
#include <vector>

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

    // --- Look-at (#372) ---

    struct LookAtSettings {
        glm::vec3 forward{0.0f, 0.0f, 1.0f}; // The joint's facing axis in its own local space
        float maxAngle = 1.2f;               // Radians the joint may turn away from its animated facing
        float weight = 1.0f;                 // 0 = animated pose untouched
    };

    // Turns `joint` so its forward axis points at target (model space), at most settings.maxAngle away from
    // the animated direction, blended by weight. Children follow. Returns false (pose untouched) for an
    // invalid joint.
    bool applyLookAt(const Skeleton& skeleton, Pose& pose, int joint, glm::vec3 target,
                     const LookAtSettings& settings = {});

    // --- FABRIK (#372) ---

    struct FabrikSettings {
        int maxIterations = 16;
        float tolerance = 1e-4f; // Stop when the end is this close to the target (model units)
        float maxBendAngle =
            3.1416f; // Joint limit: largest angle between consecutive bones (radians, pi = free)
    };

    // FABRIK (Aristidis & Lasenby 2011) on joint positions: positions[0] stays fixed, bone lengths are kept,
    // the last position moves towards target. Unreachable targets stretch the chain straight towards them.
    // Returns true when the end lands within tolerance.
    bool solveFabrik(std::vector<glm::vec3>& positions, glm::vec3 target,
                     const FabrikSettings& settings = {});

    // Solves the chain (joint indices root → tip, each a descendant of the previous) and writes local
    // rotations of every joint but the tip, blended by weight. Returns false (pose untouched) for an invalid
    // chain.
    bool applyFabrik(const Skeleton& skeleton, Pose& pose, const std::vector<int>& chain, glm::vec3 target,
                     float weight = 1.0f, const FabrikSettings& settings = {});

    // --- Foot placement (#372) ---

    // Casts a ray from `from` to `to` (world space); on a hit fills point and normal and returns true. Wrap
    // raycastVoxels, a MeshCollider or Jolt here.
    using GroundProbe =
        std::function<bool(const glm::vec3& from, const glm::vec3& to, glm::vec3& point, glm::vec3& normal)>;

    struct FootIkLeg {
        int hip = -1, knee = -1, ankle = -1;
    };

    struct FootPlacementSettings {
        float footHeight = 0.0f;          // Ankle height above the sole in the animated pose (model units)
        float probeAbove = 0.5f;          // Ray starts this far above the animated sole
        float probeBelow = 0.75f;         // ... and ends this far below it
        float maxPelvisDrop = 0.5f;       // Largest pelvis lowering so the lower foot can reach down
        bool alignToNormal = true;        // Tilt the ankle to the ground's slope
        float weight = 1.0f;              // 0 = pose untouched
        glm::vec3 pole{0.0f, 0.0f, 1.0f}; // Model-space direction knees bend towards (in front of the body)
    };

    struct FootPlacementResult {
        float pelvisOffset = 0.0f; // Applied to the pelvis along model up (<= 0)
        int grounded = 0;          // Feet whose probe hit
    };

    // Plants each leg's foot on the ground under it: probes below every animated foot, lowers the pelvis for
    // the lowest one, solves each leg with two-bone IK and optionally aligns the ankle to the surface normal.
    // The skeleton's up is model +Y. modelToWorld maps model space (computeGlobalMatrices) to the probe's
    // space.
    FootPlacementResult applyFootPlacement(const Skeleton& skeleton, Pose& pose, int pelvis,
                                           const std::vector<FootIkLeg>& legs, const GroundProbe& probe,
                                           const glm::mat4& modelToWorld,
                                           const FootPlacementSettings& settings = {});

    // --- IK system (#372) ---

    struct TwoBoneIkConstraint {
        int root = -1, mid = -1, end = -1;
        glm::vec3 target{0.0f}, pole{0.0f, 0.0f, 1.0f}; // World space
        float weight = 1.0f;
    };
    struct LookAtConstraint {
        int joint = -1;
        glm::vec3 target{0.0f}; // World space
        LookAtSettings settings;
    };
    struct FabrikConstraint {
        std::vector<int> chain;
        glm::vec3 target{0.0f}; // World space
        float weight = 1.0f;
        FabrikSettings settings;
    };
    struct FootPlacementConstraint {
        int pelvis = -1;
        std::vector<FootIkLeg> legs;
        GroundProbe probe;
        FootPlacementSettings settings;
    };

    // ECS component: IK applied after animation sampling and before skinning (updateSkinnedModels does it for
    // glTF models, in this order: foot placement, two-bone, FABRIK, look-at). Targets are in world space.
    struct IkConstraints {
        bool enabled = true;
        std::vector<FootPlacementConstraint> feet;
        std::vector<TwoBoneIkConstraint> twoBone;
        std::vector<FabrikConstraint> fabrik;
        std::vector<LookAtConstraint> lookAt;
    };

    // Applies every constraint to the pose; modelToWorld maps the skeleton's model space to world space
    void applyIkConstraints(const Skeleton& skeleton, Pose& pose, const IkConstraints& constraints,
                            const glm::mat4& modelToWorld);

} // namespace mge
