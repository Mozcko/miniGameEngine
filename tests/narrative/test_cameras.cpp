// Shots that move, frame people and focus, and the camera of a conversation (#547)
#include <doctest/doctest.h>

#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/narrative/CutscenePlayer.h>
#include <mge/narrative/DialogueCamera.h>
#include <mge/narrative/DialogueStage.h>
#include <mge/narrative/ShotDirector.h>

#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

using namespace mge;
using namespace mge::narrative;

namespace {
    json::Value value(const std::string& text) {
        const json::ParseResult parsed = json::parse(text);
        REQUIRE_MESSAGE(parsed, parsed.error);
        return *parsed.value;
    }

    ShotManifest shots(const std::string& list) {
        std::vector<std::string> errors;
        const auto manifest =
            parseShotManifest(value(R"({"format": "mge-shots", "shots": {)" + list + "}}"), &errors);
        REQUIRE_MESSAGE(manifest, (errors.empty() ? "" : errors.front()));
        return *manifest;
    }
    ShotDef shot(const std::string& fields) {
        return shots(R"("a": {)" + fields + "}").shots.at("a");
    }
    std::vector<std::string> errorsOf(const std::string& fields) {
        std::vector<std::string> errors;
        CHECK_FALSE(parseShotManifest(value(R"({"format": "mge-shots", "shots": {"a": {)" + fields + "}}}"),
                                      &errors));
        return errors;
    }

    glm::vec3 forward(const ShotState& state) {
        return state.rotation * glm::vec3(0, 0, -1);
    }
    // Where a point is on a screen of 16:9: from -1 to 1, y up; z: in front, if it's more than 0
    glm::vec3 onScreen(const ShotState& state, const glm::vec3& point) {
        const glm::vec3 seen = glm::inverse(state.rotation) * (point - state.position);
        const float size = std::tan(0.5f * state.fovY) * -seen.z;
        return {seen.x / (size * 16.0f / 9.0f), seen.y / size, -seen.z};
    }
    bool near3(const glm::vec3& a, const glm::vec3& b, float by = 1e-4f) {
        return glm::distance(a, b) < by;
    }

    // Ana at the origin and Ben 1.6 m in front of her
    struct Two {
        std::map<std::string, ShotSubject, std::less<>> people{
            {"Ana", {{0, 1.6f, 0}, glm::quat(1, 0, 0, 0)}},
            {"Ben", {{0, 1.75f, 1.6f}, glm::angleAxis(glm::pi<float>(), glm::vec3(0, 1, 0))}}};
        ShotSubjects find = [this](std::string_view name) -> std::optional<ShotSubject> {
            const auto found = people.find(name);
            if (found == people.end()) return std::nullopt;
            return found->second;
        };
        glm::vec3 eyes(const char* name) const { return people.find(name)->second.eyes; }
    };
} // namespace

