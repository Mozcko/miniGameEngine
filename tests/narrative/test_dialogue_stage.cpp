// Characters that act what a dialogue says (#543)
#include <doctest/doctest.h>

#include <mge/core/anim/Face.h>
#include <mge/core/anim/BodyGesture.h>
#include <mge/core/ecs/Registry.h>
#include <mge/narrative/DialogueStage.h>

#include <cmath>
#include <memory>
#include <string>

using namespace mge;
using namespace mge::narrative;

namespace {
    const char* kYarn = "title: Late\n---\n"
                        "Ana: You are late. #emotion:angry #gesture:nod:0.5\n"
                        "Ben: I know... #line:b1 #emotion:sad:0.6\n"
                        "<<emotion Ben happy 0.25>>\n"
                        "<<gesture Ben shrug>>\n"
                        "<<dance>>\n"
                        "Ana: Well. #emotion:none\n"
                        "It rains. #emotion:sad\n"
                        "Ana: Mamá, ven aquí. #emotion:hungry\n"
                        "===\n";
} // namespace

TEST_CASE("dialogue stage: tags and commands move the faces (#543)") {
    Registry registry;
    const Entity ana = registry.create(), ben = registry.create(), dog = registry.create();
    for (const Entity entity : {ana, ben}) {
        registry.add<Face>(entity).rig.emotions = {{"angry", {}}, {"sad", {}}, {"happy", {}}};
        registry.add<LipSync>(entity);
    }
    DialogueStage stage;
    stage.bind("Ana", ana);
    stage.bind("Ben", ben);
    stage.bind("Dog", dog); // Has neither
    DialogueProgram program;
    REQUIRE(program.parse(kYarn));
    DialogueRunner runner(program);
    REQUIRE(runner.start("Late"));

    registry.add<BodyGestures>(ana).library = GestureLibrary::basic("head");
    registry.add<BodyGestures>(ben).library = GestureLibrary::basic("head", "arm_l");
    const auto does = [&](Entity entity, const char* gesture) {
        return registry.get<BodyGestures>(entity).playing(gesture);
    };

    int unknown = 0;
    const auto next = [&] { // As a game does, for a moment
        runner.advance();
        for (; runner.step() == DialogueRunner::Step::Command; runner.advance())
            unknown += !stage.handleCommand(registry, runner.command());
        for (int i = 0; i < 4; ++i) {
            stage.update(registry, runner);
            updateFaces(registry, 0.1f);
            updateBodyGestures(registry, 0.1f);
            updateLipSync(registry, 0.1f);
        }
    };
    const auto feels = [&](Entity entity) {
        std::string out;
        for (const EmotionWeight& item : registry.get<Face>(entity).mix())
            out += item.emotion + " " + std::to_string(int(std::lround(item.weight * 100.0f)));
        return out;
    };
    const auto track = [&](Entity entity) { return registry.get<LipSync>(entity).track(); };

    next();
    CHECK(feels(ana) == "angry 100");
    CHECK(feels(ben).empty());
    CHECK(does(ana, "nod"));
    CHECK(registry.get<AnimationOverlay>(ana).turns.size() == 1);
    CHECK_FALSE(does(ben, ""));
    REQUIRE(track(ana));
    CHECK(track(ana)->duration == visemesFromText("You are late.").duration);
    const auto voice = std::make_shared<VisemeTrack>();
    voice->duration = 9.0f;
    stage.voice = [&](const DialogueLine& line) { return line.id == "b1" ? voice : nullptr; };
    next();
    CHECK(feels(ana) == "angry 100"); // Until something else
    CHECK(feels(ben) == "sad 60");
    CHECK(track(ben) == voice);
    CHECK_FALSE(registry.get<LipSync>(ana).speaking());
    next();
    CHECK(feels(ben) == "happy 25");
    CHECK(does(ben, "shrug"));
    CHECK_FALSE(does(ana, "")); // She has already nodded
    CHECK(feels(ana).empty());
    CHECK(unknown == 1); // The game has to know how to dance
    next();              // Nobody says it, so nobody feels it
    CHECK_FALSE(registry.get<LipSync>(ana).speaking());
    stage.language = "es";
    next();
    CHECK(feels(ana).empty()); // There is no such emotion
    REQUIRE(track(ana));
    CHECK(track(ana)->duration == visemesFromText("Mamá, ven aquí.", 0.0f, "es").duration);

    CHECK(stage.handleCommand(registry, {"emotion", {"Ana"}}));
    CHECK(stage.handleCommand(registry, {"emotion", {"Dog", "sad"}}));
    CHECK(stage.handleCommand(registry, {"gesture", {"Dog", "nod"}}));
    CHECK(stage.handleCommand(registry, {"gesture", {"Ana", "shrug"}})); // She doesn't know how
    CHECK_FALSE(does(ana, ""));
    CHECK(stage.handleCommand(registry, {"emotion", {"Ana", "sad", "much"}}));
}
