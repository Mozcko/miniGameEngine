#include <doctest/doctest.h>
#include <mge/core/anim/Ik.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <string>

using namespace mge;

namespace {
    struct Chain {
        glm::vec3 mid, end;
    };

    Chain applyResult(const TwoBoneIkResult& ik, glm::vec3 root, glm::vec3 mid, glm::vec3 end) {
        const glm::vec3 newMid = root + ik.rootRotation * (mid - root);
        const glm::vec3 newEnd = newMid + ik.midRotation * (ik.rootRotation * (end - mid));
        return {newMid, newEnd};
    }

    // Upper arm (0) → forearm (1) → hand (2) along +X, bones of length 1 and 0.8
    Skeleton armSkeleton() {
        std::vector<Joint> joints(3);
        joints[0].name = "upper";
        joints[1].name = "lower";
        joints[1].parent = 0;
        joints[1].rest.position = {1.0f, 0.0f, 0.0f};
        joints[2].name = "hand";
        joints[2].parent = 1;
        joints[2].rest.position = {0.8f, 0.0f, 0.0f};
        return Skeleton(std::move(joints));
    }

    glm::vec3 jointPosition(const Skeleton& skeleton, const Pose& pose, int joint) {
        std::vector<glm::mat4> globals;
        computeGlobalMatrices(skeleton, pose, globals);
        return glm::vec3(globals[std::size_t(joint)][3]);
    }

    void checkNear(const glm::vec3& a, const glm::vec3& b, float tolerance) {
        CHECK(glm::length(a - b) < tolerance);
    }
}

TEST_CASE("solveTwoBoneIk: the end reaches a reachable target and bone lengths are preserved") {
    const glm::vec3 root(0.0f), mid(1.0f, 0.0f, 0.0f), end(1.8f, 0.0f, 0.0f);
    for (const glm::vec3 target : {glm::vec3(1.0f, 1.0f, 0.0f), glm::vec3(0.2f, -0.5f, 0.9f),
                                   glm::vec3(-1.0f, 0.3f, 0.2f), glm::vec3(1.79f, 0.0f, 0.0f)}) {
        const TwoBoneIkResult ik = solveTwoBoneIk(root, mid, end, target, {0.0f, 0.0f, -1.0f});
        CHECK(ik.reached);
        const Chain chain = applyResult(ik, root, mid, end);
        checkNear(chain.end, target, 1e-4f);
        CHECK(glm::length(chain.mid - root) == doctest::Approx(1.0f).epsilon(1e-5));
        CHECK(glm::length(chain.end - chain.mid) == doctest::Approx(0.8f).epsilon(1e-5));
    }
}

TEST_CASE("solveTwoBoneIk: the elbow bends towards the pole") {
    const glm::vec3 root(0.0f), mid(1.0f, 0.0f, 0.0f), end(1.8f, 0.0f, 0.0f), target(1.2f, 0.0f, 0.0f);
    for (const glm::vec3 pole : {glm::vec3(0.5f, 0.0f, -2.0f), glm::vec3(0.5f, 3.0f, 0.0f)}) {
        const Chain chain = applyResult(solveTwoBoneIk(root, mid, end, target, pole), root, mid, end);
        checkNear(chain.end, target, 1e-4f);
        // The elbow leaves the root → target line on the pole's side
        const glm::vec3 poleSide = glm::normalize(glm::vec3(0.0f, pole.y, pole.z));
        CHECK(glm::dot(chain.mid, poleSide) > 0.5f);
    }
}

TEST_CASE("solveTwoBoneIk: an unreachable target leaves the chain straight and pointing at it") {
    const glm::vec3 root(0.0f), mid(1.0f, 0.0f, 0.0f), end(1.0f, 0.8f, 0.0f), target(0.0f, 0.0f, 5.0f);
    const TwoBoneIkResult ik = solveTwoBoneIk(root, mid, end, target, {0.0f, 1.0f, 0.0f});
    CHECK_FALSE(ik.reached);
    const Chain chain = applyResult(ik, root, mid, end);
    checkNear(chain.mid, {0.0f, 0.0f, 1.0f}, 1e-4f);
    checkNear(chain.end, {0.0f, 0.0f, 1.8f}, 1e-4f);
}