TEST_CASE("shot: moves are functions of its time (#547)") {
    const auto at = [](const std::string& move, float seconds) {
        const ShotDef def = shot(R"("position": [0, 1, 6], "target": [0, 1, 0], "fov": 40,
            "move": {"seconds": 2, "ease": "linear", )" +
                                 move + "}");
        return shotState(def, "a", seconds);
    };
    const float half = 1.0f;
    CHECK(near3(at(R"("dolly": 2)", 0).position, {0, 1, 6}));
    CHECK(near3(at(R"("dolly": 2)", half).position, {0, 1, 5}));
    CHECK(near3(at(R"("dolly": 2)", 9).position, {0, 1, 4})); // It stays there
    CHECK(at(R"("dolly": 50)", 9).position.z > 0.0f);         // Not into what it looks at
    CHECK(near3(at(R"("dolly": -2)", 9).position, {0, 1, 8}));
    CHECK(near3(at(R"("truck": 3)", half).position, {1.5f, 1, 6}));
    CHECK(near3(forward(at(R"("truck": 3)", half)), {0, 0, -1}));
    CHECK(near3(at(R"("crane": 3)", 9).position, {0, 4, 6}));
    CHECK(near3(forward(at(R"("crane": 6)", 9)), glm::normalize(glm::vec3(0, -6, -6))));
    CHECK(near3(at(R"("orbit": 90)", 9).position, {6, 1, 0}, 1e-3f));
    CHECK(near3(forward(at(R"("orbit": 90)", 9)), {-1, 0, 0}, 1e-3f));
    CHECK(glm::degrees(at(R"("fov": 20)", half).fovY) == doctest::Approx(30.0f));
    CHECK(near3(forward(at(R"("target": [6, 1, 6])", 9)), {1, 0, 0}, 1e-3f));

    // Vertigo: the camera goes back, and who it looks at has the same size
    const ShotState before = at(R"("dolly": -6, "fov": 20.6)", 0),
                    after = at(R"("dolly": -6, "fov": 20.6)", 9);
    CHECK(std::tan(before.fovY / 2) * 6 == doctest::Approx(std::tan(after.fovY / 2) * 12).epsilon(0.01));

    // Along a path, at an even speed and through its points
    const std::string path = R"("path": [[2, 1, 4], [6, 3, 4], [9, 3, 0]])";
    CHECK(near3(at(path, 0).position, {0, 1, 6}));
    CHECK(near3(at(path, 9).position, {9, 3, 0}, 1e-3f));
    float moved = 0.0f;
    for (int i = 0; i < 40; ++i) {
        const float step = glm::distance(at(path, i * 0.05f).position, at(path, (i + 1) * 0.05f).position);
        if (i > 0) CHECK(step == doctest::Approx(moved).epsilon(0.05));
        moved = step;
    }

    const ShotDef tilted = shot(R"("position": [0, 0, 1], "target": [0, 0, 0], "roll": 90)");
    CHECK(near3(shotState(tilted).rotation * glm::vec3(0, 1, 0), {1, 0, 0}, 1e-3f)); // Clockwise
}

TEST_CASE("shot: in somebody's hands (#547)") {
    const ShotDef still = shot(R"("position": [0, 1, 6], "target": [0, 1, 0])");
    ShotDef held = shot(R"("position": [0, 1, 6], "target": [0, 1, 0], "handheld": 1)");
    const ShotState there = shotState(still, "a", 3.0f);
    const ShotState now = shotState(held, "a", 3.0f);
    CHECK(now.position != there.position);
    CHECK(near3(now.position, there.position, 0.04f));
    CHECK(glm::dot(forward(now), forward(there)) > 0.999f);
    CHECK(now.position == shotState(held, "a", 3.0f).position);
    CHECK(now.position != shotState(held, "b", 3.0f).position); // Another shot, another hand
    held.handheld.seed = 4;
    CHECK(shotState(held, "a", 3.0f).position == shotState(held, "b", 3.0f).position);
    held = shot(R"("handheld": {"degrees": 0, "metres": 0.1, "hertz": 2, "seed": 9})");
    CHECK(held.handheld.seed == 9);
    CHECK(shotState(held, "a", 1.3f).rotation == shotState(shot(""), "a").rotation);
}

