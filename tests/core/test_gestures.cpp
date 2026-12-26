// Additive animation and gestures (#544): short movements over whatever a character is doing
#include <doctest/doctest.h>

#include <mge/core/anim/AnimatorPose.h>
#include <mge/core/anim/BodyGesture.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <glm/gtc/quaternion.hpp>

using namespace mge;

namespace {
    const glm::vec3 kX(1, 0, 0);

    // hips -> (leg, chest -> (head, arm))
    Skeleton body() {
        std::vector<Joint> joints(5);
        const char* const names[] = {"hips", "leg", "chest", "head", "arm"};
        const int parents[] = {-1, 0, 0, 2, 2};
        for (std::size_t i = 0; i < joints.size(); ++i) {
            joints[i].name = names[i];
            joints[i].parent = parents[i];
            joints[i].rest.position = {0.0f, 0.1f * float(i), 0.0f};
        }
        return Skeleton(joints);
    }
    AnimationChannel turn(int joint, float from, float to) { // Degrees around x in a second
        AnimationChannel out;
        out.joint = joint;
        out.path = AnimationPath::Rotation;
        out.times = {0.0f, 1.0f};
        for (const float degrees : {from, to}) {
            const glm::quat q = glm::angleAxis(glm::radians(degrees), kX);
            out.values.push_back({q.x, q.y, q.z, q.w});
        }
        return out;
    }
    AnimationClip clip(const char* name, std::vector<AnimationChannel> channels) {
        AnimationClip out;
        out.name = name;
        out.channels = std::move(channels);
        out.computeDuration();
        return out;
    }
    // Sitting, walking, and pointing with the arm: from 10 to 50 degrees, which also bends the chest and the
    // legs
    std::vector<AnimationClip> clips() {
        return {clip("sit", {turn(0, 5, 5), turn(1, -90, -90), turn(2, 10, 10)}),
                clip("walk", {turn(1, -30, 30), turn(4, 20, -20)}),
                clip("point", {turn(1, 0, 40), turn(2, 10, 20), turn(4, 10, 50)})};
    }
    float degreesOf(const Pose& pose, std::size_t joint) {
        const glm::quat& q = pose.local[joint].rotation;
        return glm::degrees(2.0f * std::atan2(q.x, q.w));
    }
} // namespace

TEST_CASE("additive poses: what one has more than another (#544)") {
    Pose reference, pose;
    reference.local.resize(3);
    reference.local[0].position = {1, 2, 3};
    reference.local[0].rotation = glm::angleAxis(0.4f, glm::normalize(glm::vec3(1, 2, 3)));
    reference.local[1].scale = {2, 0, 1};
    pose = reference;
    pose.local[0].position += glm::vec3(0, 1, 0);
    pose.local[0].rotation = pose.local[0].rotation * glm::angleAxis(0.5f, kX);
    pose.local[1].scale = {3, 5, 1};
    Pose difference;
    subtractPose(pose, reference, difference);

    Pose back = reference;
    addPose(back, difference, 1.0f);
    CHECK(glm::distance(back.local[0].position, pose.local[0].position) < 1e-6f);
    CHECK(std::abs(glm::dot(back.local[0].rotation, pose.local[0].rotation)) == doctest::Approx(1.0f));
    CHECK(back.local[1].scale.x == doctest::Approx(3.0f));
    CHECK(back.local[1].scale.y == 0.0f); // Nothing to multiply

    Pose same = pose;
    addPose(same, difference, 0.0f);
    addPose(same, difference, 1.0f, {0.0f}); // Joints past the end of the mask, too
    for (std::size_t i = 0; i < same.local.size(); ++i) {
        CHECK(same.local[i].position == pose.local[i].position);
        CHECK(same.local[i].rotation == pose.local[i].rotation);
        CHECK(same.local[i].scale == pose.local[i].scale);
    }
    Pose half = reference;
    addPose(half, difference, 0.5f, {1.0f, 1.0f, 1.0f});
    CHECK(half.local[0].position.y == doctest::Approx(2.5f));
    subtractPose(pose, reference, pose); // In place
    CHECK(pose.local[0].position == difference.local[0].position);
}