TEST_CASE("applyTwoBoneIk: writes the solve into a pose, weight 0 changes nothing") {
    const Skeleton skeleton = armSkeleton();
    const glm::vec3 target(0.6f, 1.1f, 0.3f), pole(0.0f, 0.0f, -1.0f);

    Pose untouched = skeleton.restPose();
    CHECK(applyTwoBoneIk(skeleton, untouched, 0, target, pole, 0.0f));
    for (int j = 0; j < 3; j++) {
        CHECK(untouched.local[std::size_t(j)].rotation == skeleton.restPose().local[std::size_t(j)].rotation);
    }

    Pose solved = skeleton.restPose();
    CHECK(applyTwoBoneIk(skeleton, solved, 0, target, pole, 1.0f));
    checkNear(jointPosition(skeleton, solved, 2), target, 1e-4f);
    CHECK(glm::length(jointPosition(skeleton, solved, 1)) == doctest::Approx(1.0f).epsilon(1e-5));
    CHECK(jointPosition(skeleton, solved, 1).z < 0.0f); // bends towards the pole

    // Half weight lands somewhere between the rest pose and the solve
    Pose half = skeleton.restPose();
    CHECK(applyTwoBoneIk(skeleton, half, 0, target, pole, 0.5f));
    const glm::vec3 halfEnd = jointPosition(skeleton, half, 2);
    CHECK(glm::length(halfEnd - target) > 1e-3f);
    CHECK(glm::length(halfEnd - target) < glm::length(glm::vec3(1.8f, 0.0f, 0.0f) - target));
}

TEST_CASE("applyTwoBoneIk: works under a rotated, translated root transform and rejects bad chains") {
    Skeleton skeleton = armSkeleton();
    skeleton.rootTransform = glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 1.0f)) *
                             glm::mat4_cast(glm::angleAxis(0.7f, glm::vec3(0.0f, 1.0f, 0.0f)));
    Pose pose = skeleton.restPose();
    const glm::vec3 target = glm::vec3(2.0f, 0.0f, 1.0f) + glm::vec3(0.3f, 1.2f, -0.4f);
    CHECK(applyTwoBoneIk(skeleton, pose, 0, target, glm::vec3(2.0f, 0.0f, 3.0f), 1.0f));
    checkNear(jointPosition(skeleton, pose, 2), target, 1e-4f);

    Pose other = skeleton.restPose();
    CHECK_FALSE(applyTwoBoneIk(skeleton, other, 2, target, {}, 1.0f)); // the hand has no children
    CHECK_FALSE(applyTwoBoneIk(skeleton, other, 1, 0, 2, target, {}, 1.0f));
}

// --- Look-at, FABRIK, foot placement (#372) ---

namespace {
    // A neck (0) with a head (1) above it, facing +Z
    Skeleton neckSkeleton() {
        std::vector<Joint> joints(2);
        joints[0].name = "neck";
        joints[1].name = "head";
        joints[1].parent = 0;
        joints[1].rest.position = {0.0f, 0.2f, 0.0f};
        return Skeleton(std::move(joints));
    }

    glm::vec3 headForward(const Skeleton& skeleton, const Pose& pose) {
        std::vector<glm::mat4> globals;
        computeGlobalMatrices(skeleton, pose, globals);
        return glm::normalize(glm::vec3(globals[1] * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f)));
    }

    // A straight chain of `count` joints along +Y, 0.5 apart
    Skeleton tailSkeleton(int count) {
        std::vector<Joint> joints(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) {
            joints[std::size_t(i)].name = "t" + std::to_string(i);
            joints[std::size_t(i)].parent = i - 1;
            if (i > 0) joints[std::size_t(i)].rest.position = {0.0f, 0.5f, 0.0f};
        }
        return Skeleton(std::move(joints));
    }

    // pelvis (0) at y = 1; left leg hip (1) → knee (2) → ankle (3); right leg hip (4) → knee (5) → ankle (6).
    // Legs bent slightly forward so the knees have a bend plane; ankles at y = 0.1 (footHeight).
    Skeleton legsSkeleton() {
        std::vector<Joint> joints(7);
        const char* names[] = {"pelvis", "hipL", "kneeL", "ankleL", "hipR", "kneeR", "ankleR"};
        for (int i = 0; i < 7; ++i) joints[std::size_t(i)].name = names[i];
        joints[0].rest.position = {0.0f, 1.0f, 0.0f};
        for (int side = 0; side < 2; ++side) {
            const int hip = 1 + side * 3;
            joints[std::size_t(hip)].parent = 0;
            joints[std::size_t(hip)].rest.position = {side == 0 ? 0.15f : -0.15f, 0.0f, 0.0f};
            joints[std::size_t(hip + 1)].parent = hip;
            joints[std::size_t(hip + 1)].rest.position = {0.0f, -0.45f, 0.05f};
            joints[std::size_t(hip + 2)].parent = hip + 1;
            joints[std::size_t(hip + 2)].rest.position = {0.0f, -0.45f, -0.05f};
        }
        return Skeleton(std::move(joints));
    }

    // Stairs: floor at y = 0 for x < 0, a 0.25 step for x >= 0 (right foot is at x = -0.15, left at +0.15)
    GroundProbe stairs(float stepHeight) {
        return [stepHeight](const glm::vec3& from, const glm::vec3& to, glm::vec3& point, glm::vec3& normal) {
            const float ground = from.x >= 0.0f ? stepHeight : 0.0f;
            if (from.y < ground || to.y > ground) return false;
            point = {from.x, ground, from.z};
            normal = {0.0f, 1.0f, 0.0f};
            return true;
        };
    }
} // namespace

