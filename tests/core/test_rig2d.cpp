// Characters of pieces on a skeleton (#534): poses, blending, layers, goals
#include <doctest/doctest.h>
#include <mge/core/2d/Rig2D.h>
#include <mge/core/Jobs.h>
#include <mge/core/ecs/Registry.h>

#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace mge;

namespace {
    constexpr float kPi = 3.14159265f;

    Joint joint(std::string name, int parent, const glm::vec2& position, float angle = 0.0f) {
        Joint j;
        j.name = std::move(name);
        j.parent = parent;
        j.rest.position = glm::vec3(position, 0.0f);
        j.rest.rotation = rotationFromAngle2D(angle);
        return j;
    }

    AnimationChannel turning(int which, std::vector<float> times, const std::vector<float>& angles) {
        AnimationChannel channel;
        channel.joint = which;
        channel.path = AnimationPath::Rotation;
        channel.times = std::move(times);
        for (const float angle : angles) {
            const glm::quat q = rotationFromAngle2D(angle);
            channel.values.emplace_back(q.x, q.y, q.z, q.w);
        }
        return channel;
    }

    // An arm of two bones of 10 pixels to the right of a body that stands at (0, -20)
    std::shared_ptr<Rig2D> makeRig() {
        auto rig = std::make_shared<Rig2D>();
        rig->name = "arm";
        rig->skeleton = Skeleton({joint("body", -1, {0.0f, -20.0f}), joint("upper", 0, {5.0f, 0.0f}),
                                  joint("lower", 1, {10.0f, 0.0f})});
        rig->lengths = {0.0f, 10.0f, 10.0f};
        rig->pieces = {RigPiece2D::image("chest", {8.0f, 8.0f}, {0.0f, 0.0f}, {0.5f, 0.5f}),
                       RigPiece2D::image("open", {4.0f, 4.0f}, {0.5f, 0.0f}, {1.0f, 0.5f}),
                       RigPiece2D::image("fist", {2.0f, 2.0f}, {0.5f, 0.5f}, {1.0f, 1.0f})};
        rig->slots = {{"chest", 0, glm::vec4(1.0f), 0}, {"hand", 2, glm::vec4(1.0f), 0}};
        rig->skins = {{"default", {{0}, {1, 2}}}, {"other", {{-1}}}};

        AnimationClip idle;
        idle.name = "idle";
        idle.duration = 1.0f;
        AnimationClip raise;
        raise.name = "raise";
        raise.duration = 1.0f;
        raise.channels = {turning(1, {0.0f, 1.0f}, {0.0f, -kPi * 0.5f})};
        AnimationClip grip;
        grip.name = "grip";
        grip.duration = 0.5f;
        grip.channels = {turning(2, {0.0f}, {-kPi * 0.5f})};
        rig->clips = {idle, raise, grip};
        rig->tracks.resize(3);
        rig->tracks[1].loop = false;
        rig->tracks[1].events = {{1.0f, "up"}, {0.0f, "start"}, {0.5f, "half"}};
        rig->tracks[2].loop = false;
        rig->tracks[2].pieces = {{1, {0.0f}, {1}}};
        rig->tracks[2].colors = {{1, {0.0f, 0.5f}, {glm::vec4(1.0f), glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)}}};
        std::string error;
        INFO(error);
        REQUIRE(rig->finish(&error));
        return rig;
    }

    void checkPoint(const glm::vec2& point, const glm::vec2& expected, float tolerance = 1e-3f) {
        INFO("point ", point.x, " ", point.y, ", expected ", expected.x, " ", expected.y);
        CHECK(std::abs(point.x - expected.x) < tolerance);
        CHECK(std::abs(point.y - expected.y) < tolerance);
    }
} // namespace

TEST_CASE("Rig2D: places and turns of the plane (#534)") {
    const glm::mat3x2 a = affine2D({3.0f, 4.0f}, kPi * 0.5f, {2.0f, -1.0f});
    // Clockwise on a screen whose y goes down: right becomes down
    checkPoint(transformPoint2D(a, {1.0f, 0.0f}), {3.0f, 6.0f});
    checkPoint(transformPoint2D(a, {0.0f, 1.0f}), {4.0f, 4.0f});
    checkPoint(transformPoint2D(combine2D(inverse2D(a), a), {5.0f, 7.0f}), {5.0f, 7.0f});
    CHECK(inverse2D(affine2D({1.0f, 1.0f}, 0.0f, {0.0f, 1.0f})) == glm::mat3x2(0.0f));
    CHECK(angleFromRotation2D(rotationFromAngle2D(2.5f)) == doctest::Approx(2.5f));
    CHECK(std::abs(angleFromRotation2D(rotationFromAngle2D(kPi * 2.0f + 0.25f)) - 0.25f) < 1e-5f);
}

