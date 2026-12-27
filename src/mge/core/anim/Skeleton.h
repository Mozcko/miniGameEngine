#pragma once

#include <mge/core/ecs/Transform.h>

#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/type_precision.hpp>

// Skeletons, poses and skin matrices for skeletal animation (#201). Headless and deterministic: the GPU
// skinning shader only consumes the matrices computed here.
namespace mge {

    struct Joint {
        std::string name;
        int parent = -1;             // Index in the skeleton, -1 = root
        Transform rest;              // Local bind/rest transform (relative to the parent)
        glm::mat4 inverseBind{1.0f}; // Model space → joint space at bind time
    };

    // Local transform of every joint (same order as the skeleton)
    struct Pose {
        std::vector<Transform> local;
    };

    class Skeleton {
    public:
        Skeleton() = default;
        // Joints may come in any order (as in glTF skins). Out-of-range parents become roots; a cycle is
        // broken by turning one of its joints into a root (logged).
        explicit Skeleton(std::vector<Joint> joints);

        int jointCount() const { return static_cast<int>(m_joints.size()); }
        const std::vector<Joint>& joints() const { return m_joints; }
        const Joint& joint(int index) const { return m_joints[static_cast<std::size_t>(index)]; }
        int find(std::string_view name) const; // -1 if unknown
        // Joint indices with every parent before its children
        const std::vector<int>& order() const { return m_order; }
        Pose restPose() const;
        void restPose(Pose& out) const; // Reuses the memory of `out`

        // Applied above the root joints (e.g. the armature node's transform in a glTF scene)
        glm::mat4 rootTransform{1.0f};

    private:
        std::vector<Joint> m_joints;
        std::vector<int> m_order;
    };

    // From the axes of a joint to those of the model, in the rest pose. -1: of what is above the roots
    glm::quat restRotation(const Skeleton& skeleton, int joint);

    // Model-space matrix of each joint for a pose (pose.local.size() must equal jointCount())
    void computeGlobalMatrices(const Skeleton& skeleton, const Pose& pose, std::vector<glm::mat4>& out);
    // Skinning matrices: global * inverseBind. A vertex skinned by joint j moves by out[j]
    void computeSkinMatrices(const Skeleton& skeleton, const Pose& pose, std::vector<glm::mat4>& out);

    // out = a (weight 0) → b (weight 1): lerp of translation/scale, shortest-path slerp of rotation.
    // Weights 0 and 1 return the inputs exactly. out may alias a or b.
    void blendPoses(const Pose& a, const Pose& b, float weight, Pose& out);

    // Additive animation (#544): only what a pose changes from a reference, to put it over another one. A nod
    // is the same when sitting and when walking.
    // out = what goes from the reference to the pose, joint by joint. out may alias pose
    void subtractPose(const Pose& pose, const Pose& reference, Pose& out);
    // base = base and that difference, as much as the weight says; 0 leaves it exactly as it is.
    // jointWeights: a mask as in AnimatorLayer; empty: all joints
    void addPose(Pose& base, const Pose& difference, float weight,
                 const std::vector<float>& jointWeights = {});

    // CPU reference skinning of one position: sum of weights[i] * skin[joints[i]] * p (weights should add to
    // 1)
    glm::vec3 skinPosition(const std::vector<glm::mat4>& skin, const glm::vec3& position,
                           const glm::u16vec4& joints, const glm::vec4& weights);

} // namespace mge