TEST_CASE("shot: framed from where people are, always on the same side (#547)") {
    Two two;
    const auto frame = [&](const std::string& fields, bool left = false) {
        return shotState(shot(R"("frame": {)" + fields + (left ? R"(, "left": true})" : "}")), "a", 0.0f,
                         two.find);
    };
    const std::string ana = R"("of": "Ana", "with": "Ben", "size": )";
    const std::string ben = R"("of": "Ben", "with": "Ana", "size": )";
    for (const bool left : {false, true}) {
        for (const char* size : {R"("close")", R"("medium")", R"("over")", R"("two")", R"("wide")"}) {
            CAPTURE(size);
            const ShotState one = frame(ana + size, left), other = frame(ben + size, left);
            CHECK(one.position.x * other.position.x > 0.0f); // The 180° rule
            CHECK(one.position.x * frame(ana + size, !left).position.x < 0.0f);
            const glm::vec3 face = onScreen(one, two.eyes("Ana"));
            CHECK(face.z > 0.5f);
            CHECK(std::abs(face.x) < 0.75f);
            CHECK(std::abs(face.y) < 0.6f);
            CHECK(onScreen(other, two.eyes("Ben")).z > 0.5f);
            CHECK(std::abs(onScreen(other, two.eyes("Ben")).x) < 0.75f);
        }
        // They look at each other across the cut: one to the right and the other to the left
        const ShotState one = frame(ana + R"("close")", left), other = frame(ben + R"("close")", left);
        const glm::vec3 looksA = glm::inverse(one.rotation) * glm::vec3(0, 0, 1);
        const glm::vec3 looksB = glm::inverse(other.rotation) * glm::vec3(0, 0, -1);
        CHECK(looksA.x * looksB.x < 0.0f);
    }
    // Over the shoulder: the other one is in front, at a side
    const ShotState over = frame(ana + R"("over")");
    const glm::vec3 shoulder = onScreen(over, two.eyes("Ben") - glm::vec3(0, 0.2f, 0));
    CHECK(shoulder.z > 0.3f);
    CHECK(shoulder.z < 1.2f);
    CHECK(std::abs(shoulder.x) > 0.5f);
    CHECK(onScreen(over, two.eyes("Ana")).x * shoulder.x < 0.0f);
    // Both, in a shot of two
    for (const char* name : {"Ana", "Ben"}) {
        const glm::vec3 face = onScreen(frame(ana + R"("two")"), two.eyes(name));
        CHECK(std::abs(face.x) < 0.9f);
        CHECK(std::abs(face.y) < 0.7f);
    }

    // Without the other one, from the front
    const ShotState alone = frame(R"("of": "Ana")");
    CHECK(alone.position.z > 1.0f);
    CHECK(glm::degrees(alone.fovY) == doctest::Approx(34.0f));
    CHECK(glm::degrees(shotState(shot(R"("frame": {"of": "Ana"}, "fov": 50)")).fovY) ==
          doctest::Approx(50.0f));
    // Twice as far for a giant
    const glm::vec3 far2 = frame(R"("of": "Ana", "scale": 2)").position - two.eyes("Ana");
    CHECK(glm::length(far2) == doctest::Approx(2.0f * glm::distance(alone.position, two.eyes("Ana"))));
    // Nobody is there: position and target
    const ShotDef lost = shot(R"("frame": {"of": "Eve"}, "position": [1, 2, 3])");
    CHECK(shotState(lost, "a", 0.0f, two.find).position == glm::vec3(1, 2, 3));
    CHECK(shotState(lost).position == glm::vec3(1, 2, 3));

    // A shot can also only look at somebody
    const ShotDef looks = shot(R"("position": [5, 1, 0], "target": "Ben")");
    CHECK(near3(forward(shotState(looks, "a", 0.0f, two.find)),
                glm::normalize(two.eyes("Ben") - glm::vec3(5, 1, 0))));
}

