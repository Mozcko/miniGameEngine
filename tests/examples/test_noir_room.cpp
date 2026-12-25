#include <examples/noir_room/NoirRoomRules.h>

#include <mge/core/Clock.h>
#include <mge/core/Json.h>

#include <doctest/doctest.h>

#include <filesystem>

using noir::Mode;
using noir::NoirInput;
using noir::NoirRoom;

namespace {
    // Fixed steps from a ManualClock: every run of the walkthrough is identical
    struct Player {
        NoirRoom room;
        mge::ManualClock clock{1.0 / 60.0};
        double last = clock.now();
        std::vector<noir::Cue> cues;

        void step(const NoirInput& input = {}) {
            const double now = clock.now();
            room.update(float(now - last), input);
            last = now;
            for (noir::Cue c : room.takeCues()) cues.push_back(c);
        }

        bool heard(noir::Cue cue) const { return std::find(cues.begin(), cues.end(), cue) != cues.end(); }

        // Reads every line until the conversation ends or asks for a choice
        void read(int maxSteps = 4000) {
            for (int i = 0; i < maxSteps && room.dialogue().running(); ++i) {
                if (room.dialogue().step() == mge::DialogueRunner::Step::Options) return;
                if (room.dialogue().step() == mge::DialogueRunner::Step::Line) room.advanceLine();
                step();
            }
            step();
        }

        void walkTo(glm::vec2 target, int maxSteps = 2000) {
            for (int i = 0; i < maxSteps; ++i) {
                const glm::vec2 here(room.playerPosition().x, room.playerPosition().z);
                const glm::vec2 to = target - here;
                if (glm::length(to) < 0.03f) return;
                NoirInput input;
                input.move = glm::length(to) > 0.1f ? glm::normalize(to) : to * 10.0f;
                step(input);
            }
            FAIL("never reached the target");
        }

        // Turns toward a point with a tiny step (facing follows movement)
        void face(glm::vec2 point) {
            const glm::vec2 here(room.playerPosition().x, room.playerPosition().z);
            NoirInput input;
            input.move = glm::normalize(point - here) * 0.06f;
            step(input);
        }

        void use(glm::vec2 standAt, glm::vec2 lookAt, const char* hotspot) {
            walkTo(standAt);
            face(lookAt);
            step();
            REQUIRE(room.mode() == Mode::Explore);
            REQUIRE(room.focusedHotspot().has_value());
            REQUIRE(*room.focusedHotspot() == hotspot);
            NoirInput input;
            input.interact = true;
            step(input);
        }

        // Ray from the inspect camera through a point of the prop (local space)
        std::optional<std::string> pickLocal(const glm::vec3& local) {
            const glm::vec3 p = glm::vec3(room.inspect().modelMatrix() * glm::vec4(local, 1.0f));
            return room.pick(mge::Ray(glm::vec3(0.0f), glm::normalize(p)));
        }

        void playIntro() {
            CHECK(room.mode() == Mode::Dialogue);
            CHECK(room.director().state().shot == "establishing");
            CHECK(room.director().state().letterbox > 2.0f);
            read();
            CHECK(room.mode() == Mode::Explore);
            CHECK(heard(noir::Cue::Thunder));
            CHECK(room.director().state().shot == "wide");
        }

        void lookAtWindow() {
            use({-1.4f, -1.7f}, {-1.4f, -2.5f}, "window");
            CHECK(room.director().state().shot == "window");
            read();
            CHECK(room.journal().hasClue("rain"));
            CHECK(room.mode() == Mode::Explore);
        }

        void switchScreenOn() {
            use({2.2f, 0.6f}, {2.94f, 0.6f}, "screen");
            read();
            REQUIRE(room.dialogue().step() == mge::DialogueRunner::Step::Options);
            CHECK_FALSE(room.timedChoice());
            room.choose(0); // Put the news on
            read();
            CHECK(room.screenOn());
            CHECK(heard(noir::Cue::ScreenOn));
        }

