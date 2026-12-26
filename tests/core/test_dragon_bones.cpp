// The importer of DragonBones (#534). The expected numbers are worked out by hand from the format
#include <doctest/doctest.h>
#include <mge/core/2d/DragonBones.h>
#include <mge/core/AssetManager.h>

#include <cmath>
#include <string>
#include <vector>

using namespace mge;

namespace {
    constexpr float kPi = 3.14159265f;

    // An atlas of 100 x 50 at double size: a box; one that lies on its side, 20 wide and 10 high when it
    // stands; one with its empty border cut off (4 to the left, 2 above, of a picture of 30 x 20)
    const char* const kAtlas = R"({"imagePath":"test_tex.png","width":100,"height":50,"scale":2,"SubTexture":[
        {"name":"box","x":0,"y":0,"width":20,"height":10},
        {"name":"lying","x":40,"y":10,"width":10,"height":20,"rotated":true},
        {"name":"cut","x":60,"y":0,"width":20,"height":10,"frameX":-4,"frameY":-2,"frameWidth":30,"frameHeight":20}
    ]})";

    // "arm" comes before its parent in the file, as DragonBones allows
    std::string skeleton(const std::string& animation, const std::string& more = "") {
        return R"({"frameRate":10,"armature":[{"name":"thing","frameRate":10,
            "bone":[{"name":"root"},{"name":"arm","parent":"body","length":10,"transform":{"x":20,"skX":90,"skY":90}},
                    {"name":"body","parent":"root","length":20,"transform":{"x":0,"y":-10}}],
            "slot":[{"name":"back","parent":"body","color":{"aM":50,"rM":20}},{"name":"front","parent":"arm"},
                    {"name":"top","parent":"root","displayIndex":-1}],
            "skin":[{"name":"","slot":[
                {"name":"back","display":[{"name":"box","transform":{"x":5,"y":1}},{"name":"b2","path":"lying","pivot":{"x":0,"y":0}}]},
                {"name":"front","display":[{"name":"cut"},{"type":"mesh","name":"strip","path":"lying",
                    "vertices":[0,-10,20,-10,20,0],"uvs":[0,0,1,0,1,1],"triangles":[0,1,2],
                    "weights":[1,2,1, 2,2,0.5,1,0.5, 1,1,1],"slotPose":[1,0,0,1,0,0],
                    "bonePose":[2,1,0,0,1,0,-10, 1,0,1,-1,0,20,-10]}]},
                {"name":"top","display":[{"name":"box"}]}]}])" +
               more + R"(,"animation":[)" + animation + R"(],"defaultActions":[{"gotoAndPlay":"b"}]}]})";
    }

    Rig2D read(const std::string& text) {
        std::string error;
        std::optional<Rig2D> rig = parseDragonBones(text, kAtlas, {}, &error);
        INFO(error);
        REQUIRE(rig);
        return std::move(*rig);
    }

    RigPose2D poseAt(const Rig2D& rig, float time) {
        RigPose2D pose;
        rig.restPose(0, pose);
        if (!rig.clips.empty()) sampleRig(rig, 0, time, rig.tracks[0].loop, 0, pose);
        for (const RigGoal2D& goal : rig.goals) applyRigGoal(rig, goal, pose.joints);
        return pose;
    }

    std::vector<glm::vec2> verticesAt(const Rig2D& rig, const RigPose2D& pose, const char* slot) {
        std::vector<glm::mat3x2> joints;
        rigJointMatrices(rig, pose.joints, joints);
        std::vector<glm::vec2> out;
        rigSlotVertices(rig, pose, joints, rig.findSlot(slot), glm::mat3x2(1.0f), out);
        return out;
    }

    float angleAt(const Rig2D& rig, float time, const char* joint) {
        return angleFromRotation2D(
            poseAt(rig, time).joints.local[std::size_t(rig.skeleton.find(joint))].rotation);
    }

    void checkPoint(const glm::vec2& point, const glm::vec2& expected, float tolerance = 1e-3f) {
        INFO("point ", point.x, " ", point.y, ", expected ", expected.x, " ", expected.y);
        CHECK(std::abs(point.x - expected.x) < tolerance);
        CHECK(std::abs(point.y - expected.y) < tolerance);
    }
} // namespace

