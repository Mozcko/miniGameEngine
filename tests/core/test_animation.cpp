// Skeletal animation (#201): skeletons, clip sampling, pose blending and skin matrices (headless).
#include <doctest/doctest.h>
#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Skeleton.h>

#include <cmath>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

using namespace mge;

namespace {
    glm::vec4 quatValue(const glm::quat& q) {
        return {q.x, q.y, q.z, q.w};
    }

    AnimationChannel channel(AnimationPath path, AnimationInterpolation interpolation,
                             std::vector<float> times, std::vector<glm::vec4> values, int joint = 0) {
        AnimationChannel c;
        c.joint = joint;
        c.path = path;
        c.interpolation = interpolation;
        c.times = std::move(times);
        c.values = std::move(values);
        return c;
    }

    bool near(const glm::vec3& a, const glm::vec3& b, float eps = 1e-5f) {
        return glm::length(a - b) < eps;
    }

    // Two joints along +Y: "root" at the origin, "tip" one unit above it. Inverse bind = inverse(bind global)
    Skeleton twoBoneSkeleton() {
        std::vector<Joint> joints(2);
        joints[0].name = "root";
        joints[1].name = "tip";
        joints[1].parent = 0;
        joints[1].rest.position = {0.0f, 1.0f, 0.0f};
        joints[0].inverseBind = glm::mat4(1.0f);
        joints[1].inverseBind = glm::inverse(joints[1].rest.localMatrix());
        return Skeleton(std::move(joints));
    }
} // namespace

TEST_CASE("sampleChannel: exact values at keys, linear in between, clamped outside") {
    const AnimationChannel c = channel(AnimationPath::Translation, AnimationInterpolation::Linear,
                                       {0.0f, 1.0f, 3.0f}, {{0, 0, 0, 0}, {2, 4, 6, 0}, {0, 0, 1, 0}});
    CHECK(sampleChannel(c, 0.0f) == glm::vec4(0, 0, 0, 0));
    CHECK(sampleChannel(c, 1.0f) == glm::vec4(2, 4, 6, 0)); // Bit-exact at a key
    CHECK(sampleChannel(c, 3.0f) == glm::vec4(0, 0, 1, 0));
    CHECK(sampleChannel(c, 0.5f).y == doctest::Approx(2.0f));
    CHECK(sampleChannel(c, 2.0f).z == doctest::Approx(3.5f));
    CHECK(sampleChannel(c, -1.0f) == glm::vec4(0, 0, 0, 0));
    CHECK(sampleChannel(c, 10.0f) == glm::vec4(0, 0, 1, 0));
}

TEST_CASE("sampleChannel: step holds the previous key; cubic spline passes through keys and uses tangents") {
    const AnimationChannel step = channel(AnimationPath::Scale, AnimationInterpolation::Step, {0.0f, 1.0f},
                                          {{1, 1, 1, 0}, {2, 2, 2, 0}});
    CHECK(sampleChannel(step, 0.999f) == glm::vec4(1, 1, 1, 0));
    CHECK(sampleChannel(step, 1.0f) == glm::vec4(2, 2, 2, 0));

    // Keys 0 → 1 over 2 s with zero tangents: smoothstep, so the midpoint is 0.5 and t = 0.25 of the way is
    // 3s² - 2s³ = 0.15625
    const AnimationChannel cubic =
        channel(AnimationPath::Translation, AnimationInterpolation::CubicSpline, {0.0f, 2.0f},
                {{0, 0, 0, 0},
                 {0, 0, 0, 0},
                 {0, 0, 0, 0}, // in, value, out
                 {0, 0, 0, 0},
                 {1, 0, 0, 0},
                 {0, 0, 0, 0}}); // in, value, out
    CHECK(sampleChannel(cubic, 0.0f) == glm::vec4(0, 0, 0, 0));
    CHECK(sampleChannel(cubic, 2.0f) == glm::vec4(1, 0, 0, 0));
    CHECK(sampleChannel(cubic, 1.0f).x == doctest::Approx(0.5f));
    CHECK(sampleChannel(cubic, 0.5f).x == doctest::Approx(0.15625f));
    // An out-tangent of 1 unit/s at the first key bends the curve up: (s³ - 2s² + s) * dt * 1 = 0.25 at s =
    // .5
    AnimationChannel tangent = cubic;
    tangent.values[2] = {1, 0, 0, 0};
    CHECK(sampleChannel(tangent, 1.0f).x == doctest::Approx(0.75f));
}

TEST_CASE("sampleChannel: rotations slerp along the shortest path and stay normalised") {
    const glm::quat a(1.0f, 0.0f, 0.0f, 0.0f);
    const glm::quat b = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0));
    const AnimationChannel c = channel(AnimationPath::Rotation, AnimationInterpolation::Linear, {0.0f, 1.0f},
                                       {quatValue(a), quatValue(-b)}); // -b: same rotation, other hemisphere
    const glm::vec4 mid = sampleChannel(c, 0.5f);
    CHECK(glm::length(mid) == doctest::Approx(1.0f));
    const glm::quat q(mid.w, mid.x, mid.y, mid.z);
    CHECK(glm::degrees(glm::angle(q)) == doctest::Approx(45.0f).epsilon(1e-4));
    CHECK(near(q * glm::vec3(1, 0, 0),
               glm::vec3(std::cos(glm::radians(45.0f)), 0, -std::sin(glm::radians(45.0f)))));
}

