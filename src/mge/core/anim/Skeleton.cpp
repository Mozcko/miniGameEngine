#include <mge/core/anim/Skeleton.h>

#include <mge/core/Log.h>

#include <glm/gtc/quaternion.hpp>

namespace mge {

    Skeleton::Skeleton(std::vector<Joint> joints) : m_joints(std::move(joints)) {
        const int count = jointCount();
        for (Joint& j : m_joints)
            if (j.parent < -1 || j.parent >= count) j.parent = -1;

        // Parents first: depth-first from the roots. Joints never reached sit on a cycle
        std::vector<std::vector<int>> children(m_joints.size());
        for (int i = 0; i < count; ++i)
            if (m_joints[std::size_t(i)].parent >= 0)
                children[std::size_t(m_joints[std::size_t(i)].parent)].push_back(i);
        std::vector<bool> visited(m_joints.size(), false);
        const auto visit = [&](int root) {
            std::vector<int> stack{root};
            while (!stack.empty()) {
                const int j = stack.back();
                stack.pop_back();
                if (visited[std::size_t(j)]) continue;
                visited[std::size_t(j)] = true;
                m_order.push_back(j);
                const std::vector<int>& kids = children[std::size_t(j)];
                for (auto it = kids.rbegin(); it != kids.rend(); ++it) stack.push_back(*it);
            }
        };
        for (int i = 0; i < count; ++i)
            if (m_joints[std::size_t(i)].parent < 0) visit(i);
        for (int i = 0; i < count; ++i) {
            if (visited[std::size_t(i)]) continue;
            MGE_LOG_WARN("Animation", "Skeleton: joint cycle through '", m_joints[std::size_t(i)].name,
                         "', treating it as a root");
            m_joints[std::size_t(i)].parent = -1;
            visit(i);
        }
    }

    int Skeleton::find(std::string_view name) const {
        for (int i = 0; i < jointCount(); ++i)
            if (m_joints[std::size_t(i)].name == name) return i;
        return -1;
    }

    Pose Skeleton::restPose() const {
        Pose pose;
        restPose(pose);
        return pose;
    }

    void Skeleton::restPose(Pose& out) const {
        out.local.resize(m_joints.size());
        for (std::size_t j = 0; j < m_joints.size(); ++j) out.local[j] = m_joints[j].rest;
    }

    void computeGlobalMatrices(const Skeleton& skeleton, const Pose& pose, std::vector<glm::mat4>& out) {
        out.assign(skeleton.joints().size(), glm::mat4(1.0f));
        if (pose.local.size() != skeleton.joints().size()) {
            MGE_LOG_ERROR("Animation", "Pose has ", pose.local.size(), " joints, skeleton has ",
                          skeleton.jointCount());
            return;
        }
        for (int j : skeleton.order()) {
            const int parent = skeleton.joint(j).parent;
            const glm::mat4 local = pose.local[std::size_t(j)].localMatrix();
            out[std::size_t(j)] = (parent >= 0 ? out[std::size_t(parent)] : skeleton.rootTransform) * local;
        }
    }

    void computeSkinMatrices(const Skeleton& skeleton, const Pose& pose, std::vector<glm::mat4>& out) {
        computeGlobalMatrices(skeleton, pose, out);
        for (std::size_t j = 0; j < out.size(); ++j) out[j] = out[j] * skeleton.joints()[j].inverseBind;
    }

    void blendPoses(const Pose& a, const Pose& b, float weight, Pose& out) {
        const std::size_t count = std::min(a.local.size(), b.local.size());
        if (weight <= 0.0f) {
            if (&out != &a) out = a;
            return;
        }
        if (weight >= 1.0f) {
            if (&out != &b) out = b;
            return;
        }
        out.local.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            const Transform& ta = a.local[i];
            const Transform& tb = b.local[i];
            Transform& t = out.local[i];
            t.position = glm::mix(ta.position, tb.position, weight);
            t.scale = glm::mix(ta.scale, tb.scale, weight);
            // Shortest path: q and -q are the same rotation
            const glm::quat rb = glm::dot(ta.rotation, tb.rotation) < 0.0f ? -tb.rotation : tb.rotation;
            t.rotation = glm::normalize(glm::slerp(ta.rotation, rb, weight));
        }
    }

    glm::vec3 skinPosition(const std::vector<glm::mat4>& skin, const glm::vec3& position,
                           const glm::u16vec4& joints, const glm::vec4& weights) {
        glm::vec4 sum(0.0f);
        const glm::vec4 p(position, 1.0f);
        for (int i = 0; i < 4; ++i) {
            if (weights[i] == 0.0f || joints[i] >= skin.size()) continue;
            sum += weights[i] * (skin[joints[i]] * p);
        }
        return glm::vec3(sum);
    }

} // namespace mge
