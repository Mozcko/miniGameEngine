#include <doctest/doctest.h>

#include <mge/core/AssetManager.h>
#include <mge/core/EventBus.h>
#include <mge/core/Json.h>
#include <mge/core/dialogue/Dialogue.h>
#include <mge/core/ecs/World.h>
#include <mge/gameplay/Quests.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

// Quests and objectives (#516)

using namespace mge;
using State = QuestState;

namespace {

    using Told = std::vector<std::string>;

    QuestLibrary quests(const std::string& members) {
        std::vector<std::string> errors;
        const auto library =
            parseQuestText(R"({"format": "mge-quests", "version": 1, "quests": {)" + members + "}}", &errors);
        for (const std::string& error : errors) {
            FAIL_CHECK(error);
        }
        REQUIRE(library.has_value());
        return *library;
    }

    struct Story {
        EventBus events;
        QuestLog log{&events};
        std::vector<QuestEvent> seen;

        explicit Story(const std::string& members) {
            events.subscribe<QuestEvent>([this](const QuestEvent& event) { seen.push_back(event); });
            log.use(quests(members));
        }
        // "done wolves.hunt 3/3" for each since the last call
        Told told() {
            events.dispatch();
            Told all;
            const char* const names[] = {"started", "progress", "done", "failed", "skipped"};
            for (const QuestEvent& event : seen) {
                std::string line =
                    std::string(names[static_cast<std::size_t>(event.kind)]) + " " + event.quest;
                line += event.objective.empty() ? "" : "." + event.objective;
                if (event.times > 0) {
                    line += " " + std::to_string(event.count) + "/" + std::to_string(event.times);
                }
                all.push_back(line);
            }
            seen.clear();
            return all;
        }
    };

    // The hunt can fail, and then there is another way; the prize is only for the first
    const char* const kWolves = R"("wolves": {
        "title": "Wolves at the gate", "description": "They took three sheep",
        "objectives": [
            {"name": "hunt", "title": "Kill the wolves", "count": {"event": "killed", "of": "wolf", "times": 3},
             "failWhen": [{"variable": "shepherd_dead"}]},
            {"name": "reward", "title": "Talk to the shepherd", "after": ["hunt"]},
            {"name": "revenge", "title": "Find who let them in", "afterFailed": ["hunt"]}],
        "data": {"gold": 50}})";

    // Two ways into the castle, and a secret on the way
    const char* const kCastle = R"("castle": {"objectives": [
        {"name": "bribe", "count": {"event": "paid", "of": "guard"}, "cancels": ["climb"]},
        {"name": "climb", "count": {"event": "reached", "of": "wall"}, "cancels": ["bribe"]},
        {"name": "secret", "count": {"event": "found", "of": "letter"}, "optional": true},
        {"name": "throne", "after": ["bribe", "climb"], "any": true}]})";

    json::Value parsed(const std::string& text) {
        const json::ParseResult result = json::parse(text);
        REQUIRE(result.value.has_value());
        return *result.value;
    }

    std::vector<std::string> errorsOf(const std::string& members) {
        std::vector<std::string> errors;
        const auto library =
            parseQuestText(R"({"format": "mge-quests", "version": 1, "quests": {)" + members + "}}", &errors);
        CHECK(library.has_value() == errors.empty());
        return errors;
    }

} // namespace