TEST_CASE("applyLookAt: turns towards the target within the angle limit, blended by weight") {
    const Skeleton skeleton = neckSkeleton();
    Pose pose = skeleton.restPose();
    LookAtSettings settings;
    CHECK(applyLookAt(skeleton, pose, 1, {1.0f, 0.2f, 1.0f}, settings)); // 45 degrees to the side
    checkNear(headForward(skeleton, pose), glm::normalize(glm::vec3(1.0f, 0.0f, 1.0f)), 1e-4f);

    Pose limited = skeleton.restPose();
    settings.maxAngle = 0.3f;
    CHECK(applyLookAt(skeleton, limited, 1, {1.0f, 0.2f, 0.0f}, settings)); // 90 degrees: clamped to 0.3 rad
    CHECK(std::acos(glm::dot(headForward(skeleton, limited), glm::vec3(0, 0, 1))) == doctest::Approx(0.3f));

    Pose none = skeleton.restPose();
    settings.weight = 0.0f;
    CHECK(applyLookAt(skeleton, none, 1, {1.0f, 0.2f, 0.0f}, settings));
    CHECK(none.local[1].rotation == skeleton.restPose().local[1].rotation);
    CHECK_FALSE(applyLookAt(skeleton, none, 5, {}, settings));
}

TEST_CASE("solveFabrik: reaches targets, keeps bone lengths, respects the bend limit, stretches when out of "
          "reach") {
    std::vector<glm::vec3> chain = {{0, 0, 0}, {0, 1, 0}, {0, 2, 0}, {0, 3, 0}, {0, 4, 0}};
    const glm::vec3 target(2.0f, 1.5f, 0.5f);
    CHECK(solveFabrik(chain, target));
    checkNear(chain.back(), target, 1e-3f);
    checkNear(chain.front(), {0, 0, 0}, 1e-6f);
    for (std::size_t i = 0; i + 1 < chain.size(); ++i)
        CHECK(glm::length(chain[i + 1] - chain[i]) == doctest::Approx(1.0f).epsilon(1e-4));

    std::vector<glm::vec3> limited = {{0, 0, 0}, {0, 1, 0}, {0, 2, 0}, {0, 3, 0}, {0, 4, 0}};
    FabrikSettings stiff;
    stiff.maxBendAngle = 0.4f;
    solveFabrik(limited, {2.5f, 0.5f, 0.0f}, stiff);
    for (std::size_t i = 2; i < limited.size(); ++i) {
        const glm::vec3 a = glm::normalize(limited[i - 1] - limited[i - 2]);
        const glm::vec3 b = glm::normalize(limited[i] - limited[i - 1]);
        CHECK(std::acos(std::clamp(glm::dot(a, b), -1.0f, 1.0f)) <= 0.4f + 1e-3f);
    }

    std::vector<glm::vec3> far = {{0, 0, 0}, {0, 1, 0}, {0, 2, 0}};
    CHECK_FALSE(solveFabrik(far, {10.0f, 0.0f, 0.0f}));
    checkNear(far[1], {1, 0, 0}, 1e-5f);
    checkNear(far[2], {2, 0, 0}, 1e-5f);
}

