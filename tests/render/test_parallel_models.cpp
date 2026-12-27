// updateSkinnedModels and RenderQueue::cull give the same with several threads (#497). No GPU needed.
#include <doctest/doctest.h>
#include <mge/core/Allocations.h>
#include <mge/core/Jobs.h>
#include <mge/core/Random.h>
#include <mge/core/anim/AnimatorPose.h>
#include <mge/core/anim/Ik.h>
#include <mge/core/anim/Overlay.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/math/Geometry.h>
#include <mge/core/math/OcclusionBuffer.h>
#include <mge/graphics/GpuModel.h>
#include <mge/graphics/RenderQueue.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <memory>
#include <thread>
#include <vector>

using namespace mge;

namespace {
    constexpr int kJoints = 6;

    AnimationClip swing(const char* name, float angle, float duration) {
        AnimationClip clip;
        clip.name = name;
        clip.duration = duration;
        for (int joint = 0; joint < kJoints; ++joint) {
            const glm::quat to = glm::angleAxis(angle, glm::vec3(0.0f, 0.0f, 1.0f));
            AnimationChannel channel;
            channel.joint = joint;
            channel.path = AnimationPath::Rotation;
            channel.times = {0.0f, duration * 0.5f, duration};
            channel.values = {{0, 0, 0, 1}, {to.x, to.y, to.z, to.w}, {0, 0, 0, 1}};
            clip.channels.push_back(channel);
        }
        return clip;
    }

    // A chain of joints with three clips, and a clip for the two morph targets of node 0
    GpuModel chainModel() {
        std::vector<Joint> joints;
        for (int joint = 0; joint < kJoints; ++joint) {
            Transform rest;
            rest.position = {0.0f, joint == 0 ? 0.0f : 0.5f, 0.0f};
            joints.push_back({"joint" + std::to_string(joint), joint - 1, rest, glm::mat4(1.0f)});
        }
        GpuModel model;
        GpuModelSkin skin;
        skin.skeleton = Skeleton(joints);
        skin.clips = {swing("Idle", 0.1f, 1.0f), swing("Walk", 0.5f, 1.0f), swing("Run", 0.9f, 0.6f)};
        model.skins.push_back(skin);
        MorphClip smile;
        smile.duration = 1.0f;
        smile.channels.push_back({0, 2, AnimationInterpolation::Linear, {0.0f, 1.0f}, {0, 1, 1, 0}});
        model.morphClips = {smile, smile, smile};
        return model;
    }

    std::shared_ptr<const AnimatorController> makeController(const Skeleton& skeleton) {
        auto controller = std::make_shared<AnimatorController>();
        controller->addParameter("speed", AnimatorParameterType::Float);
        const int legs = controller->addLayer("Legs");
        AnimatorState moving;
        moving.name = "Moving";
        moving.blendSpace = {"speed", {{0.0f, 0}, {1.0f, 1}, {2.0f, 2}}};
        controller->layers[static_cast<std::size_t>(legs)].addState(moving);
        const int arms = controller->addLayer("Arms");
        AnimatorLayer& layer = controller->layers[static_cast<std::size_t>(arms)];
        layer.jointWeights = maskFromJoint(skeleton, 3);
        AnimatorState one, other;
        one.name = "One";
        one.clip = 1;
        other.name = "Other";
        other.clip = 2;
        const int first = layer.addState(one);
        const int second = layer.addState(other);
        layer.addTransition(first, second, 0.3f).exitTime = 0.5f;
        layer.addTransition(second, first, 0.3f).exitTime = 0.5f;
        return controller;
    }

