// Animator state machine (#202): transitions, crossfades, triggers, events, root motion, determinism.
#include <doctest/doctest.h>
#include <mge/core/2d/SpriteSheet.h>
#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Animator.h>
#include <mge/core/anim/AnimatorPose.h>
#include <mge/core/ecs/World.h>

#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace mge;

namespace {
    AnimatorState state(std::string name, float duration, bool loop,
                        std::vector<AnimatorEventMarker> events = {}) {
        AnimatorState s;
        s.name = std::move(name);
        s.duration = duration;
        s.loop = loop;
        s.events = std::move(events);
        return s;
    }

    // idle (loop) ⇄ walk (loop, footsteps at 0.25 and 0.75) on "speed"; "jump" trigger from any state
    std::shared_ptr<AnimatorController> locomotion() {
        auto c = std::make_shared<AnimatorController>();
        c->addParameter("speed", AnimatorParameterType::Float);
        c->addParameter("jump", AnimatorParameterType::Trigger);
        c->addParameter("grounded", AnimatorParameterType::Bool);
        AnimatorLayer& base = c->layers[std::size_t(c->addLayer("base"))];
        const int idle = base.addState(state("idle", 2.0f, true));
        const int walk = base.addState(state("walk", 1.0f, true, {{0.25f, "footstep"}, {0.75f, "footstep"}}));
        const int jump = base.addState(state("jump", 0.5f, false, {{0.0f, "takeoff"}}));
        base.addTransition(idle, walk, 0.2f).conditions = {{"speed", AnimatorConditionOp::Greater, 0.1f}};
        base.addTransition(walk, idle, 0.2f).conditions = {{"speed", AnimatorConditionOp::Less, 0.1f}};
        base.addTransition(-1, jump, 0.0f).conditions = {{"jump", AnimatorConditionOp::IsTrue, 0.0f}};
        AnimatorTransition& land = base.addTransition(jump, idle, 0.1f);
        land.exitTime = 1.0f;
        land.conditions = {{"grounded", AnimatorConditionOp::IsTrue, 0.0f}};
        return c;
    }

    int countEvents(const Animator& a, const std::string& name) {
        int n = 0;
        for (const AnimationEvent& e : a.events()) n += e.name == name ? 1 : 0;
        return n;
    }
} // namespace

TEST_CASE("Animator: float condition starts a crossfade whose weight ramps over its duration") {
    Animator a(locomotion());
    REQUIRE(a.valid());
    CHECK(a.currentState() == 0);
    a.update(0.5f);
    CHECK(a.currentState() == 0); // speed 0: stays idle
    a.setFloat("speed", 2.0f);
    a.update(0.1f); // Transition taken at the end of this step
    CHECK(a.currentState() == 1);
    CHECK(a.layer().inTransition());
    CHECK(a.layer().previousState == 0);
    CHECK(a.layer().weight() == 0.0f);
    a.update(0.05f);
    CHECK(a.layer().weight() == doctest::Approx(0.25f));
    a.update(0.1f);
    CHECK(a.layer().weight() == doctest::Approx(0.75f));
    a.update(0.05f);
    CHECK_FALSE(a.layer().inTransition());
    CHECK(a.layer().weight() == 1.0f);
    CHECK(a.layer().time == doctest::Approx(0.2f));
}

TEST_CASE("Animator: events fire once per crossing, across loops and with large steps") {
    auto c = locomotion();
    Animator big(c);
    big.play(0, 1);   // walk
    big.update(3.0f); // Three loops in one step: six footsteps
    CHECK(countEvents(big, "footstep") == 6);

    Animator small(c);
    small.setFloat("speed", 1.0f); // Keep walking
    small.play(0, 1);
    int total = 0;
    for (int i = 0; i < 180; ++i) {
        small.update(1.0f / 60.0f);
        total += countEvents(small, "footstep");
    }
    CHECK(total == 6);
    CHECK(small.layer().time == doctest::Approx(3.0f));

    // Exactly on a marker: [from, to) — fires at the step that starts there, not twice
    Animator exact(c);
    exact.setFloat("speed", 1.0f);
    exact.play(0, 1);
    exact.update(0.25f);
    CHECK(countEvents(exact, "footstep") == 0);
    exact.update(0.25f);
    CHECK(countEvents(exact, "footstep") == 1);
    exact.update(0.25f);
    CHECK(countEvents(exact, "footstep") == 0);
    exact.update(0.25f);
    CHECK(countEvents(exact, "footstep") == 1);
}

