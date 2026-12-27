// Cutscenes as data (#541): what each track does, sections, dialogues that branch, seeking and skipping
#include <doctest/doctest.h>

#include <mge/core/AssetManager.h>
#include <mge/core/anim/Attention.h>
#include <mge/core/anim/Face.h>
#include <mge/core/anim/BodyGesture.h>
#include <mge/core/anim/LipSync.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/narrative/CutscenePlayer.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using namespace mge;
using namespace mge::narrative;
using Type = CutsceneEvent::Type;

namespace {
    const char* kScene = R"({
        "format": "mge-cutscene", "blendOut": 1,
        "grades": {"noir": {"saturation": 0}},
        "shots": {
            "wide": {"position": [0, 2, 8], "target": [0, 2, 0], "fov": 60, "letterbox": 2.39, "grade": "noir"},
            "ana":  {"position": [2, 2, 2], "target": [2, 2, 0], "fov": 30, "lights": [{"name": "lamp"}]}
        },
        "sections": {
            "main": {"next": "goodbye", "tracks": [
                {"type": "camera", "keys": [{"time": 2, "shot": "ana", "blend": 1, "ease": "linear"},
                                            {"time": 0, "shot": "wide"}]},
                {"type": "animation", "actor": "Ana", "clips": [
                    {"time": 0, "clip": "sit", "in": 0, "loop": true},
                    {"time": 2, "clip": "stand", "in": 0.5, "speed": 2, "offset": 0.25}]},
                {"type": "transform", "actor": "Ana", "keys": [
                    {"time": 1}, {"time": 3, "position": [4, 0, 0]}, {"time": 4, "rotation": [0, 90, 0]}]},
                {"type": "morph", "actor": "Ana", "target": "smile", "keys": [
                    {"time": 1, "value": 0}, {"time": 2, "value": 1, "ease": "linear"}]},
                {"type": "emotion", "actor": "Ana", "keys": [
                    {"time": 0.5, "emotion": "sad"}, {"time": 2, "emotion": "angry", "intensity": 0.8, "in": 1}]},
                {"type": "gesture", "actor": "Ana", "cues": [{"time": 1.9, "name": "nod"},
                                                              {"time": 3.4, "name": "nod", "weight": 0.5}]},
                {"type": "look", "actor": "Ana", "keys": [
                    {"time": 0.5, "target": "Ben", "in": 0.5}, {"time": 2, "target": "camera", "in": 1}]},
                {"type": "value", "name": "rain", "keys": [{"time": 0, "value": 2}, {"time": 4, "value": 4, "ease": "linear"}]},
                {"type": "sound", "cues": [{"time": 0, "id": "rain"}]},
                {"type": "line", "cues": [{"time": 0.5, "speaker": "Ana", "text": "You came.", "voice": "ana_1", "duration": 1}]},
                {"type": "event", "cues": [{"time": 2.5, "name": "open_door", "args": ["left", 2]}]},
                {"type": "dialogue", "cues": [{"time": 3.5, "node": "Ask"}]}
            ]},
            "angry": {"next": "goodbye", "duration": 1, "tracks": [
                {"type": "transform", "actor": "Ben", "keys": [{"time": 1, "position": [0, 0, -5]}]},
                {"type": "event", "cues": [{"time": 1, "name": "slam"}]}]},
            "goodbye": {"tracks": [
                {"type": "look", "actor": "Ana", "keys": [{"time": 0.5, "position": [4, 1.6, 20], "weight": 0.5, "in": 1}]},
                {"type": "emotion", "actor": "Ana", "keys": [{"time": 1, "emotion": "none", "in": 2}]},
                {"type": "camera", "keys": [{"time": 0, "shot": {"position": [0, 1, 5], "target": [0, 1, 0]}}]},
                {"type": "animation", "actor": "Ana", "clips": [{"time": 0, "clip": "wave", "duration": 1.5, "in": 0.5, "out": 0.5}]},
                {"type": "transform", "actor": "Ana", "keys": [{"time": 2, "position": [4, 0, 6]}]}]}
        }
    })";
    const char* kYarn =
        "title: Ask\n---\nAna: Why?\n<<look ben>>\n-> I had to.\n    Ana: I see.\n-> None of your "
        "business.\n    <<section angry>>\n    Ana: Fine.\n===\n";

    std::shared_ptr<const Cutscene> parse(const std::string& text = kScene) {
        const json::ParseResult parsed = json::parse(text);
        REQUIRE_MESSAGE(parsed, parsed.error);
        std::vector<std::string> errors;
        std::optional<Cutscene> cutscene = parseCutscene(*parsed.value, &errors);
        for (const std::string& error : errors) MESSAGE(error);
        REQUIRE(cutscene);
        return std::make_shared<const Cutscene>(std::move(*cutscene));
    }

    struct Stage {
        Registry registry;
        DialogueProgram program;
        std::unique_ptr<DialogueRunner> runner;
        Entity ana, ben, camera;
        CutscenePlayer player;
        std::vector<CutsceneEvent> events;

        explicit Stage(bool dialogue = true) : player(parse()) {
            REQUIRE(program.parse(kYarn));
            runner = std::make_unique<DialogueRunner>(program);
            ana = registry.create();
            registry.add<Transform>(ana).position = {0.0f, 0.0f, 2.0f};
            registry.add<Attention>(ana);
            registry.add<BodyGestures>(ana).library = GestureLibrary::basic("head");
            registry.add<Face>(ana).rig.emotions = {{"sad", {}}, {"angry", {}}, {"happy", {}}};
            ben = registry.create();
            registry.add<Transform>(ben).position = {1.0f, 0.0f, 0.0f};
            camera = registry.create();
            registry.add<Transform>(camera).position = {9.0f, 9.0f, 9.0f};
            registry.add<Camera>(camera).fovY = 1.0f;
            player.bind("Ana", ana);
            player.bind("Ben", ben);
            player.setCamera(camera);
            if (dialogue) player.setDialogue(runner.get());
        }
        void update(float dt) {
            player.update(registry, dt);
            collect();
        }
        void collect() {
            for (CutsceneEvent& event : player.takeEvents()) events.push_back(std::move(event));
        }
        // Plays it as a game would, with this answer
        void run(std::size_t answer, float dt = 1.0f / 64.0f) {
            for (int i = 0; i < 10000 && player.playing(); ++i) {
                update(dt);
                if (!player.waiting() || !runner->running()) continue;
                if (runner->step() == DialogueRunner::Step::Options) runner->choose(answer);
                if (runner->step() == DialogueRunner::Step::Command) player.handleCommand(runner->command());
                runner->advance();
            }
            CHECK_FALSE(player.playing());
        }
        std::vector<std::string> ids(Type type) const {
            std::vector<std::string> out;
            for (const CutsceneEvent& event : events)
                if (event.type == type) out.push_back(event.id);
            return out;
        }
        // How much she feels that
        float feels(const std::string& emotion) {
            for (const EmotionWeight& item : registry.get<Face>(ana).mix())
                if (item.emotion == emotion) return item.weight;
            return 0.0f;
        }
        glm::vec3 at(Entity entity) { return registry.get<Transform>(entity).position; }
        Attention& looks() { return registry.get<Attention>(ana); }
        const std::vector<ClipPlay>& clips() { return registry.get<AnimationOverlay>(ana).clips; }
    };

    bool close(const glm::vec3& a, const glm::vec3& b) {
        return glm::distance(a, b) < 1e-3f;
    }
} // namespace