    // Characters of every kind: animators, players, only at rest, with IK, probes and morph targets
    std::vector<Entity> addCharacters(Registry& registry, const GpuModel& model, const GroundProbe& probe) {
        const std::shared_ptr<const AnimatorController> controller =
            makeController(model.skins.at(0).skeleton);
        Pcg32 rng(497);
        std::vector<Entity> characters;
        for (int i = 0; i < 240; ++i) {
            const Entity e = registry.create();
            characters.push_back(e);
            SkinnedModelComponent skinned;
            skinned.model = &model;
            skinned.skinIndex = i % 40 == 39 ? 5 : 0; // Some don't have it
            registry.add<SkinnedModelComponent>(e, skinned);
            if (i % 3 == 0) {
                registry.add<Animator>(e, Animator(controller)).setFloat("speed", rng.nextFloat01() * 2.0f);
            } else if (i % 3 == 1) {
                registry.add<AnimationPlayer>(e, AnimationPlayer{i % 4, rng.nextFloat01(), 1.0f, true});
            }
            if (i % 4 == 0) {
                IkConstraints ik;
                const glm::vec3 target(rng.nextFloat01(), rng.nextFloat01(), 0.5f);
                ik.twoBone.push_back({0, 1, 2, target, {0.0f, 0.0f, 1.0f}, 0.7f});
                ik.fabrik.push_back({{2, 3, 4, 5}, target, 0.5f, {}});
                ik.lookAt.push_back({5, target, {}});
                if (i % 8 == 0) ik.feet.push_back({0, {{0, 1, 2}}, probe, {}});
                registry.add<IkConstraints>(e, ik);
            }
            if (i % 6 == 0) {
                AnimationOverlay& over = registry.add<AnimationOverlay>(e);
                over.play({"Run", rng.nextFloat01(), true, 0.6f, "joint2", OverlaySource::Gesture});
                over.set({"b", 1.0f, 0.5f, OverlaySource::Speech});
            }
            if (i % 5 == 0) registry.add<MorphWeights>(e, MorphWeights{{"a", "b"}, {0.0f, 0.0f}, 0});
        }
        return characters;
    }
}

TEST_CASE("Skinned models: the same poses with several threads, and probes on the calling one (#497)") {
    const GpuModel model = chainModel();
    JobSystem jobs(3);
    const std::thread::id here = std::this_thread::get_id();
    int probes = 0;
    bool probedHere = true;
    const GroundProbe probe = [&](const glm::vec3& from, const glm::vec3&, glm::vec3& point, glm::vec3&) {
        probedHere = probedHere && std::this_thread::get_id() == here;
        probes++;
        point = {from.x, 0.1f, from.z};
        return true;
    };
    Registry serial, parallel;
    const std::vector<Entity> characters = addCharacters(serial, model, probe);
    addCharacters(parallel, model, probe);
    for (int frame = 0; frame < 40; ++frame) {
        for (Registry* const registry : {&serial, &parallel})
            registry->each<Animator>([](Entity, Animator& animator) { animator.update(1.0f / 30.0f); });
        updateSkinnedModels(serial, 1.0f / 30.0f);
        updateSkinnedModels(parallel, 1.0f / 30.0f, &jobs);
        bool same = true;
        for (const Entity e : characters) {
            const SkinnedModelComponent& a = serial.get<SkinnedModelComponent>(e);
            const SkinnedModelComponent& b = parallel.get<SkinnedModelComponent>(e);
            same = same && a.skin == b.skin && a.skin.size() == (a.skinIndex == 0 ? kJoints : 0u);
            if (const AnimationPlayer* player = serial.tryGet<AnimationPlayer>(e))
                same = same && player->time == parallel.get<AnimationPlayer>(e).time;
            if (const MorphWeights* morph = serial.tryGet<MorphWeights>(e))
                same = same && morph->weights == parallel.get<MorphWeights>(e).weights;
        }
        REQUIRE(same);
    }
    CHECK(probes > 0);
    CHECK(probedHere);
    CHECK(parallel.get<MorphWeights>(characters.at(10)).weights.at(0) > 0.0f);
}