TEST_CASE("Animator: triggers are consumed by the transition that uses them; exit time waits for the clip") {
    Animator a(locomotion());
    a.setTrigger("jump");
    CHECK(a.getBool("jump"));
    a.update(1.0f / 60.0f);
    CHECK(a.currentState() == 2);
    CHECK_FALSE(a.getBool("jump"));        // Consumed
    CHECK_FALSE(a.layer().inTransition()); // Duration 0: a cut
    a.update(1.0f / 60.0f);
    CHECK(countEvents(a, "takeoff") == 1); // Marker at 0 fires on the state's first step

    // Any-state transitions never restart the state they lead to
    a.setTrigger("jump");
    a.update(0.1f);
    CHECK(a.currentState() == 2);
    CHECK(a.getBool("jump")); // Not consumed: nothing used it

    // Landing needs the clip to finish (exit time 1) and grounded
    a.resetTrigger("jump");
    a.update(1.0f); // Clamped at the end of the one-shot clip
    CHECK(a.finished());
    CHECK(a.layer().time == 0.5f);
    CHECK(a.currentState() == 2); // Not grounded yet
    a.setBool("grounded", true);
    a.update(0.0f);
    CHECK(a.currentState() == 0);
}

TEST_CASE("Animator: same inputs give the same states and events (determinism)") {
    auto c = locomotion();
    Animator a(c);
    Animator b(c);
    std::vector<AnimationEvent> eventsA;
    std::vector<AnimationEvent> eventsB;
    for (int i = 0; i < 600; ++i) {
        const float speed = (i / 90) % 2 == 0 ? 1.5f : 0.0f;
        for (Animator* x : {&a, &b}) {
            x->setFloat("speed", speed);
            if (i % 200 == 150) x->setTrigger("jump");
            x->setBool("grounded", true);
            x->update(1.0f / 60.0f);
        }
        eventsA.insert(eventsA.end(), a.events().begin(), a.events().end());
        eventsB.insert(eventsB.end(), b.events().begin(), b.events().end());
        REQUIRE(a == b);
    }
    CHECK(eventsA == eventsB);
    CHECK(eventsA.size() > 10);
}

TEST_CASE("Animator: light → light → heavy combo with buffered input and event-driven hit windows") {
    auto c = std::make_shared<AnimatorController>();
    c->addParameter("attack", AnimatorParameterType::Trigger);
    AnimatorLayer& layer = c->layers[std::size_t(c->addLayer("combat"))];
    const std::vector<AnimatorEventMarker> hits = {{0.15f, "hit_start"}, {0.30f, "hit_end"}};
    const int idle = layer.addState(state("idle", 1.0f, true));
    const int light1 = layer.addState(state("light1", 0.5f, false, hits));
    const int light2 = layer.addState(state("light2", 0.5f, false, hits));
    const int heavy = layer.addState(state("heavy", 0.8f, false, {{0.4f, "hit_start"}, {0.55f, "hit_end"}}));
    const AnimatorCondition attack{"attack", AnimatorConditionOp::IsTrue, 0.0f};
    layer.addTransition(idle, light1, 0.05f).conditions = {attack};
    // Chain windows: from 60 % of the swing; an earlier press waits (the trigger stays set = buffered)
    AnimatorTransition& toLight2 = layer.addTransition(light1, light2, 0.05f);
    toLight2.exitTime = 0.6f;
    toLight2.conditions = {attack};
    AnimatorTransition& toHeavy = layer.addTransition(light2, heavy, 0.05f);
    toHeavy.exitTime = 0.6f;
    toHeavy.conditions = {attack};
    for (int s : {light1, light2, heavy}) layer.addTransition(s, idle, 0.1f).exitTime = 1.0f;

    Animator a(c);
    const float dt = 1.0f / 60.0f;
    std::vector<int> visited;           // Distinct states after each update
    std::vector<std::string> hitStates; // State that was dealing damage when each hit window opened
    bool hitboxActive = false;
    int hitFrames = 0;
    for (int frame = 0; frame < 150; ++frame) {
        if (frame == 0 || frame == 6 || frame == 40) a.setTrigger("attack"); // 0 s, 0.1 s (early), 0.67 s
        a.update(dt);
        for (const AnimationEvent& e : a.events()) {
            if (e.name == "hit_start") {
                hitboxActive = true;
                hitStates.push_back(layer.states[std::size_t(e.state)].name);
            }
            if (e.name == "hit_end") hitboxActive = false;
        }
        hitFrames += hitboxActive ? 1 : 0;
        if (visited.empty() || visited.back() != a.currentState()) visited.push_back(a.currentState());
    }
    INFO("visited: " << [&] {
        std::string out;
        for (int v : visited) out += std::to_string(v) + " ";
        return out;
    }());
    // Frame 0 already starts the first swing
    CHECK(visited == std::vector<int>{light1, light2, heavy, idle});
    CHECK(hitStates == std::vector<std::string>{"light1", "light2", "heavy"});
    CHECK_FALSE(hitboxActive);
    // 0.15 s per window = 9 frames at 60 Hz, give or take one frame for where the step edges fall
    CHECK(hitFrames >= 3 * 8);
    CHECK(hitFrames <= 3 * 10);
    CHECK_FALSE(a.getBool("attack")); // Every press was used
}