TEST_CASE("Quests: from the start to the end (#516)") {
    Story story(kWolves);
    QuestLog& log = story.log;
    CHECK(log.library().quest("wolves")->title == "Wolves at the gate");
    CHECK(log.library().quest("wolves")->data.integer("gold") == 50);
    CHECK(log.state("wolves") == State::Inactive);
    CHECK(log.find("wolves") == nullptr);
    CHECK(log.report("killed", "wolf") == 0); // Not yet
    CHECK(log.canStart("wolves"));
    CHECK(log.start("wolves"));
    CHECK_FALSE(log.start("wolves")); // Only once
    CHECK_FALSE(log.canStart("wolves"));
    CHECK_FALSE(log.start("dragons"));
    CHECK(story.told() == Told{"started wolves", "started wolves.hunt 0/3"});
    CHECK(log.state("wolves") == State::Active);
    CHECK(log.state("wolves", "hunt") == State::Active);
    CHECK(log.state("wolves", "reward") == State::Inactive);
    CHECK(log.state("wolves", "nothing") == State::Inactive);

    CHECK(log.report("killed", "bear") == 0);
    CHECK(log.report("seen", "wolf") == 0);
    CHECK(log.report("killed", "wolf", 0) == 0);
    CHECK(log.report("killed", "wolf", -2) == 0);
    CHECK(log.report("killed", "wolves") == 0); // Not a kind of wolf
    CHECK(log.report("killed", "wolf.white") == 1);
    CHECK(log.find("wolves")->objective("hunt")->count == 1);
    CHECK_FALSE(log.complete("wolves", "reward")); // Its turn hasn't come
    CHECK(story.told() == Told{"progress wolves.hunt 1/3"});
    CHECK(log.report("killed", "wolf", 5) == 1); // More than it needs
    CHECK(story.told() == Told{"progress wolves.hunt 3/3", "done wolves.hunt 3/3", "started wolves.reward"});
    CHECK(log.state("wolves", "revenge") == State::Skipped); // Nobody has heard of it: no event
    CHECK(log.report("killed", "wolf") == 0);

    CHECK(log.complete("wolves", "reward"));
    CHECK(story.told() == Told{"done wolves.reward", "done wolves"});
    CHECK(log.state("wolves") == State::Done);
    CHECK_FALSE(log.complete("wolves"));
    CHECK_FALSE(log.fail("wolves"));
    log.set("shepherd_dead", true); // Too late to matter
    CHECK(log.state("wolves", "hunt") == State::Done);
    CHECK(story.told().empty());
}

TEST_CASE("Quests: failing opens another way (#516)") {
    Story story(kWolves);
    QuestLog& log = story.log;
    log.start("wolves");
    log.report("killed", "wolf", 2);
    story.told();
    log.set("shepherd_dead", true);
    CHECK(story.told() == Told{"failed wolves.hunt 2/3", "started wolves.revenge"});
    CHECK(log.state("wolves") == State::Active);
    CHECK(log.state("wolves", "reward") == State::Skipped);
    CHECK(log.complete("wolves", "revenge"));
    CHECK(story.told() == Told{"done wolves.revenge", "done wolves"});

    // It fails there too: that was the last way
    REQUIRE(log.reset("wolves"));
    CHECK_FALSE(log.reset("wolves"));
    CHECK(log.state("wolves") == State::Inactive);
    CHECK(log.start("wolves")); // The shepherd is still dead
    CHECK(log.state("wolves", "revenge") == State::Active);
    story.told();
    CHECK(log.fail("wolves", "revenge"));
    CHECK(story.told() == Told{"failed wolves.revenge", "failed wolves"});
    CHECK(log.state("wolves") == State::Failed);
}

TEST_CASE("Quests: one of several ways, and what is optional (#516)") {
    Story story(kCastle);
    QuestLog& log = story.log;
    log.start("castle");
    CHECK(story.told() == Told{"started castle", "started castle.bribe 0/1", "started castle.climb 0/1",
                               "started castle.secret 0/1"});
    CHECK(log.report("reached", "wall") == 1);
    CHECK(story.told() == Told{"progress castle.climb 1/1", "done castle.climb 1/1",
                               "skipped castle.bribe 0/1", "started castle.throne"});
    CHECK(log.report("paid", "guard") == 0);
    CHECK(log.complete("castle", "throne"));
    CHECK(story.told() == Told{"done castle.throne", "skipped castle.secret 0/1", "done castle"});

    // Failing what is optional isn't the end
    log.reset("castle");
    log.start("castle");
    CHECK(log.fail("castle", "secret"));
    CHECK(log.state("castle") == State::Active);
    CHECK(log.report("paid", "guard") == 1);
    CHECK(log.complete("castle", "throne"));
    CHECK(log.state("castle") == State::Done);
    CHECK(log.state("castle", "secret") == State::Failed);

    // And the whole quest at once, by the game
    log.reset("castle");
    log.start("castle");
    story.told();
    CHECK(log.complete("castle"));
    CHECK(log.state("castle", "bribe") == State::Skipped);
    CHECK(story.told() == Told{"skipped castle.bribe 0/1", "skipped castle.climb 0/1",
                               "skipped castle.secret 0/1", "done castle"});
}