TEST_CASE("Skinned models: an overlay on the root goes over what they play (#541)") {
    const GpuModel model = chainModel();
    Registry registry;
    const Entity root = registry.create(), body = registry.create(), face = registry.create();
    registry.add<Parent>(body, Parent{root});
    registry.add<Parent>(face, Parent{root});
    SkinnedModelComponent skinned;
    skinned.model = &model;
    skinned.skinIndex = 0;
    registry.add<SkinnedModelComponent>(body, skinned);
    registry.add<SkinnedModelComponent>(face, skinned);
    registry.add<AnimationPlayer>(body, AnimationPlayer{0, 0.5f, 0.0f, true}); // Idle, at its widest
    registry.add<MorphWeights>(face, MorphWeights{{"a", "b"}, {0.25f, 0.0f}, 0});
    AnimationOverlay& over = registry.add<AnimationOverlay>(root);
    over.play({"Walk", 0.5f, false, 1.0f, "joint3"});
    over.set({"b", 1.0f});
    updateSkinnedModels(registry, 0.0f);
    const auto angle = [&](Entity entity, std::size_t joint) {
        return glm::angle(registry.get<SkinnedModelComponent>(entity).pose.local.at(joint).rotation);
    };
    CHECK(angle(body, 2) == doctest::Approx(0.1f));
    CHECK(angle(body, 3) == doctest::Approx(0.5f));
    CHECK(angle(body, 5) == doctest::Approx(0.5f));
    CHECK(angle(face, 2) == doctest::Approx(0.0f)); // At rest, without an animator
    CHECK(angle(face, 4) == doctest::Approx(0.5f));
    CHECK(registry.get<MorphWeights>(face).weights == std::vector<float>{0.25f, 1.0f});

    registry.get<AnimationOverlay>(root).clear(OverlaySource::Game);
    updateSkinnedModels(registry, 0.0f);
    CHECK(angle(body, 3) == doctest::Approx(0.1f));
    CHECK(angle(face, 4) == doctest::Approx(0.0f));
    CHECK(registry.get<MorphWeights>(face).weights == std::vector<float>{0.25f, 0.0f});
}

TEST_CASE("Skinned models: allocate nothing once warm (#497)") {
    if (!countsAllocations()) return;
    const GpuModel model = chainModel();
    Registry registry;
    addCharacters(registry, model, [](const glm::vec3&, const glm::vec3&, glm::vec3& point, glm::vec3&) {
        point = glm::vec3(0.0f);
        return true;
    });
    std::uint64_t before = 0;
    for (int frame = 0; frame < 120; ++frame) {
        if (frame == 60) before = threadAllocations().count;
        registry.each<Animator>([](Entity, Animator& animator) { animator.update(1.0f / 30.0f); });
        updateSkinnedModels(registry, 1.0f / 30.0f);
    }
    CHECK(threadAllocations().count - before == 0);
}

TEST_CASE("RenderQueue: cull keeps the same items, in order, with several threads (#497)") {
    const glm::mat4 viewProjection = glm::perspectiveRH_ZO(1.0f, 1.5f, 0.1f, 200.0f) *
                                     glm::lookAt(glm::vec3(0, 2, 10), glm::vec3(0, 2, 0), glm::vec3(0, 1, 0));
    const Frustum frustum = Frustum::fromViewProjection(viewProjection);
    OcclusionBuffer occlusion;
    occlusion.begin(viewProjection);
    occlusion.addOccluder(Aabb({-6.0f, -1.0f, 1.0f}, {2.0f, 6.0f, 2.0f}));
    occlusion.finish();

    GpuMesh known, unknown; // Never drawn
    known.indexCount = unknown.indexCount = 3;
    known.boundsCenter = {0.0f, 0.5f, 0.0f};
    known.boundsRadius = 0.5f;
    Pcg32 rng(8);
    RenderQueue all;
    for (int i = 0; i < 3000; ++i) {
        const glm::vec3 at(rng.nextFloat01() * 80.0f - 40.0f, rng.nextFloat01() * 4.0f,
                           rng.nextFloat01() * 100.0f - 80.0f);
        DrawItem item;
        item.mesh = i % 40 == 0 ? &unknown : &known;
        item.model = glm::translate(glm::mat4(1.0f), at);
        item.center = {static_cast<float>(i), 0.0f, 0.0f}; // To tell them apart
        all.add(item);
    }
    std::vector<float> expected;
    for (const DrawItem& item : all.items()) {
        const Sphere bounds{glm::vec3(item.model[3]) + known.boundsCenter, known.boundsRadius};
        if (item.mesh == &unknown || (frustum.intersects(bounds) && occlusion.isVisible(bounds)))
            expected.push_back(item.center.x);
    }
    CHECK(expected.size() > 200);
    CHECK(expected.size() < 2000);

    JobSystem jobs(3);
    for (JobSystem* const threads : {static_cast<JobSystem*>(nullptr), &jobs}) {
        RenderQueue queue = all;
        CHECK(queue.cull(&frustum, &occlusion, threads) == all.size() - expected.size());
        std::vector<float> kept;
        for (const DrawItem& item : queue.items()) kept.push_back(item.center.x);
        CHECK(kept == expected);
    }
}
