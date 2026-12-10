#pragma once

#include <mge/core/anim/Skeleton.h>
#include <mge/jolt/JoltWorld.h>

#include <glm/glm.hpp>

#include <vector>

// Ragdolls from a skeleton (#222). Every joint with children gets a capsule from the joint to its children's
// centre; consecutive capsules are linked by cone joints (swing + twist limits) at the joint. Leaves follow
// their parent rigidly. Parts of one ragdoll don't collide with each other.
//
//     Ragdoll ragdoll = createRagdoll(physics, skeleton, currentPose, modelMatrix);
//     ... physics.step(dt) ...
//     Pose pose = ragdollPose(physics, ragdoll, skeleton, currentPose); // → computeSkinMatrices
namespace mge {

    struct RagdollSettings {
        float totalMass = 70.0f;   // Shared by the capsules in proportion to their length
        float radiusScale = 0.22f; // Capsule radius = bone length × this, clamped:
        float minRadius = 0.03f, maxRadius = 0.15f;
        float coneAngle = 0.7f;                     // Swing limit (half angle, radians)
        float twistAngle = 0.4f;                    // Twist limit (±, radians)
        float minBoneLength = 0.02f;                // Shorter bones get no capsule
        std::uint32_t collisionGroup = 0x52414744u; // Shared by its parts; use a different one per ragdoll
    };

    struct Ragdoll {
        std::vector<BodyId> bodies;         // Per joint (invalid: follows its parent)
        std::vector<JointId> joints;        // The cone joints
        std::vector<glm::mat4> bodyToJoint; // Per joint with a body: body space → joint space at creation
        glm::mat4 model{1.0f};              // Skeleton space → world at creation
        bool valid() const { return !joints.empty() || !bodies.empty(); }
    };

    // `pose` = the skeleton's current pose (the ragdoll starts there); `model` places the skeleton in the
    // world
    Ragdoll createRagdoll(JoltWorld& physics, const Skeleton& skeleton, const Pose& pose,
                          const glm::mat4& model, const RagdollSettings& settings = {});
    // The simulated pose, in the skeleton's local terms (relative to `model`); leaves keep `pose`'s local
    // transforms
    Pose ragdollPose(const JoltWorld& physics, const Ragdoll& ragdoll, const Skeleton& skeleton,
                     const Pose& pose);
    // Gives every body the velocity (e.g. the character's velocity when it dies)
    void setRagdollVelocity(JoltWorld& physics, const Ragdoll& ragdoll, const glm::vec3& velocity);
    void removeRagdoll(JoltWorld& physics, Ragdoll& ragdoll);

} // namespace mge
