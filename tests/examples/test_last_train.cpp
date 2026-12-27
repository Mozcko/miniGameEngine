// The example of the last train (#541): its story without a window, and its characters
#include <doctest/doctest.h>

#include <examples/last_train/People.h>
#include <examples/last_train/Station.h>
#include <examples/last_train/Story.h>
#include <mge/core/anim/Face.h>
#include <mge/core/anim/BodyGesture.h>
#include <mge/core/anim/LipSync.h>
#include <mge/core/ecs/Transform.h>
#include <mge/gltf/GltfAnimation.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

using last_train::Story;

namespace {
    // Answers as a player who doesn't read
    void talk(Story& story, std::size_t answer) {
        mge::DialogueRunner& runner = story.dialogue();
        if (!runner.running()) return;
        if (runner.step() == mge::DialogueRunner::Step::Options) runner.choose(answer);
        if (runner.step() != mge::DialogueRunner::Step::Command) runner.advance(); // The story does those
    }
} // namespace

TEST_CASE("whoever speaks moves the mouth (#542)") {
    mge::Registry registry;
    Story story(registry);
    const mge::LipSync& ana = registry.get<mge::LipSync>(story.ana());
    const mge::LipSync& ben = registry.get<mge::LipSync>(story.ben());
    story.start();
    int lines = 0;
    for (int i = 0; i < 3000 && story.player().playing(); ++i) {
        story.update(1.0f / 30.0f);
        mge::DialogueRunner& runner = story.dialogue();
        if (!runner.running() || runner.step() != mge::DialogueRunner::Step::Line) {
            talk(story, 0);
            continue;
        }
        const bool hers = runner.line().speaker == "Ana";
        CHECK((hers ? ana : ben).speaking());
        CHECK_FALSE((hers ? ben : ana).speaking());
        for (int j = 0; j < 300 && (hers ? ana : ben).speaking(); ++j) story.update(1.0f / 30.0f);
        CHECK_FALSE((hers ? ana : ben).speaking()); // Until it has said it
        ++lines;
        runner.advance();
    }
    CHECK(lines == 7);
}

TEST_CASE("both choices end as they should, also when they are skipped (#541)") {
    for (const std::size_t answer : {std::size_t(0), std::size_t(1)}) {
        mge::Registry played, skipped;
        Story story(played), quick(skipped);
        REQUIRE(story.valid());
        story.start();
        std::vector<std::string> sounds;
        for (int i = 0; i < 3000 && story.player().playing(); ++i) {
            story.update(1.0f / 30.0f);
            talk(story, answer);
            for (std::string& sound : story.takeSounds()) sounds.push_back(std::move(sound));
        }
        CHECK(story.ending() == (answer == 0 ? "leave" : "stay"));
        // Ana remembers it (#549), and the end says what the others did
        CHECK(story.choices().option("last_word") == (answer == 0 ? "go" : "stay"));
        CHECK(story.choices().takeNotices().size() == 1);
        const std::vector<mge::narrative::ChoiceSummary> summary = story.summary();
        REQUIRE(summary.size() == 1);
        CHECK(summary[0].options.at(answer).chosen);
        CHECK(*summary[0].options.at(answer).share == doctest::Approx(answer == 0 ? 0.38f : 0.62f));
        CHECK(sounds == (answer == 0 ? std::vector<std::string>{"night", "train", "doors"}
                                     : std::vector<std::string>{"night", "train"}));

        quick.start();
        quick.skip();
        REQUIRE(quick.player().waiting());
        talk(quick, answer);
        while (quick.dialogue().running()) {
            quick.update(0.0f);
            talk(quick, answer);
        }
        quick.skip();
        CHECK_FALSE(quick.player().playing());
        CHECK(quick.ending() == story.ending());
        const auto at = [](mge::Registry& registry, mge::Entity entity) {
            return registry.get<mge::Transform>(entity).position;
        };
        CHECK(at(played, story.ana()) == at(skipped, quick.ana()));
        CHECK(at(played, story.ben()) == at(skipped, quick.ben()));
        CHECK(at(played, story.train()) == at(skipped, quick.train()));
        CHECK((at(played, story.ana()).x < -50.0f) == (answer == 0)); // On the train
    }
}