TEST_CASE("cutscene: the tracks at each moment (#541)") {
    Stage s;
    CHECK(s.player.cutscene()->actors() == std::vector<std::string>{"Ana", "Ben"});
    CHECK(s.player.play());
    s.update(0.0f);
    CHECK(s.player.section() == "main");
    CHECK(s.player.duration() == 4.0f);
    CHECK(s.ids(Type::Sound) == std::vector<std::string>{"rain"});
    CHECK(close(s.at(s.camera), {0.0f, 2.0f, 8.0f}));
    CHECK(s.registry.get<Camera>(s.camera).fovY == doctest::Approx(glm::radians(60.0f)));
    CHECK(s.player.view().shot == "wide");
    CHECK(s.player.view().grade.saturation == 0.0f);
    CHECK(s.player.view().letterbox == doctest::Approx(2.39f));
    REQUIRE(s.clips().size() == 1);
    CHECK(s.clips()[0].clip == "sit");
    CHECK(s.clips()[0].loop);
    CHECK(s.player.lines().empty());

    s.update(1.0f);
    CHECK(close(s.at(s.ana), {0.0f, 0.0f, 2.0f})); // A key without anything: still where it was
    REQUIRE(s.player.lines().size() == 1);
    CHECK(s.player.lines()[0]->text == "You came.");
    REQUIRE(s.ids(Type::Line).size() == 1);
    CHECK(s.events[1].voice == "ana_1");
    CHECK(s.player.value("rain") == doctest::Approx(2.5f));
    CHECK(s.player.value("snow", 7.0f) == 7.0f);

    s.update(1.25f); // 2.25
    CHECK(s.ids(Type::Light) == std::vector<std::string>{"lamp"});
    CHECK(close(s.at(s.camera), {0.5f, 2.0f, 6.5f}));
    CHECK(s.player.view().grade.saturation == 0.0f); // This shot has no grade of its own
    CHECK(s.at(s.ana).x == doctest::Approx(2.5f));
    REQUIRE(s.clips().size() == 2); // The new one over the old one, until it's all there
    CHECK(s.clips()[0].clip == "sit");
    CHECK(s.clips()[0].weight == 1.0f);
    CHECK(s.clips()[1].weight == doctest::Approx(0.5f));
    CHECK(s.clips()[1].time == doctest::Approx(0.75f));
    REQUIRE(s.registry.get<AnimationOverlay>(s.ana).morphs.size() == 1);
    CHECK(s.registry.get<AnimationOverlay>(s.ana).morphs[0].value == 1.0f);

    s.update(1.0f); // 3.25
    REQUIRE(s.clips().size() == 1);
    CHECK(s.clips()[0].clip == "stand");
    REQUIRE(s.ids(Type::Event) == std::vector<std::string>{"open_door"});
    const auto door = std::find_if(s.events.begin(), s.events.end(),
                                   [](const CutsceneEvent& e) { return e.type == Type::Event; });
    CHECK(door->args == std::vector<std::string>{"left", "2"});
    CHECK_FALSE(door->skipped);
}