TEST_CASE("Animator drives sprite-sheet animations through AnimatorState::clip") {
    const std::vector<SpriteAnimation> sprites = {
        {"idle", {0, 1}, {0.5f, 0.5f}, AnimationMode::Loop},
        {"run", {4, 5, 6, 7}, {0.1f, 0.1f, 0.1f, 0.1f}, AnimationMode::Loop},
    };
    auto c = locomotion();
    c->layers[0].states[0].clip = 0; // idle → sprites[0]
    c->layers[0].states[1].clip = 1; // walk → sprites[1]
    Animator animator(c);
    SpriteAnimator sprite;
    const auto sync = [&] {
        const int clip = animator.currentStateDesc().clip;
        if (clip >= 0) sprite.play(&sprites[std::size_t(clip)]);
    };
    sync();
    CHECK(sprite.frame() == 0);
    animator.setFloat("speed", 3.0f);
    for (int i = 0; i < 9; ++i) { // 0.15 s
        animator.update(1.0f / 60.0f);
        sync();
        sprite.update(1.0f / 60.0f);
    }
    CHECK(sprite.current() == &sprites[1]);
    CHECK(sprite.frame() == 5); // 0.133 s into "run" (switched after the first step): second frame
}

TEST_CASE("rootMotionDelta: translation moved between two clip times, including loop wraps") {
    AnimationClip walk;
    AnimationChannel root;
    root.joint = 0;
    root.path = AnimationPath::Translation;
    root.times = {0.0f, 1.0f};
    root.values = {{0, 0, 0, 0}, {0, 0, 2, 0}}; // 2 m forward per cycle
    walk.channels.push_back(root);
    walk.computeDuration();
    CHECK(rootMotionDelta(walk, 0, 0.25f, 0.5f, true).z == doctest::Approx(0.5f));
    CHECK(rootMotionDelta(walk, 0, 0.75f, 1.25f, true).z == doctest::Approx(1.0f)); // Across the wrap
    CHECK(rootMotionDelta(walk, 0, 0.0f, 3.0f, true).z == doctest::Approx(6.0f));
    CHECK(rootMotionDelta(walk, 0, 0.5f, 3.0f, false).z == doctest::Approx(1.0f)); // One-shot clamps
    CHECK(rootMotionDelta(walk, 1, 0.0f, 1.0f, true) == glm::vec3(0.0f));
}

TEST_CASE("addAnimatorSystem updates Animator components in the Fixed phase") {
    World world;
    addAnimatorSystem(world);
    const Entity e = world.registry().create();
    world.registry().add<Animator>(e, Animator(locomotion()));
    world.registry().get<Animator>(e).setFloat("speed", 1.0f);
    world.run(SystemPhase::Fixed, 0.1f);
    CHECK(world.registry().get<Animator>(e).currentState() == 1);
    world.run(SystemPhase::Update, 0.1f); // Not in this phase
    CHECK(world.registry().get<Animator>(e).layer().fade == 0.0f);
}

