#include <doctest/doctest.h>

#include <mge/core/anim/Animator.h>
#include <mge/core/anim/Morph.h>
#include <mge/core/ecs/Registry.h>

#include <memory>

using namespace mge;

TEST_CASE("Morph: applyMorphTargets adds weighted deltas and renormalises normals (#368)") {
    std::vector<glm::vec3> positions = {{0, 0, 0}, {1, 0, 0}};
    std::vector<glm::vec3> normals = {{0, 1, 0}, {0, 1, 0}};
    std::vector<MorphTarget> targets(2);
    targets[0].positions = {{0, 1, 0}, {0, 2, 0}};
    targets[1].positions = {{1, 0, 0}, {0, 0, 0}};
    targets[1].normals = {{1, -1, 0}, {0, 0, 0}};
    applyMorphTargets(positions, normals, targets, {0.5f, 1.0f});
    CHECK(positions[0] == glm::vec3(1.0f, 0.5f, 0.0f));
    CHECK(positions[1] == glm::vec3(1.0f, 1.0f, 0.0f));
    CHECK(normals[0] == glm::vec3(1.0f, 0.0f, 0.0f));
    CHECK(normals[1] == glm::vec3(0.0f, 1.0f, 0.0f));
}

TEST_CASE("Morph: selectMorphTargets keeps the 8 largest |weights| (#368)") {
    const std::vector<float> weights = {0.1f, 0.0f, -0.9f, 0.5f, 0.2f, 0.3f, 0.05f, 0.6f, 0.7f, 0.15f, 0.25f};
    std::uint32_t indices[8];
    float values[8];
    const int count = selectMorphTargets(weights, indices, values);
    REQUIRE(count == 8);
    CHECK(indices[0] == 2);
    CHECK(values[0] == doctest::Approx(-0.9f));
    CHECK(indices[1] == 8);
    CHECK(indices[2] == 7);
    CHECK(indices[3] == 3);
    // 0.1, 0.05 and 0 are dropped
    for (int i = 0; i < count; ++i) CHECK(std::abs(values[i]) >= 0.15f);
    CHECK(selectMorphTargets({0.0f, 0.0f}, indices, values) == 0);
    CHECK(selectMorphTargets({0.3f, 0.4f}, indices, values, 1) == 1);
    CHECK(indices[0] == 1);
}

TEST_CASE("Morph: weight channels sample step, linear and cubic keys (#368)") {
    MorphChannel linear;
    linear.node = 3;
    linear.targetCount = 2;
    linear.times = {0.0f, 1.0f};
    linear.values = {0.0f, 1.0f, 1.0f, 0.0f}; // key 0: (0, 1), key 1: (1, 0)
    std::vector<float> w(2, -1.0f);
    sampleMorphChannel(linear, 0.25f, w);
    CHECK(w[0] == doctest::Approx(0.25f));
    CHECK(w[1] == doctest::Approx(0.75f));
    sampleMorphChannel(linear, 5.0f, w);
    CHECK(w[0] == doctest::Approx(1.0f));

    MorphChannel step = linear;
    step.interpolation = AnimationInterpolation::Step;
    sampleMorphChannel(step, 0.9f, w);
    CHECK(w[0] == doctest::Approx(0.0f));

    MorphChannel cubic = linear;
    cubic.interpolation = AnimationInterpolation::CubicSpline;
    // Per key: in-tangents (2), values (2), out-tangents (2); zero tangents = smoothstep
    cubic.values = {0, 0, 0.0f, 1.0f, 0, 0, 0, 0, 1.0f, 0.0f, 0, 0};
    sampleMorphChannel(cubic, 0.5f, w);
    CHECK(w[0] == doctest::Approx(0.5f));
    sampleMorphChannel(cubic, 0.25f, w);
    CHECK(w[0] == doctest::Approx(0.15625f)); // 3u² − 2u³

    MorphClip clip;
    clip.duration = 1.0f;
    clip.channels.push_back(linear);
    CHECK(sampleMorphClip(clip, 3, 1.25f, true, w));
    CHECK(w[0] == doctest::Approx(0.25f));
    CHECK_FALSE(sampleMorphClip(clip, 4, 0.5f, true, w));
}

TEST_CASE("Morph: setMorphWeight by name and Animator-driven weights with crossfade (#368)") {
    Registry registry;
    const Entity e = registry.create();
    CHECK_FALSE(setMorphWeight(registry, e, "smile", 1.0f));
    registry.add<MorphWeights>(e, MorphWeights{{"smile", "blink"}, {0.0f, 0.0f}, 0});
    CHECK(setMorphWeight(registry, e, "blink", 0.8f));
    CHECK_FALSE(setMorphWeight(registry, e, "frown", 1.0f));
    CHECK(registry.get<MorphWeights>(e).weights[1] == doctest::Approx(0.8f));

    // Two clips: "open" holds weight 0 at 1, "closed" at 0
    std::vector<MorphClip> clips(2);
    for (int c = 0; c < 2; ++c) {
        MorphChannel ch;
        ch.node = 0;
        ch.targetCount = 1;
        ch.times = {0.0f};
        ch.values = {c == 0 ? 1.0f : 0.0f};
        clips[std::size_t(c)].channels.push_back(ch);
    }
    auto controller = std::make_shared<AnimatorController>();
    controller->addParameter("closed", AnimatorParameterType::Bool);
    AnimatorLayer& layer = controller->layers[std::size_t(controller->addLayer("base"))];
    AnimatorState open;
    open.name = "open";
    open.clip = 0;
    AnimatorState closed;
    closed.name = "closed";
    closed.clip = 1;
    const int openState = layer.addState(open);
    const int closedState = layer.addState(closed);
    AnimatorTransition toClosed;
    toClosed.from = openState;
    toClosed.to = closedState;
    toClosed.duration = 1.0f;
    toClosed.conditions.push_back({"closed", AnimatorConditionOp::IsTrue, 0.0f});
    layer.transitions.push_back(toClosed);

    Animator animator(controller);
    std::vector<float> weights(1, -1.0f);
    animator.update(0.0f);
    CHECK(evaluateMorphAnimator(animator, clips, 0, weights));
    CHECK(weights[0] == doctest::Approx(1.0f));
    CHECK_FALSE(evaluateMorphAnimator(animator, clips, 5, weights));
    animator.setBool("closed", true);
    animator.update(0.0f);
    animator.update(0.25f); // A quarter into the crossfade
    weights[0] = -1.0f;
    CHECK(evaluateMorphAnimator(animator, clips, 0, weights));
    CHECK(weights[0] == doctest::Approx(1.0f - animator.layer().weight()));
    CHECK(weights[0] < 1.0f);
    CHECK(weights[0] > 0.0f);
}