TEST_CASE("cutscene: the camera comes from the game and goes back to it (#541)") {
    Stage s(false);
    s.player.setCutscene(parse(R"({"format": "mge-cutscene", "blendOut": 1, "duration": 4, "tracks": [
        {"type": "camera", "keys": [{"time": 0, "blend": 2, "ease": "linear",
                                     "shot": {"position": [1, 9, 9], "target": [1, 9, 0]}}]}]})"));
    REQUIRE(s.player.play());
    s.update(1.0f);
    CHECK(close(s.at(s.camera), {5.0f, 9.0f, 9.0f}));
    s.update(0.5f);
    CHECK(close(s.at(s.camera), {3.0f, 9.0f, 9.0f})); // From where the game had it, not from where it was
    s.registry.get<Transform>(s.camera).position = {17.0f, 9.0f, 9.0f}; // The game moves its camera meanwhile
    s.update(2.0f);
    CHECK(close(s.at(s.camera), {9.0f, 9.0f, 9.0f}));
    s.update(1.0f);
    CHECK_FALSE(s.player.playing());
    CHECK(close(s.at(s.camera), {17.0f, 9.0f, 9.0f}));
    CHECK(s.registry.get<Camera>(s.camera).fovY == 1.0f);
    CHECK(s.ids(Type::Finished).size() == 1);
}

TEST_CASE("cutscene: a choice in a dialogue says what comes next (#541)") {
    Stage s;
    REQUIRE(s.player.play());
    for (int i = 0; i < 10; ++i) s.update(0.5f);
    CHECK(s.player.waiting());
    CHECK(s.player.time() == 3.5f);
    CHECK(s.ids(Type::Dialogue) == std::vector<std::string>{"Ask"});
    REQUIRE(s.runner->step() == DialogueRunner::Step::Line);
    CHECK(s.runner->line().text == "Why?");

    SUBCASE("on with this section") {
        s.run(0);
        CHECK(s.ids(Type::Event) == std::vector<std::string>{"open_door"});
        CHECK(close(s.at(s.ben), {1.0f, 0.0f, 0.0f}));
    }
    SUBCASE("to another section, and its next one") {
        s.runner->advance(); // <<look ben>>
        s.runner->advance();
        REQUIRE(s.runner->step() == DialogueRunner::Step::Options);
        s.runner->choose(1);
        s.runner->advance();
        REQUIRE(s.runner->step() == DialogueRunner::Step::Command);
        CHECK(s.player.handleCommand(s.runner->command()));
        CHECK_FALSE(s.player.handleCommand({"look", {"ben"}}));
        s.runner->advance();
        s.update(0.5f);
        CHECK(s.player.section() == "main"); // "Fine." is still to be read
        s.runner->advance();
        s.update(0.5f);
        CHECK(s.player.section() == "angry");
        CHECK(s.player.time() == 0.5f);
        CHECK(close(s.at(s.camera), {2.0f, 2.0f, 2.0f})); // Without a camera of its own, the one there was
        s.run(1);
        CHECK(s.ids(Type::Event) == std::vector<std::string>{"open_door", "slam"});
        CHECK(close(s.at(s.ben), {0.0f, 0.0f, -5.0f}));
    }
    CHECK(close(s.at(s.ana), {4.0f, 0.0f, 6.0f}));
    CHECK(s.clips().empty());
    CHECK(close(s.at(s.camera), {9.0f, 9.0f, 9.0f}));
}