TEST_CASE("additive clips: a gesture of the upper body when sitting and walking (#544)") {
    const Skeleton skeleton = body();
    const std::vector<AnimationClip> moves = clips();
    for (const char* const base : {"sit", "walk"}) {
        AnimationOverlay overlay;
        overlay.play({base, 0.25f, true});
        Pose below = skeleton.restPose();
        applyOverlay(overlay, skeleton, moves, below);

        overlay.play({"point", 0.5f, false, 1.0f, "chest", OverlaySource::Gesture, LayerBlend::Additive});
        Pose pose = skeleton.restPose();
        applyOverlay(overlay, skeleton, moves, pose);
        CHECK(pose.local[0].rotation == below.local[0].rotation); // Out of the mask
        CHECK(pose.local[1].rotation == below.local[1].rotation);
        CHECK(degreesOf(pose, 2) == doctest::Approx(degreesOf(below, 2) + 5.0f)); // From its first frame
        CHECK(degreesOf(pose, 4) == doctest::Approx(degreesOf(below, 4) + 20.0f));

        overlay.clear(OverlaySource::Gesture);
        overlay.play(
            {"point", 0.5f, false, 0.5f, "arm", OverlaySource::Gesture, LayerBlend::AdditiveFromRest});
        pose = skeleton.restPose();
        applyOverlay(overlay, skeleton, moves, pose);
        CHECK(degreesOf(pose, 4) == doctest::Approx(degreesOf(below, 4) + 15.0f)); // Half of 30
        CHECK(pose.local[2].rotation == below.local[2].rotation);
    }
}

TEST_CASE("additive layers of an animator (#544)") {
    const Skeleton skeleton = body();
    const std::vector<AnimationClip> moves = clips();
    auto controller = std::make_shared<AnimatorController>();
    controller->addParameter("point", AnimatorParameterType::Bool);
    controller->addLayer("base");
    controller->addLayer("gestures");
    AnimatorState walk, idle, point;
    walk.name = "walk";
    walk.clip = 1;
    walk.duration = 1.0f;
    controller->layers[0].addState(walk);
    AnimatorLayer& layer = controller->layers[1];
    layer.blend = LayerBlend::Additive;
    layer.jointWeights = maskFromJoint(skeleton, 2);
    idle.name = "nothing";
    idle.clip = -1;
    idle.duration = 1.0f;
    point.name = "point";
    point.clip = 2;
    point.loop = false;
    point.duration = 1.0f;
    const int from = layer.addState(idle), to = layer.addState(point);
    layer.addTransition(from, to, 0.5f).conditions = {{"point", AnimatorConditionOp::IsTrue}};

    Animator animator(controller);
    animator.update(0.25f);
    Pose base, pose;
    evaluateAnimatorLayer(animator, 0, skeleton, moves, base);
    evaluateAnimator(animator, skeleton, moves, pose);
    for (std::size_t j = 0; j < 5; ++j) CHECK(degreesOf(pose, j) == doctest::Approx(degreesOf(base, j)));
    animator.setBool("point", true);
    animator.update(0.0f);
    animator.update(0.25f); // Half of the crossfade
    evaluateAnimatorLayer(animator, 0, skeleton, moves, base);
    evaluateAnimator(animator, skeleton, moves, pose);
    CHECK(pose.local[1].rotation == base.local[1].rotation);
    CHECK(degreesOf(pose, 4) - degreesOf(base, 4) == doctest::Approx(5.0f)); // Of the 10 at 0.25 s
}

TEST_CASE("gestures: they come and go over the pose (#544)") {
    const Skeleton skeleton = body();
    const std::vector<AnimationClip> moves = clips();
    Registry registry;
    const Entity ana = registry.create();
    BodyGestures& gestures = registry.add<BodyGestures>(ana);
    updateBodyGestures(registry, 0.1f);
    CHECK_FALSE(registry.has<AnimationOverlay>(ana)); // Nothing to say yet
    gestures.library = GestureLibrary::basic("head");
    gestures.library.gestures["point"] = BodyGesture::fromClip("point", "chest");
    CHECK_FALSE(gestures.play("point")); // How long is it?
    CHECK_FALSE(gestures.play("dance"));
    gestures.library.useClips(moves);
    CHECK(gestures.library.find("point")->duration() == 1.0f);
    CHECK_FALSE(gestures.library.find("shrug"));

    const auto angle = [&](std::size_t joint) {
        Pose pose = skeleton.restPose();
        applyOverlay(registry.get<AnimationOverlay>(ana), skeleton, moves, pose);
        return degreesOf(pose, joint);
    };
    CHECK(gestures.play("nod"));
    CHECK(gestures.play("point"));
    updateBodyGestures(registry, 0.2f);
    CHECK(angle(3) == doctest::Approx(13.0f)); // The head bows
    CHECK(angle(4) == doctest::Approx(8.0f));
    CHECK(angle(1) == 0.0f);
    updateBodyGestures(registry, 0.6f);
    CHECK(gestures.playing("nod"));
    updateBodyGestures(registry, 0.15f);
    CHECK_FALSE(gestures.playing("nod"));
    CHECK(gestures.playing("point"));
    updateBodyGestures(registry, 0.1f);
    CHECK_FALSE(gestures.playing());
    CHECK(registry.get<AnimationOverlay>(ana).empty());

    // Stopped half way it doesn't jump, and neither does one that starts again
    gestures.play("point");
    updateBodyGestures(registry, 0.5f);
    CHECK(angle(4) == doctest::Approx(20.0f));
    gestures.stop();
    updateBodyGestures(registry, 0.0f);
    CHECK(angle(4) == doctest::Approx(20.0f));
    gestures.play("point");
    updateBodyGestures(registry, 0.01f);
    CHECK(angle(4) == doctest::Approx(20.4f).epsilon(0.02));
    updateBodyGestures(registry, 0.25f);
    CHECK(angle(4) < 11.0f); // Only the new one

    BodyGestures late;
    late.library = GestureLibrary::basic("head");
    CHECK(late.play("nod", 0.5f, 0.2f)); // From there
    AnimationOverlay overlay;
    late.apply(overlay);
    REQUIRE(overlay.turns.size() == 1);
    CHECK(glm::degrees(glm::angle(overlay.turns[0].turn)) == doctest::Approx(6.5f));
}

