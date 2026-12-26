// Where characters look (#545): which target, how fast, and how far each joint turns
#include <doctest/doctest.h>

#include <mge/core/anim/Attention.h>
#include <mge/core/anim/Face.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

using namespace mge;

namespace {
    glm::quat about(float degrees, const glm::vec3& axis) {
        return glm::angleAxis(glm::radians(degrees), glm::normalize(axis));
    }
    Joint joint(const char* name, int parent, const glm::vec3& at, const glm::quat& turned) {
        Joint out;
        out.name = name;
        out.parent = parent;
        out.rest.position = at;
        out.rest.rotation = turned;
        return out;
    }
    // Their axes point anywhere, as those of the programs that make them do
    Skeleton person() {
        const glm::quat none(1, 0, 0, 0), odd = about(90, {1, 0, 0}), odder = about(70, {1, 2, 3});
        const glm::quat back = glm::conjugate(odd), backer = glm::inverse(odder);
        return Skeleton({
            joint("Root", -1, {0, 0, 0}, none),
            joint("Hips", 0, {0, 1, 0}, none),
            joint("Spine", 1, {0, 0.1f, 0}, odd),
            joint("Chest", 2, back * glm::vec3(0, 0.2f, 0), none),
            joint("Neck", 3, back * glm::vec3(0, 0.2f, 0), back * odder),
            joint("mixamo:Head", 4, backer * glm::vec3(0, 0.1f, 0), none),
            joint("eye_L", 5, backer * glm::vec3(0.03f, 0.08f, 0.08f), backer * odd),
            joint("eye_R", 5, backer * glm::vec3(-0.03f, 0.08f, 0.08f), backer * odd),
            joint("eyebrow_L", 5, {0, 0, 0}, none),
        });
    }
    // (To the left, up) of where a joint faces
    glm::vec2 facing(const Skeleton& skeleton, const Pose& pose, const char* name) {
        std::vector<glm::mat4> now, rest;
        computeGlobalMatrices(skeleton, pose, now);
        computeGlobalMatrices(skeleton, skeleton.restPose(), rest);
        const auto i = static_cast<std::size_t>(skeleton.find(name));
        const glm::vec3 to = glm::mat3(now[i]) * glm::inverse(glm::mat3(rest[i])) * glm::vec3(0, 0, 1);
        return glm::degrees(glm::vec2(std::atan2(to.x, to.z), std::asin(glm::clamp(to.y, -1.0f, 1.0f))));
    }
    glm::vec3 placeOf(const Skeleton& skeleton, const Pose& pose, const char* name) {
        std::vector<glm::mat4> now;
        computeGlobalMatrices(skeleton, pose, now);
        return glm::vec3(now[static_cast<std::size_t>(skeleton.find(name))][3]);
    }
    float between(const glm::vec2& a, const glm::vec2& b) {
        return glm::length(glm::vec2(std::remainder(a.x - b.x, 360.0f), a.y - b.y));
    }

    struct Scene {
        Registry registry;
        Skeleton skeleton = person();
        Entity ana = registry.create();
        Scene() {
            registry.add<Transform>(ana);
            registry.add<Attention>(ana, Attention::forSkeleton(skeleton));
        }
        Attention& eyes() { return registry.get<Attention>(ana); }
        Entity thing(const glm::vec3& at) {
            const Entity out = registry.create();
            registry.add<Transform>(out).position = at;
            return out;
        }
        void wait(float seconds) {
            for (int i = 0, frames = int(std::lround(seconds * 60)); i < frames; ++i)
                updateAttention(registry, 1.0f / 60);
        }
        Pose posed(Pose pose) {
            applyAttention(eyes(), skeleton, pose, registry.get<Transform>(ana).localMatrix());
            return pose;
        }
        std::string target() { return eyes().target() ? eyes().target()->name : ""; }
    };
} // namespace

TEST_CASE("attention: what a skeleton has to look with (#545)") {
    const Attention found = Attention::forSkeleton(person());
    REQUIRE(found.parts.size() == 4);
    CHECK(found.parts[0].joint == "Spine"); // Not the hips: its legs would turn
    CHECK(found.parts[1].joint == "Chest");
    CHECK(found.parts[2].joint == "Neck");
    CHECK(found.parts[3].joint == "mixamo:Head");
    CHECK(found.eyes == std::vector<std::string>{"eye_L", "eye_R"});
    CHECK(glm::length(found.from - glm::vec3(0, 1.68f, 0.08f)) < 1e-4f);

    CHECK(Attention::forSkeleton(person(), "Chest").parts.back().joint == "Chest");
    CHECK(Attention::forSkeleton(person(), "Tail").parts.empty());
    CHECK(Attention::forSkeleton(Skeleton({joint("Head", -1, {}, {1, 0, 0, 0})})).parts.size() == 1);
    CHECK(Attention::forSkeleton(Skeleton()).parts.empty());
}