TEST_CASE("cutscene: clips go on below the first ones of the next section (#541)") {
    Stage s;
    REQUIRE(s.player.play("main"));
    s.update(3.5f);
    while (s.runner->running()) {
        if (s.runner->step() == DialogueRunner::Step::Options) s.runner->choose(0);
        s.runner->advance();
    }
    s.update(0.75f); // 0.25 into the next one
    REQUIRE(s.player.section() == "goodbye");
    REQUIRE(s.clips().size() == 2);
    CHECK(s.clips()[0].clip == "stand");
    CHECK(s.clips()[0].weight == 1.0f);
    CHECK(s.clips()[1].clip == "wave");
    CHECK(s.clips()[1].weight == doctest::Approx(0.5f));
    s.update(0.25f);
    CHECK(s.clips().size() == 1);
    s.update(0.75f);
    CHECK(s.clips()[0].weight == doctest::Approx(0.5f)); // "out"
    s.update(0.25f);
    CHECK(s.clips().empty());
}

TEST_CASE("cutscene: skipping and seeking end as playing it (#541)") {
    for (const std::size_t answer : {std::size_t(0), std::size_t(1)}) {
        Stage played, coarse, skipped;
        played.player.play();
        played.run(answer);
        coarse.player.play();
        coarse.run(answer, 0.7f);
        skipped.player.play();
        skipped.update(0.1f);
        skipped.player.skip(skipped.registry); // To the choice
        skipped.collect();
        CHECK(skipped.player.waiting());
        REQUIRE(skipped.runner->step() == DialogueRunner::Step::Options);
        CHECK(skipped.ids(Type::Event) == std::vector<std::string>{"open_door", "look"});
        CHECK(std::all_of(skipped.events.begin(), skipped.events.end(),
                          [](const CutsceneEvent& e) { return e.skipped || e.type != Type::Event; }));
        CHECK(skipped.ids(Type::Sound) == std::vector<std::string>{"rain"}); // From before
        CHECK(skipped.ids(Type::Line).empty());
        CHECK(skipped.ids(Type::Jumped).size() == 1);
        skipped.player.skip(skipped.registry); // Nobody can choose for the player
        CHECK(skipped.player.waiting());
        skipped.runner->choose(answer);
        skipped.runner->advance();
        skipped.player.skip(skipped.registry); // The rest
        CHECK_FALSE(skipped.player.playing());
        for (Stage* s : {&coarse, &skipped}) {
            for (Entity Stage::* who : {&Stage::ana, &Stage::ben, &Stage::camera}) {
                const Transform& a = played.registry.get<Transform>(played.*who);
                const Transform& b = s->registry.get<Transform>(s->*who);
                CHECK(a.position == b.position);
                CHECK(a.rotation == b.rotation);
            }
            CHECK(s->clips().empty());
            CHECK_FALSE(s->registry.get<Face>(s->ana).held());
            CHECK_FALSE(s->looks().held());
            CHECK(s->looks().headGaze().weight == 0.5f);
            CHECK(s->looks().headGaze().degrees == played.looks().headGaze().degrees);
        }
    }
}