        void openLamp() {
            use({1.45f, -0.95f}, {1.45f, -1.85f}, "lamp");
            read();
            REQUIRE(room.mode() == Mode::Inspect);
            REQUIRE(room.inspectedProp() == noir::Prop::Lamp);
        }

        void findBug() {
            // The shade hides nothing; tipping the lamp over shows the box under the base
            CHECK_FALSE(pickLocal({0.0f, 0.42f, 0.0f}));
            REQUIRE(room.mode() == Mode::Inspect);
            NoirInput tip;
            tip.rotate = {0.0f, -250.0f};
            step(tip);
            REQUIRE(room.mode() == Mode::Inspect);
            const std::optional<std::string> hit = pickLocal({0.0f, 0.0f, 0.0f});
            REQUIRE(hit);
            CHECK(*hit == "bug");
            read();
            CHECK(room.journal().hasClue("bug"));
            CHECK(room.beat() == "found_bug");
        }

        void readNotebook() {
            use({0.55f, -0.95f}, {0.55f, -1.55f}, "notebook");
            read();
            REQUIRE(room.mode() == Mode::Inspect);
            REQUIRE(room.inspectedProp() == noir::Prop::Notebook);
            // Page 1 (the cover) has nothing to find; page 2 has the circled number
            CHECK_FALSE(pickLocal({0.11f, -0.06f, 0.007f}));
            REQUIRE(room.mode() == Mode::Inspect);
            NoirInput page;
            page.nextPage = true;
            step(page);
            CHECK(room.inspect().page() == 1);
            CHECK(heard(noir::Cue::Page));
            const std::optional<std::string> hit = pickLocal({0.11f, -0.06f, 0.007f});
            REQUIRE(hit);
            CHECK(*hit == "frequency");
            read(); // FoundFrequency, then the deduction starts on its own
        }
    };

    std::filesystem::path tempFile(const char* name) {
        return std::filesystem::temp_directory_path() / (std::string("mge_noir_room_") + name);
    }
} // namespace

TEST_CASE("noir_room: masked search, live bug and the lie ending (#417)") {
    Player p;
    p.room.setAutosavePath(tempFile("masked.sav"));
    p.playIntro();
    p.lookAtWindow();
    p.switchScreenOn();

    p.openLamp();
    // The broadcast masks the search: the bug never gets suspicious
    for (int i = 0; i < 240; ++i) p.step();
    CHECK(p.room.mode() == Mode::Inspect);
    CHECK(p.room.bugSuspicion() == doctest::Approx(0.0f));
    CHECK(p.heard(noir::Cue::Screw));
    p.findBug();
    CHECK_FALSE(p.room.bugDead());
    CHECK(std::filesystem::exists(tempFile("masked.sav")));

    p.readNotebook();
    CHECK(p.room.journal().hasDeduction("listening_post"));
    CHECK(p.room.director().state().shot == "reveal");
    REQUIRE(p.room.dialogue().step() == mge::DialogueRunner::Step::Options);
    CHECK(p.room.timedChoice());
    CHECK(p.room.choiceTimeRemaining() > 0.0f);
    REQUIRE(p.room.dialogue().options().size() == 3);
    CHECK(p.room.dialogue().options()[1].available); // The bug is live: lying works
    p.room.choose(1);
    p.read();
    CHECK(p.room.mode() == Mode::Solved);
    CHECK(p.room.ending() == "lie");
    CHECK(p.room.beat() == "solved");
    CHECK_FALSE(p.room.dialogue().running());
    std::filesystem::remove(tempFile("masked.sav"));
}