TEST_CASE("DragonBones: bones, pictures and meshes at rest (#534)") {
    const Rig2D rig = read(skeleton(R"({"name":"a"},{"name":"b","playTimes":0,"fadeInTime":0.3})"));
    CHECK(rig.name == "thing");
    CHECK(rig.texture == "test_tex.png");
    CHECK(rig.skeleton.joint(rig.skeleton.find("arm")).parent == rig.skeleton.find("body"));
    CHECK(rig.defaultClip == 1);
    CHECK(rig.tracks[1].loop);
    CHECK(rig.tracks[1].fadeIn == doctest::Approx(0.3f));
    CHECK_FALSE(rig.tracks[0].loop);

    RigPose2D pose = poseAt(rig, 0.0f);
    CHECK(pose.pieces[2] == -1);
    CHECK(pose.colors[0].r == doctest::Approx(0.2f));
    CHECK(pose.colors[0].a == doctest::Approx(0.5f));
    // 10 x 5 (half of the atlas), its centre at (5, 1) of a bone that is at (0, -10)
    const std::vector<glm::vec2> box = verticesAt(rig, pose, "back");
    REQUIRE(box.size() == 4);
    checkPoint(box[0], {0.0f, -11.5f});
    checkPoint(box[2], {10.0f, -6.5f});
    const RigPiece2D& first = rig.pieces[std::size_t(rig.findPiece("box"))];
    checkPoint(first.uvs[0], {0.0f, 1.0f});
    checkPoint(first.uvs[2], {0.2f, 0.8f});

    // Its own top left is at the top right of where it lies
    const RigPiece2D& lying = rig.pieces[std::size_t(rig.findPiece("b2"))];
    checkPoint(lying.vertices[0], {0.0f, 0.0f});
    checkPoint(lying.vertices[2], {10.0f, 5.0f});
    checkPoint(lying.uvs[0], {0.5f, 0.8f});
    checkPoint(lying.uvs[1], {0.5f, 0.4f});
    checkPoint(lying.uvs[2], {0.4f, 0.4f});

    // Centred as if its border were there: from (-15 + 4, -10 + 2), at half size
    const RigPiece2D& cut = rig.pieces[std::size_t(rig.findPiece("cut"))];
    checkPoint(cut.vertices[0], {-5.5f, -4.0f});
    checkPoint(cut.vertices[2], {4.5f, 1.0f});

    // The mesh is where it was drawn while nothing moves, whatever bones hold it
    pose.pieces[1] = rig.findPiece("strip");
    const std::vector<glm::vec2> strip = verticesAt(rig, pose, "front");
    REQUIRE(strip.size() == 3);
    checkPoint(strip[0], {0.0f, -10.0f});
    checkPoint(strip[1], {20.0f, -10.0f});
    checkPoint(strip[2], {20.0f, 0.0f});
    // The arm goes from pointing down to pointing right: its corner turns around (20, -10)
    pose.joints.local[1].rotation = rotationFromAngle2D(0.0f);
    checkPoint(verticesAt(rig, pose, "front")[2], {30.0f, -10.0f});
}

TEST_CASE("DragonBones: movement (#534)") {
    // Ten frames a second. Straight, then a jump, then an ease that is a quarter behind at the middle
    const Rig2D rig = read(skeleton(R"({"name":"a","duration":40,"playTimes":0,"bone":[
        {"name":"body","translateFrame":[{"duration":10,"tweenEasing":0},{"duration":10,"x":10,"y":4},
            {"duration":20,"tweenEasing":-1,"x":20,"y":4}],
         "scaleFrame":[{"duration":40,"tweenEasing":0,"x":2}]},
        {"name":"arm","rotateFrame":[{"duration":10,"tweenEasing":0,"clockwise":2},
            {"duration":10,"rotate":90,"tweenEasing":0},{"duration":0,"rotate":-100}]}]})"));
    const auto body = [&](float time) {
        return glm::vec2(poseAt(rig, time).joints.local[std::size_t(rig.skeleton.find("body"))].position);
    };
    checkPoint(body(0.5f), {5.0f, -8.0f}); // On top of where it rests, (0, -10)
    checkPoint(body(1.0f), {10.0f, -6.0f});
    checkPoint(body(1.99f), {10.0f, -6.0f});
    checkPoint(body(2.0f), {20.0f, -6.0f});
    // The last key goes to the first one, since the clip starts again
    checkPoint(body(3.0f), {15.0f, -7.0f});
    CHECK(poseAt(rig, 1.0f).joints.local[2].scale.x == doctest::Approx(2.0f));

    // "clockwise": the second time that it passes there. 450 degrees in a second, from the 90 of the rest
    CHECK(std::abs(std::remainder(angleAt(rig, 0.4f, "arm") - (90.0f + 180.0f) * kPi / 180.0f, 2.0f * kPi)) <
          1e-3f);
    CHECK(std::abs(std::remainder(angleAt(rig, 1.0f, "arm") - kPi, 2.0f * kPi)) < 1e-3f);
    // From 90 to -100 the short way is 170 forward
    CHECK(std::abs(std::remainder(angleAt(rig, 1.5f, "arm") - (90.0f + 90.0f + 85.0f) * kPi / 180.0f,
                                  2.0f * kPi)) < 1e-3f);
}