TEST_CASE("Quests: ways that close (#516)") {
    // Both must have failed; the third way needs one of the two and something that never comes
    Story story(R"("door": {"objectives": [
        {"name": "key"}, {"name": "lockpick"},
        {"name": "break", "afterFailed": ["key", "lockpick"]},
        {"name": "ask", "after": ["note"], "afterFailed": ["key"]},
        {"name": "note", "optional": true}]})");
    QuestLog& log = story.log;
    log.start("door");
    CHECK(log.fail("door", "key"));
    CHECK(log.state("door", "break") == State::Inactive);
    CHECK(log.state("door", "ask") == State::Inactive);
    CHECK(log.fail("door", "note"));
    CHECK(log.state("door", "ask") == State::Skipped);
    CHECK(log.state("door") == State::Active);
    SUBCASE("the other fails, too") {
        CHECK(log.fail("door", "lockpick"));
        CHECK(log.state("door", "break") == State::Active);
        CHECK(log.complete("door", "break"));
        CHECK(log.state("door") == State::Done);
    }
    SUBCASE("the other is done: nothing makes up for the key") {
        CHECK(log.complete("door", "lockpick"));
        CHECK(log.state("door", "break") == State::Skipped);
        CHECK(log.state("door") == State::Failed);
    }

    // Everything it needs hangs on what is optional, and that fails
    Story lost(
        R"("lost": {"objectives": [{"name": "map", "optional": true}, {"name": "treasure", "after": ["map"]}]})");
    lost.log.start("lost");
    lost.log.fail("lost", "map");
    CHECK(lost.told() == Told{"started lost", "started lost.map", "failed lost.map", "failed lost"});

    // One of two is enough: it waits for the other
    Story any(R"("any": {"objectives": [{"name": "a", "optional": true}, {"name": "b", "optional": true},
        {"name": "c", "after": ["a", "b"], "any": true}]})");
    any.log.start("any");
    any.log.fail("any", "a");
    CHECK(any.log.state("any", "c") == State::Inactive);
    any.log.complete("any", "b");
    CHECK(any.log.state("any", "c") == State::Active);

    // A way out of a way out
    Story chain(R"("chain": {"objectives": [
        {"name": "a"}, {"name": "b", "afterFailed": ["a"]}, {"name": "c", "afterFailed": ["b"]}]})");
    chain.log.start("chain");
    chain.log.fail("chain", "a");
    chain.log.fail("chain", "b");
    CHECK(chain.log.state("chain") == State::Active);
    chain.log.complete("chain", "c");
    CHECK(chain.log.state("chain") == State::Done);
}

TEST_CASE("Quests: conditions on variables (#516)") {
    const auto holds = [](const std::string& condition, const DialogueValue* value) {
        const QuestLibrary library =
            quests(R"("q": {"objectives": [{"name": "o", "when": [{"variable": "$x")" + condition + "}]}]}");
        std::map<std::string, DialogueValue, std::less<>> variables;
        if (value) {
            variables["x"] = *value;
        }
        return library.quest("q")->objectives[0].when[0].holds(variables);
    };
    const DialogueValue three = 3;
    const DialogueValue yes = true;
    const DialogueValue no = false;
    const DialogueValue red = "red";
    CHECK(holds("", &yes));
    CHECK(holds("", &three));
    CHECK_FALSE(holds("", &no));
    CHECK_FALSE(holds("", nullptr));
    CHECK(holds(R"(, "is": "red")", &red));
    CHECK_FALSE(holds(R"(, "is": "blue")", &red));
    CHECK(holds(R"(, "isNot": "blue")", &red));
    CHECK(holds(R"(, "isNot": "blue")", nullptr));
    CHECK_FALSE(holds(R"(, "isNot": 3)", &three));
    CHECK(holds(R"(, "is": false)", nullptr)); // As if somebody had set it to nothing
    CHECK(holds(R"(, "is": 0)", nullptr));
    CHECK(holds(R"(, "is": "")", nullptr));
    CHECK_FALSE(holds(R"(, "is": true)", nullptr));
    CHECK(holds(R"(, "atLeast": 3)", &three));
    CHECK_FALSE(holds(R"(, "atLeast": 3.5)", &three));
    CHECK(holds(R"(, "atMost": 3)", &three));
    CHECK_FALSE(holds(R"(, "atMost": 2)", &three));
    CHECK(holds(R"(, "atMost": 2)", nullptr));

    // A count and conditions: all of it, in any order
    Story story(R"("q": {"objectives": [{"name": "o", "count": {"event": "e"},
        "when": [{"variable": "a"}, {"variable": "b", "atLeast": 2}]}]})");
    QuestLog& log = story.log;
    CHECK(log.get("a") == DialogueValue(false));
    log.set("a", true);
    log.start("q");
    log.set("b", 2);
    CHECK(log.state("q") == State::Active);
    log.set("a", false);
    CHECK(log.report("e", "whatever") == 1);
    CHECK(log.report("e") == 0); // It has them all
    CHECK(log.state("q") == State::Active);
    log.set("a", true);
    CHECK(log.state("q") == State::Done);
    CHECK(log.get("b") == DialogueValue(2));
    CHECK(log.variables().size() == 2);
    log.set("b", 1);
    log.set("b", true); // Equal, but of another type
    CHECK(log.get("b").type == DialogueValue::Type::Bool);
}