TEST_CASE("Rig2D: finish finds what points to nothing (#534)") {
    const auto wrong = [](void (*change)(Rig2D&)) {
        const std::shared_ptr<Rig2D> rig = makeRig();
        change(*rig);
        std::string error;
        CHECK_FALSE(rig->finish(&error));
        CHECK_FALSE(error.empty());
    };
    wrong([](Rig2D& rig) { rig.skeleton = Skeleton(); });
    wrong([](Rig2D& rig) { rig.slots[0].joint = 9; });
    wrong([](Rig2D& rig) { rig.pieces[0].indices[0] = 4; });
    wrong([](Rig2D& rig) { rig.pieces[0].indices.pop_back(); });
    wrong([](Rig2D& rig) { rig.pieces[0].uvs.pop_back(); });
    wrong([](Rig2D& rig) { rig.pieces[0].binds = {{0, glm::mat3x2(1.0f)}}; });
    wrong([](Rig2D& rig) { rig.skins[0].pieces[0][0] = 3; });
    wrong([](Rig2D& rig) { rig.tracks[2].pieces[0].slot = 2; });
    wrong([](Rig2D& rig) { rig.tracks[2].colors[0].times = {1.0f, 0.0f}; });
    wrong([](Rig2D& rig) { rig.tracks[0].order = {{0.0f}, {0, 0}}; });
    wrong([](Rig2D& rig) { rig.tracks[0].deforms = {{0, {0.0f}, {glm::vec2(1.0f)}}}; });
    wrong([](Rig2D& rig) { rig.goals = {RigGoal2D{}}; });
    wrong([](Rig2D& rig) { rig.defaultClip = 3; });
}

TEST_CASE("Rig2D: joints and pieces follow the clip (#534)") {
    const std::shared_ptr<Rig2D> rig = makeRig();
    RigPlayer2D player(rig);
    checkPoint(player.jointTip("lower"), {25.0f, -20.0f});
    CHECK(player.finished());
    CHECK_FALSE(player.play("nothing"));
    REQUIRE(player.play("raise"));
    player.update(1.0f);
    // A quarter turn up
    checkPoint(player.jointTip("lower"), {5.0f, -40.0f});
    CHECK(player.finished());

    std::vector<glm::vec2> vertices;
    rigSlotVertices(*rig, player.pose(), player.joints(), 1, affine2D({100.0f, 50.0f}, 0.0f, {-1.0f, 1.0f}),
                    vertices);
    REQUIRE(vertices.size() == 4);
    // The hand is centred on its joint, at (5, -30), and the character looks the other way
    checkPoint((vertices[0] + vertices[2]) * 0.5f, {95.0f, 20.0f});
    CHECK(glm::length(vertices[1] - vertices[0]) == doctest::Approx(4.0f));
}

TEST_CASE("Rig2D: markers are told once, in order (#534)") {
    RigPlayer2D player(makeRig());
    RigPlay2D options;
    options.loop = 1;
    player.play("raise", options);
    const auto told = [&](float dt) {
        player.update(dt);
        std::string all;
        for (const std::string& event : player.events()) all += event + ' ';
        return all;
    };
    CHECK(told(0.0f) == "start ");
    CHECK(told(0.0f).empty());
    CHECK(told(0.5f) == "half ");
    CHECK(told(0.25f).empty());
    CHECK(told(0.5f) == "up start ");
    CHECK(player.fired("up"));
    CHECK(player.time() == doctest::Approx(0.25f));
    CHECK(told(1.0f) == "half up start ");
    player.setSpeed(-1.0f);
    CHECK(told(0.5f).empty());
    CHECK(player.time() == doctest::Approx(0.75f));
    player.setTime(1.25f);
    CHECK(player.time() == doctest::Approx(0.25f));
}

TEST_CASE("Rig2D: one clip goes into the next (#534)") {
    RigPlayer2D player(makeRig());
    player.play("raise");
    player.update(1.0f);
    RigPlay2D fade;
    fade.fade = 1.0f;
    player.play("idle", fade);
    CHECK(player.playing("idle"));
    player.update(0.5f);
    // Half way of a quarter turn
    const float half = std::sqrt(0.5f) * 20.0f;
    checkPoint(player.jointTip("lower"), {5.0f + half, -20.0f - half});
    // Changing one's mind doesn't jump
    const glm::vec2 before = player.jointTip("lower");
    player.play("raise", fade);
    player.update(1e-4f);
    checkPoint(player.jointTip("lower"), before, 0.05f);
    player.update(2.0f);
    checkPoint(player.jointTip("lower"), {5.0f, -40.0f});
    player.stop(0, 0.5f);
    player.update(0.25f);
    checkPoint(player.jointTip("lower"), {5.0f + half, -20.0f - half});
    player.update(0.3f);
    checkPoint(player.jointTip("lower"), {25.0f, -20.0f});
    CHECK(player.clip() == -1);
}

