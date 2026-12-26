#pragma once

#include <mge/core/ScratchVector.h>
#include <mge/core/anim/Skeleton.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

// Internal: what the parts that mix poses share
namespace mge::anim_detail {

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

    inline void blendTransform(Transform& base, const Transform& over, float weight) {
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

} // namespace mge::anim_detail