TEST_CASE("cutscene: a moment is the same wherever it's reached from (#541)") {
    Stage stepped, sought;
    stepped.player.play();
    for (int i = 0; i < 9; ++i) stepped.update(0.25f);
    sought.player.play();
    sought.player.seek(sought.registry, 3.9f);
    sought.collect();
    CHECK_FALSE(sought.player.waiting()); // It passes by dialogues
    CHECK(sought.ids(Type::Event) == std::vector<std::string>{"open_door"});
    sought.player.seek(sought.registry, 2.25f);
    CHECK(sought.player.time() == stepped.player.time());
    CHECK(sought.at(sought.ana) == stepped.at(stepped.ana));
    CHECK(sought.at(sought.camera) == stepped.at(stepped.camera));
    REQUIRE(sought.clips().size() == stepped.clips().size());
    for (std::size_t i = 0; i < sought.clips().size(); ++i) {
        CHECK(sought.clips()[i].time == stepped.clips()[i].time);
        CHECK(sought.clips()[i].weight == stepped.clips()[i].weight);
    }
    const auto nods = [](Stage& s) { return s.registry.get<AnimationOverlay>(s.ana).turns; };
    REQUIRE(nods(sought).size() == 1);
    REQUIRE(nods(stepped).size() == 1);
    CHECK(nods(sought)[0].turn == nods(stepped)[0].turn);
    CHECK(nods(sought)[0].turn.x > 0.01f);
    CHECK(sought.feels("sad") > 0.5f);
    CHECK(sought.feels("sad") == stepped.feels("sad"));
    CHECK(sought.feels("angry") > 0.05f);
    CHECK(sought.feels("angry") == stepped.feels("angry"));
    CHECK(sought.looks().headGaze().degrees == stepped.looks().headGaze().degrees);
    CHECK(sought.looks().eyesGaze().degrees == stepped.looks().eyesGaze().degrees);
    CHECK(sought.looks().eyesGaze().degrees != sought.looks().headGaze().degrees);
    sought.player.seek(sought.registry, 0.0f);
    CHECK(sought.feels("sad") == 0.0f);
    CHECK(close(sought.at(sought.ana), {0.0f, 0.0f, 2.0f}));
    sought.events.clear();
    sought.update(0.0f);
    CHECK(sought.ids(Type::Sound) == std::vector<std::string>{"rain"}); // From the start again
}

TEST_CASE("cutscene: mouths say the lines (#542)") {
    const char* const scene = R"({"format": "mge-cutscene", "language": "es", "sections": {
        "main": {"next": "end", "tracks": [
            {"type": "visemes", "actor": "Ana", "cues": [{"time": 3, "text": "Oh", "duration": 1},
                                                         {"time": 1, "file": "ana_1.visemes.json"}]},
            {"type": "line", "cues": [
                {"time": 0.5, "speaker": "Ana", "text": "Not this one", "duration": 1},
                {"time": 2, "speaker": "Ben", "text": "Mamá.", "duration": 9},
                {"time": 2, "speaker": "Narrator", "text": "It rains.", "duration": 1}]}]},
        "end": {"duration": 1, "tracks": []}}})";
    std::vector<std::string> errors;
    const auto files = [](const std::string& path) -> std::optional<json::Value> {
        if (path != "ana_1.visemes.json") return std::nullopt;
        return *json::parse(
                    R"({"format": "mge-visemes", "duration": 1, "visemes": [[0, "aa"], [0.5, "PP"]]})")
                    .value;
    };
    const std::optional<Cutscene> cutscene = parseCutscene(*json::parse(scene).value, &errors, files);
    REQUIRE_MESSAGE(cutscene, (errors.empty() ? std::string() : errors.front()));
    CHECK(cutscene->actors() == std::vector<std::string>{"Ana"});

    Stage s;
    s.player.setCutscene(std::make_shared<const Cutscene>(*cutscene));
    s.registry.add<LipSync>(s.ana);
    s.registry.add<LipSync>(s.ben);
    const auto lips = [&](Entity entity) -> LipSync& { return s.registry.get<LipSync>(entity); };
    const auto update = [&](float dt) {
        s.update(dt);
        updateLipSync(s.registry, dt);
    };
    s.player.play();
    update(0.75f);
    CHECK_FALSE(lips(s.ana).speaking()); // The one that is written wins over what the line would give
    update(0.5f);
    CHECK(lips(s.ana).weights()[Viseme::Aa] > 0.95f);
    update(0.5f);
    CHECK(lips(s.ana).weights()[Viseme::Pp] > 0.95f);
    update(0.5f);
    CHECK_FALSE(lips(s.ana).speaking());
    const VisemeTrack mama = visemesFromText("Mamá.", 0.0f, "es");
    CHECK(lips(s.ben).speaking());
    CHECK(lips(s.ben).track()->duration == doctest::Approx(mama.duration)); // Not the 9 s of its text

    // The same from anywhere
    const VisemeWeights there = lips(s.ben).weights();
    s.player.seek(s.registry, 0.0f);
    s.player.seek(s.registry, 2.25f);
    updateLipSync(s.registry, 0.0f);
    CHECK(lips(s.ben).weights().amount == there.amount);

    lips(s.ben).speak(visemesFromText("No.", 5.0f)); // The game gives him something else to say
    update(0.1f);
    CHECK(lips(s.ben).track()->duration == doctest::Approx(5.0f));
    update(1.0f);
    CHECK(lips(s.ana).speaking());
    s.player.stop(s.registry);
    CHECK_FALSE(lips(s.ana).speaking());
    CHECK(lips(s.ben).speaking());

    CHECK_FALSE(parseCutscene(*json::parse(R"({"format": "mge-cutscene", "tracks": [{"type": "visemes",
        "actor": "Ana", "cues": [{"time": 0}, {"time": 1, "file": "gone.visemes.json"}]}]})")
                                   .value,
                              &errors, files)
                    .has_value());
    REQUIRE(errors.size() == 2);
    CHECK(errors[0].find("/tracks/0/cues/0: ") == 0);
    CHECK(errors[1].find("/tracks/0/cues/1/file: ") == 0);
}

