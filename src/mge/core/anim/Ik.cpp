#include <mge/core/anim/Ik.h>

#include <mge/core/ScratchVector.h>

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

        ScratchVector<glm::mat4> scratchGlobals;
        std::vector<glm::mat4>& globals = *scratchGlobals;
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

    // --- Look-at ---

    bool applyLookAt(const Skeleton& skeleton, Pose& pose, int joint, glm::vec3 target,
                     const LookAtSettings& settings) {
        if (joint < 0 || joint >= skeleton.jointCount() ||
            pose.local.size() != std::size_t(skeleton.jointCount()))
            return false;
        if (!(settings.weight > 0.0f) || glm::length(settings.forward) < kEpsilon) return true;
        ScratchVector<glm::mat4> scratchGlobals;
        std::vector<glm::mat4>& globals = *scratchGlobals;
        computeGlobalMatrices(skeleton, pose, globals);
        const glm::mat4& global = globals[std::size_t(joint)];
        const glm::vec3 toTarget = target - glm::vec3(global[3]);
        if (glm::length(toTarget) < kEpsilon) return true;
        const glm::quat rotation = rotationOf(global);
        const glm::vec3 facing = glm::normalize(rotation * glm::normalize(settings.forward));
        const glm::vec3 desired = glm::normalize(toTarget);
        glm::quat delta = rotationBetween(facing, desired);
        const float angle = std::acos(std::clamp(glm::dot(facing, desired), -1.0f, 1.0f));
        const float maxAngle = std::max(settings.maxAngle, 0.0f);
        if (angle > maxAngle) {
            const glm::vec3 axis = glm::cross(facing, desired);
            const float axisLength = glm::length(axis);
            delta = glm::angleAxis(maxAngle,
                                   axisLength > kEpsilon ? axis / axisLength : anyPerpendicular(facing));
        }
        setGlobalRotation(skeleton, pose, globals, joint, delta * rotation, std::min(settings.weight, 1.0f));
        return true;
    }

    // --- FABRIK ---

    bool solveFabrik(std::vector<glm::vec3>& positions, glm::vec3 target, const FabrikSettings& settings) {
        const std::size_t n = positions.size();
        if (n < 2) return false;
        ScratchVector<float> scratchLengths;
        std::vector<float>& lengths = *scratchLengths;
        lengths.resize(n - 1);
        float total = 0.0f;
        for (std::size_t i = 0; i + 1 < n; ++i)
            total += lengths[i] = glm::length(positions[i + 1] - positions[i]);
        const glm::vec3 root = positions[0];
        const float tolerance = std::max(settings.tolerance, 0.0f);

        auto direction = [](const glm::vec3& v, const glm::vec3& fallback) {
            const float length = glm::length(v);
            return length > kEpsilon ? v / length : fallback;
        };

        if (glm::length(target - root) >= total) {
            // Out of reach: straight towards the target
            const glm::vec3 dir =
                direction(target - root, direction(positions[n - 1] - root, glm::vec3(0, 1, 0)));
            for (std::size_t i = 1; i < n; ++i) positions[i] = positions[i - 1] + dir * lengths[i - 1];
            return glm::length(positions[n - 1] - target) <= tolerance;
        }

        const float maxBend = std::clamp(settings.maxBendAngle, 0.0f, glm::pi<float>());
        for (int iteration = 0; iteration < std::max(settings.maxIterations, 1); ++iteration) {
            if (glm::length(positions[n - 1] - target) <= tolerance) return true;
            // Backward: from the target to the root
            positions[n - 1] = target;
            for (std::size_t i = n - 1; i-- > 0;) {
                const glm::vec3 dir = direction(positions[i] - positions[i + 1], glm::vec3(0, -1, 0));
                positions[i] = positions[i + 1] + dir * lengths[i];
            }
            // Forward: from the root back out, applying the bend limit
            positions[0] = root;
            for (std::size_t i = 1; i < n; ++i) {
                glm::vec3 dir = direction(positions[i] - positions[i - 1], glm::vec3(0, 1, 0));
                if (i >= 2 && maxBend < glm::pi<float>()) {
                    const glm::vec3 previous = direction(positions[i - 1] - positions[i - 2], dir);
                    const float bend = std::acos(std::clamp(glm::dot(previous, dir), -1.0f, 1.0f));
                    if (bend > maxBend) {
                        const glm::vec3 axis = glm::cross(previous, dir);
                        const float axisLength = glm::length(axis);
                        dir = glm::angleAxis(maxBend, axisLength > kEpsilon ? axis / axisLength
                                                                            : anyPerpendicular(previous)) *
                              previous;
                    }
                }
                positions[i] = positions[i - 1] + dir * lengths[i - 1];
            }
        }
        return glm::length(positions[n - 1] - target) <= tolerance;
    }

    bool applyFabrik(const Skeleton& skeleton, Pose& pose, const std::vector<int>& chain, glm::vec3 target,
                     float weight, const FabrikSettings& settings) {
        const int count = skeleton.jointCount();
        if (chain.size() < 2 || pose.local.size() != std::size_t(count)) return false;
        for (std::size_t i = 0; i < chain.size(); ++i) {
            if (chain[i] < 0 || chain[i] >= count) return false;
            if (i > 0 && !isDescendant(skeleton, chain[i], chain[i - 1])) return false;
        }
        if (!(weight > 0.0f)) return true;
        weight = std::min(weight, 1.0f);

        ScratchVector<glm::mat4> scratchGlobals;
        std::vector<glm::mat4>& globals = *scratchGlobals;
        computeGlobalMatrices(skeleton, pose, globals);
        ScratchVector<glm::vec3> scratchSolved;
        std::vector<glm::vec3>& solved = *scratchSolved;
        solved.resize(chain.size());
        for (std::size_t i = 0; i < chain.size(); ++i)
            solved[i] = glm::vec3(globals[std::size_t(chain[i])][3]);
        solveFabrik(solved, target, settings);

        // Rotate each bone onto its solved direction, root first (children move with their parents)
        for (std::size_t i = 0; i + 1 < chain.size(); ++i) {
            const glm::vec3 from(globals[std::size_t(chain[i])][3]);
            const glm::vec3 to(globals[std::size_t(chain[i + 1])][3]);
            const glm::quat delta = rotationBetween(to - from, solved[i + 1] - solved[i]);
            setGlobalRotation(skeleton, pose, globals, chain[i],
                              delta * rotationOf(globals[std::size_t(chain[i])]), weight);
            computeGlobalMatrices(skeleton, pose, globals);
        }
        return true;
    }

    // --- Foot placement ---

    FootPlacementResult applyFootPlacement(const Skeleton& skeleton, Pose& pose, int pelvis,
                                           const std::vector<FootIkLeg>& legs, const GroundProbe& probe,
                                           const glm::mat4& modelToWorld,
                                           const FootPlacementSettings& settings) {
        FootPlacementResult result;
        const int count = skeleton.jointCount();
        auto valid = [count](int j) { return j >= 0 && j < count; };
        if (!probe || !valid(pelvis) || pose.local.size() != std::size_t(count) || !(settings.weight > 0.0f))
            return result;
        const float weight = std::min(settings.weight, 1.0f);
        const glm::vec3 up(0.0f, 1.0f, 0.0f);
        const glm::mat4 worldToModel = glm::inverse(modelToWorld);

        ScratchVector<glm::mat4> scratchGlobals;
        std::vector<glm::mat4>& globals = *scratchGlobals;
        computeGlobalMatrices(skeleton, pose, globals);

        struct Plant {
            const FootIkLeg* leg;
            glm::vec3 ankle; // Animated, model space
            glm::quat ankleRotation;
            float offset;     // Along up, to put the sole on the ground
            glm::vec3 normal; // Model space
        };
        ScratchVector<Plant> scratchPlants;
        std::vector<Plant>& plants = *scratchPlants;
        float lowest = 0.0f;
        for (const FootIkLeg& leg : legs) {
            if (!valid(leg.hip) || !valid(leg.knee) || !valid(leg.ankle)) continue;
            const glm::vec3 ankle(globals[std::size_t(leg.ankle)][3]);
            const glm::vec3 sole = ankle - up * settings.footHeight;
            const glm::vec3 from(modelToWorld * glm::vec4(sole + up * settings.probeAbove, 1.0f));
            const glm::vec3 to(modelToWorld * glm::vec4(sole - up * settings.probeBelow, 1.0f));
            glm::vec3 hit(0.0f), normal(0.0f, 1.0f, 0.0f);
            if (!probe(from, to, hit, normal)) continue;
            const glm::vec3 hitModel(worldToModel * glm::vec4(hit, 1.0f));
            glm::vec3 normalModel = glm::mat3(worldToModel) * normal;
            normalModel = glm::length(normalModel) > kEpsilon ? glm::normalize(normalModel) : up;
            const float offset = glm::dot(hitModel - sole, up);
            plants.push_back({&leg, ankle, rotationOf(globals[std::size_t(leg.ankle)]), offset, normalModel});
            lowest = std::min(lowest, offset);
        }
        result.grounded = static_cast<int>(plants.size());
        if (plants.empty()) return result;

        // Lower the pelvis so the lowest foot can reach its ground
        result.pelvisOffset = std::max(lowest, -std::max(settings.maxPelvisDrop, 0.0f)) * weight;
        if (result.pelvisOffset < 0.0f) {
            const int parent = skeleton.joint(pelvis).parent;
            const glm::mat4& parentGlobal =
                parent >= 0 ? globals[std::size_t(parent)] : skeleton.rootTransform;
            pose.local[std::size_t(pelvis)].position +=
                glm::vec3(glm::inverse(parentGlobal) * glm::vec4(up * result.pelvisOffset, 0.0f));
        }

        for (const Plant& plant : plants) {
            computeGlobalMatrices(skeleton, pose, globals);
            const glm::vec3 knee(globals[std::size_t(plant.leg->knee)][3]);
            const glm::vec3 target = plant.ankle + up * plant.offset;
            applyTwoBoneIk(skeleton, pose, plant.leg->hip, plant.leg->knee, plant.leg->ankle, target,
                           knee + settings.pole, weight);
            if (settings.alignToNormal) {
                computeGlobalMatrices(skeleton, pose, globals);
                const glm::quat tilt = rotationBetween(up, plant.normal);
                setGlobalRotation(skeleton, pose, globals, plant.leg->ankle, tilt * plant.ankleRotation,
                                  weight);
            }
        }
        return result;
    }

    // --- IK system ---

    void applyIkConstraints(const Skeleton& skeleton, Pose& pose, const IkConstraints& constraints,
                            const glm::mat4& modelToWorld) {
        if (!constraints.enabled) return;
        const glm::mat4 worldToModel = glm::inverse(modelToWorld);
        auto toModel = [&worldToModel](const glm::vec3& p) {
            return glm::vec3(worldToModel * glm::vec4(p, 1.0f));
        };
        for (const FootPlacementConstraint& c : constraints.feet)
            applyFootPlacement(skeleton, pose, c.pelvis, c.legs, c.probe, modelToWorld, c.settings);
        for (const TwoBoneIkConstraint& c : constraints.twoBone)
            applyTwoBoneIk(skeleton, pose, c.root, c.mid, c.end, toModel(c.target), toModel(c.pole),
                           c.weight);
        for (const FabrikConstraint& c : constraints.fabrik)
            applyFabrik(skeleton, pose, c.chain, toModel(c.target), c.weight, c.settings);
        for (const LookAtConstraint& c : constraints.lookAt)
            applyLookAt(skeleton, pose, c.joint, toModel(c.target), c.settings);
    }

} // namespace mge