TEST_CASE("DragonBones: curves of the editor (#534)") {
    // One bezier, symmetric; then two of them with a point in the middle at (0.5, 0.2)
    const Rig2D rig = read(skeleton(R"({"name":"a","duration":20,"bone":[{"name":"body","translateFrame":[
        {"duration":10,"curve":[0.5,0,0.5,1]},
        {"duration":10,"x":10,"curve":[0.1,0.04,0.4,0.16,0.5,0.2,0.6,0.36,0.9,0.84]},{"duration":0}]}]})"));
    const auto x = [&](float time) { return poseAt(rig, time).joints.local[2].position.x; };
    CHECK(x(0.5f) == doctest::Approx(5.0f).epsilon(0.001));
    // x(t) = 1.5t(1-t)²·… at t = 0.25: x = 0.21094 + 0.07031 + 0.015625 = 0.296875; y = 0.15625
    CHECK(std::abs(x(0.296875f) - 1.5625f) < 0.15f);
    CHECK(x(0.25f) + x(0.75f) == doctest::Approx(10.0f).epsilon(0.01));
    CHECK(x(1.5f) == doctest::Approx(8.0f).epsilon(0.001)); // A fifth of the way from 10 to 0
    CHECK(x(1.25f) == doctest::Approx(9.0f).epsilon(0.01)); // Straight until then
}

TEST_CASE("DragonBones: pieces, colours, shapes, order and events (#534)") {
    const Rig2D rig = read(skeleton(R"({"name":"a","duration":20,"slot":[
            {"name":"front","displayFrame":[{"duration":5},{"duration":10,"value":1},{"duration":5,"value":-1}],
             "colorFrame":[{"duration":10,"tweenEasing":0},{"duration":0,"value":{"gM":0}}]}],
        "ffd":[{"slot":"front","name":"strip","frame":[{"duration":10,"tweenEasing":0},
            {"duration":0,"offset":3,"vertices":[6,8]}]}],
        "zOrder":{"frame":[{"duration":10},{"duration":10,"zOrder":[0,2]}]},
        "frame":[{"duration":5,"event":"first"},{"duration":15,"events":[{"name":"second"},{"name":"third"}],"sound":"boom"}]})"));
    const auto shown = [&](float time) {
        const int piece = poseAt(rig, time).pieces[1];
        return piece < 0 ? std::string() : rig.pieces[std::size_t(piece)].name;
    };
    CHECK(shown(0.4f) == "cut");
    CHECK(shown(0.5f) == "strip");
    CHECK(shown(1.4f) == "strip");
    CHECK(shown(1.6f).empty());
    CHECK(poseAt(rig, 0.5f).colors[1].g == doctest::Approx(0.5f));
    CHECK(poseAt(rig, 0.5f).colors[1].r == doctest::Approx(1.0f));

    // From the fourth number on: the y of the second corner and the x of the third
    const std::vector<glm::vec2> strip = verticesAt(rig, poseAt(rig, 1.0f), "front");
    checkPoint(strip[0], {0.0f, -10.0f});
    checkPoint(strip[1], {20.0f, -4.0f});
    checkPoint(strip[2], {28.0f, 0.0f});

    CHECK(poseAt(rig, 0.9f).order == std::vector<std::uint16_t>{0, 1, 2});
    CHECK(poseAt(rig, 1.0f).order == std::vector<std::uint16_t>{1, 2, 0});

    REQUIRE(rig.tracks[0].events.size() == 4);
    CHECK(rig.tracks[0].events[0].name == "first");
    CHECK(rig.tracks[0].events[1].name == "boom");
    CHECK(rig.tracks[0].events[3].name == "third");
    CHECK(rig.tracks[0].events[3].time == doctest::Approx(0.5f));
}

TEST_CASE("DragonBones: files of version 4 (#534)") {
    // All of a bone in one list, and all of a slot in another
    const Rig2D rig = read(skeleton(R"({"name":"a","duration":10,
        "bone":[{"name":"body","frame":[{"duration":10,"tweenEasing":0},{"duration":0,"event":"end",
            "transform":{"x":8,"skX":40,"skY":40,"scX":3}}]}],
        "slot":[{"name":"back","frame":[{"duration":5,"displayIndex":1},{"duration":5,"displayIndex":-1,"color":{"aM":0}}]}]})"));
    const RigPose2D pose = poseAt(rig, 0.499f);
    CHECK(pose.joints.local[2].position.x == doctest::Approx(4.0f).epsilon(0.01));
    CHECK(pose.joints.local[2].scale.x == doctest::Approx(2.0f).epsilon(0.01));
    CHECK(angleAt(rig, 0.5f, "body") == doctest::Approx(20.0f * kPi / 180.0f).epsilon(0.01));
    CHECK(rig.pieces[std::size_t(pose.pieces[0])].name == "b2");
    CHECK(poseAt(rig, 0.6f).pieces[0] == -1);
    REQUIRE(rig.tracks[0].events.size() == 1);
    CHECK(rig.tracks[0].events[0].time == doctest::Approx(1.0f));
}

