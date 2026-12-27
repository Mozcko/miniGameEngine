// Quick time events (#548): with input that is injected and a clock that is moved by hand
#include <doctest/doctest.h>

#include <mge/core/Application.h>
#include <mge/core/Clock.h>
#include <mge/core/ecs/Registry.h>
#include <mge/narrative/CutscenePlayer.h>
#include <mge/narrative/QuickTime.h>
#ifdef MGE_HAS_UI
#include <mge/narrative/QteUi.h>
#endif

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace mge;
using namespace mge::narrative;
using Type = CutsceneEvent::Type;

namespace {
    constexpr float kStep = 1.0f / 60.0f;

    QteStep press(const char* action, float seconds = 1.0f) {
        QteStep step;
        step.action = action;
        step.seconds = seconds;
        return step;
    }
    QteStep hold(float held, float seconds) {
        QteStep step = press("Use", seconds);
        step.kind = PromptKind::Hold;
        step.hold = held;
        return step;
    }
    QteStep mash(int count, float drain, float seconds) {
        QteStep step = press("Use", seconds);
        step.kind = PromptKind::Mash;
        step.count = count;
        step.drain = drain;
        return step;
    }

    // Somebody who plays: `keys` says which are down at each frame
    struct Player {
        ActionMap actions;
        InputState input;
        QuickTime quick;
        int frame = 0;

        Player() {
            actions.bind("Use", Key::E);
            actions.bind("Jump", Key::Space);
            QuickTime::bindDirections(actions);
        }
        void step(const std::vector<Key>& keys = {}) {
            input.beginFrame();
            for (const Key key : {Key::E, Key::Space, Key::Left, Key::Right, Key::Q})
                input.setKey(key, std::find(keys.begin(), keys.end(), key) != keys.end());
            quick.update(kStep, actions, input);
            ++frame;
        }
        void wait(float seconds) {
            for (int i = 0; i < int(seconds / kStep + 0.5f); ++i) step();
        }
        // Until it's over. Presses every `every` frames
        void mashUntilOver(int every) {
            for (int i = 0; i < 2000 && quick.active(); ++i)
                step(i % every == 0 ? std::vector<Key>{Key::E} : std::vector<Key>{});
        }
        void holdUntilOver() {
            for (int i = 0; i < 2000 && quick.active(); ++i) step({Key::E});
        }
        void waitUntilOver() {
            for (int i = 0; i < 2000 && quick.active(); ++i) step();
        }
    };

    std::shared_ptr<const Cutscene> parse(const std::string& text) {
        const json::ParseResult parsed = json::parse(text);
        REQUIRE_MESSAGE(parsed, parsed.error);
        std::vector<std::string> errors;
        std::optional<Cutscene> cutscene = parseCutscene(*parsed.value, &errors);
        for (const std::string& error : errors) MESSAGE(error);
        REQUIRE(cutscene);
        return std::make_shared<const Cutscene>(std::move(*cutscene));
    }
} // namespace

TEST_CASE("quick time: a press in its time wins, a late one loses (#548)") {
    Player player;
    player.quick.start({{press("Use")}});
    CHECK(player.quick.active());
    player.wait(0.5f);
    CHECK(player.quick.timeLeft() == doctest::Approx(0.5f).epsilon(0.01));
    player.step({Key::Q}); // Nothing of its business
    CHECK(player.quick.active());
    player.step({Key::E});
    CHECK(player.quick.won());

    player.quick.start({{press("Use")}});
    player.wait(1.1f);
    CHECK(player.quick.over());
    CHECK_FALSE(player.quick.won());
    CHECK(player.quick.sinceOver() > 0.0f);
    player.step({Key::E});
    CHECK_FALSE(player.quick.won());
}

TEST_CASE("quick time: what was already down doesn't press (#548)") {
    Player player;
    player.step({Key::E});
    player.quick.start({{press("Use")}});
    player.step({Key::E});
    CHECK(player.quick.active());
}