TEST_CASE("cutscene: what they feel, and what the dialogue makes them feel (#543)") {
    Stage s;
    Face& face = s.registry.get<Face>(s.ana);
    face.feel("happy", 0.5f, 0.0f);
    s.player.play();
    s.update(0.4f);
    CHECK_FALSE(face.held()); // Not a word about it yet
    s.update(1.1f);
    CHECK(face.held());
    CHECK(s.feels("sad") == 1.0f);
    CHECK(s.feels("happy") == 0.0f);
    s.update(3.0f);
    REQUIRE(s.player.waiting());
    CHECK(s.feels("angry") == doctest::Approx(0.8f));
    CHECK(s.feels("sad") == 0.0f);

    face.feel("happy", 0.7f, 0.0f); // A tag of the dialogue
    s.update(0.5f);
    face.update(0.5f);
    CHECK_FALSE(face.held());
    CHECK(s.feels("happy") == doctest::Approx(0.7f));
    while (s.runner->running()) {
        if (s.runner->step() == DialogueRunner::Step::Options) s.runner->choose(0);
        s.runner->advance();
    }
    s.update(0.5f);
    REQUIRE(s.player.section() == "goodbye");
    CHECK(s.feels("happy") == doctest::Approx(0.7f)); // Until the next key
    s.update(2.0f);
    CHECK(face.held());
    CHECK(s.feels("happy") == doctest::Approx(0.35f));
    s.update(5.0f);
    REQUIRE_FALSE(s.player.playing());
    CHECK_FALSE(face.held());
    face.update(1.0f);
    CHECK(s.feels("happy") == doctest::Approx(0.7f)); // As the game has it
}

