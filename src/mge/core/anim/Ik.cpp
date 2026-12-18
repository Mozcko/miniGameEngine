#include <mge/core/anim/Ik.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        constexpr float kEpsilon = 1e-6f;

        glm::vec3 anyPerpendicular(const glm::vec3& v) {
            const glm::vec3 axis = std::abs(v.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
            return glm::normalize(glm::cross(v, axis));
        }

        // Shortest-arc rotation taking direction from onto direction to (both non-zero)
        glm::quat rotationBetween(const glm::vec3& from, const glm::vec3& to) {
            const float fromLength = glm::length(from), toLength = glm::length(to);
            if (fromLength < kEpsilon || toLength < kEpsilon) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            const glm::vec3 a = from / fromLength, b = to / toLength;
            const glm::vec3 axis = glm::cross(a, b);
            const float sine = glm::length(axis);
            const float cosine = glm::dot(a, b);
            // atan2 keeps full precision near 0 and 180 degrees, where (1 + cos, axis) loses it
            if (sine < 1e-7f) {
                return cosine > 0.0f ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f)
                                     : glm::angleAxis(glm::pi<float>(), anyPerpendicular(a));
            }
            return glm::angleAxis(std::atan2(sine, cosine), axis / sine);
        }

        // Unit component of v perpendicular to dir (unit), or a zero vector if v is (nearly) along dir
        glm::vec3 perpendicularPart(const glm::vec3& v, const glm::vec3& dir) {
            const glm::vec3 p = v - dir * glm::dot(v, dir);
            const float length = glm::length(p);
            return length > 1e-5f ? p / length : glm::vec3(0.0f);
        }

        glm::quat rotationOf(const glm::mat4& m) {
            glm::mat3 r(m);
            for (int c = 0; c < 3; c++) {
                const float length = glm::length(r[c]);
                if (length > kEpsilon) r[c] /= length;
            }
            return glm::normalize(glm::quat_cast(r));
        }

        bool isDescendant(const Skeleton& skeleton, int joint, int ancestor) {
            for (int j = skeleton.joint(joint).parent; j >= 0; j = skeleton.joint(j).parent) {
                if (j == ancestor) return true;
            }
            return false;
        }

        int firstChild(const Skeleton& skeleton, int joint) {
            for (int j = 0; j < skeleton.jointCount(); j++) {
                if (skeleton.joint(j).parent == joint) return j;
            }
            return -1;
        }

        // Sets joint's local rotation so its model-space rotation becomes globalRotation, given the current
        // model-space matrices (the parent's must be up to date)
        void setGlobalRotation(const Skeleton& skeleton, Pose& pose, const std::vector<glm::mat4>& globals,
                               int joint, const glm::quat& globalRotation, float weight) {
            const int parent = skeleton.joint(joint).parent;
            const glm::quat parentRotation =
                rotationOf(parent >= 0 ? globals[std::size_t(parent)] : skeleton.rootTransform);
            const glm::quat solved = glm::normalize(glm::inverse(parentRotation) * globalRotation);
            glm::quat& local = pose.local[std::size_t(joint)].rotation;
            local = weight >= 1.0f ? solved : glm::normalize(glm::slerp(local, solved, weight));
        }
    } // namespace

    TwoBoneIkResult solveTwoBoneIk(glm::vec3 root, glm::vec3 mid, glm::vec3 end, glm::vec3 target,
                                   glm::vec3 poleHint) {
        TwoBoneIkResult result;
        const float upper = glm::length(mid - root);
        const float lower = glm::length(end - mid);
        if (upper < kEpsilon || lower < kEpsilon) return result;

        const glm::vec3 toTarget = target - root;
        const float targetDistance = glm::length(toTarget);
        glm::vec3 dir;
        if (targetDistance > kEpsilon) {
            dir = toTarget / targetDistance;
        } else {
            const glm::vec3 toEnd = end - root;
            dir = glm::length(toEnd) > kEpsilon ? glm::normalize(toEnd) : glm::normalize(mid - root);
        }

        const float minReach = std::abs(upper - lower), maxReach = upper + lower;
        const float tolerance = 1e-5f * maxReach;
        result.reached = targetDistance >= minReach - tolerance && targetDistance <= maxReach + tolerance;
        const float distance = std::clamp(targetDistance, minReach, maxReach);

        // Bend direction: the pole hint, else the current bend, else anything perpendicular to dir
        glm::vec3 bend = perpendicularPart(poleHint - root, dir);
        if (bend == glm::vec3(0.0f)) bend = perpendicularPart(mid - root, dir);
        if (bend == glm::vec3(0.0f)) bend = anyPerpendicular(dir);

        // Angle at the root between dir and the upper bone (law of cosines)
        // At full extension or full fold the angle is exact: sqrt(1 - cos^2) would turn float rounding of cos
        // into a visible elbow offset
        float cosRoot;
        if (distance >= maxReach) {
            cosRoot = 1.0f;
        } else if (distance <= minReach) {
            cosRoot = upper >= lower ? 1.0f : -1.0f;
        } else {
            cosRoot =
                std::clamp((upper * upper + distance * distance - lower * lower) / (2.0f * upper * distance),
                           -1.0f, 1.0f);
        }
        const float sinRoot = std::sqrt(std::max(0.0f, 1.0f - cosRoot * cosRoot));
        const glm::vec3 newMid = root + upper * (cosRoot * dir + sinRoot * bend);
        const glm::vec3 newEnd = root + dir * distance;

        result.rootRotation = rotationBetween(mid - root, newMid - root);
        const glm::vec3 rotatedLower = result.rootRotation * (end - mid);
        result.midRotation = rotationBetween(rotatedLower, newEnd - newMid);
        return result;
    }

    bool applyTwoBoneIk(const Skeleton& skeleton, Pose& pose, int rootJoint, int midJoint, int endJoint,
                        glm::vec3 target, glm::vec3 pole, float weight) {
        const int count = skeleton.jointCount();
        if (rootJoint < 0 || midJoint < 0 || endJoint < 0 || rootJoint >= count || midJoint >= count ||
            endJoint >= count || pose.local.size() != std::size_t(count) ||
            !isDescendant(skeleton, midJoint, rootJoint) || !isDescendant(skeleton, endJoint, midJoint)) {
            return false;
        }
        if (!(weight > 0.0f)) return true;
        weight = std::min(weight, 1.0f);

        std::vector<glm::mat4> globals;
        computeGlobalMatrices(skeleton, pose, globals);
        const glm::vec3 root(globals[std::size_t(rootJoint)][3]);
        const glm::vec3 mid(globals[std::size_t(midJoint)][3]);
        const glm::vec3 end(globals[std::size_t(endJoint)][3]);
        const TwoBoneIkResult ik = solveTwoBoneIk(root, mid, end, target, pole);

        const glm::quat rootGlobal = ik.rootRotation * rotationOf(globals[std::size_t(rootJoint)]);
        const glm::quat midGlobal =
            ik.midRotation * ik.rootRotation * rotationOf(globals[std::size_t(midJoint)]);
        setGlobalRotation(skeleton, pose, globals, rootJoint, rootGlobal, weight);
        computeGlobalMatrices(skeleton, pose, globals); // mid's parents moved with the root
        setGlobalRotation(skeleton, pose, globals, midJoint, midGlobal, weight);
        return true;
    }

    bool applyTwoBoneIk(const Skeleton& skeleton, Pose& pose, int rootJoint, glm::vec3 target, glm::vec3 pole,
                        float weight) {
        if (rootJoint < 0 || rootJoint >= skeleton.jointCount()) return false;
        const int midJoint = firstChild(skeleton, rootJoint);
        const int endJoint = midJoint >= 0 ? firstChild(skeleton, midJoint) : -1;
        return applyTwoBoneIk(skeleton, pose, rootJoint, midJoint, endJoint, target, pole, weight);
    }

} // namespace mge