namespace {
    // One joint whose x translation goes 0 → `distance` over `duration` seconds (linear)
    AnimationClip moveClip(float duration, float distance) {
        AnimationClip clip;
        AnimationChannel channel;
        channel.joint = 0;
        channel.path = AnimationPath::Translation;
        channel.times = {0.0f, duration};
        channel.values = {glm::vec4(0.0f), glm::vec4(distance, 0.0f, 0.0f, 0.0f)};
        clip.channels.push_back(channel);
        clip.computeDuration();
        return clip;
    }

    Skeleton oneJoint() {
        std::vector<Joint> joints(1);
        joints[0].name = "root";
        return Skeleton(std::move(joints));
    }

    // walk (clip 0, 1 s, x → 1) at speed 1, run (clip 1, 0.5 s, x → 4) at speed 3, in a blend space on
    // "speed"
    std::shared_ptr<AnimatorController> locomotionBlend() {
        auto c = std::make_shared<AnimatorController>();
        c->addParameter("speed", AnimatorParameterType::Float);
        AnimatorLayer& base = c->layers[std::size_t(c->addLayer("base"))];
        AnimatorState move = state("move", 1.0f, true);
        move.blendSpace.parameter = "speed";
        move.blendSpace.points = {{3.0f, 1}, {1.0f, 0}}; // any order
        base.addState(move);
        return c;
    }

    float rootX(const Animator& animator, const std::vector<AnimationClip>& clips) {
        Pose pose;
        evaluateAnimatorLayer(animator, 0, oneJoint(), clips, pose);
        return pose.local[0].position.x;
    }
} // namespace

TEST_CASE("blendSpaceSamples: neighbours of the value, clamped outside the points (#349)") {
    BlendSpace1D space{"speed", {{2.0f, 7}, {0.0f, 5}, {1.0f, 6}}};
    BlendSpaceSample s[2];
    REQUIRE(blendSpaceSamples(space, 1.0f, s) == 1);
    CHECK(s[0].clip == 6);
    CHECK(s[0].weight == 1.0f);
    REQUIRE(blendSpaceSamples(space, 1.25f, s) == 2);
    CHECK(s[0].clip == 6);
    CHECK(s[0].weight == doctest::Approx(0.75f));
    CHECK(s[1].clip == 7);
    CHECK(s[1].weight == doctest::Approx(0.25f));
    REQUIRE(blendSpaceSamples(space, -3.0f, s) == 1);
    CHECK(s[0].clip == 5);
    REQUIRE(blendSpaceSamples(space, 9.0f, s) == 1);
    CHECK(s[0].clip == 7);
    CHECK(blendSpaceSamples(BlendSpace1D{}, 1.0f, s) == 0);
}

TEST_CASE("Animator blend space: exact points, halfway blends, clamping and phase matching (#349)") {
    const std::vector<AnimationClip> clips = {moveClip(1.0f, 1.0f), moveClip(0.5f, 4.0f)};
    Animator animator(locomotionBlend());
    animator.update(0.25f); // phase 0.25 of the 1 s cycle

    animator.setFloat("speed", 1.0f); // exactly walk: walk at 0.25 s
    CHECK(rootX(animator, clips) == doctest::Approx(0.25f));
    animator.setFloat("speed", 3.0f); // exactly run: phase-matched, run at 0.25 * 0.5 s → x = 1
    CHECK(rootX(animator, clips) == doctest::Approx(1.0f));
    animator.setFloat("speed", 2.0f); // halfway: 50/50
    CHECK(rootX(animator, clips) == doctest::Approx(0.5f * 0.25f + 0.5f * 1.0f));
    animator.setFloat("speed", 0.0f); // below the range: walk
    CHECK(rootX(animator, clips) == doctest::Approx(0.25f));
    animator.setFloat("speed", 10.0f); // above: run
    CHECK(rootX(animator, clips) == doctest::Approx(1.0f));

    // Both clips stay at the same normalised time as the state loops
    animator.setFloat("speed", 2.0f);
    animator.update(1.5f); // 1.75 s → phase 0.75
    CHECK(animator.normalizedTime() == doctest::Approx(0.75f));
    CHECK(rootX(animator, clips) == doctest::Approx(0.5f * 0.75f + 0.5f * 3.0f));
}