TEST_CASE("Quests: one after the other, by themselves (#516)") {
    Story story(R"(
        "a": {"objectives": [{"name": "o", "when": [{"variable": "ready"}]}]},
        "b": {"after": ["a"], "automatic": true, "objectives": [{"name": "o", "count": {"event": "e"}}]},
        "c": {"after": ["b"], "when": [{"variable": "level", "atLeast": 5}], "automatic": true,
              "failWhen": [{"variable": "war"}], "objectives": [{"name": "o"}]},
        "d": {"after": ["a"], "objectives": [{"name": "o"}]})");
    QuestLog& log = story.log;
    CHECK(log.quests().empty());
    CHECK_FALSE(log.start("d")); // After a
    log.set("ready", true);
    log.start("a"); // Done at once
    CHECK(story.told() ==
          Told{"started a", "started a.o", "done a.o", "done a", "started b", "started b.o 0/1"});
    CHECK(log.canStart("d"));
    log.report("e");
    CHECK(log.state("b") == State::Done);
    CHECK(log.state("c") == State::Inactive);
    log.set("level", 4);
    CHECK(log.state("c") == State::Inactive);
    log.set("level", 5);
    CHECK(log.state("c") == State::Active);
    story.told();
    log.set("war", true);
    CHECK(story.told() == Told{"skipped c.o", "failed c"});
    REQUIRE(log.quests().size() == 3);
    CHECK(log.quests()[1].name == "b"); // As they were started

    // Starting over makes an automatic one start by itself
    log.set("war", false);
    log.reset("c");
    CHECK(log.state("c") == State::Active);
    // Failed isn't done: what comes after waits
    log.reset("b");
    log.reset("c");
    CHECK(log.state("b") == State::Active);
    CHECK(log.state("c") == State::Inactive);
    log.fail("b");
    CHECK(log.state("c") == State::Inactive);
}

TEST_CASE("Quests: time limits, and too many mistakes (#516)") {
    Story story(R"(
        "bomb": {"objectives": [
            {"name": "find", "count": {"event": "found", "of": "bomb"}},
            {"name": "defuse", "after": ["find"], "timeLimit": 1.0,
             "failCount": {"event": "cut", "of": "wire.red", "times": 2}}]})");
    QuestLog& log = story.log;
    World world;
    addQuestSystem(world, log);
    const auto step = [&](int times) {
        for (int i = 0; i < times; ++i) {
            world.run(SystemPhase::Fixed, 1.0f / 60.0f);
        }
    };
    log.start("bomb");
    step(120);
    CHECK(log.state("bomb") == State::Active); // Its time starts when it becomes active
    log.report("found", "bomb");
    CHECK(log.find("bomb")->objective("defuse")->left == 1.0f);
    step(59);
    CHECK(log.find("bomb")->objective("defuse")->left == doctest::Approx(1.0f / 60.0f).epsilon(0.01));
    CHECK(log.state("bomb") == State::Active);
    story.told();
    step(1);
    CHECK(story.told() == Told{"failed bomb.defuse", "failed bomb"});
    step(5);
    CHECK(story.told().empty());

    log.reset("bomb");
    log.start("bomb");
    log.report("found", "bomb");
    CHECK(log.report("cut", "wire.blue") == 0);
    CHECK(log.report("cut", "wire.red") == 1);
    CHECK(log.find("bomb")->objective("defuse")->failures == 1);
    CHECK(log.state("bomb") == State::Active);
    log.report("cut", "wire.red", 7);
    CHECK(log.find("bomb")->objective("defuse")->failures == 2);
    CHECK(log.state("bomb") == State::Failed);

    // In time
    log.reset("bomb");
    log.start("bomb");
    log.report("found", "bomb");
    step(30);
    CHECK(log.complete("bomb", "defuse"));
    step(60);
    CHECK(log.state("bomb") == State::Done);
}