TEST_CASE("DragonBones: IK, mirrored bones and slot order (#534)") {
    const std::string text = R"({"armature":[{"name":"leg","bone":[{"name":"hip","length":10},
        {"name":"knee","parent":"hip","length":10,"transform":{"x":10}},{"name":"goal","transform":{"x":10,"y":10}},
        {"name":"flipped","transform":{"skX":180}}],"slot":[],"skin":[],
        "ik":[{"name":"k","bone":"knee","target":"goal","chain":1,"bendPositive":true}]}]})";
    const Rig2D rig = read(text);
    CHECK(rig.skeleton.joint(3).rest.scale.y == doctest::Approx(-1.0f));
    CHECK(angleFromRotation2D(rig.skeleton.joint(3).rest.rotation) == doctest::Approx(0.0f));
    const RigPose2D pose = poseAt(rig, 0.0f);
    std::vector<glm::mat3x2> joints;
    rigJointMatrices(rig, pose.joints, joints);
    // Two sides of a square: the runtime's bendPositive goes by the right, (10, 0)
    checkPoint(joints[1][2], {10.0f, 0.0f});
    checkPoint(transformPoint2D(joints[1], {10.0f, 0.0f}), {10.0f, 10.0f});
}

TEST_CASE("DragonBones: files that are wrong (#534)") {
    std::string error;
    CHECK_FALSE(parseDragonBones("{", kAtlas, {}, &error));
    CHECK(error.find("JSON") != std::string::npos);
    CHECK_FALSE(parseDragonBones("{}", kAtlas, {}, &error));
    CHECK_FALSE(parseDragonBones(skeleton(""), "[", {}, &error));
    CHECK_FALSE(parseDragonBones(skeleton(""), kAtlas, "nobody", &error));
    CHECK(error.find("nobody") != std::string::npos);
    CHECK_FALSE(loadRig2D("rigs/missing_ske.json"));
    // A mesh whose weights are cut short, triangles without vertices, keys of nobody: left out, not a crash
    const std::string bad =
        R"({"armature":[{"bone":[{"name":"a","parent":"a"}],"slot":[{"name":"s","parent":"zzz"}],
        "skin":[{"slot":[{"name":"s","display":[
            {"type":"mesh","name":"m","path":"box","vertices":[0,0,1,0,1,1],"uvs":[0,0,1,0,1,1],"triangles":[0,1,2],
             "weights":[3,0,1],"bonePose":[0,1,0,0,1,0,0]},
            {"type":"mesh","name":"n","path":"box","vertices":[0,0,1,0,1,1],"uvs":[0,0,1,0,1,1],"triangles":[0,1,7]},
            {"type":"mesh","name":"o","path":"box"},{"name":"nowhere"},{"type":"armature","name":"child"}]}]}],
        "animation":[{"bone":[{"name":"q","rotateFrame":[{}]},{"name":"a","rotateFrame":[{"duration":-5,"curve":[1]},{"duration":1e30,"clockwise":900}]}],
            "slot":[{"name":"s","displayFrame":[{"value":99}]}],"zOrder":{"frame":[{"zOrder":[7,1,-1,0,0]}]},
            "ffd":[{"slot":"s","name":"m","frame":[{"offset":-3,"vertices":[1,2,3,4,5,6,7,8,9,10]}]}]}]}]})";
    const Rig2D rig = read(bad);
    CHECK(poseAt(rig, 0.0f).pieces[0] == -1);
}

TEST_CASE("DragonBones: the fox of the assets (#534)") {
    AssetManager assets;
    registerRig2DLoader(assets);
    const Handle<Rig2D> fox = assets.loadNow<Rig2D>("rigs/fox_ske.json");
    REQUIRE(fox.ready());
    CHECK(fox->texture == "rigs/fox_tex.png");
    CHECK(fox->findClip("run") >= 0);
    RigPlayer2D player(std::shared_ptr<const Rig2D>(std::shared_ptr<void>(), &*fox));
    CHECK(player.playing("idle"));
    // Its feet are on the ground, at the end of legs that bend to reach them
    checkPoint(player.jointTip("leg_f2"), {5.0f, -6.0f}, 0.2f);
    checkPoint(player.jointTip("leg_b2"), {-3.0f, -6.0f}, 0.2f);
    player.setSkin("arctic");
    player.update(0.0f);
    CHECK(player.rig().pieceOf(1, fox->findSlot("lantern"), 0) == fox->findPiece("lantern"));
}
