// Actors that go to their marks, from cutscenes and dialogues (#546)
#include <doctest/doctest.h>

#include <mge/core/ecs/Registry.h>
#include <mge/gltf/GltfModel.h>
#include <mge/narrative/CutscenePlayer.h>
#include <mge/narrative/DialogueStage.h>
#include <mge/narrative/SceneConvention.h>

#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace mge;
using namespace mge::narrative;

namespace {
    // Ana goes to the bench and sits down; Ben goes to her when she's there, and turns to the window
    const char* kScene = R"({
        "format": "mge-cutscene", "sections": {
            "main": {"duration": 9, "next": "after", "tracks": [
                {"type": "stage", "actor": "Ana", "keys": [
                    {"time": 0.5, "do": "walk", "to": "MARK_bench"}]},
                {"type": "stage", "actor": "Ben", "keys": [
                    {"time": 0, "do": "place", "to": "door"},
                    {"time": 6, "do": "turn", "position": [9, 0, 9]},
                    {"time": 2, "do": "walk", "to": "Ana", "distance": 1.5, "seconds": 3},
                    {"time": 7, "do": "turn", "facing": 0}]}]},
            "after": {"duration": 4, "tracks": [
                {"type": "stage", "actor": "Ana", "keys": [
                    {"time": 0, "do": "stand"},
                    {"time": 1.5, "do": "walk", "position": [0, 0, 4], "gait": "run"}]}]},
            "talk": {"duration": 6, "tracks": [
                {"type": "stage", "actor": "Ana", "keys": [
                    {"time": 0, "do": "walk", "position": [0, 0, 3]},
                    {"time": 4, "do": "walk", "to": "door", "seconds": 1.5}]},
                {"type": "dialogue", "cues": [{"time": 1, "node": "Ask"}]}]}
        }})";

    std::optional<Cutscene> parse(const std::string& text, std::vector<std::string>* errors = nullptr) {
        const json::ParseResult parsed = json::parse(text);
        REQUIRE_MESSAGE(parsed, parsed.error);
        return parseCutscene(*parsed.value, errors);
    }

    struct Set {
        Registry registry;
        Entity ana = registry.create(), ben = registry.create();
        std::shared_ptr<StageSet> stage = std::make_shared<StageSet>();
        CutscenePlayer player;

        Set() {
            auto moves = std::make_shared<StageMoves>();
            moves->gaits["walk"] = {"walk"};
            moves->gaits["run"] = {"run", 4.0f};
            moves->poses["sit"] = {"sit_down", "sitting", "stand_up"};
            for (const Entity entity : {ana, ben}) {
                registry.add<Transform>(entity);
                registry.add<Staging>(entity).moves = moves;
            }
            stage->marks["bench"] = {{-3, 0, 2}, facing(90), "sit"};
            stage->marks["door"] = {{5, 0, 0}, facing(-90), {}};
            player.setCutscene(std::make_shared<const Cutscene>(*parse(kScene)));
            player.setStage(stage);
            player.bind("Ana", ana);
            player.bind("Ben", ben);
        }
        glm::vec3 at(Entity entity) { return registry.get<Transform>(entity).position; }
        float yaw(Entity entity) { return yawOf(registry.get<Transform>(entity).rotation); }
        Staging& staging(Entity entity) { return registry.get<Staging>(entity); }
        void step(float dt = 1.0f / 60.0f) {
            player.update(registry, dt);
            updateStaging(registry, dt);
        }
        void run(float seconds) {
            for (int i = 0; i < int(std::lround(seconds * 60.0f)); ++i) step();
        }
    };

    bool same(Set& a, Set& b, float within) {
        for (const auto& [x, y] : {std::pair{a.ana, b.ana}, std::pair{a.ben, b.ben}}) {
            if (glm::distance(a.at(x), b.at(y)) > within) return false;
            if (std::abs(std::remainder(a.yaw(x) - b.yaw(y), 360.0f)) > within * 200.0f) return false;
            const auto& over = a.registry.get<AnimationOverlay>(x).clips;
            const auto& other = b.registry.get<AnimationOverlay>(y).clips;
            if (over.size() != other.size()) return false;
            for (std::size_t i = 0; i < over.size(); ++i)
                if (over[i].clip != other[i].clip || std::abs(over[i].weight - other[i].weight) > 0.1f)
                    return false;
        }
        return true;
    }
} // namespace