TEST_CASE("shot: what is in focus (#547)") {
    Two two;
    const auto lens = [&](const std::string& focus) {
        return shotState(shot(R"("position": [0, 1.6, 6], "target": [0, 1.6, 1], "focus": )" + focus), "a",
                         0.0f, two.find)
            .lens;
    };
    CHECK(lens(R"("Ana")").distance == doctest::Approx(6.0f));
    CHECK(lens(R"("Ben")").distance == doctest::Approx(4.4f).epsilon(0.001));
    CHECK(lens(R"("target")").distance == doctest::Approx(5.0f));
    CHECK(lens("2.5").distance == doctest::Approx(2.5f));
    CHECK(lens("2.5").region == doctest::Approx(0.25f));
    CHECK(lens(R"("none")").blur == 0.0f);
    CHECK(lens(R"("Eve")").blur == 0.0f); // Nobody: all is sharp
    const ShotLens own = lens(R"({"on": "Ana", "region": 0.3, "falloff": 1, "blur": 12})");
    CHECK(own.region == 0.3f);
    CHECK(own.falloff == 1.0f);
    CHECK(own.blur == 12.0f);
    CHECK(shotState(shot("")).lens.blur == 0.0f);

    // From near to far, always in between; and from no blur, only the blur
    const ShotLens near1 = lens("1"), far8 = lens("8");
    float before = 1.0f;
    for (float t = 0.1f; t < 1.0f; t += 0.1f) {
        const float now = mixLenses(near1, far8, t).distance;
        CHECK(now > before);
        CHECK(now < 8.0f);
        before = now;
    }
    CHECK(mixLenses({}, far8, 0.25f).distance == 8.0f);
    CHECK(mixLenses({}, far8, 0.25f).blur == doctest::Approx(2.0f));
    CHECK(mixLenses(far8, {}, 0.25f).blur == doctest::Approx(6.0f));
}

TEST_CASE("shot: errors say where (#547)") {
    const auto first = [](const std::string& fields) {
        const std::vector<std::string> errors = errorsOf(fields);
        return errors.empty() ? std::string() : errors.front();
    };
    CHECK(first(R"("frame": {})") == "/shots/a/frame/of: it needs somebody");
    CHECK(first(R"("frame": 3)") == "/shots/a/frame: expected an object");
    CHECK(first(R"("frame": {"of": "Ana", "size": "huge"})") == "/shots/a/frame/size: unknown size \"huge\"");
    CHECK(first(R"("frame": {"of": "Ana", "size": "over"})") ==
          "/shots/a/frame/with: a shot like this needs two of them");
    CHECK(first(R"("frame": {"of": "Ana", "scale": 0})") == "/shots/a/frame/scale: it has to be more than 0");
    CHECK(first(R"("move": {"seconds": 0})") == "/shots/a/move/seconds: it has to be more than 0");
    CHECK(first(R"("move": {"path": 3})") == "/shots/a/move/path: expected a list of positions");
    CHECK(first(R"("move": {"path": [[1, 2]]})") == "/shots/a/move/path/0: expected [x, y, z]");
    CHECK(first(R"("frame": {"of": "Ana"}, "move": {"path": [[1, 2, 3]]})") ==
          "/shots/a/move/path: it can't go with a \"frame\"");
    CHECK(first(R"("handheld": "much")") == "/shots/a/handheld: expected how much, or an object");
    CHECK(first(R"("focus": {})") == "/shots/a/focus: it needs somebody, \"target\" or a distance");
    CHECK(first(R"("focus": true)") == "/shots/a/focus: expected somebody, metres or an object");
}