TEST_CASE("Quests: saves (#516)") {
    const std::string all = std::string(kWolves) + "," + kCastle +
                            R"(, "race": {"objectives": [{"name": "run", "timeLimit": 10,
                                "failCount": {"event": "fell", "times": 3}}]})";
    Story story(all);
    QuestLog& log = story.log;
    log.start("wolves");
    log.start("castle");
    log.start("race");
    log.report("killed", "wolf", 2);
    log.report("reached", "wall");
    log.report("fell");
    log.complete("castle", "throne");
    log.update(2.5f);
    log.set("name", "Ana");
    log.set("level", 2.5);
    log.set("met", true);
    const std::string text = json::write(log.save());

    Story other(all);
    other.log.start("race");
    other.log.set("old", 1);
    other.told();
    REQUIRE(other.log.load(parsed(text)));
    CHECK(other.told().empty()); // Nothing happened
    CHECK(json::write(other.log.save()) == text);
    CHECK(other.log.find("wolves")->objective("hunt")->count == 2);
    CHECK(other.log.state("castle") == State::Done);
    CHECK(other.log.state("castle", "bribe") == State::Skipped);
    CHECK(other.log.find("race")->objective("run")->left == 7.5f);
    CHECK(other.log.find("race")->objective("run")->failures == 1);
    CHECK(other.log.get("name") == DialogueValue("Ana"));
    CHECK(other.log.get("level") == DialogueValue(2.5));
    CHECK(other.log.get("met") == DialogueValue(true));
    CHECK(other.log.variables().size() == 3);
    other.log.report("killed", "wolf");
    CHECK(other.log.state("wolves", "reward") == State::Active);

    // Before the quests are there: they go on when they come
    QuestLog early;
    REQUIRE(early.load(parsed(text)));
    CHECK(early.report("killed", "wolf") == 0);
    CHECK(json::write(early.save()) == text);
    early.use(quests(all));
    CHECK(json::write(early.save()) == text);
    CHECK(early.report("killed", "wolf") == 1);
    CHECK(early.state("wolves", "reward") == State::Active);

    REQUIRE(early.load(parsed(R"({"variables": {}, "quests": [{"name": "unknown", "state": "active",
        "objectives": [{"name": "o", "state": "active", "count": -4, "failures": -1, "left": -2}]}]})")));
    CHECK(early.find("unknown")->objectives[0].count == 0);
    CHECK(early.find("unknown")->objectives[0].failures == 0);
    CHECK(early.find("unknown")->objectives[0].left == 0.0f);
    log.fail("race", "run"); // It has no time left any more
    CHECK(json::write(log.save()).find("left") == std::string::npos);

    // What isn't a save changes nothing
    const std::string before = json::write(other.log.save());
    for (
        const char* bad : {
            "3",
            "{}",
            R"({"quests": []})",
            R"({"quests": {}, "variables": {}})",
            R"({"quests": [{"state": "active"}], "variables": {}})",
            R"({"quests": [{"name": "a"}], "variables": {}})",
            R"({"quests": [{"name": "a", "state": "skipped"}], "variables": {}})",
            R"({"quests": [{"name": "a", "state": "inactive"}], "variables": {}})",
            R"({"quests": [{"name": "a", "state": "done"}, {"name": "a", "state": "done"}], "variables": {}})",
            R"({"quests": [{"name": "a", "state": "active", "objectives": [{"name": "o"}]}], "variables": {}})",
        }) {
        CAPTURE(bad);
        CHECK_FALSE(other.log.load(parsed(bad)));
        CHECK(json::write(other.log.save()) == before);
    }
    // Numbers that can't be
    REQUIRE(other.log.load(parsed(R"({"variables": {"list": []}, "quests": [
        {"name": "wolves", "state": "active", "objectives": [{"name": "hunt", "state": "active", "count": -4}]},
        {"name": "race", "state": "active", "objectives": [
            {"name": "run", "state": "active", "left": 1e300, "failures": 2}, {"name": "gone", "state": "done"}]}
        ]})")));
    CHECK(other.log.variables().empty());
    CHECK(other.log.find("wolves")->objective("hunt")->count == 0);
    CHECK(other.log.find("wolves")->objectives.size() == 3); // The rest as at the start
    CHECK(other.log.find("race")->objectives.size() == 1);
    CHECK(other.log.find("race")->objective("run")->left == 10.0f);
    CHECK(other.log.find("race")->objective("run")->failures == 2);
}