TEST_CASE("staging in a cutscene: marks, somebody, and turns (#546)") {
    Set s;
    REQUIRE(s.player.play());
    s.step(0.0f);
    CHECK(s.at(s.ben) == glm::vec3(5, 0, 0));
    s.run(5.0f);
    CHECK(s.staging(s.ana).pose() == "sit");
    CHECK(glm::distance(s.at(s.ana), glm::vec3(-3, 0, 2)) < 1e-3f);
    // To where she was going when he started, which is on her way
    const glm::vec3 there = s.at(s.ben);
    CHECK_FALSE(s.staging(s.ben).busy());
    s.run(0.5f);
    CHECK(s.at(s.ben) == there);
    s.run(1.4f);
    CHECK(s.yaw(s.ben) == doctest::Approx(glm::degrees(std::atan2(9 - there.x, 9 - there.z))).epsilon(0.01));
    s.run(1.6f);
    CHECK(s.yaw(s.ben) == doctest::Approx(0).epsilon(0.01));
    CHECK(s.player.section() == "main");

    s.run(3.6f); // The next section, from there
    CHECK(s.player.section() == "after");
    CHECK(s.staging(s.ana).pose().empty());
    CHECK(glm::distance(s.at(s.ana), glm::vec3(0, 0, 4)) < 1e-3f);
    CHECK(s.at(s.ben) == there);
    s.run(1.0f);
    CHECK_FALSE(s.player.playing());
    CHECK_FALSE(s.staging(s.ana).held()); // The game has them again
    CHECK(glm::distance(s.at(s.ana), glm::vec3(0, 0, 4)) < 1e-3f);
}

TEST_CASE("staging in a cutscene: playing, seeking and skipping end the same way (#546)") {
    Set played;
    played.player.play();
    played.step(0.0f);
    Set sought;
    sought.player.play();
    sought.step(0.0f);
    for (const float time : {1.0f, 2.5f, 3.1f, 4.2f, 5.0f, 6.3f, 7.4f, 8.9f}) {
        played.run(time - played.player.time());
        sought.player.seek(sought.registry, 8.0f); // Also backwards
        sought.player.seek(sought.registry, 0.0f);
        sought.player.seek(sought.registry, played.player.time());
        CAPTURE(time);
        CHECK(same(played, sought, 1e-3f));
    }
    // It ends while she still runs, and she gets there
    Set a, b;
    a.player.play();
    b.player.play();
    a.run(13.1f);
    b.step(0.0f);
    b.player.skip(b.registry);
    REQUIRE_FALSE(a.player.playing());
    REQUIRE_FALSE(b.player.playing());
    updateStaging(b.registry, 0.1f);
    CHECK(same(a, b, 0.02f));
}