TEST_CASE("quick time: holding and mashing (#548)") {
    Player player;
    player.quick.start({{hold(0.5f, 2.0f)}});
    for (int i = 0; i < 20; ++i) player.step({Key::E});
    CHECK(player.quick.progress() == doctest::Approx(20.0f / 30.0f).epsilon(0.02));
    player.step();
    CHECK(player.quick.progress() == 0.0f); // Let go: again
    player.holdUntilOver();
    CHECK(player.quick.won());

    player.quick.start({{mash(10, 2.0f, 4.0f)}});
    player.mashUntilOver(6); // 10 each second
    CHECK(player.quick.won());
    player.quick.start({{mash(10, 2.0f, 4.0f)}});
    player.mashUntilOver(30); // 2: what drains
    CHECK_FALSE(player.quick.won());
}

TEST_CASE("quick time: steps in order, strict ones, and another attempt (#548)") {
    QteDef fight{{press("QteLeft"), press("QteRight"), press("Use")}};
    Player player;
    player.quick.start(fight);
    player.step({Key::Left});
    CHECK(player.quick.stepIndex() == 1);
    player.step({Key::Left, Key::Right}); // One press is one step
    CHECK(player.quick.stepIndex() == 2);
    player.step({Key::E});
    CHECK(player.quick.won());

    player.quick.start(fight);
    player.step({Key::Right}); // Not yet its turn: nothing
    CHECK(player.quick.active());
    fight.strict = true;
    fight.retries = 1;
    player.step();
    player.quick.start(fight);
    player.step({Key::Left});
    player.step({Key::E});
    CHECK(player.quick.retrying());
    CHECK(player.quick.active());
    CHECK(player.quick.step() == nullptr);
    player.wait(0.6f);
    CHECK_FALSE(player.quick.retrying());
    CHECK(player.quick.attempt() == 2);
    CHECK(player.quick.stepIndex() == 0); // From the first one
    player.step({Key::Q});                // No other prompt has it
    CHECK(player.quick.step() != nullptr);
    player.step({Key::Right});
    CHECK(player.quick.over());
    CHECK_FALSE(player.quick.won());
}

TEST_CASE("quick time: directions with the stick, once for each push (#548)") {
    Player player;
    player.input.setGamepadConnected(0, true, "Xbox");
    player.quick.start({{press("QteDown"), press("QteDown")}});
    const auto stick = [&](float x, float y) {
        player.input.setGamepadAxis(0, GamepadAxis::LeftX, x);
        player.input.setGamepadAxis(0, GamepadAxis::LeftY, y);
        player.step();
    };
    stick(0.9f, 0.1f);
    CHECK(player.quick.stepIndex() == 0);
    stick(0.1f, 0.95f);
    CHECK(player.quick.stepIndex() == 1);
    stick(0.0f, 1.0f);
    CHECK(player.quick.active());
    stick(0.0f, 0.0f);
    stick(0.0f, 1.0f);
    CHECK(player.quick.won());
    CHECK(press("QteDown").direction() == glm::vec2(0.0f, 1.0f));
    CHECK(press("Use").direction() == glm::vec2(0.0f));
}

TEST_CASE("quick time: every setting makes it possible for somebody (#548)") {
    Player player;
    QteSettings& settings = player.quick.settings;

    SUBCASE("more time") {
        settings.time = 3.0f;
        player.quick.start({{press("Use")}});
        player.wait(2.5f);
        player.step({Key::E});
        CHECK(player.quick.won());
    }
    SUBCASE("no limit") {
        settings.time = 0.0f;
        for (const QteStep& step : {press("Use"), hold(1.0f, 2.0f), mash(10, 1.0f, 3.0f)}) {
            player.quick.start({{step}});
            player.wait(20.0f);
            CHECK(player.quick.active());
            CHECK(player.quick.timeLeft() == 1.0f);
            CHECK_FALSE(player.quick.timed());
            step.kind == PromptKind::Hold ? player.holdUntilOver() : player.mashUntilOver(4);
            CHECK(player.quick.won());
        }
    }
    SUBCASE("fewer presses") {
        settings.mash = 0.3f;
        player.quick.start({{mash(10, 2.0f, 4.0f)}});
        CHECK(player.quick.step()->count == 3);
        player.mashUntilOver(30);
        CHECK(player.quick.won());
    }
    SUBCASE("holding instead of mashing") {
        settings.holdInsteadOfMash = true;
        player.quick.start({{mash(30, 5.0f, 3.0f)}});
        CHECK(player.quick.step()->kind == PromptKind::Hold); // What the UI shows
        player.holdUntilOver();
        CHECK(player.quick.won());
        settings.time = 0.0f;
        player.quick.start({{mash(30, 5.0f, 3.0f)}});
        player.holdUntilOver();
        CHECK(player.quick.won());
    }
    SUBCASE("one press for everything") {
        settings.holdInsteadOfMash = settings.pressInsteadOfHold = true;
        for (const QteStep& step : {press("Use"), hold(1.0f, 2.0f), mash(10, 1.0f, 3.0f)}) {
            player.step();
            player.quick.start({{step}});
            player.step({Key::E});
            CHECK(player.quick.won());
        }
    }
    SUBCASE("automatic") {
        settings.automatic = true;
        player.quick.start({{press("QteLeft"), mash(10, 1.0f, 3.0f), hold(1.0f, 2.0f)}});
        player.step();
        CHECK(player.quick.active()); // It is seen
        player.waitUntilOver();
        CHECK(player.quick.won());
        CHECK(player.quick.stepIndex() == 2);
    }
    SUBCASE("less time is still enough to hold") {
        settings.time = 0.1f;
        player.quick.start({{hold(1.0f, 2.0f)}});
        player.holdUntilOver();
        CHECK(player.quick.won());
    }
}

