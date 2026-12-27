// Faces that act (#543): emotions that blend, blinks and glances, and the order in which they go together
#include <doctest/doctest.h>

#include <mge/core/anim/Face.h>
#include <mge/core/anim/Morph.h>
#include <mge/core/anim/Skeleton.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include <glm/gtc/quaternion.hpp>

using namespace mge;

namespace {
    FaceRig rig() {
        FaceRig out;
        out.emotions["angry"] = {{{"brow", -1.0f}, {"mouth", 0.6f}, {"lid", 0.4f}},
                                 {{"head", {10.0f, 0, 0}}}};
        out.emotions["happy"] = {{{"mouth", 1.0f}}, {{"head", {-10.0f, 0, 0}}}};
        out.visemes.set("mouth", {{Viseme::Aa, 0.9f}});
        out.blink = {"lid"};
        out.eyes = {"eye"};
        return out;
    }
    Face still() { // Without blinks nor glances
        Face face;
        face.rig = rig();
        face.blinkEvery = face.glanceEvery = 0.0f;
        return face;
    }
    float weightOf(const EmotionMix& mix, const std::string& emotion) {
        for (const EmotionWeight& item : mix)
            if (item.emotion == emotion) return item.weight;
        return 0.0f;
    }
    // On a face where everything is at 0.1
    struct Model {
        MorphWeights face{{"brow", "mouth", "lid"}, {0.1f, 0.1f, 0.1f}, 0};
        float operator()(const AnimationOverlay& overlay, std::size_t target) {
            applyOverlay(overlay, face);
            const float value = face.weights[target];
            restoreMorphs(face);
            return value;
        }
    };
} // namespace

TEST_CASE("face: from one emotion to another (#543)") {
    Face face = still();
    CHECK(face.feel("angry", 1.0f, 1.0f));
    face.update(0.5f);
    CHECK(weightOf(face.mix(), "angry") == doctest::Approx(0.5f));
    face.update(0.6f);
    CHECK(weightOf(face.mix(), "angry") == 1.0f);

    CHECK(face.feel("happy", 0.6f, 1.0f));
    face.update(0.25f);
    const float there = weightOf(face.mix(), "happy") / 0.6f;
    CHECK(there == doctest::Approx(0.15625f));
    CHECK(weightOf(face.mix(), "angry") == doctest::Approx(1.0f - there));
    face.feel("angry", 1.0f, 1.0f); // It changes its mind half way, without a jump
    CHECK(weightOf(face.mix(), "happy") == doctest::Approx(0.6f * there));
    face.update(1.0f);
    REQUIRE(face.mix().size() == 1);
    CHECK(weightOf(face.mix(), "angry") == 1.0f);

    CHECK_FALSE(face.feel("hungry"));
    face.update(1.0f);
    CHECK(weightOf(face.mix(), "angry") == 1.0f); // As it was
    face.relax(0.0f);
    CHECK(face.mix().empty());
}

TEST_CASE("face: each target goes between the emotions that move it (#543)") {
    AnimationOverlay overlay;
    Model model;
    applyFace(rig(), {{"angry", 0.5f}}, 0.0f, {}, overlay);
    CHECK(model(overlay, 0) == doctest::Approx(0.5f * 0.1f - 0.5f));
    applyFace(rig(), {{"angry", 0.5f}, {"happy", 0.5f}}, 0.0f, {}, overlay);
    CHECK(model(overlay, 0) == doctest::Approx(-0.5f)); // Happy: 0
    CHECK(model(overlay, 1) == doctest::Approx(0.8f));
    const auto head = std::find_if(overlay.turns.begin(), overlay.turns.end(),
                                   [](const JointTurn& turn) { return turn.joint == "head"; });
    REQUIRE(head != overlay.turns.end());
    CHECK(head->character);
    CHECK(std::abs(head->turn.w) == doctest::Approx(1.0f)); // One looks up, the other down
    applyFace(rig(), {{"happy", 1.0f}, {"unknown", 1.0f}}, 0.0f, {}, overlay);
    CHECK(model(overlay, 0) == doctest::Approx(0.1f)); // The animation again
    applyFace(rig(), {}, 0.0f, {}, overlay);
    CHECK(model(overlay, 1) == doctest::Approx(0.1f));
}