TEST_CASE("staging in a cutscene: a dialogue moves them meanwhile (#546)") {
    Set s;
    DialogueProgram program;
    REQUIRE(
        program.parse("title: Ask\n---\nBen: Come here.\n<<walk Ana bench>>\n<<wait Ana>>\n<<turn Ben Ana>>\n"
                      "<<place Ana door now>>\nAna: And now? #walk:Ben\n<<dance>>\n===\n"));
    DialogueRunner runner(program);
    s.player.setDialogue(&runner);
    DialogueStage talk;
    talk.place = s.stage;
    talk.bind("Ana", s.ana);
    talk.bind("Ben", s.ben);
    s.registry.get<Transform>(s.ben).position = {2, 0, -4};
    int unknown = 0;
    const auto step = [&] { // As a game does
        while (runner.running() && runner.step() == DialogueRunner::Step::Command &&
               !talk.waiting(s.registry)) {
            unknown += !talk.handleCommand(s.registry, runner.command());
            if (talk.waiting(s.registry)) break;
            runner.advance();
        }
        s.player.update(s.registry, 1.0f / 60.0f);
        talk.update(s.registry, runner);
        updateStaging(s.registry, 1.0f / 60.0f);
    };
    REQUIRE(s.player.play("talk"));
    for (int i = 0; i < 62; ++i) step();
    REQUIRE(s.player.waiting());
    const float before = s.at(s.ana).z;
    CHECK(before > 0.1f);
    for (int i = 0; i < 20; ++i) step();
    CHECK(s.at(s.ana).z > before + 0.2f); // She goes on
    runner.advance();
    for (int i = 0; i < 30; ++i) step();
    CHECK(runner.command().name == "wait");
    CHECK(s.staging(s.ana).pose() == "sit");
    for (int i = 0; i < 400; ++i) step();
    CHECK(runner.step() == DialogueRunner::Step::Line);
    CHECK(s.yaw(s.ben) == doctest::Approx(glm::degrees(std::atan2(-5.0f, 6.0f))).epsilon(0.01));
    CHECK(glm::distance(s.at(s.ana), s.at(s.ben)) == doctest::Approx(1.0f)); // From the door
    CHECK(s.at(s.ana).x > 2.0f);
    runner.advance();
    for (int i = 0; i < 30; ++i) step();
    CHECK(unknown == 1);
    CHECK_FALSE(s.player.waiting());
    const glm::vec3 now = s.at(s.ana);
    CHECK(glm::distance(now, glm::vec3(2, 0, -4)) == doctest::Approx(1.0f));
    while (s.player.playing() && s.player.time() < 3.9f) step();
    CHECK(s.at(s.ana) == now); // Until the next key
    while (s.player.playing()) step();
    CHECK(glm::distance(s.at(s.ana), glm::vec3(5, 0, 0)) < 1e-3f);

    // What was skipped is there at once
    CHECK(talk.handleCommand(s.registry, {"walk", {"Ana", "bench"}}, true));
    CHECK(talk.handleCommand(s.registry, {"wait", {}}, true));
    CHECK_FALSE(talk.waiting(s.registry));
    updateStaging(s.registry, 0.0f);
    CHECK(glm::distance(s.at(s.ana), glm::vec3(-3, 0, 2)) < 1e-3f);
    CHECK(talk.handleCommand(s.registry, {"stand", {"Ana"}}, true));
    CHECK(s.staging(s.ana).pose().empty());
    for (const DialogueCommand& wrong :
         {DialogueCommand{"walk", {"Ana"}}, DialogueCommand{"walk", {"Ana", "moon"}},
          DialogueCommand{"walk", {"Eve", "door"}}, DialogueCommand{"stand", {}},
          DialogueCommand{"place", {"Ana", "Ben"}}, DialogueCommand{"turn", {"Ana", "Ana"}}})
        CHECK(talk.handleCommand(s.registry, wrong)); // Only a log
    CHECK_FALSE(s.staging(s.ana).pose() == "sit");
}

TEST_CASE("staging in a cutscene: errors have a place (#546)") {
    const auto errors = [](const std::string& tracks) {
        std::vector<std::string> out;
        parse(R"({"format": "mge-cutscene", "tracks": [)" + tracks + "]}", &out);
        std::string all;
        for (const std::string& line : out) all += line + "\n";
        return all;
    };
    CHECK(errors(R"({"type": "stage", "actor": "Ana", "keys": [{"time": 0, "do": "dance"}]})")
              .find("/tracks/0/keys/0/do") != std::string::npos);
    CHECK(
        errors(R"({"type": "stage", "actor": "Ana", "keys": [{"time": 0, "do": "walk"}]})").find("\"to\"") !=
        std::string::npos);
    CHECK(errors(R"({"type": "stage", "actor": "Ana", "keys": [{"time": 0, "do": "turn", "to": "Ana"}]})")
              .find("itself") != std::string::npos);
    const std::string track = R"({"type": "stage", "actor": "Ana", "keys": [{"time": 0, "do": "stand"}]})";
    CHECK(errors(track).empty());
    CHECK(errors(track + "," + track).find("already") != std::string::npos);
    CHECK(errors(R"({"type": "transform", "actor": "Ana", "keys": []},)" + track).find("/tracks/0") !=
          std::string::npos);
}

TEST_CASE("staging: marks of a glTF scene (#546)") {
    GltfModel model;
    for (const char* name : {"MARK_bench__posesit", "MARK_door.001"}) {
        GltfNode node;
        node.name = name;
        node.transform.position = {float(model.nodes.size()), 0, 2};
        node.transform.rotation = facing(90);
        model.nodes.push_back(node);
    }
    const SceneConvention room = parseSceneConvention(model);
    CHECK(room.warnings.empty());
    REQUIRE(room.marks.size() == 2);
    StageSet stage;
    Transform root;
    root.position = {10, 0, 0};
    root.rotation = facing(90);
    addConventionMarks(room, stage, root.localMatrix());
    REQUIRE(stage.find("MARK_bench"));
    CHECK(stage.find("bench")->pose == "sit");
    CHECK(glm::distance(stage.find("bench")->position, glm::vec3(12, 0, 0)) < 1e-5f);
    CHECK(std::abs(yawOf(stage.find("door")->rotation)) == doctest::Approx(180.0f));
    CHECK_FALSE(stage.find("window"));
}