TEST_CASE("Quests: new data in the middle of a quest (#516)") {
    Story story(kWolves);
    QuestLog& log = story.log;
    log.start("wolves");
    log.report("killed", "wolf", 2);
    story.told();
    // Two are enough now, and there is something else to do
    log.use(quests(R"("wolves": {"objectives": [
        {"name": "bury", "timeLimit": 5, "count": {"event": "buried", "times": 2}},
        {"name": "hunt", "count": {"event": "killed", "of": "wolf", "times": 2}},
        {"name": "reward", "after": ["hunt", "bury"]}]})"));
    CHECK(story.told() == Told{"started wolves.bury 0/2", "done wolves.hunt 2/2"});
    CHECK(log.find("wolves")->objectives[0].name == "bury");
    CHECK(log.find("wolves")->objective("bury")->left == 5.0f);

    // A time limit for one that had none, and less time for one that had
    log.use(quests(R"("wolves": {"objectives": [
        {"name": "bury", "timeLimit": 3}, {"name": "hunt"}, {"name": "reward", "after": ["hunt"], "timeLimit": 4}]})"));
    CHECK(log.find("wolves")->objective("bury")->left == 3.0f);
    CHECK(log.find("wolves")->objective("reward")->left == 4.0f);
    log.use(quests(R"("wolves": {"objectives": [
        {"name": "bury", "timeLimit": 3}, {"name": "hunt"}, {"name": "reward", "timeLimit": 4}, {"name": "x"}]})"));
    log.update(1.0f);
    CHECK(log.find("wolves")->objective("bury")->left == 2.0f);

    // Fewer are enough, but not all of it is there: it never shows 2/1. What is over stays as it was
    Story fewer(R"("a": {"objectives": [{"name": "o", "count": {"event": "e", "times": 4},
        "failCount": {"event": "f", "times": 4}}]}, "b": {"objectives": [{"name": "o"}]})");
    fewer.log.start("a");
    fewer.log.start("b");
    fewer.log.complete("b", "o");
    fewer.log.report("e", "", 3);
    fewer.log.report("f", "", 3);
    fewer.log.use(quests(R"("a": {"objectives": [{"name": "o", "when": [{"variable": "ready"}],
        "count": {"event": "e", "times": 2}, "failCount": {"event": "f", "times": 5}}]},
        "b": {"objectives": [{"name": "p"}]})"));
    CHECK(fewer.log.find("a")->objective("o")->count == 2);
    CHECK(fewer.log.find("a")->objective("o")->failures == 3);
    CHECK(fewer.log.find("b")->objectives[0].name == "o");
    CHECK(fewer.log.library().quest("b")->title == "b"); // Without one, the name
    CHECK(fewer.log.library().quest("b")->objectives[0].title == "p");
    fewer.log.use(quests(R"("a": {"objectives": [{"name": "o"}]})"));
    CHECK(fewer.log.find("a")->objective("o")->failures == 0);

    // What was added stays when the file changes
    log.add(quests(R"("bonus": {"automatic": true, "objectives": [{"name": "o"}]})"));
    CHECK(log.state("bonus") == State::Active);
    log.use(quests(kCastle));
    CHECK(log.canStart("castle"));
    CHECK(log.library().quest("bonus") != nullptr);
    CHECK(log.library().quest("wolves") == nullptr);
    CHECK(log.state("wolves") == State::Active); // It waits for its data
    log.update(100.0f);
    CHECK(log.state("wolves") == State::Active);
    CHECK_FALSE(log.complete("wolves", "nothing"));
    CHECK(log.complete("wolves"));
}

TEST_CASE("Quests: files load and reload (#516)") {
    namespace fs = std::filesystem;
    const fs::path file = fs::temp_directory_path() / "mge_test.quests.json";
    const auto write = [&](const std::string& text, int age) {
        std::ofstream(file, std::ios::binary) << text;
        fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::seconds(age));
    };
    const std::string head = R"({"format": "mge-quests", "version": 1, "quests": {)";
    write(head + R"("q": {"objectives": [{"name": "o", "count": {"event": "e", "times": 3}}]}}})", 60);
    AssetManager assets;
    registerQuestLoader(assets);
    QuestLog log;
    log.use(assets.load<QuestLibrary>(file.string()));
    assets.finishAll();
    log.update(0.0f);
    REQUIRE(log.start("q"));
    log.report("e");
    write(head + R"("q": {"objectives": [{"name": "o", "count": {"event": "e", "times": 0}}]}}})", 40);
    assets.reloadChanged();
    assets.finishAll();
    log.update(0.0f);
    CHECK(log.library().quest("q")->objectives[0].count->times == 3); // A mistake: as before
    write(head + R"("q": {"objectives": [{"name": "o", "count": {"event": "e", "times": 2}}]}}})", 20);
    assets.reloadChanged();
    assets.finishAll();
    log.update(0.0f);
    CHECK(log.find("q")->objective("o")->count == 1);
    log.report("e");
    CHECK(log.state("q") == State::Done);
    // Another file, of the same version as this one
    const fs::path other = fs::temp_directory_path() / "mge_test_other.quests.json";
    std::ofstream(other, std::ios::binary) << head + R"("p": {"objectives": [{"name": "o"}]}}})";
    AssetManager fresh;
    registerQuestLoader(fresh);
    log.use(fresh.load<QuestLibrary>(file.string()));
    const Handle<QuestLibrary> second = fresh.load<QuestLibrary>(other.string());
    fresh.finishAll();
    log.update(0.0f);
    log.use(second);
    CHECK(log.library().quest("p") != nullptr);
    fs::remove(file);
    fs::remove(other);
}