// The order that the documentation gives: animation, emotion, mouth, eyes
TEST_CASE("face: words go over the emotion, and blinks over both (#543)") {
    Registry registry;
    const Entity ana = registry.create();
    registry.add<Face>(ana, still()).feel("angry", 1.0f, 0.0f);
    LipSync& lips = registry.add<LipSync>(ana);
    lips.shapes = rig().visemes;
    lips.smoothing = 0.0f;
    VisemeTrack aa;
    aa.keys = {{0.0f, Viseme::Aa, 1.0f}};
    aa.duration = 10.0f;

    for (const bool mouthFirst : {false, true}) {
        registry.remove<AnimationOverlay>(ana);
        const auto update = [&](float dt) {
            if (mouthFirst) updateLipSync(registry, dt);
            updateFaces(registry, dt);
            if (!mouthFirst) updateLipSync(registry, dt);
        };
        const auto overlay = [&]() -> AnimationOverlay& { return registry.get<AnimationOverlay>(ana); };
        Model model;
        registry.get<LipSync>(ana).stop();
        update(1.0f);
        CHECK(model(overlay(), 0) == doctest::Approx(-1.0f));
        CHECK(model(overlay(), 1) == doctest::Approx(0.6f));
        CHECK(model(overlay(), 2) == doctest::Approx(0.4f));

        registry.get<LipSync>(ana).speak(aa);
        update(1.0f);
        update(1.0f);
        CHECK(model(overlay(), 0) == doctest::Approx(-1.0f)); // Words don't touch the brows
        CHECK(model(overlay(), 1) == doctest::Approx(0.9f));  // And they don't add up

        registry.get<Face>(ana).blink();
        update(0.06f);
        CHECK(registry.get<Face>(ana).lids() == 1.0f);
        CHECK(model(overlay(), 2) == doctest::Approx(1.0f)); // Closed, whatever it feels
        CHECK(model(overlay(), 1) == doctest::Approx(0.9f));
        update(0.2f);
        CHECK(model(overlay(), 2) == doctest::Approx(0.4f));
    }
}

TEST_CASE("face: eyes blink and move a little, always in the same way (#543)") {
    const auto run = [](std::uint32_t seed, int fps) {
        Face face;
        face.rig = rig();
        face.seed = seed;
        face.gaze = {20.0f, -5.0f};
        std::vector<float> starts; // Of the blinks
        int jumps = 0;
        float closed = 0.0f, farthest = 0.0f;
        glm::vec2 before = face.gaze;
        for (int i = 0; i < 600 * fps; ++i) {
            const bool open = face.lids() == 0.0f;
            face.update(1.0f / float(fps));
            if (open && face.lids() > 0.0f) starts.push_back(float(i) / float(fps));
            closed = std::max(closed, face.lids());
            const glm::vec2 eyes = face.eyes() - face.gaze;
            farthest = std::max(farthest, glm::length(eyes));
            jumps += glm::distance(face.eyes(), before) > 0.3f;
            before = face.eyes();
        }
        CHECK(closed > 0.95f);
        CHECK(farthest < 2.51f);
        CHECK(farthest > 1.5f);
        CHECK(jumps > 150);
        return std::make_pair(starts, face.eyes());
    };
    const auto [starts, eyes] = run(7, 60);
    CHECK(starts.size() > 600 / 3.8f * 0.95f); // One each 3.8 s, and some more that are double
    CHECK(starts.size() < 600 / 3.8f * 1.35f);
    float longest = 0.0f;
    for (std::size_t i = 1; i < starts.size(); ++i) longest = std::max(longest, starts[i] - starts[i - 1]);
    CHECK(longest < 2.0f * 3.8f);
    CHECK(longest > 1.2f * 3.8f); // They aren't those of a clock
    const auto again = run(7, 60);
    CHECK(again.first == starts);
    CHECK(again.second == eyes);
    CHECK(run(8, 60).first != starts);
    CHECK(run(7, 30).first.size() == doctest::Approx(double(starts.size())).epsilon(0.02));
}

TEST_CASE("face: eyes turn where they look (#543)") {
    std::vector<Joint> joints(2);
    joints[0].name = "head";
    joints[1].name = "eye";
    joints[1].parent = 0;
    const Skeleton skeleton(joints);
    const auto look = [&](const glm::vec2& gaze) {
        AnimationOverlay overlay;
        applyFace(rig(), {}, 0.0f, gaze, overlay);
        Pose pose = skeleton.restPose();
        applyOverlay(overlay, skeleton, {}, pose);
        return pose.local[1].rotation * glm::vec3(0, 0, 1);
    };
    CHECK(look({30.0f, 0.0f}).x == doctest::Approx(0.5f)); // Its left, when it looks along +z
    CHECK(look({0.0f, 30.0f}).y == doctest::Approx(0.5f));
}