TEST_CASE("attention: the most important target that it can see (#545)") {
    Scene scene;
    const Entity door = scene.thing({2, 1.6f, 2}), ben = scene.thing({-1, 1.6f, 3});
    CHECK(scene.target().empty());
    scene.eyes().look("door", door, attention::kHotspot);
    scene.wait(0.02f);
    CHECK(scene.target() == "door");
    scene.eyes().look("speaker", ben, attention::kSpeaker);
    scene.wait(0.02f);
    CHECK(scene.target() == "speaker");
    // Behind it: it doesn't turn around
    scene.registry.get<Transform>(ben).position = {-0.5f, 1.6f, -3};
    scene.wait(0.02f);
    CHECK(scene.target() == "door");
    // Nor does it go back and forth at the edge of what it reaches
    const auto at = [&](float degrees) {
        const float side = glm::radians(degrees);
        scene.registry.get<Transform>(ben).position = {3 * std::sin(side), 1.6f, 3 * std::cos(side)};
        scene.wait(0.02f);
        return scene.target();
    };
    CHECK(at(107) == "door");
    CHECK(at(103) == "speaker");
    CHECK(at(107) == "speaker");
    CHECK(at(119) == "door");
    CHECK(at(0) == "speaker");

    scene.eyes().forget("speaker");
    scene.wait(0.02f);
    CHECK(scene.target() == "door");
    // Of two that are the same, the one that came last
    scene.eyes().look("window", glm::vec3(1, 1, 4), attention::kHotspot);
    scene.wait(0.02f);
    CHECK(scene.target() == "window");
    scene.eyes().look("door", door, attention::kHotspot); // Not new
    scene.wait(0.02f);
    CHECK(scene.target() == "window");
    CHECK(scene.eyes().targets().size() == 2);
    // What isn't there anymore
    scene.eyes().forget("window");
    scene.registry.destroy(door);
    scene.wait(0.02f);
    CHECK(scene.target().empty());
    scene.eyes().forget();
    CHECK(scene.eyes().targets().empty());
}

TEST_CASE("attention: the head and the eyes end up on the target (#545)") {
    Scene scene;
    Transform& place = scene.registry.get<Transform>(scene.ana);
    place.position = {10, 2, -4};
    place.rotation = about(130, {0, 1, 0});
    const glm::vec3 spots[] = {{0, 1.6f, 1}, {1.5f, 1.6f, 2}, {-2, 0.5f, 2}, {-3, 2.6f, 0.4f}, {2, 3, 1.5f}};
    Pose turned = scene.skeleton.restPose(); // An animation that already moves the back and the head
    turned.local[2].rotation = turned.local[2].rotation * about(12, {1, 0, 1});
    turned.local[5].rotation = turned.local[5].rotation * about(20, {0.3f, 1, 0});
    for (const Pose& animation : {scene.skeleton.restPose(), turned}) {
        for (const glm::vec3& spot : spots) {
            scene.eyes().look("it", glm::vec3(place.localMatrix() * glm::vec4(spot, 1)));
            scene.wait(3.0f);
            const Pose pose = scene.posed(animation);
            for (const char* eye : {"eye_L", "eye_R"}) {
                const glm::vec3 to = spot - placeOf(scene.skeleton, pose, eye);
                const glm::vec2 want =
                    glm::degrees(glm::vec2(std::atan2(to.x, to.z), std::atan2(to.y, std::hypot(to.x, to.z))));
                CAPTURE(spot.x);
                CAPTURE(spot.y);
                CHECK(between(facing(scene.skeleton, pose, eye), want) < 0.5f);
                CHECK(between(facing(scene.skeleton, pose, "mixamo:Head"), want) < 9.0f);
            }
            // The hips and the legs stay
            CHECK(glm::length(facing(scene.skeleton, pose, "Hips")) < 0.01f);
        }
    }
    // The rest of the body follows a little
    scene.eyes().look("it", glm::vec3(place.localMatrix() * glm::vec4(3, 1.68f, 0.08f, 1)));
    scene.wait(3.0f);
    const float chest = facing(scene.skeleton, scene.posed(scene.skeleton.restPose()), "Chest").x;
    CHECK(chest > 5.0f);
    CHECK(chest < 25.0f);
}