TEST_CASE("Rig2D: a gesture plays over the rest and leaves (#534)") {
    RigPlayer2D player(makeRig());
    player.play("raise");
    player.update(1.0f);
    RigPlay2D over;
    over.layer = 1;
    over.fade = 0.0f;
    REQUIRE(player.play("grip", over));
    player.update(0.25f);
    // The upper arm keeps what the layer below does; the lower one is the gesture's: a quarter turn more
    checkPoint(player.jointTip("upper"), {5.0f, -30.0f});
    checkPoint(player.jointTip("lower"), {-5.0f, -30.0f});
    const int fist = player.rig().findPiece("fist");
    CHECK(player.pose().pieces[1] == fist);
    CHECK(player.pose().colors[1].r == doctest::Approx(0.5f));
    player.update(0.25f);
    CHECK(player.finished(1));
    player.update(0.05f);
    CHECK(player.pose().pieces[1] == fist);
    player.update(0.2f);
    CHECK(player.pose().pieces[1] == player.rig().findPiece("open"));
    checkPoint(player.jointTip("lower"), {5.0f, -40.0f});
    CHECK(player.clip(1) == -1);

    // Only from a joint on: this clip moves the upper arm, which isn't in it
    RigPlay2D part;
    part.layer = 2;
    part.fade = 0.0f;
    part.joint = "lower";
    player.play("idle");
    player.update(1.0f);
    player.play("raise", part);
    player.update(0.9f);
    checkPoint(player.jointTip("lower"), {25.0f, -20.0f});
    part.joint = "nobody";
    CHECK_FALSE(player.play("raise", part));
}

TEST_CASE("Rig2D: skins, pieces and colours by hand (#534)") {
    RigPlayer2D player(makeRig());
    CHECK(player.pose().pieces == std::vector<int>{0, 1});
    REQUIRE(player.setSkin("other"));
    CHECK_FALSE(player.setSkin("nobody"));
    player.update(0.0f);
    // It has nothing for the chest, and says nothing of the hand
    CHECK(player.pose().pieces == std::vector<int>{-1, 1});
    REQUIRE(player.setPiece("chest", "fist"));
    REQUIRE(player.setPiece("hand", ""));
    CHECK_FALSE(player.setPiece("hand", "foot"));
    CHECK(player.setColor("chest", {1.0f, 0.5f, 0.0f, 1.0f}));
    player.update(0.0f);
    CHECK(player.pose().pieces == std::vector<int>{2, -1});
    CHECK(player.pose().colors[0].g == doctest::Approx(0.5f));
    player.clearPiece("hand");
    player.update(0.0f);
    CHECK(player.pose().pieces == std::vector<int>{2, 1});
}

TEST_CASE("Rig2D: arms reach and heads look (#534)") {
    RigPlayer2D player(makeRig());
    RigGoal2D reach;
    reach.twoBones = true;
    for (const bool bend : {true, false}) {
        reach.bendPositive = bend;
        reach.target = {15.0f, -8.0f};
        REQUIRE(player.setGoal("lower", reach));
        player.update(0.1f);
        checkPoint(player.jointTip("lower"), reach.target);
        // The elbow is on one side of the way from the shoulder, or on the other
        const glm::vec2 elbow = player.jointTip("upper") - glm::vec2(5.0f, -20.0f);
        const float side = elbow.x * 12.0f - elbow.y * 10.0f;
        CHECK((side > 0.0f) == bend);
        CHECK(glm::length(elbow) == doctest::Approx(10.0f));
    }
    // Too far: the whole arm points there
    reach.target = {5.0f, 100.0f};
    player.setGoal("lower", reach);
    player.update(0.1f);
    checkPoint(player.jointTip("lower"), {5.0f, 0.0f}, 0.01f);
    player.clearGoal("lower");

    RigGoal2D look;
    look.target = {5.0f, 100.0f};
    look.maxTurn = kPi * 0.25f;
    player.setGoal("upper", look);
    player.update(0.1f);
    const float half = std::sqrt(0.5f) * 10.0f;
    checkPoint(player.jointTip("upper"), {5.0f + half, -20.0f + half});
    CHECK_FALSE(player.setGoal("nobody", look));
    // Its left side looks up: the bone itself points to the right
    look.target = {5.0f, -100.0f};
    look.facing = -kPi * 0.5f;
    player.setGoal("upper", look);
    player.update(0.1f);
    checkPoint(player.jointTip("upper"), {15.0f, -20.0f});
}