TEST_CASE("clipTime loops or clamps; samplePose writes only animated joints") {
    AnimationClip clip;
    clip.channels.push_back(channel(AnimationPath::Translation, AnimationInterpolation::Linear, {0.0f, 2.0f},
                                    {{0, 0, 0, 0}, {4, 0, 0, 0}}, 1));
    clip.channels.push_back(channel(AnimationPath::Translation, AnimationInterpolation::Linear, {0.0f, 1.0f},
                                    {{0, 0, 0, 0}, {1, 0, 0, 0}}, 7)); // Not in the skeleton: ignored
    clip.computeDuration();
    CHECK(clip.duration == 2.0f);
    CHECK(clipTime(clip, 5.0f, true) == doctest::Approx(1.0f));
    CHECK(clipTime(clip, -0.5f, true) == doctest::Approx(1.5f));
    CHECK(clipTime(clip, 5.0f, false) == 2.0f);

    const Skeleton skeleton = twoBoneSkeleton();
    const Pose looped = samplePose(skeleton, clip, 3.0f, true);
    CHECK(looped.local[0].position == glm::vec3(0.0f)); // Untouched root keeps its rest pose
    CHECK(looped.local[1].position.x == doctest::Approx(2.0f));
    const Pose clamped = samplePose(skeleton, clip, 3.0f, false);
    CHECK(clamped.local[1].position.x == 4.0f);
}

TEST_CASE("blendPoses: weight 0 and 1 return the inputs exactly; 0.5 is halfway") {
    Pose a;
    Pose b;
    a.local.resize(1);
    b.local.resize(1);
    a.local[0].position = {0.1f, 0.2f, 0.3f};
    b.local[0].position = {2.0f, 0.0f, 0.0f};
    b.local[0].rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 0, 1));
    b.local[0].scale = {3.0f, 1.0f, 1.0f};

    Pose out;
    blendPoses(a, b, 0.0f, out);
    CHECK(out.local[0].position == a.local[0].position);
    CHECK(out.local[0].rotation == a.local[0].rotation);
    blendPoses(a, b, 1.0f, out);
    CHECK(out.local[0].position == b.local[0].position);
    CHECK(out.local[0].rotation == b.local[0].rotation);
    CHECK(out.local[0].scale == b.local[0].scale);
    blendPoses(a, b, 0.5f, out);
    CHECK(out.local[0].position.x == doctest::Approx(1.05f));
    CHECK(out.local[0].scale.x == doctest::Approx(2.0f));
    CHECK(glm::degrees(glm::angle(out.local[0].rotation)) == doctest::Approx(45.0f).epsilon(1e-4));
    // In place (out aliases a)
    blendPoses(a, b, 0.5f, a);
    CHECK(a.local[0].position.x == doctest::Approx(1.05f));
}

TEST_CASE("Skeleton: joints in any order are evaluated parents first; cycles become roots") {
    std::vector<Joint> joints(3);
    joints[0].name = "hand";
    joints[0].parent = 2;
    joints[0].rest.position = {0, 0, 1};
    joints[1].name = "hips";
    joints[2].name = "arm";
    joints[2].parent = 1;
    joints[2].rest.position = {1, 0, 0};
    const Skeleton skeleton(std::move(joints));
    CHECK(skeleton.order() == std::vector<int>{1, 2, 0});
    CHECK(skeleton.find("arm") == 2);
    CHECK(skeleton.find("tail") == -1);
    std::vector<glm::mat4> global;
    computeGlobalMatrices(skeleton, skeleton.restPose(), global);
    CHECK(near(glm::vec3(global[0][3]), {1, 0, 1}));

    std::vector<Joint> cyclic(2);
    cyclic[0].parent = 1;
    cyclic[1].parent = 0;
    cyclic.push_back(Joint{"bad parent", 42, {}, glm::mat4(1.0f)});
    const Skeleton broken(std::move(cyclic));
    CHECK(broken.order().size() == 3);
    CHECK(broken.joint(2).parent == -1);
}

TEST_CASE("Skinning: rest pose is identity; bending the tip matches a CPU reference") {
    Skeleton skeleton = twoBoneSkeleton();
    std::vector<glm::mat4> skin;
    computeSkinMatrices(skeleton, skeleton.restPose(), skin);
    for (const glm::mat4& m : skin)
        CHECK(near(glm::vec3(m * glm::vec4(0.3f, 1.7f, -2.0f, 1.0f)), {0.3f, 1.7f, -2.0f}));

    // Tip rotated 90° around +Z: a vertex 1 unit above the tip, (0, 2, 0), swings to (-1, 1, 0)
    Pose pose = skeleton.restPose();
    pose.local[1].rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 0, 1));
    computeSkinMatrices(skeleton, pose, skin);
    CHECK(near(skinPosition(skin, {0, 2, 0}, {1, 0, 0, 0}, {1, 0, 0, 0}), {-1, 1, 0}));
    // Half root, half tip: the average of the unmoved and the swung positions
    CHECK(near(skinPosition(skin, {0, 2, 0}, {0, 1, 0, 0}, {0.5f, 0.5f, 0, 0}), {-0.5f, 1.5f, 0}));
    // The root transform moves everything
    skeleton.rootTransform = glm::translate(glm::mat4(1.0f), glm::vec3(5, 0, 0));
    computeSkinMatrices(skeleton, skeleton.restPose(), skin);
    CHECK(near(skinPosition(skin, {0, 2, 0}, {1, 0, 0, 0}, {1, 0, 0, 0}), {5, 2, 0}));
}
