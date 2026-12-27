// What plays over the animation of a character (#541)
#include <doctest/doctest.h>

#include <mge/core/anim/Overlay.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <string>
#include <vector>

using namespace mge;

namespace {
    // hip → chest → arm; the clips move joints along x
    Skeleton skeleton() {
        std::vector<Joint> joints(3);
        joints[0].name = "hip";
        joints[1].name = "chest";
        joints[1].parent = 0;
        joints[2].name = "arm";
        joints[2].parent = 1;
        return Skeleton(joints);
    }
    AnimationClip clip(const char* name, std::vector<int> joints, float to) {
        AnimationClip c;
        c.name = name;
        for (const int joint : joints) {
            AnimationChannel channel;
            channel.joint = joint;
            channel.times = {0.0f, 1.0f};
            channel.values = {glm::vec4(0.0f), glm::vec4(to, 0.0f, 0.0f, 0.0f)};
            c.channels.push_back(channel);
        }
        c.computeDuration();
        return c;
    }
} // namespace

TEST_CASE("overlay: clips over a pose, by joint and in the order of their sources") {
    const Skeleton s = skeleton();
    const std::vector<AnimationClip> clips = {clip("walk", {0, 1, 2}, 10.0f), clip("wave", {2}, 4.0f)};
    Pose pose = s.restPose();
    const auto x = [&](std::size_t joint) { return pose.local[joint].position.x; };

    AnimationOverlay over;
    over.play({"wave", 1.0f, false, 1.0f, "", OverlaySource::Gesture});
    over.play({"walk", 0.5f, true, 1.0f, "", OverlaySource::Cutscene});
    REQUIRE(over.clips[0].clip == "walk"); // The gesture goes over it, whoever came first
    applyOverlay(over, s, clips, pose);
    CHECK(x(0) == 5.0f);
    CHECK(x(2) == 4.0f);

    over.clear(OverlaySource::Cutscene);
    CHECK(over.clips.size() == 1);
    over.clear(OverlaySource::Gesture);
    CHECK(over.empty());

    pose = s.restPose();
    over.play({"walk", 9.0f, false, 0.5f, "chest"});
    over.play({"nothing"});
    over.play({"walk", 1.0f, false, 1.0f, "tail"});
    applyOverlay(over, s, clips, pose);
    CHECK(x(0) == 0.0f);
    CHECK(x(1) == 5.0f); // The last frame of the clip, half of it
    CHECK(x(2) == 5.0f);
}

TEST_CASE("overlay: joints that turn a little more") {
    const Skeleton s = skeleton();
    Pose pose = s.restPose();
    pose.local[2].rotation = glm::angleAxis(0.5f, glm::vec3(1, 0, 0));
    AnimationOverlay over;
    over.turn({"arm", glm::angleAxis(9.0f, glm::vec3(1, 0, 0))});
    over.turn({"arm", glm::angleAxis(0.4f, glm::vec3(1, 0, 0)), 0.5f});
    over.turn({"arm", glm::angleAxis(0.1f, glm::vec3(1, 0, 0)), 1.0f, OverlaySource::Speech});
    over.turn({"tail", glm::angleAxis(1.0f, glm::vec3(1, 0, 0))});
    applyOverlay(over, s, {}, pose);
    CHECK(glm::angle(pose.local[2].rotation) == doctest::Approx(0.8f));
    CHECK(glm::angle(pose.local[1].rotation) == doctest::Approx(0.0f));
    over.clear();
    CHECK(over.turns.size() == 1);
}

TEST_CASE("overlay: a turn in the axes of the character (#543)") {
    // Bones as those of Blender: the parent lies on its back and the joint is turned, too
    std::vector<Joint> joints(2);
    joints[0].name = "neck";
    joints[0].rest.rotation = glm::angleAxis(1.2f, glm::normalize(glm::vec3(1, 2, 0)));
    joints[1].name = "head";
    joints[1].parent = 0;
    joints[1].rest.rotation = glm::angleAxis(0.7f, glm::vec3(0, 0, 1));
    Skeleton s(joints);
    s.rootTransform = glm::mat4_cast(glm::angleAxis(-0.6f, glm::vec3(1, 0, 0)));
    const auto facing = [&](const Pose& pose) {
        return glm::quat_cast(glm::mat3(s.rootTransform)) * pose.local[0].rotation * pose.local[1].rotation;
    };
    Pose pose = s.restPose();
    const glm::quat before = facing(pose), yaw = glm::angleAxis(0.5f, glm::vec3(0, 1, 0));
    AnimationOverlay over;
    over.turn("head", yaw, 1.0f, OverlaySource::Eyes, true);
    applyOverlay(over, s, {}, pose);
    CHECK(std::abs(glm::dot(facing(pose), yaw * before)) == doctest::Approx(1.0f));
}

TEST_CASE("overlay: morph weights come back") {
    MorphWeights face{{"smile", "blink"}, {0.2f, 0.0f}, 0};
    AnimationOverlay over;
    over.set({"smile", 0.7f, 0.5f});
    over.set({"smile", 1.0f, 0.5f}); // Instead of that
    over.set({"smile", 0.0f, 0.5f, OverlaySource::Speech});
    over.set({"nose", 1.0f});
    applyOverlay(over, face);
    CHECK(face.weights[0] == doctest::Approx(0.3f));
    restoreMorphs(face);
    CHECK(face.weights == std::vector<float>{0.2f, 0.0f});

    applyOverlay(over, face);
    face.weights[0] = 0.9f; // The game sets another one meanwhile
    restoreMorphs(face);
    CHECK(face.weights[0] == 0.9f);
}

TEST_CASE("overlay: from the root of a character to its meshes") {
    Registry registry;
    const Entity root = registry.create(), mesh = registry.create(), other = registry.create();
    registry.add<Parent>(mesh, Parent{root});
    registry.add<Parent>(root, Parent{mesh}); // A cycle has to end
    CHECK(findOverlay(registry, mesh) == nullptr);
    AnimationOverlay& over = registry.add<AnimationOverlay>(root);
    CHECK(findOverlay(registry, mesh) == &over);
    CHECK(findOverlay(registry, root) == &over);
    CHECK(findOverlay(registry, other) == nullptr);
}