TEST_CASE("face: somebody else can say what it feels for a while (#543)") {
    Face face = still();
    face.feel("happy", 0.5f, 0.0f);
    face.hold({{"angry", 0.9f}});
    face.update(1.0f);
    CHECK(face.held());
    CHECK(weightOf(face.mix(), "angry") == 0.9f);
    face.release(1.0f);
    CHECK(weightOf(face.mix(), "angry") == 0.9f);
    face.update(2.0f);
    REQUIRE(face.mix().size() == 1);
    CHECK(weightOf(face.mix(), "happy") == 0.5f);
}

TEST_CASE("face: files (#543)") {
    const std::string text = R"({"format": "mge-face",
        "emotions": {"angry": {"targets": {"browDown": 1, "frown": 0.5}, "turns": {"head": [8, 0, 0]}}, "calm": {}},
        "visemes": {"jawOpen": {"aa": 0.75, "O": 0.5}},
        "jaw": {"joint": "jaw", "degrees": 18, "axis": [0, 0, 1]},
        "blink": ["blink_l", "blink_r"], "eyes": ["eye_l"]})";
    std::string error;
    const std::optional<FaceRig> read = FaceRig::parse(text, &error);
    REQUIRE_MESSAGE(read, error);
    CHECK(read->emotions.at("angry").targets.size() == 2);
    CHECK(read->emotions.at("angry").turns[0].degrees.x == 8.0f);
    CHECK(read->emotions.count("calm") == 1);
    CHECK(read->visemes.shapes[0].amount[std::size_t(Viseme::Oh)] == 0.5f);
    CHECK(read->visemes.jawAxis.z == 1.0f);
    CHECK(json::write(read->toJson()) == json::write(*json::parse(text).value));
    const std::string arkit = json::write(FaceRig::arkit().toJson());
    const std::optional<FaceRig> again = FaceRig::parse(arkit);
    REQUIRE(again);
    CHECK(json::write(again->toJson()) == arkit);

    const auto errorOf = [](const std::string& members) {
        std::string why;
        CHECK_FALSE(FaceRig::parse(R"({"format": "mge-face", )" + members + "}", &why));
        return why;
    };
    CHECK(errorOf(R"("mouth": 1)") == "/mouth: unknown member");
    CHECK(errorOf(R"("emotions": {"sad": {"target": {}}})") == "/emotions/sad/target: unknown member");
    CHECK(errorOf(R"("emotions": {"sad": {"targets": {"brow": "up"}}})") ==
          "/emotions/sad/targets/brow: expected a number");
    CHECK(errorOf(R"("emotions": {"sad": {"turns": {"head": 3}}})") ==
          "/emotions/sad/turns/head: expected degrees [x, y, z]");
    CHECK(errorOf(R"("visemes": {"jawOpen": {"ooh": 1}})") == "/visemes/jawOpen: unknown viseme \"ooh\"");
    CHECK(errorOf(R"("visemes": "disney")").find("/visemes: ") == 0);
    CHECK(errorOf(R"("jaw": {"joint": "jaw", "degrees": 8, "axis": [0, 0, 0]})").find("/jaw/axis: ") == 0);
    CHECK(errorOf(R"("blink": ["a", 2])") == "/blink/1: expected a name");
    CHECK_FALSE(FaceRig::parse("{}", &error));

    CHECK(FaceRig::forTargets({"smile"}).emotions.empty());
    CHECK(FaceRig::forTargets({"browInnerUp", "jawOpen", "eyeBlinkLeft"}).emotions.count("sad") == 1);
}

TEST_CASE("face: as a system (#543)") {
    World world;
    const Entity ana = world.registry().create(), ben = world.registry().create();
    for (const Entity entity : {ana, ben}) world.registry().add<Face>(entity).rig = rig();
    addFaceSystem(world);
    world.run(SystemPhase::Update, 0.5f);
    CHECK(world.registry().has<AnimationOverlay>(ana));
    CHECK(world.registry().get<Face>(ana).seed != 0);
    CHECK(world.registry().get<Face>(ana).seed != world.registry().get<Face>(ben).seed); // Not at once
}