TEST_CASE("cutscene: where they look, and what the dialogue does with it (#545)") {
    Stage s;
    s.registry.add<Attention>(s.ben);
    Attention& looks = s.looks();
    const auto gazeTo = [&](const AttentionTarget& target) {
        return gazeAt(s.registry, s.ana, target).degrees;
    };
    s.player.play();
    s.update(0.4f);
    CHECK_FALSE(looks.held());
    s.update(0.2f); // The eyes go first
    CHECK(looks.held());
    CHECK(looks.eyesGaze().weight > looks.headGaze().weight);
    s.update(0.9f);
    CHECK(looks.headGaze().weight == 1.0f);
    CHECK(looks.headGaze().degrees.x == doctest::Approx(looks.reach.x)); // He is behind her
    s.registry.get<Transform>(s.ben).position = {1.0f, 0.0f, 4.0f};
    s.update(0.1f);
    CHECK(looks.headGaze().degrees == gazeTo({"ben", s.ben})); // It follows him
    s.update(1.8f);                                            // At 3.4: the camera
    CHECK(looks.headGaze().degrees == looks.eyesGaze().degrees);
    CHECK(looks.headGaze().degrees ==
          glm::clamp(gazeTo({"camera", kNullEntity, s.at(s.camera)}), -looks.reach, looks.reach));
    s.update(1.0f);
    REQUIRE(s.player.waiting()); // From here on, it is the dialogue's
    CHECK_FALSE(looks.held());
    looks.look("speaker", s.ben, attention::kSpeaker);
    looks.update(s.registry, s.ana, 5.0f);
    CHECK(looks.headGaze().degrees.x == doctest::Approx(gazeTo({"ben", s.ben}).x));
    s.runner->advance();
    while (s.runner->running()) {
        if (s.runner->step() == DialogueRunner::Step::Options) s.runner->choose(0);
        s.runner->advance();
    }
    s.update(0.4f);
    REQUIRE(s.player.section() == "main");
    CHECK_FALSE(looks.held()); // Until the next key
    looks.forget();

    // One that is there when a section ends goes on in the next one
    Stage on;
    on.player.setCutscene(parse(R"({"format": "mge-cutscene", "sections": {
        "main": {"next": "b", "duration": 1, "tracks": [{"type": "look", "actor": "Ana", "keys": [
            {"time": 0, "target": "Ben", "in": 0.5}]}]},
        "b": {"duration": 2, "tracks": []}}})"));
    on.registry.get<Transform>(on.ben).position = {1.0f, 0.0f, 4.0f};
    on.player.play();
    on.update(1.5f);
    REQUIRE(on.player.section() == "b");
    on.registry.get<Transform>(on.ben).position = {-1.0f, 0.0f, 4.0f};
    on.update(0.1f);
    CHECK(on.looks().held());
    CHECK(on.looks().headGaze().degrees.x < 0.0f);
    on.player.stop(on.registry);
    CHECK_FALSE(on.looks().held());
}

TEST_CASE("cutscene: gestures end while it waits, and go on after a section (#544)") {
    Stage s;
    const auto nods = [&] {
        const std::vector<JointTurn>& turns = s.registry.get<AnimationOverlay>(s.ana).turns;
        return std::any_of(turns.begin(), turns.end(),
                           [](const JointTurn& turn) { return turn.source == OverlaySource::Cutscene; });
    };
    s.player.play();
    s.update(3.4f);
    s.update(0.2f);
    REQUIRE(s.player.waiting());
    CHECK(nods());
    s.update(1.0f);
    CHECK_FALSE(nods());
    s.player.resume();
    s.runner->start("Ask"); // Without its end the player would wait
    while (s.runner->running()) {
        if (s.runner->step() == DialogueRunner::Step::Options) s.runner->choose(0);
        s.runner->advance();
    }
    s.update(0.1f);
    CHECK(s.player.time() == doctest::Approx(3.6f));
    CHECK_FALSE(nods()); // It doesn't nod again

    s.player.play();
    s.player.seek(s.registry, 3.45f);
    s.player.setDialogue(nullptr);
    s.update(0.06f);
    s.player.resume();
    s.update(0.55f);
    REQUIRE(s.player.section() == "goodbye");
    BodyGestures& gestures = s.registry.get<BodyGestures>(s.ana);
    CHECK(gestures.playing("nod"));
    updateBodyGestures(s.registry, 1.0f);
    CHECK_FALSE(gestures.playing("nod"));
}

TEST_CASE("cutscene: waiting, pausing, stopping (#541)") {
    Stage s(false); // The game does the dialogues by itself
    s.player.play();
    s.update(3.0f);
    s.player.setPaused(true);
    s.update(1.0f);
    CHECK(s.player.time() == 3.0f);
    s.player.setPaused(false);
    s.player.setCutscene(parse(R"({"format": "mge-cutscene", "tracks": [
        {"type": "animation", "actor": "Ana", "clips": [{"time": 0, "clip": "idle", "loop": true}]},
        {"type": "dialogue", "cues": [{"time": 1, "node": "X"}, {"time": 2, "node": "Bark", "hold": false}]}],
        "duration": 3})"));
    s.player.play();
    s.update(2.0f);
    CHECK(s.player.waiting());
    CHECK(s.player.time() == 1.0f);
    CHECK(s.clips()[0].time == 2.0f); // It still breathes
    s.player.skip(s.registry);
    CHECK(s.player.waiting());
    s.player.resume();
    s.update(1.5f);
    CHECK(s.player.time() == 2.5f);
    CHECK_FALSE(s.player.waiting());
    s.player.stop(s.registry);
    CHECK(s.clips().empty());
    CHECK_FALSE(s.player.playing());

    // Round in circles without any time in between
    s.player.setCutscene(parse(R"({"format": "mge-cutscene", "start": "a", "sections": {
        "a": {"tracks": [], "next": "b"}, "b": {"tracks": [], "next": "a"}}})"));
    s.player.play();
    s.update(0.1f);
    s.player.skip(s.registry);
    CHECK(s.player.playing());
}