TEST_CASE("Quests: mistakes in the data say where they are (#516)") {
    using Errors = std::vector<std::string>;
    const auto objective = [](const std::string& more) {
        return errorsOf(R"("q": {"objectives": [{"name": "o")" + more + "}]}");
    };
    CHECK(objective("").empty());
    CHECK(objective(R"(, "color": 1)") == Errors{"/quests/q/objectives/0/color: unknown member"});
    CHECK(objective(R"(, "count": {"times": 2})") ==
          Errors{"/quests/q/objectives/0/count: it needs an \"event\""});
    CHECK(objective(R"(, "count": {"event": "e", "times": 0})") ==
          Errors{"/quests/q/objectives/0/count/times: expected a whole number, 1 or more"});
    CHECK(objective(R"(, "count": 3)") == Errors{"/quests/q/objectives/0/count: expected an object"});
    CHECK(objective(R"(, "timeLimit": -1)") ==
          Errors{"/quests/q/objectives/0/timeLimit: it can't be negative"});
    CHECK(objective(R"(, "when": [{"is": 3}])") ==
          Errors{"/quests/q/objectives/0/when/0: it needs a \"variable\""});
    CHECK(objective(R"(, "when": [{"variable": "x", "is": 3, "atMost": 4}])") ==
          Errors{"/quests/q/objectives/0/when/0: only one of \"is\", \"isNot\", \"atLeast\" and \"atMost\""});
    CHECK(objective(R"(, "failWhen": [{"variable": "x", "is": []}])") ==
          Errors{"/quests/q/objectives/0/failWhen/0/is: expected true, false, a number or a text"});
    CHECK(objective(R"(, "when": [{"variable": "x", "atLeast": "3"}])") ==
          Errors{"/quests/q/objectives/0/when/0/atLeast: expected a number"});
    CHECK(objective(R"(, "after": ["p"])") ==
          Errors{"/quests/q/objectives/0/after/0: there is no objective \"p\" in this quest"});
    CHECK(objective(R"(, "cancels": ["o"])") == Errors{"/quests/q/objectives/0/cancels/0: that's itself"});
    CHECK(objective(R"(}, {"name": "o")") == Errors{"/quests/q/objectives/1/name: there is another \"o\""});
    CHECK(objective(R"(}, {"title": "x")") == Errors{"/quests/q/objectives/1: it needs a \"name\""});
    CHECK(objective(R"(}, {"name": "a", "after": ["b"]}, {"name": "b", "afterFailed": ["a"])") ==
          Errors{"/quests/q/objectives/1: it can never start: it waits for itself",
                 "/quests/q/objectives/2: it can never start: it waits for itself"});
    CHECK(
        objective(R"(}, {"name": "a", "after": ["b"], "any": true}, {"name": "b", "after": ["a"])").size() ==
        2);
    // With "any" there is a way in
    CHECK(objective(R"(}, {"name": "a", "after": ["b", "o"], "any": true}, {"name": "b", "after": ["a"])")
              .empty());
    CHECK(objective(R"(, "optional": true)") ==
          Errors{"/quests/q/objectives: it needs one that isn't optional"});
    CHECK(errorsOf(R"("q": {})") == Errors{"/quests/q/objectives: it needs one that isn't optional"});
    CHECK(errorsOf(R"("q": 1)") == Errors{"/quests/q: expected an object"});
    CHECK(errorsOf(R"("a": {"after": ["b"], "objectives": [{"name": "o"}]},
                      "b": {"after": ["a"], "objectives": [{"name": "o"}]})") ==
          Errors{"/quests/a/after: it can never start: it waits for itself",
                 "/quests/b/after: it can never start: it waits for itself"});
    CHECK(errorsOf(R"("a": {"after": ["of another file"], "objectives": [{"name": "o"}]})").empty());
    std::vector<std::string> errors;
    CHECK_FALSE(parseQuestText("{", &errors).has_value());
    CHECK(errors.size() == 1);
    CHECK_FALSE(parseQuestText(R"({"format": "mge-items", "version": 1})").has_value());
}