TEST_CASE("applyFabrik: a tail chain in a Pose reaches its target") {
    const Skeleton skeleton = tailSkeleton(6);
    Pose pose = skeleton.restPose();
    const glm::vec3 target(1.2f, 1.6f, -0.4f);
    CHECK(applyFabrik(skeleton, pose, {0, 1, 2, 3, 4, 5}, target));
    checkNear(jointPosition(skeleton, pose, 5), target, 1e-3f);
    CHECK_FALSE(applyFabrik(skeleton, pose, {0, 2, 1}, target)); // not a parent → child chain
}

TEST_CASE("applyFootPlacement: both feet stay on stairs, the pelvis drops for a lower foot") {
    const Skeleton skeleton = legsSkeleton();
    const std::vector<FootIkLeg> legs = {{1, 2, 3}, {4, 5, 6}};
    FootPlacementSettings settings;
    settings.footHeight = 0.1f;

    // Left foot over a 0.25 step: it bends up, the right one stays on the floor, the pelvis stays
    Pose pose = skeleton.restPose();
    FootPlacementResult result =
        applyFootPlacement(skeleton, pose, 0, legs, stairs(0.25f), glm::mat4(1.0f), settings);
    CHECK(result.grounded == 2);
    CHECK(result.pelvisOffset == doctest::Approx(0.0f));
    CHECK(jointPosition(skeleton, pose, 3).y == doctest::Approx(0.35f).epsilon(1e-3));
    CHECK(jointPosition(skeleton, pose, 6).y == doctest::Approx(0.1f).epsilon(1e-3));
    CHECK(jointPosition(skeleton, pose, 2).z > 0.0f); // the knee bends forward (pole)

    // Placed 0.2 above the ground, standing on the step's edge: the right foot is 0.2 lower → pelvis drops
    // 0.2
    const glm::mat4 raised = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.25f, 0.0f));
    Pose down = skeleton.restPose();
    result = applyFootPlacement(skeleton, down, 0, legs, stairs(0.05f), raised, settings);
    CHECK(result.pelvisOffset == doctest::Approx(-0.25f).epsilon(1e-3));
    CHECK(jointPosition(skeleton, down, 6).y + 0.25f == doctest::Approx(0.1f).epsilon(1e-3)); // world y
    CHECK(jointPosition(skeleton, down, 3).y + 0.25f == doctest::Approx(0.15f).epsilon(1e-3));
    // Bone lengths survive
    CHECK(glm::length(jointPosition(skeleton, down, 3) - jointPosition(skeleton, down, 2)) ==
          doctest::Approx(glm::length(glm::vec3(0.0f, -0.45f, -0.05f))).epsilon(1e-4));

    // No ground under the feet: nothing changes
    Pose air = skeleton.restPose();
    const GroundProbe none = [](const glm::vec3&, const glm::vec3&, glm::vec3&, glm::vec3&) { return false; };
    result = applyFootPlacement(skeleton, air, 0, legs, none, glm::mat4(1.0f), settings);
    CHECK(result.grounded == 0);
    CHECK(jointPosition(skeleton, air, 3).y == doctest::Approx(0.1f));
}

TEST_CASE("applyIkConstraints: world-space targets through modelToWorld") {
    const Skeleton skeleton = tailSkeleton(4);
    Pose pose = skeleton.restPose();
    const glm::mat4 modelToWorld = glm::translate(glm::mat4(1.0f), glm::vec3(5.0f, 0.0f, 0.0f));
    IkConstraints ik;
    FabrikConstraint tail;
    tail.chain = {0, 1, 2, 3};
    tail.target = {5.8f, 1.0f, 0.3f}; // world
    ik.fabrik.push_back(tail);
    applyIkConstraints(skeleton, pose, ik, modelToWorld);
    checkNear(jointPosition(skeleton, pose, 3) + glm::vec3(5.0f, 0.0f, 0.0f), tail.target, 1e-3f);

    Pose untouched = skeleton.restPose();
    ik.enabled = false;
    applyIkConstraints(skeleton, untouched, ik, modelToWorld);
    checkNear(jointPosition(skeleton, untouched, 3), {0.0f, 1.5f, 0.0f}, 1e-6f);
}