TEST_CASE("ShotDirector: shots that move, focus and shake (#547)") {
    Two two;
    ShotDirector director;
    director.setManifest(shots(R"(
        "push": {"position": [0, 1.6, 6], "target": [0, 1.6, 0], "focus": "Ana",
                 "move": {"dolly": 2, "seconds": 2, "ease": "linear"}},
        "ben": {"frame": {"of": "Ben", "with": "Ana", "size": "over"}, "duration": 1})"));
    director.setSubjects(two.find);
    const auto command = [&](std::string name, std::vector<std::string> args) {
        return director.handleCommand({std::move(name), std::move(args)});
    };
    REQUIRE(director.cut("push"));
    CHECK(near3(director.state().position, {0, 1.6f, 6}));
    CHECK(director.state().lens.distance == doctest::Approx(6.0f));
    director.update(0.5f);
    CHECK(near3(director.state().position, {0, 1.6f, 5.5f}));
    CHECK(director.state().lens.distance == doctest::Approx(5.5f)); // It goes with it

    // A focus pull
    CHECK(command("focus", {"Ben", "0.5"}));
    CHECK(director.state().lens.distance == doctest::Approx(5.5f));
    director.update(0.25f);
    CHECK(director.state().lens.distance < 5.0f);
    CHECK(director.state().lens.distance > 3.7f);
    director.update(0.25f);
    CHECK(director.state().lens.distance == doctest::Approx(5.0f - 1.6f).epsilon(0.01));
    CHECK(command("focus", {"2"}));
    CHECK(director.state().lens.distance == doctest::Approx(2.0f));
    CHECK(command("focus", {"none"}));
    CHECK(director.state().lens.blur == 0.0f);

    // It goes on while the next one comes, and that one follows Ben
    director.shot("ben");
    const float before = director.state().position.z;
    director.update(0.01f);
    CHECK(director.state().position.z < before);
    CHECK(director.state().position.z == doctest::Approx(before - 0.01f).epsilon(0.001));
    director.update(1.0f);
    CHECK_FALSE(director.transitioning());
    const ShotState there = director.state();
    CHECK(near3(there.position, shotState(director.manifest().shots.at("ben"), "ben", 9, two.find).position));
    two.people["Ben"].eyes.x += 1.0f;
    two.people["Ana"].eyes.x += 1.0f;
    director.update(0.1f);
    CHECK(near3(director.state().position, there.position + glm::vec3(1, 0, 0)));

    CHECK(command("shake", {"1", "0.5"}));
    float most = 0.0f;
    for (int i = 0; i < 10; ++i) {
        director.update(0.04f);
        most = std::max(most, glm::distance(director.state().position, there.position + glm::vec3(1, 0, 0)));
    }
    CHECK(most > 0.02f);
    director.update(0.2f);
    CHECK(near3(director.state().position, there.position + glm::vec3(1, 0, 0), 1e-5f));
}

TEST_CASE("DialogueCamera: cuts as a film does (#547)") {
    DialogueProgram program;
    std::string error;
    REQUIRE_MESSAGE(
        program.parse("title: Talk\n---\nAna: You came.\nBen: I did.\nAna: Why?\nAna: Tell me.\n"
                      "Ana: Now.\nIt rains.\nBen: Well... #shot:close\n-> Go\n    Ana: Go.\n===\n",
                      &error),
        error);
    DialogueRunner runner(program);
    REQUIRE(runner.start("Talk"));
    Two two;
    DialogueCamera camera;
    camera.player = "Ana";
    glm::vec3 place(-5, 1, 0); // On one side of them
    const auto shown = [&] { return camera.shot()->framing->size; };
    const auto wait = [&](float seconds) {
        const bool cut = camera.update(runner, two.find, place, seconds);
        if (camera.shot()) place = camera.view(two.find).position;
        return cut;
    };
    CHECK_FALSE(wait(0.1f));
    CHECK(camera.shot() == nullptr);

    runner.advance();
    CHECK(wait(0.1f));
    CHECK(shown() == ShotSize::Two); // Where we are
    CHECK(place.x < 0.0f);
    CHECK(camera.shot()->focus == std::nullopt);

    runner.advance();
    CHECK_FALSE(wait(0.5f)); // Too soon
    CHECK(wait(0.8f));
    CHECK(shown() == ShotSize::Over);
    CHECK(camera.subject() == "Ben");
    CHECK(place.x < 0.0f);
    CHECK(camera.view(two.find).lens.blur > 0.0f);

    runner.advance();
    CHECK(wait(2.0f));
    CHECK(camera.subject() == "Ana");
    CHECK(shown() == ShotSize::Over);
    CHECK(place.x < 0.0f); // It never crosses the line
    runner.advance();
    CHECK_FALSE(wait(2.0f)); // She goes on
    CHECK(camera.seconds() == doctest::Approx(2.0f));
    runner.advance();
    CHECK(wait(2.0f)); // And on
    CHECK(shown() == ShotSize::Close);
    CHECK(place.x < 0.0f);
    runner.advance();
    CHECK_FALSE(wait(2.0f)); // A narrator
    runner.advance();
    CHECK(wait(2.0f));
    CHECK(camera.subject() == "Ben");
    CHECK(shown() == ShotSize::Close); // As the line says
    CHECK(runner.advance() == DialogueRunner::Step::Options);
    CHECK(wait(2.0f));
    CHECK(camera.subject() == "Ana"); // Who has to answer
    CHECK(shown() == ShotSize::Medium);
    CHECK(place.x < 0.0f);

    // Quick answers: when it can cut, it is to whoever speaks then
    camera.reset();
    CHECK(camera.shot() == nullptr);
    camera.opening = false;
    REQUIRE(runner.start("Talk"));
    runner.advance();
    place = {5, 1, 0}; // The other side
    CHECK(wait(0.0f));
    CHECK(shown() == ShotSize::Over);
    CHECK(place.x > 0.0f);
    runner.advance();
    CHECK_FALSE(wait(0.3f));
    runner.advance();
    CHECK_FALSE(wait(3.0f)); // Ana again
    CHECK(camera.subject() == "Ana");
}

namespace {
    const char* kScene = R"({
        "format": "mge-cutscene",
        "shots": {
            "wide": {"position": [6, 2, 0.8], "target": [0, 1.4, 0.8], "focus": "Ana", "handheld": 1,
                     "move": {"dolly": 2, "seconds": 8, "ease": "linear"}},
            "ana": {"frame": {"of": "Ana", "with": "Ben", "size": "close"}, "focus": "Ana"}},
        "sections": {
            "main": {"duration": 8, "tracks": [
                {"type": "camera", "keys": [{"time": 0, "shot": "wide"}, {"time": 5, "shot": "ana", "blend": 1}]},
                {"type": "focus", "keys": [
                    {"time": 1, "on": "Ben", "in": 1}, {"time": 3, "distance": 20, "blur": 4},
                    {"time": 4, "on": "shot", "in": 0.5}, {"time": 6, "on": "none", "in": 1}]},
                {"type": "shake", "cues": [{"time": 2, "strength": 1, "seconds": 0.5}]},
                {"type": "transform", "actor": "Ana", "keys": [{"time": 5}, {"time": 7, "position": [0, 0, -3]}]}]},
            "talk": {"duration": 3, "tracks": [
                {"type": "camera", "keys": [{"time": 0, "shot": "wide"}, {"time": 1, "shot": "speaker"},
                                            {"time": 2, "shot": "ana"}]},
                {"type": "dialogue", "cues": [{"time": 1, "node": "Talk"}]}]}
        }})";

    struct Set {
        Registry registry;
        Entity ana = registry.create(), ben = registry.create(), camera = registry.create();
        CutscenePlayer player;

        Set() {
            registry.add<Transform>(ana);
            registry.add<Transform>(ben).position = {0, 0, 1.6f};
            registry.add<Transform>(camera);
            registry.add<Camera>(camera);
            std::vector<std::string> errors;
            const auto scene = parseCutscene(value(kScene), &errors);
            REQUIRE_MESSAGE(scene, (errors.empty() ? "" : errors.front()));
            CHECK(scene->actors() == std::vector<std::string>{"Ana", "Ben"});
            player = CutscenePlayer(std::make_shared<Cutscene>(*scene));
            player.bind("Ana", ana);
            player.bind("Ben", ben);
            player.setCamera(camera);
        }
        const ShotState& at(float time) {
            player.play("main");
            player.update(registry, 0.0f);
            player.seek(registry, time);
            return player.view();
        }
    };
} // namespace