TEST_CASE("gestures: two that turn the same joint add up (#544)") {
    AnimationOverlay overlay;
    overlay.addTurn("head", glm::angleAxis(0.2f, kX), 1.0f, OverlaySource::Gesture, true);
    overlay.addTurn("head", glm::angleAxis(0.4f, kX), 0.5f, OverlaySource::Gesture, true);
    overlay.addTurn("head", glm::angleAxis(0.4f, kX), 0.5f, OverlaySource::Eyes, true);
    REQUIRE(overlay.turns.size() == 2);
    CHECK(glm::angle(overlay.turns[0].turn) == doctest::Approx(0.4f));
}

TEST_CASE("gestures: files (#544)") {
    const std::string text = R"({"format": "mge-gestures", "gestures": {
        "nod": {"turns": {"head": [[0, [0, 0, 0]], [0.5, [12, 0, 0]]]}, "out": 0.5},
        "point": {"clip": "point", "blend": "additiveFromRest", "joint": "chest", "speed": 2, "seconds": 0.5}}})";
    std::string error;
    const std::optional<GestureLibrary> set = GestureLibrary::parse(text, &error);
    REQUIRE_MESSAGE(set, error);
    CHECK(set->find("nod")->duration() == 0.5f);
    CHECK(set->find("nod")->turns[0].keys[1].degrees.x == 12.0f);
    CHECK(set->find("point")->blend == LayerBlend::AdditiveFromRest);
    CHECK(json::write(set->toJson()) == json::write(*json::parse(text).value));

    const auto errorOf = [](const std::string& gesture) {
        std::string why;
        CHECK_FALSE(GestureLibrary::parse(
            R"({"format": "mge-gestures", "gestures": {"nod": )" + gesture + "}}", &why));
        return why;
    };
    CHECK(errorOf("{}") == "/gestures/nod: it needs a \"clip\" or \"turns\"");
    CHECK(errorOf(R"({"clip": "nod", "fade": 1})") == "/gestures/nod/fade: unknown member");
    CHECK(errorOf(R"({"clip": "nod", "in": -1})") == "/gestures/nod/in: expected a number from 0 up");
    CHECK(errorOf(R"({"clip": "nod", "blend": "add"})").find("/gestures/nod/blend: ") == 0);
    CHECK(errorOf(R"({"turns": {"head": [[0, 5]]}})").find("/gestures/nod/turns/head/0: expected") == 0);
    CHECK(errorOf(R"({"turns": {"head": [[1, [0, 0, 0]], [0, [0, 0, 0]]]}})") ==
          "/gestures/nod/turns/head/1: it comes before the last one");
    CHECK_FALSE(GestureLibrary::parse(R"({"format": "mge-gestures"})", &error));
}

TEST_CASE("gestures: as a system (#544)") {
    World world;
    const Entity ana = world.registry().create();
    BodyGestures& gestures = world.registry().add<BodyGestures>(ana);
    gestures.library = GestureLibrary::basic("head", "left", "right");
    gestures.play("shrug");
    addBodyGestureSystem(world);
    world.run(SystemPhase::Update, 0.3f);
    CHECK(world.registry().get<AnimationOverlay>(ana).turns.size() == 3);
}
