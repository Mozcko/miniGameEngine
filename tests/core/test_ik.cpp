#include <doctest/doctest.h>
#include <mge/core/anim/Ik.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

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

TEST_CASE("applyTwoBoneIk: writes the solve into a pose; weight 0 changes nothing") {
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