TEST_CASE("quick time: the same input gives the same, with a manual clock (#548)") {
    struct Game : Application {
        Player player;
        std::vector<float> seen;
        Game() {
            setClock(std::make_unique<ManualClock>(double(kStep)));
            player.quick.start({{mash(8, 1.5f, 3.0f), press("Use")}, 1});
        }
        void onUpdate(float dt) override {
            const int frame = int(seen.size());
            player.input.beginFrame();
            player.input.setKey(Key::E, frame % 7 < 2);
            player.quick.update(dt, player.actions, player.input);
            seen.push_back(player.quick.progress() + player.quick.timeLeft());
            if (player.quick.over() || frame > 600) requestStop();
        }
    };
    Game first, second;
    CHECK(first.run() == 0);
    CHECK(second.run() == 0);
    CHECK(first.player.quick.won());
    CHECK(first.seen.size() < 600);
    CHECK(first.seen == second.seen);
}

TEST_CASE("quick time: a dialogue asks for one and goes on with what came out (#548)") {
    const std::string yarn = "title: Fall\n---\nAna: Careful!\n<<qte grab>>\n<<if $qte>>\nAna: Got you.\n"
                             "<<else>>\nAna: No!\n<<endif>>\n===\n";
    DialogueProgram program;
    REQUIRE(program.parse(yarn));
    Player player;
    player.quick.add("grab", {{press("Use")}});
    const auto play = [&](bool well) {
        DialogueRunner runner(program);
        REQUIRE(runner.start("Fall"));
        runner.advance();
        CHECK_FALSE(runQteCommand(player.quick, runner)); // A line
        runner.advance();
        for (int i = 0; i < 200 && runner.step() == DialogueRunner::Step::Command; ++i) {
            CHECK(runQteCommand(player.quick, runner));
            player.step(well && i == 20 ? std::vector<Key>{Key::E} : std::vector<Key>{});
        }
        CHECK(runner.get("qte_grab") == DialogueValue(well));
        return runner.line().text;
    };
    CHECK(play(true) == "Got you.");
    CHECK(play(false) == "No!");
    CHECK(play(true) == "Got you."); // It starts again each time

    Player other; // Nobody knows it: the story goes on
    DialogueRunner runner(program);
    runner.start("Fall");
    runner.advance();
    runner.advance();
    CHECK(runQteCommand(other.quick, runner));
    CHECK(runner.line().text == "Got you.");
}