TEST_CASE("cutscene: a component with a file that changes (#541)") {
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() /
        ("mge-cutscene-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(folder);
    const auto write = [&](const char* name, const std::string& text) {
        std::ofstream(folder / name, std::ios::binary) << text;
    };
    write("room.shots.json", R"({"format": "mge-shots", "shots": {"desk": {"position": [1, 0, 0]}}})");
    const std::string head =
        R"({"format": "mge-cutscene", "shots": "room.shots.json", "duration": 9, "tracks": [
        {"type": "camera", "keys": [{"time": 0, "shot": "desk"}]}, {"type": "value", "name": "x", "keys": [{"time": 0, "value": )";
    write("a.cutscene.json", head + "1}]}]}");

    AssetManager assets;
    registerCutsceneLoader(assets);
    World world;
    addCutsceneSystem(world);
    const Entity e = world.registry().create();
    world.registry().add<CutscenePlayer>(e, assets.load<Cutscene>((folder / "a.cutscene.json").string()));
    const auto player = [&]() -> CutscenePlayer& { return world.registry().get<CutscenePlayer>(e); };
    player().play(); // It may be still loading
    assets.finishAll();
    world.run(SystemPhase::Update, 0.5f);
    CHECK(player().playing());
    CHECK(player().time() == 0.5f);
    CHECK(player().view().position.x == 1.0f);
    CHECK(player().value("x") == 1.0f);

    write("a.cutscene.json", head + "25}]}]}");
    assets.reloadChanged();
    assets.finishAll();
    world.run(SystemPhase::Update, 0.5f);
    CHECK(player().time() == 1.0f);
    CHECK(player().value("x") == 25.0f);
    std::filesystem::remove_all(folder);
}

TEST_CASE("cutscene: errors say where (#541)") {
    const auto errorsOf = [](const std::string& text) {
        std::vector<std::string> errors;
        const json::ParseResult parsed = json::parse(text);
        REQUIRE_MESSAGE(parsed, parsed.error);
        CHECK_FALSE(parseCutscene(*parsed.value, &errors));
        return errors;
    };
    const auto tracks = [](const std::string& list) {
        return R"({"format": "mge-cutscene", "tracks": [)" + list + "]}";
    };
    using Errors = std::vector<std::string>;
    CHECK(errorsOf("{}").size() == 1);
    CHECK(errorsOf(R"({"format": "mge-cutscene"})").size() == 1);
    CHECK(errorsOf(tracks(R"({"type": "dance"})")) == Errors{"/tracks/0/type: unknown track \"dance\""});
    CHECK(errorsOf(tracks(R"({"type": "sound", "cues": [{"time": 0, "id": "x", "text": "y"}]})")) ==
          Errors{"/tracks/0/cues/0/text: unknown member"});
    CHECK(errorsOf(tracks(R"({"type": "morph", "actor": "A", "keys": []})")) ==
          Errors{"/tracks/0: it needs a \"target\""});
    CHECK(errorsOf(tracks(R"({"type": "camera", "keys": [{"time": -1, "shot": "x", "ease": "slow"}]})")) ==
          Errors{"/tracks/0/keys/0/time: it can't be negative",
                 "/tracks/0/keys/0/ease: unknown curve \"slow\"",
                 "/tracks/0/keys/0/shot: unknown shot \"x\""});
    CHECK(errorsOf(tracks(R"({"type": "emotion", "actor": "A", "keys": []},
                             {"type": "emotion", "actor": "A", "keys": []})")) ==
          Errors{"/tracks/1: \"A\" already has a track of emotions"});
    CHECK(errorsOf(R"({"format": "mge-cutscene", "sections": {"main": {"tracks": [], "next": "x"}}})") ==
          Errors{"/sections/main/next: unknown section \"x\""});
    CHECK(errorsOf(R"({"format": "mge-cutscene", "shots": "a.shots.json", "tracks": []})") ==
          Errors{"/shots: can't read \"a.shots.json\""});
}