TEST_CASE("attention: no joint turns beyond its limit (#545)") {
    Scene scene;
    scene.eyes().reach = {180, 90};
    const glm::vec3 spots[] = {{3, 1.6f, -2}, {-3, 1.6f, -2}, {0, 9, 0.3f}, {0.2f, -4, 0.3f}, {0, 1.6f, -2}};
    for (const glm::vec3& spot : spots) {
        scene.eyes().look("it", spot);
        scene.wait(3.0f);
        const Pose rest = scene.skeleton.restPose(), pose = scene.posed(rest);
        glm::vec2 sum(0.0f);
        for (const Attention::Part& part : scene.eyes().parts) sum += part.limit;
        const glm::vec2 head = facing(scene.skeleton, pose, "mixamo:Head");
        CHECK(std::abs(head.x) <= sum.x + 0.1f);
        CHECK(std::abs(head.y) <= sum.y + 0.1f);
        for (const Attention::Part& part : scene.eyes().parts) {
            const auto i = static_cast<std::size_t>(scene.skeleton.find(part.joint));
            const float turned = glm::degrees(
                glm::angle(glm::normalize(glm::conjugate(rest.local[i].rotation) * pose.local[i].rotation)));
            CHECK(std::min(turned, 360 - turned) <= part.limit.x + part.limit.y + 0.1f);
        }
        for (const char* eye :
             scene.eyes().eyes.empty() ? std::vector<const char*>{} : std::vector<const char*>{"eye_L"}) {
            const auto i = static_cast<std::size_t>(scene.skeleton.find(eye));
            const float turned = glm::degrees(
                glm::angle(glm::normalize(glm::conjugate(rest.local[i].rotation) * pose.local[i].rotation)));
            CHECK(std::min(turned, 360 - turned) <= glm::length(scene.eyes().eyesLimit) + 0.1f);
        }
    }
}

TEST_CASE("attention: the eyes first, then the head, and back slowly (#545)") {
    Scene scene;
    Attention& eyes = scene.eyes();
    eyes.look("a", glm::vec3(0, 1.68f, 3.08f), attention::kIdle);
    scene.wait(3.0f);
    CHECK(eyes.headGaze().weight == doctest::Approx(1.0f).epsilon(0.001));
    eyes.look("b", glm::vec3(3, 1.68f, 3.08f), attention::kHotspot); // 45 degrees to its left
    scene.wait(0.15f);
    CHECK(eyes.eyesGaze().degrees.x > 35.0f);
    CHECK(eyes.headGaze().degrees.x < 20.0f);
    CHECK(eyes.headGaze().degrees.x > 1.0f);
    float before = eyes.headGaze().degrees.x, most = 0.0f;
    for (int i = 0; i < 90; ++i) {
        scene.wait(1.0f / 60);
        CHECK(eyes.headGaze().degrees.x >= before - 0.001f); // Neither beyond nor back
        most = std::max(most, eyes.headGaze().degrees.x - before);
        before = eyes.headGaze().degrees.x;
    }
    CHECK(before == doctest::Approx(45.0f).epsilon(0.01));
    CHECK(most < 5.0f); // No jump, at 60 images per second

    // Without a target, back to the animation: the weight goes, the direction stays
    eyes.forget();
    scene.wait(0.2f);
    CHECK(eyes.headGaze().weight < 1.0f);
    CHECK(eyes.headGaze().weight > 0.3f);
    CHECK(eyes.headGaze().degrees.x == doctest::Approx(before));
    scene.wait(3.0f);
    CHECK(eyes.headGaze().weight == 0.0f);
    const Pose rest = scene.skeleton.restPose(), pose = scene.posed(rest);
    for (std::size_t i = 0; i < rest.local.size(); ++i)
        CHECK(pose.local[i].rotation == rest.local[i].rotation);

    // The same with other steps
    Scene coarse;
    coarse.eyes().look("b", glm::vec3(3, 1.68f, 3.08f));
    updateAttention(coarse.registry, 0.4f);
    Scene fine;
    fine.eyes().look("b", glm::vec3(3, 1.68f, 3.08f));
    fine.wait(0.4f);
    CHECK(coarse.eyes().headGaze().weight == doctest::Approx(fine.eyes().headGaze().weight).epsilon(0.001));
}