TEST_CASE("cutscene: moves, focus and shakes at each moment (#547)") {
    Set set;
    CHECK(set.at(0.5f).lens.distance == doctest::Approx(5.9f).epsilon(0.02)); // Ana, from the shot
    const float ana = set.at(1.0f).lens.distance;
    const float half = set.at(1.5f).lens.distance;
    CHECK(set.at(2.6f).lens.distance == doctest::Approx(6.0f - 0.65f).epsilon(0.02));
    CHECK(half != ana);
    CHECK(set.at(3.5f).lens.distance == 20.0f);
    CHECK(set.at(3.5f).lens.blur == 4.0f);
    CHECK(set.at(4.7f).lens.distance < 7.0f); // As the shot says, again
    CHECK(set.at(7.0f).lens.blur == 0.0f);
    CHECK(set.at(4.0f).position.x == doctest::Approx(5.0f).epsilon(0.02));
    // The camera goes with her
    const float gap = set.at(6.5f).position.z - set.registry.get<Transform>(set.ana).position.z;
    CHECK(set.registry.get<Transform>(set.ana).position.z < -1.0f);
    CHECK(gap == doctest::Approx(set.at(7.5f).position.z + 3.0f).epsilon(0.05));

    // Playing gets to the same pictures
    set.player.play("main");
    for (int i = 0; i < 460; ++i) {
        set.player.update(set.registry, 1.0f / 60.0f);
        if (i % 20 != 10) continue;
        const ShotState played = set.player.view();
        const float time = set.player.time();
        const ShotState sought = set.at(time);
        CHECK(near3(played.position, sought.position, 1e-3f));
        CHECK(std::abs(glm::dot(played.rotation, sought.rotation)) > 0.99999f);
        CHECK(played.lens.distance == doctest::Approx(sought.lens.distance).epsilon(0.001));
        CHECK(played.lens.blur == doctest::Approx(sought.lens.blur).epsilon(0.001));
    }
}