TEST_CASE("noir_room: unmasked search alerts the bug, the timed choice times out (#417)") {
    Player p;
    p.playIntro();
    p.openLamp();
    // Nothing masks the search: suspicion climbs until the listener cuts the line
    float suspicion = 0.0f;
    int steps = 0;
    while (p.room.mode() == Mode::Inspect && steps < 600) {
        p.step();
        suspicion = std::max(suspicion, p.room.bugSuspicion());
        ++steps;
    }
    CHECK(steps < 200);
    CHECK(suspicion == doctest::Approx(1.0f));
    CHECK(p.room.bugDead());
    CHECK(p.heard(noir::Cue::Static));
    REQUIRE(p.room.mode() == Mode::Dialogue);
    CHECK(p.room.dialogue().currentNode() == "Caught");
    p.read(); // Caught → back to the lamp
    REQUIRE(p.room.mode() == Mode::Inspect);
    p.findBug();

    p.readNotebook();
    REQUIRE(p.room.dialogue().step() == mge::DialogueRunner::Step::Options);
    REQUIRE(p.room.timedChoice());
    CHECK_FALSE(p.room.dialogue().options()[1].available); // They know: no lie to feed
    const float start = p.room.choiceTimeRemaining();
    p.step();
    CHECK(p.room.choiceTimeRemaining() < start);
    for (int i = 0; i < 60 * 7 && p.room.dialogue().step() == mge::DialogueRunner::Step::Options; ++i)
        p.step();
    CHECK(p.room.choiceTimeRemaining() == doctest::Approx(0.0f));
    p.read();
    CHECK(p.room.ending() == "silence");
    CHECK(p.room.mode() == Mode::Solved);
}

TEST_CASE("noir_room: StorySave checkpoints reload the beat, flags and journal (#417)") {
    const std::filesystem::path path = tempFile("checkpoint.sav");
    {
        Player p;
        p.room.setAutosavePath(path);
        p.playIntro();
        p.lookAtWindow();
        p.switchScreenOn();
        p.openLamp();
        p.findBug();
    }
    Player q;
    std::string error;
    REQUIRE_MESSAGE(q.room.loadCheckpoint(path, &error), error);
    CHECK(q.room.beat() == "found_bug");
    CHECK(q.room.mode() == Mode::Explore);
    CHECK(q.room.screenOn());
    CHECK_FALSE(q.room.bugDead());
    CHECK(q.room.journal().hasClue("bug"));
    CHECK(q.room.journal().hasClue("rain"));
    CHECK_FALSE(q.room.journal().hasClue("frequency"));
    CHECK(q.room.dialogue().get("has_bug").truthy());
    q.step();
    // The lamp remembers: no second search
    q.use({1.45f, -0.95f}, {1.45f, -1.85f}, "lamp");
    q.read();
    CHECK(q.room.mode() == Mode::Explore);

    q.readNotebook();
    REQUIRE(q.room.dialogue().step() == mge::DialogueRunner::Step::Options);
    q.room.choose(0);
    q.read();
    CHECK(q.room.ending() == "call");
    REQUIRE(q.room.saveCheckpoint(path));

    NoirRoom solved;
    REQUIRE(solved.loadCheckpoint(path));
    CHECK(solved.mode() == Mode::Solved);
    CHECK(solved.ending() == "call");
    CHECK(solved.journal().hasDeduction("listening_post"));

    std::filesystem::remove(path);
    CHECK_FALSE(solved.loadCheckpoint(path));
}

TEST_CASE("noir_room: embedded script and shot manifest are valid (#417)") {
    mge::DialogueProgram program;
    std::string error;
    REQUIRE_MESSAGE(program.parse(NoirRoom::script(), &error), error);
    for (const char* node : {"Intro", "Window", "Screen", "Lamp", "Caught", "FoundBug", "Notebook",
                             "FoundFrequency", "Deduction"})
        CHECK(program.hasNode(node));
    const mge::json::ParseResult parsed = mge::json::parse(NoirRoom::manifest());
    REQUIRE(parsed);
    std::vector<std::string> errors;
    CHECK(mge::narrative::parseShotManifest(*parsed.value, &errors));
    CHECK(errors.empty());
    CHECK(NoirRoom::lampMesh().validate().empty());
    CHECK(NoirRoom::notebookMesh(0).validate().empty());
    CHECK(NoirRoom::notebookMesh(1).validate().empty());
}