TEST_CASE("attention: at the eyes of others, wherever they are (#545)") {
    Scene scene;
    const Entity seat = scene.thing({0, 0, 4});
    const Entity child = scene.registry.create();
    scene.registry.add<Transform>(child).position = {2, 0, 0};
    scene.registry.add<Parent>(child).entity = seat;
    Attention small;
    small.from = {0, 1, 0};
    scene.registry.add<Attention>(child, small);
    const Gaze gaze = gazeAt(scene.registry, scene.ana, {"child", child});
    CHECK(gaze.weight == 1.0f);
    CHECK(gaze.degrees.x == doctest::Approx(glm::degrees(std::atan2(2.0f, 3.92f))));
    CHECK(gaze.degrees.y < -5.0f);
    AttentionTarget hand{"hand", child};
    hand.point = glm::vec3(0, 0.68f + 1.0f, 0);
    CHECK(gazeAt(scene.registry, scene.ana, hand).degrees.y == doctest::Approx(0.0f).epsilon(0.001));
    CHECK(gazeAt(scene.registry, scene.ana, {"nothing"}).weight == 0.0f);
    CHECK(gazeAt(scene.registry, scene.ana, {"itself", kNullEntity, scene.eyes().from}).weight == 0.0f);

    const Entity hat = scene.registry.create();
    scene.registry.add<Parent>(hat).entity = child;
    CHECK(findAttention(scene.registry, hat) == scene.registry.tryGet<Attention>(child));
    CHECK(findAttention(scene.registry, seat) == nullptr);
}

TEST_CASE("attention: a cutscene holds it (#545)") {
    Scene scene;
    scene.eyes().look("it", glm::vec3(0, 1.68f, 3));
    const Gaze there{{30, 5}, 2, 1};
    scene.eyes().hold(there, there);
    scene.wait(1.0f);
    CHECK(scene.eyes().headGaze().degrees == there.degrees);
    CHECK(facing(scene.skeleton, scene.posed(scene.skeleton.restPose()), "eye_L").x ==
          doctest::Approx(30).epsilon(0.05));
    scene.eyes().release();
    scene.wait(0.05f);
    CHECK(scene.eyes().headGaze().degrees.x > 20.0f); // From there
    scene.wait(3.0f);
    CHECK(scene.eyes().headGaze().degrees.x == doctest::Approx(0.0f).epsilon(0.1));

    const Gaze none;
    CHECK(mixGaze(none, there, 0.5f).degrees == there.degrees);
    CHECK(mixGaze(none, there, 0.5f).weight == 0.5f);
    CHECK(mixGaze(there, none, 0.25f).weight == 0.75f);
    CHECK(mixGaze({{10, 0}, 4, 1}, there, 0.5f).degrees == glm::vec2(20, 2.5f));
}

TEST_CASE("attention: eyes that are morph targets (#545)") {
    Scene scene;
    scene.eyes().eyes.clear();
    Face& face = scene.registry.add<Face>(scene.ana);
    face.rig = FaceRig::arkit();
    face.blinkEvery = face.glanceEvery = 0.0f;
    scene.eyes().look("it", glm::vec3(1.5f, 1.68f, 1.6f));
    scene.wait(0.1f);
    updateFaces(scene.registry, 1.0f / 60);
    CHECK(face.gaze.x > 10.0f); // The head isn't there yet
    const auto weight = [&](const char* name) {
        for (const MorphPlay& morph : scene.registry.get<AnimationOverlay>(scene.ana).morphs)
            if (morph.target == name) return morph.weight;
        return 0.0f;
    };
    CHECK(weight("eyeLookOutLeft") > 0.3f);
    CHECK(weight("eyeLookInRight") == weight("eyeLookOutLeft"));
    CHECK(weight("eyeLookInLeft") == 0.0f);
    scene.wait(3.0f);
    CHECK(std::abs(face.gaze.x) < 1.0f); // The head does it all
    scene.eyes().forget();
    scene.wait(3.0f);
    CHECK(face.gaze == glm::vec2(0));
    face.gaze = {7, 0}; // And then it is the game's
    scene.wait(0.1f);
    CHECK(face.gaze.x == 7.0f);

    std::string error;
    const std::optional<FaceRig> read = FaceRig::parse(json::write(face.rig.toJson()), &error);
    REQUIRE(read);
    CHECK(read->look.left == face.rig.look.left);
    CHECK(read->look.down == face.rig.look.down);
    CHECK_FALSE(FaceRig::parse(R"({"format": "mge-face", "look": {"degrees": 0}})", &error));
    CHECK(error.find("/look/degrees") != std::string::npos);
    CHECK_FALSE(FaceRig::parse(R"({"format": "mge-face", "look": {"back": []}})", &error));
}