TEST_CASE("cutscene: the shot of whoever speaks (#547)") {
    Set set;
    DialogueProgram program;
    REQUIRE(program.parse("title: Talk\n---\nAna: You came.\nBen: I did.\n===\n"));
    DialogueRunner runner(program);
    set.player.setDialogue(&runner);
    set.player.dialogueCamera.opening = false;
    set.player.play("talk");
    set.player.update(set.registry, 0.5f);
    CHECK(set.player.dialogueCamera.shot() == nullptr);
    set.player.update(set.registry, 0.6f);
    REQUIRE(set.player.waiting());
    REQUIRE(set.player.dialogueCamera.shot());
    CHECK(set.player.view().shot == "speaker");
    const auto shows = [&](Entity who) {
        const glm::vec3 eyes = set.registry.get<Transform>(who).position + glm::vec3(0, 1.6f, 0);
        return glm::dot(glm::normalize(eyes - set.player.view().position), forward(set.player.view())) >
               0.98f;
    };
    CHECK(shows(set.ana));
    CHECK(set.player.view().position.x > 0.0f); // The side of "wide"
    CHECK(near3(set.registry.get<Transform>(set.camera).position, set.player.view().position));
    runner.advance();
    set.player.update(set.registry, 1.5f);
    CHECK(shows(set.ben));
    CHECK(set.player.view().position.x > 0.0f);
    runner.advance();
    set.player.update(set.registry, 0.5f);
    CHECK_FALSE(set.player.waiting());
    CHECK(shows(set.ben)); // Until the next key
    set.player.update(set.registry, 0.6f);
    CHECK(set.player.view().shot == "ana");

    std::vector<std::string> errors;
    CHECK_FALSE(parseCutscene(value(R"({"format": "mge-cutscene", "tracks": [
        {"type": "focus", "keys": [{"time": 1}]},
        {"type": "focus", "keys": [{"time": 1, "on": "target"}]}]})"),
                              &errors));
    REQUIRE(errors.size() == 2);
    CHECK(errors[0].find("/tracks/0: a focus is \"on\" somebody") != std::string::npos);
}