namespace {
    const char* kChase = R"({
        "format": "mge-cutscene",
        "qtes": {"jump": {"press": "Jump", "seconds": 1}, "look": {"press": "Use", "seconds": 0.5}},
        "sections": {
            "main": {"next": "end", "duration": 4, "tracks": [
                {"type": "qte", "cues": [
                    {"time": 0.5, "qte": "look"},
                    {"time": 2, "qte": "jump", "speed": 0.25, "success": "safe", "fail": "hit"}]},
                {"type": "event", "cues": [{"time": 1, "name": "horn"}, {"time": 3, "name": "never"}]}]},
            "safe": {"next": "end", "duration": 1, "tracks": [{"type": "event", "cues": [{"time": 0, "name": "safe"}]}]},
            "hit": {"next": "end", "duration": 1, "tracks": [{"type": "event", "cues": [{"time": 0, "name": "hit"}]}]},
            "end": {"duration": 1, "tracks": []}
        }
    })";

    struct Film {
        Registry registry;
        Player hands;
        CutscenePlayer player;
        std::vector<CutsceneEvent> events;

        explicit Film(const std::string& text = kChase, bool quick = true) : player(parse(text)) {
            if (quick) player.setQuickTime(&hands.quick);
            player.play();
        }
        void step(const std::vector<Key>& keys = {}) {
            hands.step(keys);
            player.update(registry, kStep);
            for (CutsceneEvent& event : player.takeEvents()) events.push_back(std::move(event));
        }
        void take() {
            for (CutsceneEvent& event : player.takeEvents()) events.push_back(std::move(event));
        }
        bool until(const std::function<bool()>& done, const std::vector<Key>& keys = {}) {
            for (int i = 0; i < 1200 && !done(); ++i) step(keys);
            return done();
        }
        bool had(const std::string& name) const {
            return std::any_of(events.begin(), events.end(), [&](const CutsceneEvent& event) {
                return event.type == Type::Event && event.id == name;
            });
        }
        const CutsceneEvent* over(const std::string& name) const {
            for (const CutsceneEvent& event : events)
                if (event.type == Type::QteOver && event.id == name) return &event;
            return nullptr;
        }
    };
} // namespace

TEST_CASE("quick time: in a cutscene, slower and with two ways out (#548)") {
    for (const bool well : {true, false}) {
        CAPTURE(well);
        Film film;
        REQUIRE(film.until([&] { return film.player.inQte(); }));
        CHECK(film.hands.quick.name() == "look");
        REQUIRE(film.until([&] { return !film.player.inQte(); })); // It decides nothing
        REQUIRE(film.over("look"));
        CHECK_FALSE(film.over("look")->won);
        CHECK(film.player.section() == "main");
        REQUIRE(film.until([&] { return film.player.inQte(); }));
        CHECK(film.had("horn"));
        CHECK(film.player.time() == doctest::Approx(2.0f).epsilon(0.02));
        for (int i = 0; i < 30; ++i) film.step();
        CHECK(film.player.time() == doctest::Approx(2.125f).epsilon(0.02)); // A quarter
        if (well) film.step({Key::Space});
        REQUIRE(film.until([&] { return film.player.section() == (well ? "safe" : "hit"); }));
        CHECK(film.over("jump")->won == well);
        REQUIRE(film.until([&] { return !film.player.playing(); }));
        CHECK(film.had(well ? "safe" : "hit"));
        CHECK_FALSE(film.had(well ? "hit" : "safe"));
        CHECK_FALSE(film.had("never"));
    }
}

TEST_CASE("quick time: the cutscene waits for it before anything else (#548)") {
    Film film(R"({"format": "mge-cutscene", "duration": 1.2, "tracks": [
        {"type": "qte", "cues": [{"time": 0.2, "qte": {"press": "Use", "seconds": 3}, "speed": 0},
                                 {"time": 0.5, "qte": {"press": "Use", "seconds": 3}},
                                 {"time": 1, "qte": {"press": "Use", "seconds": 3}}]},
        {"type": "event", "cues": [{"time": 0.2, "name": "with"}, {"time": 0.9, "name": "between"}]}]})");
    for (int i = 0; i < 90; ++i) film.step();
    CHECK(film.player.time() == doctest::Approx(0.2f));
    CHECK(film.had("with"));
    film.step({Key::E});
    for (int i = 0; i < 90; ++i) film.step();
    CHECK(film.had("between"));
    CHECK(film.player.time() == doctest::Approx(1.0f)); // The next one is there
    film.step({Key::E});
    for (int i = 0; i < 90; ++i) film.step();
    CHECK(film.player.time() == doctest::Approx(1.2f)); // And here the section ends
    CHECK(film.player.playing());
    film.step({Key::E});
    film.step();
    CHECK_FALSE(film.player.playing());
}