TEST_CASE("Rig2D: a mesh bends with two bones and changes its shape (#534)") {
    std::shared_ptr<Rig2D> rig = makeRig();
    RigPiece2D sleeve;
    sleeve.name = "sleeve";
    // Along both bones, where they are at rest
    sleeve.vertices = {{5.0f, -20.0f}, {15.0f, -20.0f}, {25.0f, -20.0f}};
    sleeve.uvs.resize(3);
    sleeve.indices = {0, 1, 2};
    sleeve.binds = {{1, inverse2D(affine2D({5.0f, -20.0f}, 0.0f))},
                    {2, inverse2D(affine2D({15.0f, -20.0f}, 0.0f))}};
    sleeve.influences = {{0, 0, 0, 0}, {0, 1, 0, 0}, {1, 0, 0, 0}};
    sleeve.weights = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.5f, 0.5f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f}};
    rig->pieces.push_back(sleeve);
    rig->skins[0].pieces[0] = {3};
    rig->tracks[0].deforms = {{3, {0.0f, 1.0f}, {{}, {}, {}, {}, {}, {0.0f, 8.0f}}}};
    rig->tracks[0].order = {{0.0f, 0.5f}, {0, 1, 1, 0}};
    REQUIRE(rig->finish());

    RigPlayer2D player(rig);
    std::vector<glm::vec2> vertices;
    RigPlay2D now;
    now.fade = 0.0f;
    player.play("grip", now);
    player.update(0.1f);
    rigSlotVertices(*rig, player.pose(), player.joints(), 0, glm::mat3x2(1.0f), vertices);
    checkPoint(vertices[0], {5.0f, -20.0f});
    checkPoint(vertices[1], {15.0f, -20.0f});
    checkPoint(vertices[2], {15.0f, -30.0f}); // With the lower arm, a quarter turn up

    player.play("idle", now);
    player.update(0.25f);
    CHECK(player.pose().order == std::vector<std::uint16_t>{0, 1});
    rigSlotVertices(*rig, player.pose(), player.joints(), 0, glm::mat3x2(1.0f), vertices);
    checkPoint(vertices[2], {25.0f, -18.0f});
    player.update(0.5f);
    CHECK(player.pose().order == std::vector<std::uint16_t>{1, 0});
}

TEST_CASE("Rig2D: an Animator can move it (#534)") {
    const std::shared_ptr<Rig2D> rig = makeRig();
    auto controller = std::make_shared<AnimatorController>();
    const int layer = controller->addLayer("base");
    AnimatorState state;
    state.name = "grip";
    state.clip = rig->findClip("grip");
    state.duration = 0.5f;
    state.loop = false;
    controller->layers[std::size_t(layer)].addState(state);
    Animator animator(controller);
    animator.update(0.25f);
    RigPose2D pose;
    evaluateRigAnimator(animator, *rig, 0, pose);
    CHECK(pose.pieces[1] == rig->findPiece("fist"));
    CHECK(pose.colors[1].g == doctest::Approx(0.5f));
    std::vector<glm::mat3x2> joints;
    rigJointMatrices(*rig, pose.joints, joints);
    checkPoint(transformPoint2D(joints[2], {10.0f, 0.0f}), {15.0f, -30.0f});
}

TEST_CASE("Rig2D: many players on many threads (#534)") {
    const std::shared_ptr<Rig2D> rig = makeRig();
    JobSystem jobs(3);
    const auto run = [&](JobSystem* with) {
        Registry registry;
        for (int i = 0; i < 100; ++i) {
            RigPlayer2D& player = registry.add<RigPlayer2D>(registry.create(), RigPlayer2D(rig));
            RigPlay2D options;
            options.speed = 0.2f + 0.01f * static_cast<float>(i);
            player.play("raise", options);
        }
        for (int i = 0; i < 20; ++i) updateRigPlayers2D(registry, 0.05f, with);
        std::vector<glm::vec2> tips;
        registry.each<RigPlayer2D>(
            [&](Entity, RigPlayer2D& player) { tips.push_back(player.jointTip("lower")); });
        return tips;
    };
    CHECK(run(nullptr) == run(&jobs));
}