TEST_CASE("Quests: in dialogues (#516)") {
    Story story(std::string(kWolves) + "," + kCastle);
    QuestLog& log = story.log;
    DialogueProgram program;
    REQUIRE(program.parse(R"(title: Shepherd
---
<<if $quest_wolves == "inactive">>
    Shepherd: Wolves took three sheep.
    -> I'll get them.
        <<quest start wolves>>
        Shepherd: Thank you!
    -> Not my problem.
        <<set $rude to true>>
<<elseif $quest_wolves_hunt == "active">>
    Shepherd: They are still out there.
    <<quest report killed wolf 3>>
    <<if $quest_wolves_reward == "active">>
        Shepherd: You did it!
        <<quest complete wolves reward>>
    <<endif>>
<<else>>
    Shepherd: Good day.
<<endif>>
<<wave>>
===
)"));
    DialogueRunner runner(program);
    std::string other;
    // What it says; takes the option `choose`
    const auto talk = [&](int choose) {
        std::string said;
        shareWithDialogue(log, runner);
        runner.start("Shepherd");
        for (int i = 0; i < 50; ++i) {
            switch (runner.advance()) {
            case DialogueRunner::Step::Line: said += runner.line().text + "|"; break;
            case DialogueRunner::Step::Options: runner.choose(choose); break;
            case DialogueRunner::Step::Command:
                if (!runQuestCommand(log, runner)) {
                    other = runner.command().name;
                }
                break;
            case DialogueRunner::Step::End: shareWithDialogue(log, runner); return said;
            }
        }
        return said;
    };
    CHECK(talk(1) == "Wolves took three sheep.|");
    CHECK(other == "wave");
    CHECK(log.get("rude") == DialogueValue(true));
    CHECK(log.variables().size() == 1); // Not $quest_…: those are the log's own
    CHECK(log.state("wolves") == State::Inactive);
    CHECK(talk(0) == "Wolves took three sheep.|Thank you!|");
    CHECK(log.state("wolves") == State::Active);
    CHECK(talk(0) == "They are still out there.|You did it!|");
    CHECK(log.state("wolves") == State::Done);
    CHECK(talk(0) == "Good day.|");

    // A command sees what the script has just set
    log.add(quests(R"("polite": {"when": [{"variable": "please"}], "objectives": [{"name": "o"}]})"));
    DialogueProgram asks;
    REQUIRE(asks.parse("title: A\n---\n<<set $please to true>>\n<<quest start polite>>\n===\n"));
    DialogueRunner polite(asks);
    polite.start("A");
    REQUIRE(polite.advance() == DialogueRunner::Step::Command);
    CHECK(runQuestCommand(log, polite));
    CHECK(log.state("polite") == State::Active);
    CHECK(polite.get("quest_polite") == DialogueValue("active"));
    CHECK(log.reset("polite"));

    // The rest of the commands, and mistakes
    const auto run = [&](const std::string& command) {
        DialogueProgram one;
        REQUIRE(one.parse("title: A\n---\n" + command + "\n===\n"));
        DialogueRunner alone(one);
        CHECK_FALSE(runQuestCommand(log, alone)); // There is no command yet
        alone.start("A");
        REQUIRE(alone.advance() == DialogueRunner::Step::Command);
        return runQuestCommand(log, alone);
    };
    CHECK(run("<<quest reset wolves>>"));
    CHECK(log.state("wolves") == State::Inactive);
    CHECK(run("<<quest start wolves>>"));
    CHECK(run("<<quest report killed wolf>>"));
    CHECK(log.find("wolves")->objective("hunt")->count == 1);
    CHECK(run("<<quest fail wolves hunt>>"));
    CHECK(log.state("wolves", "revenge") == State::Active);
    CHECK(run("<<quest fail wolves>>"));
    CHECK(log.state("wolves") == State::Failed);
    CHECK(run("<<quest start>>"));
    CHECK(run("<<quest>>"));
    CHECK(run("<<quest cheer wolves>>"));
    CHECK_FALSE(run("<<wave>>"));
    CHECK(log.quests().size() == 1);
}