TEST_CASE("quick time: skipping stops where it decides, unless it's automatic (#548)") {
    SUBCASE("it stops") {
        Film film;
        film.step();
        film.player.skip(film.registry);
        film.take();
        CHECK(film.player.inQte());
        CHECK(film.hands.quick.name() == "jump");
        CHECK_FALSE(film.over("look")); // Passed
        CHECK(film.had("horn"));
        film.player.skip(film.registry); // No
        CHECK(film.player.inQte());
        film.step({Key::Space});
        film.step();
        CHECK(film.player.section() == "safe");
        film.player.skip(film.registry);
        CHECK_FALSE(film.player.playing());
    }
    SUBCASE("one that decides nothing goes with it") {
        Film film;
        REQUIRE(film.until([&] { return film.player.inQte(); }));
        film.player.skip(film.registry);
        CHECK(film.hands.quick.name() == "jump");
    }
    SUBCASE("automatic") {
        Film film;
        film.hands.quick.settings.automatic = true;
        film.player.skip(film.registry);
        film.take();
        CHECK_FALSE(film.player.playing());
        CHECK(film.had("safe"));
        CHECK_FALSE(film.hands.quick.active());
    }
    SUBCASE("seeking takes it away") {
        Film film;
        REQUIRE(film.until([&] { return film.player.inQte(); }));
        film.player.seek(film.registry, 1.5f);
        CHECK_FALSE(film.player.inQte());
        CHECK_FALSE(film.hands.quick.active());
        REQUIRE(film.until([&] { return film.player.inQte(); }));
        CHECK(film.hands.quick.name() == "jump");
        film.player.stop(film.registry);
        CHECK_FALSE(film.hands.quick.active());
    }
    SUBCASE("without anybody to play them, all are won") {
        Film film(kChase, false);
        REQUIRE(film.until([&] { return !film.player.playing(); }));
        CHECK(film.had("safe"));
    }
    SUBCASE("the game takes it away") {
        Film film;
        REQUIRE(film.until([&] { return film.hands.quick.name() == "jump"; }));
        film.hands.quick.cancel();
        film.step();
        CHECK(film.player.section() == "hit"); // It wasn't won
    }
}

TEST_CASE("quick time: a skipped dialogue stops at one, or passes it if it's automatic (#548)") {
    DialogueProgram program;
    REQUIRE(program.parse("title: Fall\n---\nAna: Careful!\n<<qte jump>>\n<<if $qte>>\n<<section safe>>\n"
                          "<<else>>\n<<section hit>>\n<<endif>>\n===\n"));
    const std::string scene = R"({"format": "mge-cutscene", "qtes": {"jump": {"press": "Jump"}}, "sections": {
        "main": {"tracks": [{"type": "dialogue", "cues": [{"time": 0.5, "node": "Fall"}]}]},
        "safe": {"tracks": [{"type": "event", "cues": [{"time": 0, "name": "safe"}]}]},
        "hit": {"tracks": [{"type": "event", "cues": [{"time": 0, "name": "hit"}]}]}}})";
    for (const bool automatic : {false, true}) {
        DialogueRunner runner(program);
        Film film(scene);
        film.player.setDialogue(&runner);
        film.hands.quick.settings.automatic = automatic;
        film.player.skip(film.registry);
        film.take();
        CHECK(film.player.playing() != automatic);
        CHECK(film.had("safe") == automatic);
        if (automatic) continue;
        CHECK(runQteCommand(film.hands.quick, runner)); // It knows that of the cutscene
        film.step({Key::Space});
        CHECK(runQteCommand(film.hands.quick, runner));
        CHECK(runner.command().name == "section");
    }
}

