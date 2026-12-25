#include <doctest/doctest.h>
#include <mge/core/anim/Animator.h>
#include <mge/core/anim/RootMotion.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/physics/CharacterController.h>
#include <mge/physics/GridQuery.h>
#include <mge/physics/RootMotionSystem.h>

#include <cmath>
#include <memory>
#include <vector>

#include <glm/gtc/quaternion.hpp>

using namespace mge;

namespace {
    // Root joint 0 walks `distance` along +Z over `duration` seconds and turns `turn` radians about +Y
    std::vector<AnimationClip> walkClips(float duration, float distance, float turn = 0.0f) {
        AnimationClip clip;
        AnimationChannel move;
        move.joint = 0;
        move.path = AnimationPath::Translation;
        move.times = {0.0f, duration};
        move.values = {glm::vec4(0.0f), glm::vec4(0.0f, 0.0f, distance, 0.0f)};
        clip.channels.push_back(move);
        if (turn != 0.0f) {
            AnimationChannel rotate;
            rotate.joint = 0;
            rotate.path = AnimationPath::Rotation;
            rotate.times = {0.0f, duration};
            const glm::quat q = glm::angleAxis(turn, glm::vec3(0.0f, 1.0f, 0.0f));
            rotate.values = {glm::vec4(0, 0, 0, 1), glm::vec4(q.x, q.y, q.z, q.w)};
            clip.channels.push_back(rotate);
        }
        clip.computeDuration();
        return {clip};
    }

    std::shared_ptr<AnimatorController> oneState(float duration, bool loop) {
        auto c = std::make_shared<AnimatorController>();
        AnimatorState walk;
        walk.name = "walk";
        walk.duration = duration;
        walk.loop = loop;
        walk.clip = 0;
        c->layers[std::size_t(c->addLayer("base"))].addState(walk);
        return c;
    }

    // Floor below y = 0, and a wall from z = wallZ on (if > 0)
    SolidQuery floorAndWall(int wallZ) {
        return [wallZ](const glm::ivec3& block) { return block.y < 0 || (wallZ > 0 && block.z >= wallZ); };
    }

    // Runs `seconds` of fixed steps of dt with a root-motion character; returns its feet position
    glm::vec3 simulate(const std::vector<AnimationClip>& clips, float clipDuration, bool loop, float seconds,
                       float dt, int wallZ, float yaw = 90.0f,
                       RootMotionMode mode = RootMotionMode::Translation, float* finalYaw = nullptr) {
        World world;
        addAnimatorSystem(world);
        addRootMotionSystem(world);
        addCharacterSystem(world, floorAndWall(wallZ));
        Registry& registry = world.registry();
        const Entity e = registry.create();
        registry.add<Transform>(e).position = {0.5f, 0.0f, 0.5f};
        CharacterController& controller = registry.add<CharacterController>(e);
        controller.yaw = yaw; // 90 = looking along +Z
        controller.grounded = true;
        registry.add<Animator>(e, oneState(clipDuration, loop));
        RootMotion& rootMotion = registry.add<RootMotion>(e);
        rootMotion.clips = &clips;
        rootMotion.mode = mode;
        const int steps = static_cast<int>(std::lround(seconds / dt));
        for (int i = 0; i < steps; ++i) world.run(SystemPhase::Fixed, dt);
        if (finalYaw) *finalYaw = registry.get<CharacterController>(e).yaw;
        return registry.get<Transform>(e).position;
    }
} // namespace

TEST_CASE("Root motion: a clip walking 1 m forward moves the controller 1 m on a flat floor (#371)") {
    const std::vector<AnimationClip> clips = walkClips(1.0f, 1.0f);
    const glm::vec3 feet = simulate(clips, 1.0f, false, 1.5f, 1.0f / 60.0f, 0);
    CHECK(feet.z == doctest::Approx(1.5f).epsilon(1e-3)); // 0.5 + 1 m, then the one-shot clip stops
    CHECK(feet.x == doctest::Approx(0.5f).epsilon(1e-4));
    CHECK(feet.y == doctest::Approx(0.0f).epsilon(1e-3));
}

TEST_CASE("Root motion: turned to the controller's facing, stops at a wall") {
    const std::vector<AnimationClip> clips = walkClips(1.0f, 1.0f);
    // Facing -X (yaw 180): the clip's +Z becomes -X
    const glm::vec3 sideways = simulate(clips, 1.0f, false, 1.0f, 1.0f / 60.0f, 0, 180.0f);
    CHECK(sideways.x == doctest::Approx(-0.5f).epsilon(1e-3));
    CHECK(sideways.z == doctest::Approx(0.5f).epsilon(1e-3));

    // A looping walk of 1 m/s for 5 s against a wall at z = 3: stops at the wall face minus the half extent
    const glm::vec3 blocked = simulate(clips, 1.0f, true, 5.0f, 1.0f / 60.0f, 3);
    CHECK(blocked.z == doctest::Approx(3.0f - 0.3f).epsilon(1e-2));
}

TEST_CASE("Root motion: independent of the fixed step rate") {
    const std::vector<AnimationClip> clips = walkClips(1.0f, 2.0f);
    const glm::vec3 a = simulate(clips, 1.0f, true, 2.0f, 1.0f / 30.0f, 0);
    const glm::vec3 b = simulate(clips, 1.0f, true, 2.0f, 1.0f / 120.0f, 0);
    CHECK(a.z == doctest::Approx(4.5f).epsilon(1e-3)); // loops keep moving forward: 2 m/s for 2 s
    CHECK(b.z == doctest::Approx(a.z).epsilon(1e-3));
}

TEST_CASE("Root motion: TranslationAndRotation turns the controller, Off does nothing") {
    const std::vector<AnimationClip> clips = walkClips(1.0f, 0.0f, glm::radians(90.0f));
    float yaw = 0.0f;
    simulate(clips, 1.0f, false, 1.0f, 1.0f / 60.0f, 0, 90.0f, RootMotionMode::TranslationAndRotation, &yaw);
    CHECK(yaw == doctest::Approx(0.0f).epsilon(1e-2)); // +Z turned 90° counter-clockwise → +X: yaw 90 → 0

    const std::vector<AnimationClip> walk = walkClips(1.0f, 1.0f);
    const glm::vec3 off = simulate(walk, 1.0f, false, 1.0f, 1.0f / 60.0f, 0, 90.0f, RootMotionMode::Off);
    CHECK(off.z == doctest::Approx(0.5f));
}