TEST_CASE("the characters are valid models with the clips of the cutscene (#541)") {
    last_train::PersonDesc desc;
    desc.ponytail = desc.longCoat = true;
    const mge::GltfModel model = last_train::person(desc);
    for (const mge::GltfMesh& mesh : model.meshes) {
        const mge::GltfPrimitive& part = mesh.primitives[0];
        CHECK(part.mesh.validate() == "");
        CHECK(part.joints.size() == part.mesh.vertexCount());
        for (const glm::vec4& w : part.weights) REQUIRE(w.x + w.y + w.z + w.w == doctest::Approx(1.0f));
        CHECK(part.targets.size() == mesh.targetNames.size());
        for (const mge::MorphTarget& target : part.targets)
            CHECK(target.positions.size() == part.mesh.vertexCount());
    }
    const auto skeleton = mge::buildSkeleton(model, 0);
    REQUIRE(skeleton);
    CHECK(skeleton->jointCount() == 24);
    std::vector<std::string> clips;
    for (const mge::AnimationClip& clip : mge::buildAnimationClips(model, 0)) clips.push_back(clip.name);

    mge::Registry registry;
    const Story story(registry);
    for (const auto& [name, section] : story.player().cutscene()->sections) {
        for (const auto& track : section.animations)
            for (const auto& clip : track.clips)
                CHECK_MESSAGE(std::find(clips.begin(), clips.end(), clip.clip) != clips.end(), clip.clip);
        for (const auto& track : section.gestures)
            for (const auto& cue : track.cues)
                CHECK_MESSAGE(registry.get<mge::BodyGestures>(story.ana()).library.find(cue.name), cue.name);
        for (const auto& track : section.emotions)
            for (const auto& key : track.keys)
                CHECK_MESSAGE(registry.get<mge::Face>(story.ana()).rig.emotions.count(key.emotion) == 1,
                              key.emotion);
    }
    // What the faces use is there
    const auto has = [&](const std::string& target) {
        const auto& names = model.meshes[1].targetNames;
        return std::find(names.begin(), names.end(), target) != names.end();
    };
    const mge::FaceRig& rig = registry.get<mge::Face>(story.ana()).rig;
    for (const auto& [name, emotion] : rig.emotions)
        for (const auto& target : emotion.targets) CHECK_MESSAGE(has(target.name), target.name);
    for (const auto& shape : rig.visemes.shapes) CHECK_MESSAGE(has(shape.target), shape.target);
    for (const std::string& target : rig.blink) CHECK(has(target));
    for (const std::string& eye : rig.eyes) CHECK(skeleton->find(eye) >= 0);
    // Waving is for the arm, and nodding for the head, also when she sits or walks (#544)
    const std::vector<mge::AnimationClip> moves = mge::buildAnimationClips(model, 0);
    for (const char* base : {"sit", "walk"}) {
        mge::AnimationOverlay below, over;
        below.play({base, 0.4f, true});
        over = below;
        mge::GestureLibrary known = registry.get<mge::BodyGestures>(story.ana()).library;
        known.gestures["wave"] = mge::BodyGesture::fromClip("wave", "arm_r");
        known.useClips(moves);
        mge::applyGesture(*known.find("wave"), 0.8f, 1.0f, over);
        mge::applyGesture(*known.find("nod"), 0.2f, 1.0f, over);
        mge::Pose a = skeleton->restPose(), b = a;
        mge::applyOverlay(below, *skeleton, moves, a);
        mge::applyOverlay(over, *skeleton, moves, b);
        const auto turned = [&](const char* joint) {
            const auto j = std::size_t(skeleton->find(joint));
            return glm::degrees(glm::angle(glm::conjugate(a.local[j].rotation) * b.local[j].rotation));
        };
        for (const char* still : {"hips", "spine", "chest", "thigh_l", "shin_r", "arm_l"})
            CHECK(a.local[std::size_t(skeleton->find(still))].rotation ==
                  b.local[std::size_t(skeleton->find(still))].rotation);
        CHECK(turned("arm_r") > 30.0f);
        CHECK(turned("head") == doctest::Approx(13.0f).epsilon(0.05));
    }
    CHECK(last_train::station().solid.validate() == "");
    CHECK(last_train::train().body.validate() == "");
}