TEST_CASE("quick time: errors of the file say where (#548)") {
    const auto errors = [](const std::string& qtes, const std::string& cue) {
        const json::ParseResult parsed =
            json::parse(R"({"format": "mge-cutscene", "qtes": )" + qtes +
                        R"(, "sections": {"main": {"tracks": [{"type": "qte", "cues": [)" + cue + "]}]}}}");
        REQUIRE_MESSAGE(parsed, parsed.error);
        std::vector<std::string> out;
        const bool fine = parseCutscene(*parsed.value, &out).has_value();
        CHECK(fine == out.empty());
        return out;
    };
    const auto has = [](const std::vector<std::string>& all, const std::string& part) {
        return std::any_of(all.begin(), all.end(),
                           [&](const std::string& error) { return error.find(part) != std::string::npos; });
    };
    const std::string fine = R"({"time": 0, "qte": "a"})";
    CHECK(errors(R"({"a": {"press": "Use"}})", fine).empty());
    CHECK(errors(R"({"a": {"steps": [{"push": "up"}, {"mash": "Use", "count": 5, "drain": 0}], "retries": 2,
                       "strict": true, "text": "Run", "at": [0.2, 0.5]}})",
                 fine)
              .empty());
    CHECK(has(errors(R"({"a": {}})", fine), "/qtes/a: it needs one of"));
    CHECK(has(errors(R"({"a": {"press": "Use", "hold": "Use"}})", fine), "/qtes/a: it needs one of"));
    CHECK(has(errors(R"({"a": {"push": "north"}})", fine), "/qtes/a/push"));
    CHECK(has(errors(R"({"a": {"press": "Use", "seconds": 0}})", fine), "/qtes/a/seconds"));
    CHECK(has(errors(R"({"a": {"hold": "Use", "for": 3, "seconds": 2}})", fine), "/qtes/a/seconds"));
    CHECK(has(errors(R"({"a": {"steps": []}})", fine), "/qtes/a/steps"));
    CHECK(has(errors(R"({"a": {"steps": [{"press": "Use", "text": "x"}]}})", fine), "/qtes/a/steps/0/text"));
    CHECK(has(errors(R"({"a": {"press": "Use", "colour": 1}})", fine), "/qtes/a/colour: unknown member"));
    CHECK(has(errors(R"({"a": {"press": "Use", "at": [1]}})", fine), "/qtes/a/at"));
    CHECK(has(errors(R"({"a": {"press": "Use", "retries": -1}})", fine), "/qtes/a/retries"));
    CHECK(has(errors(R"({"a": 3})", fine), "/qtes/a"));
    CHECK(has(errors("{}", fine), "unknown qte \"a\""));
    CHECK(has(errors(R"({"a": {"press": "Use"}})", R"({"time": 0})"), "it needs a \"qte\""));
    CHECK(has(errors(R"({"a": {"press": "Use"}})", R"({"time": 0, "qte": "a", "fail": "no"})"),
              "a qte goes to \"no\""));
    CHECK(has(errors("{}", R"({"time": 0, "qte": {"push": "x"}})"), "/cues/0/qte/push"));
}

#ifdef MGE_HAS_UI
TEST_CASE("quick time: on the screen, also for the fingers (#548)") {
    using Kind = ui::DrawCommand::Kind;
    ui::Context ui;
    Player player;
    QteUi view;
    const glm::vec2 screen(1280.0f, 720.0f);
    const auto draw = [&](const ui::UiInput& input = {}) {
        ui.begin(screen, input);
        view.draw(ui, player.quick, player.actions, player.input, screen);
        ui.end();
        return ui.drawList().size();
    };
    const auto shows = [&](const std::string& text) {
        return std::any_of(ui.drawList().begin(), ui.drawList().end(),
                           [&](const ui::DrawCommand& c) { return c.kind == Kind::Text && c.text == text; });
    };
    CHECK(draw() == 0);
    QteDef def{{press("Use"), press("QteLeft")}};
    def.text = "Grab the rope";
    player.quick.start(def);
    CHECK(draw() > 0);
    CHECK(shows("E"));
    CHECK(shows("Grab the rope"));
    for (const ui::DrawCommand& command : ui.drawList()) { // On the screen, also at a corner
        CHECK(command.rect.pos.x >= 0.0f);
        CHECK(command.rect.pos.y + command.rect.size.y <= screen.y);
    }

    ui::UiInput finger;
    Touch touch;
    touch.id = 1;
    touch.began = true;
    touch.start.x = touch.position.x = def.at.x * screen.x;
    touch.start.y = touch.position.y = def.at.y * screen.y;
    finger.touches = {touch};
    player.input.beginFrame();
    player.input.setTouch(1, 0.0f, 0.0f); // So that it is the device of the last time
    draw(finger);
    player.step();
    CHECK(player.quick.stepIndex() == 1);
    draw(finger);
    player.step();
    CHECK(player.quick.won());
    CHECK(draw() > 0); // A moment more
    player.wait(0.5f);
    CHECK(draw() == 0);
}
#endif