TEST_CASE("evaluateAnimatorLayer: single clips and crossfades between states") {
    const std::vector<AnimationClip> clips = {moveClip(1.0f, 1.0f), moveClip(1.0f, -1.0f)};
    auto c = std::make_shared<AnimatorController>();
    c->addParameter("back", AnimatorParameterType::Bool);
    AnimatorLayer& base = c->layers[std::size_t(c->addLayer("base"))];
    AnimatorState forward = state("forward", 1.0f, true);
    forward.clip = 0;
    AnimatorState backward = state("backward", 1.0f, true);
    backward.clip = 1;
    const int f = base.addState(forward);
    const int b = base.addState(backward);
    base.addTransition(f, b, 0.5f).conditions = {{"back", AnimatorConditionOp::IsTrue, 0.0f}};
    Animator animator(c);
    animator.update(0.5f);
    CHECK(rootX(animator, clips) == doctest::Approx(0.5f));
    animator.setBool("back", true);
    animator.update(0.25f); // transition starts this step
    animator.update(0.25f); // halfway through the 0.5 s crossfade
    REQUIRE(animator.layer().inTransition());
    const float w = animator.layer().weight();
    CHECK(w > 0.0f);
    CHECK(w < 1.0f);
    // Both clips loop over 1 s: forward at x = t, backward at x = -t
    const float expected = (1.0f - w) * std::fmod(animator.layer().previousTime, 1.0f) +
                           w * -std::fmod(animator.layer().time, 1.0f);
    CHECK(rootX(animator, clips) == doctest::Approx(expected));
}

namespace {
    // Strafe space: idle (0) at the centre, forward (1), back (2), left (3), right (4)
    BlendSpace2D strafeSpace() {
        BlendSpace2D space;
        space.parameterX = "x";
        space.parameterY = "y";
        space.points = {
            {0.0f, 0.0f, 0}, {0.0f, 1.0f, 1}, {0.0f, -1.0f, 2}, {-1.0f, 0.0f, 3}, {1.0f, 0.0f, 4}};
        space.triangulate();
        return space;
    }

    float weightOf(const BlendSpaceSample* samples, int count, int clip) {
        float w = 0.0f;
        for (int i = 0; i < count; ++i)
            if (samples[i].clip == clip) w += samples[i].weight;
        return w;
    }
} // namespace

TEST_CASE("BlendSpace2D: Delaunay triangles, exact points, barycentric weights inside (#370)") {
    const BlendSpace2D space = strafeSpace();
    CHECK(space.triangles.size() == 4); // a diamond split around the centre
    BlendSpaceSample s[3];
    for (const auto& point : space.points) {
        const int count = blendSpaceSamples(space, point.x, point.y, s);
        CHECK(weightOf(s, count, point.clip) == doctest::Approx(1.0f));
    }
    // Inside the forward-right triangle (centre, forward, right)
    const int count = blendSpaceSamples(space, 0.25f, 0.5f, s);
    CHECK(count == 3);
    CHECK(weightOf(s, count, 1) == doctest::Approx(0.5f));
    CHECK(weightOf(s, count, 4) == doctest::Approx(0.25f));
    CHECK(weightOf(s, count, 0) == doctest::Approx(0.25f));
    float total = 0.0f;
    for (int i = 0; i < count; ++i) total += s[i].weight;
    CHECK(total == doctest::Approx(1.0f));
}

TEST_CASE("BlendSpace2D: outside the hull projects onto the nearest edge (#370)") {
    const BlendSpace2D space = strafeSpace();
    BlendSpaceSample s[3];
    // Far beyond (1, 1): projects onto the middle of the forward-right edge
    int count = blendSpaceSamples(space, 3.0f, 3.0f, s);
    CHECK(count == 2);
    CHECK(weightOf(s, count, 1) == doctest::Approx(0.5f));
    CHECK(weightOf(s, count, 4) == doctest::Approx(0.5f));
    // Straight ahead, far: the forward clip alone
    count = blendSpaceSamples(space, 0.0f, 5.0f, s);
    CHECK(weightOf(s, count, 1) == doctest::Approx(1.0f));
}

