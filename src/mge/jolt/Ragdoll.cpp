#include <mge/jolt/Ragdoll.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        glm::vec3 translationOf(const glm::mat4& m) {
            return glm::vec3(m[3]);
        }

        glm::quat rotationOf(const glm::mat4& m) {
            const glm::mat3 r(glm::normalize(glm::vec3(m[0])), glm::normalize(glm::vec3(m[1])),
                              glm::normalize(glm::vec3(m[2])));
            return glm::normalize(glm::quat_cast(r));
        }

        // Shortest rotation taking unit vector `from` to unit vector `to`
        glm::quat rotationBetween(const glm::vec3& from, const glm::vec3& to) {
            const float d = glm::dot(from, to);
            if (d < -0.9999f) {
                const glm::vec3 axis = std::abs(from.x) < 0.9f ? glm::cross(from, glm::vec3(1, 0, 0))
                                                               : glm::cross(from, glm::vec3(0, 0, 1));
                return glm::angleAxis(3.14159265f, glm::normalize(axis));
            }
            const glm::vec3 c = glm::cross(from, to);
            return glm::normalize(glm::quat(1.0f + d, c.x, c.y, c.z));
        }

        glm::mat4 rigid(const glm::vec3& position, const glm::quat& rotation) {
            return glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation);
        }

        // World-space joint matrices without scale
        std::vector<glm::mat4> worldJoints(const Skeleton& skeleton, const Pose& pose,
                                           const glm::mat4& model) {
            std::vector<glm::mat4> global;
            computeGlobalMatrices(skeleton, pose, global);
            for (glm::mat4& m : global) {
                const glm::mat4 world = model * m;
                m = rigid(translationOf(world), rotationOf(world));
            }
            return global;
        }
    } // namespace

    Ragdoll createRagdoll(JoltWorld& physics, const Skeleton& skeleton, const Pose& pose,
                          const glm::mat4& model, const RagdollSettings& settings) {
        Ragdoll ragdoll;
        ragdoll.model = model;
        const int count = skeleton.jointCount();
        ragdoll.bodies.assign(std::size_t(count), BodyId{});
        ragdoll.bodyToJoint.assign(std::size_t(count), glm::mat4(1.0f));
        const std::vector<glm::mat4> world = worldJoints(skeleton, pose, model);

        // Bone of each joint: from the joint to the centre of its children
        std::vector<glm::vec3> boneEnd(static_cast<std::size_t>(count), glm::vec3(0.0f));
        std::vector<int> childCount(static_cast<std::size_t>(count), 0);
        for (int j = 0; j < count; ++j) {
            const int parent = skeleton.joint(j).parent;
            if (parent < 0 || parent >= count) continue;
            boneEnd[std::size_t(parent)] += translationOf(world[std::size_t(j)]);
            ++childCount[std::size_t(parent)];
        }
        float totalLength = 0.0f;
        std::vector<float> length(static_cast<std::size_t>(count), 0.0f);
        for (int j = 0; j < count; ++j) {
            if (childCount[std::size_t(j)] == 0) continue;
            boneEnd[std::size_t(j)] /= float(childCount[std::size_t(j)]);
            length[std::size_t(j)] =
                glm::distance(translationOf(world[std::size_t(j)]), boneEnd[std::size_t(j)]);
            if (length[std::size_t(j)] >= settings.minBoneLength) totalLength += length[std::size_t(j)];
        }
        if (totalLength <= 0.0f) return ragdoll;

        // Bodies, parents first
        for (int j : skeleton.order()) {
            const float len = length[std::size_t(j)];
            if (len < settings.minBoneLength) continue;
            const glm::vec3 start = translationOf(world[std::size_t(j)]);
            const glm::vec3 dir = (boneEnd[std::size_t(j)] - start) / len;
            const glm::quat rotation = rotationBetween(glm::vec3(0.0f, 1.0f, 0.0f), dir);
            const float radius =
                std::clamp(len * settings.radiusScale, settings.minRadius, settings.maxRadius);
            BodyDesc desc;
            desc.shape = ShapeType::Capsule;
            desc.radius = radius;
            desc.halfHeight = std::max(len * 0.5f - radius, 0.01f);
            desc.mass = settings.totalMass * len / totalLength;
            desc.collisionGroup = settings.collisionGroup;
            desc.angularDamping = 0.3f;
            const glm::vec3 center = start + dir * (len * 0.5f);
            const BodyId body = physics.addBody(desc, center, rotation);
            ragdoll.bodies[std::size_t(j)] = body;
            ragdoll.bodyToJoint[std::size_t(j)] =
                glm::inverse(rigid(center, rotation)) * world[std::size_t(j)];

            // Link to the nearest ancestor with a body
            int parent = skeleton.joint(j).parent;
            while (parent >= 0 && !ragdoll.bodies[std::size_t(parent)].valid())
                parent = skeleton.joint(parent).parent;
            if (parent < 0) continue;
            ConeJointDesc cone;
            cone.anchor = start;
            cone.twistAxis = dir;
            cone.coneAngle = settings.coneAngle;
            cone.twistMin = -settings.twistAngle;
            cone.twistMax = settings.twistAngle;
            const JointId joint = physics.addConeJoint(body, ragdoll.bodies[std::size_t(parent)], cone);
            if (joint.valid()) ragdoll.joints.push_back(joint);
        }
        return ragdoll;
    }

    Pose ragdollPose(const JoltWorld& physics, const Ragdoll& ragdoll, const Skeleton& skeleton,
                     const Pose& pose) {
        Pose out = pose;
        const int count = skeleton.jointCount();
        if (int(ragdoll.bodies.size()) != count) return out;
        const glm::mat4 toSkeleton = glm::inverse(ragdoll.model);
        std::vector<glm::mat4> global(static_cast<std::size_t>(count), glm::mat4(1.0f)); // Skeleton space
        for (int j : skeleton.order()) {
            const int parent = skeleton.joint(j).parent;
            const BodyId body = ragdoll.bodies[std::size_t(j)];
            if (body.valid() && physics.contains(body)) {
                global[std::size_t(j)] = toSkeleton * rigid(physics.position(body), physics.rotation(body)) *
                                         ragdoll.bodyToJoint[std::size_t(j)];
            } else {
                const glm::mat4 parentGlobal = parent >= 0 ? global[std::size_t(parent)] : glm::mat4(1.0f);
                const Transform& local = pose.local[std::size_t(j)];
                global[std::size_t(j)] = parentGlobal * rigid(local.position, local.rotation);
            }
            if (body.valid()) {
                const glm::mat4 parentGlobal = parent >= 0 ? global[std::size_t(parent)] : glm::mat4(1.0f);
                const glm::mat4 local = glm::inverse(parentGlobal) * global[std::size_t(j)];
                out.local[std::size_t(j)].position = translationOf(local);
                out.local[std::size_t(j)].rotation = rotationOf(local);
            }
        }
        return out;
    }

    void setRagdollVelocity(JoltWorld& physics, const Ragdoll& ragdoll, const glm::vec3& velocity) {
        for (const BodyId body : ragdoll.bodies)
            if (body.valid()) physics.setLinearVelocity(body, velocity);
    }

    void removeRagdoll(JoltWorld& physics, Ragdoll& ragdoll) {
        for (const JointId joint : ragdoll.joints) physics.removeJoint(joint);
        for (const BodyId body : ragdoll.bodies)
            if (body.valid()) physics.removeBody(body);
        ragdoll = Ragdoll{};
    }

} // namespace mge