TEST_CASE("BlendSpace2D: collinear and tiny inputs fall back to 1D (#370)") {
    BlendSpace2D line;
    line.points = {{0.0f, 0.0f, 0}, {2.0f, 2.0f, 2}, {1.0f, 1.0f, 1}};
    line.triangulate();
    CHECK(line.triangles.empty());
    BlendSpaceSample s[3];
    int count = blendSpaceSamples(line, 1.5f, 1.5f, s);
    CHECK(weightOf(s, count, 1) == doctest::Approx(0.5f));
    CHECK(weightOf(s, count, 2) == doctest::Approx(0.5f));
    count = blendSpaceSamples(line, 0.5f, 1.5f, s); // off the line: projected onto it (t = 1)
    CHECK(weightOf(s, count, 1) == doctest::Approx(1.0f));

    BlendSpace2D one;
    one.points = {{3.0f, 4.0f, 7}};
    one.triangulate();
    count = blendSpaceSamples(one, -1.0f, 0.0f, s);
    REQUIRE(count == 1);
    CHECK(s[0].clip == 7);
    CHECK(blendSpaceSamples(BlendSpace2D{}, 0.0f, 0.0f, s) == 0);
}

TEST_CASE("Animator 2D blend space: phase-matched poses and triangulation in addState (#370)") {
    // Clips move the root along x: idle 0, right +2 over 0.5 s, forward +1 over 1 s (x stands in for any
    // channel)
    const std::vector<AnimationClip> clips = {moveClip(1.0f, 0.0f), moveClip(1.0f, 1.0f),
                                              moveClip(1.0f, 0.0f), moveClip(1.0f, 0.0f),
                                              moveClip(0.5f, 2.0f)};
    auto c = std::make_shared<AnimatorController>();
    c->addParameter("x", AnimatorParameterType::Float);
    c->addParameter("y", AnimatorParameterType::Float);
    AnimatorState move = state("move", 1.0f, true);
    move.blendSpace2D = strafeSpace();
    move.blendSpace2D.triangles.clear(); // addState triangulates
    c->layers[std::size_t(c->addLayer("base"))].addState(move);
    CHECK(c->layers[0].states[0].blendSpace2D.triangles.size() == 4);

    Animator animator(c);
    animator.update(0.25f); // phase 0.25
    animator.setFloat("x", 0.25f);
    animator.setFloat("y", 0.5f);
    // forward 0.5 × 0.25 + right 0.25 × (0.25 × 2) + idle 0.25 × 0
    CHECK(rootX(animator, clips) == doctest::Approx(0.5f * 0.25f + 0.25f * 0.5f));
    animator.setFloat("x", 1.0f);
    animator.setFloat("y", 0.0f);
    CHECK(rootX(animator, clips) == doctest::Approx(0.5f));
}

namespace {
    // hips (0) → spine (1) → arm (2), hips → leg (3)
    Skeleton body() {
        std::vector<Joint> joints(4);
        joints[0].name = "hips";
        joints[1].name = "spine";
        joints[1].parent = 0;
        joints[2].name = "arm";
        joints[2].parent = 1;
        joints[3].name = "leg";
        joints[3].parent = 0;
        return Skeleton(std::move(joints));
    }

    // Moves every joint of the body along x by `distance` over 1 s
    AnimationClip moveAll(float distance) {
        AnimationClip clip;
        for (int j = 0; j < 4; ++j) {
            AnimationChannel channel;
            channel.joint = j;
            channel.times = {0.0f, 1.0f};
            channel.values = {glm::vec4(0.0f), glm::vec4(distance, 0.0f, 0.0f, 0.0f)};
            clip.channels.push_back(channel);
        }
        AnimationChannel turn;
        turn.joint = 2;
        turn.path = AnimationPath::Rotation;
        turn.times = {0.0f, 1.0f};
        const glm::quat q = glm::angleAxis(distance, glm::vec3(0.0f, 1.0f, 0.0f));
        turn.values = {glm::vec4(0, 0, 0, 1), glm::vec4(q.x, q.y, q.z, q.w)};
        clip.channels.push_back(turn);
        clip.computeDuration();
        return clip;
    }

    // Base layer plays clip 0 (locomotion), "upper" layer plays clip 1 (attack) masked from the spine
    std::shared_ptr<AnimatorController> upperBody(const Skeleton& skeleton, float upperWeight) {
        auto c = std::make_shared<AnimatorController>();
        AnimatorState walk = state("walk", 1.0f, true);
        walk.clip = 0;
        c->layers[std::size_t(c->addLayer("base"))].addState(walk);
        AnimatorLayer& upper = c->layers[std::size_t(c->addLayer("upper"))];
        AnimatorState attack = state("attack", 1.0f, true);
        attack.clip = 1;
        upper.addState(attack);
        upper.jointWeights = maskFromJoint(skeleton, skeleton.find("spine"));
        upper.weight = upperWeight;
        return c;
    }
} // namespace

TEST_CASE("maskFromJoint: the joint and its descendants (#350)") {
    const Skeleton skeleton = body();
    CHECK(maskFromJoint(skeleton, 1) == std::vector<float>{0.0f, 1.0f, 1.0f, 0.0f});
    CHECK(maskFromJoint(skeleton, 0) == std::vector<float>{1.0f, 1.0f, 1.0f, 1.0f});
    CHECK(maskFromJoint(skeleton, 7) == std::vector<float>{0.0f, 0.0f, 0.0f, 0.0f});
}

TEST_CASE("evaluateAnimator: a masked upper-body layer only changes the spine and arms (#350)") {
    const Skeleton skeleton = body();
    const std::vector<AnimationClip> clips = {moveAll(1.0f), moveAll(-2.0f)};
    Animator animator(upperBody(skeleton, 1.0f));
    animator.update(0.5f);

    Pose base;
    evaluateAnimatorLayer(animator, 0, skeleton, clips, base);
    Pose pose;
    evaluateAnimator(animator, skeleton, clips, pose);
    // Outside the mask: the base layer bit for bit
    CHECK(pose.local[0].position == base.local[0].position);
    CHECK(pose.local[0].rotation == base.local[0].rotation);
    CHECK(pose.local[3].position == base.local[3].position);
    // Inside: the upper layer
    CHECK(pose.local[1].position.x == doctest::Approx(-1.0f));
    CHECK(pose.local[2].position.x == doctest::Approx(-1.0f));
    CHECK(glm::angle(pose.local[2].rotation) == doctest::Approx(1.0f));
}

TEST_CASE("evaluateAnimator: joint and layer weights blend partially (#350)") {
    const Skeleton skeleton = body();
    const std::vector<AnimationClip> clips = {moveAll(1.0f), moveAll(-2.0f)};
    {
        Animator animator(upperBody(skeleton, 0.5f));
        animator.update(0.5f);
        Pose pose;
        evaluateAnimator(animator, skeleton, clips, pose);
        CHECK(pose.local[1].position.x == doctest::Approx(0.5f * 0.5f + 0.5f * -1.0f));
        CHECK(pose.local[3].position.x == doctest::Approx(0.5f));
    }
    {
        auto c = upperBody(skeleton, 1.0f);
        c->layers[1].jointWeights = {0.0f, 0.5f}; // spine halfway; joints past the end = 0
        Animator animator(c);
        animator.update(0.5f);
        Pose pose;
        evaluateAnimator(animator, skeleton, clips, pose);
        CHECK(pose.local[1].position.x == doctest::Approx(0.5f * 0.5f + 0.5f * -1.0f));
        CHECK(pose.local[2].position.x == doctest::Approx(0.5f));
    }
    {
        auto c = upperBody(skeleton, 1.0f);
        c->layers[1].jointWeights.clear(); // empty mask: the whole skeleton
        Animator animator(c);
        animator.update(0.5f);
        Pose pose;
        evaluateAnimator(animator, skeleton, clips, pose);
        CHECK(pose.local[0].position.x == doctest::Approx(-1.0f));
        CHECK(pose.local[3].position.x == doctest::Approx(-1.0f));
    }
}
