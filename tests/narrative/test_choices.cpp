// The choices of the player, in the saves, in dialogues and on the screen (#549)
#include <doctest/doctest.h>

#include <mge/narrative/ChapterManifest.h>
#include <mge/narrative/ChoiceLog.h>
#include <mge/narrative/ChoiceUi.h>
#include <mge/narrative/StorySave.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

using namespace mge;
using namespace mge::narrative;
namespace fs = std::filesystem;

namespace {
    const char* kChapter = R"({"format": "mge-chapter", "chapterId": "ch1", "order": 1,
        "canonicalDefaults": {"ana_knows": false},
        "choices": [
            {"id": "tell_ana", "text": "What did you tell Ana?", "options": [
                {"id": "truth", "text": "The truth", "if": {"ana_knows": true}},
                {"id": "lie", "text": "A lie", "if": {"ana_knows": false}}]},
            {"id": "ticket", "text": "Who has the ticket?", "options": [
                {"id": "ana"}, {"id": "ben", "text": "Ben"}]}
        ]})";

    ChapterManifest chapter(const char* text = kChapter) {
        std::vector<std::string> errors;
        const std::optional<ChapterManifest> m = parseChapterManifest(*json::parse(text).value, &errors);
        for (const std::string& e : errors) MESSAGE(e);
        REQUIRE(m);
        return *m;
    }
    ChoiceStats stats(const char* text) {
        const std::optional<ChoiceStats> s = ChoiceStats::parse(*json::parse(text).value);
        REQUIRE(s);
        return *s;
    }
    bool shows(const ui::DrawList& list, const std::string& text) {
        return std::any_of(list.begin(), list.end(),
                           [&](const ui::DrawCommand& c) { return c.text.find(text) != std::string::npos; });
    }
} // namespace

TEST_CASE("choices: recorded once, by chapter, and kept (#549)") {
    ChoiceLog log;
    log.beginChapter("ch1");
    log.record("tell_ana", "truth");
    log.record("ticket", "ben");
    log.record("tell_ana", "lie"); // Another answer to the same
    log.record("", "x");
    log.record("nothing", "");
    log.beginChapter("ch2");
    log.record("door", "open");
    REQUIRE(log.choices().size() == 3);
    CHECK(log.choices()[0].id == "tell_ana");
    CHECK(log.chose("tell_ana", "lie"));
    CHECK_FALSE(log.made("nothing"));
    CHECK(log.option("nothing").empty());

    const ChoiceLog again = ChoiceLog::fromJson(log.toJson());
    REQUIRE(again.choices().size() == 3);
    CHECK(again.choices()[1].option == "ben");
    CHECK(again.choices()[2].chapter == "ch2");
    CHECK(ChoiceLog::fromJson(json::Value("nonsense")).choices().empty());
    CHECK(ChoiceLog::fromJson(json::Value::Array{1, json::Value::Object{{"id", "x"}}}).choices().empty());

    log.forgetChapter("ch1");
    REQUIRE(log.choices().size() == 1);
    CHECK(log.made("door"));
}

TEST_CASE("choices: a dialogue makes them and says who remembers (#549)") {
    DialogueProgram program;
    std::string error;
    REQUIRE_MESSAGE(program.parse(R"(title: Start
---
<<choice tell_ana truth>>
<<remember Ana>>
<<remember Ben "Ben won't forget this.">>
<<if $choice_tell_ana == "truth">>
Ana: Thank you.
<<else>>
Ana: Liar.
<<endif>>
<<walk Ana door>>
<<choice>>
===
)",
                                  &error),
                    error);
    ChoiceLog log;
    DialogueRunner runner(program);
    REQUIRE(runner.start("Start"));
    runner.advance();
    CHECK(runChoiceCommand(log, runner));
    CHECK(runner.step() == DialogueRunner::Step::Command); // The game goes on
    runner.advance();
    CHECK(runChoiceCommand(log, runner));
    runner.advance();
    CHECK(runChoiceCommand(log, runner));
    runner.advance();
    REQUIRE(runner.step() == DialogueRunner::Step::Line);
    CHECK(runner.line().text == "Thank you.");
    CHECK_FALSE(runChoiceCommand(log, runner));
    runner.advance();
    CHECK_FALSE(runChoiceCommand(log, runner)); // Somebody else's
    runner.advance();
    CHECK(runChoiceCommand(log, runner)); // Its own, though it says nothing
    CHECK(log.choices().size() == 1);

    const std::vector<ChoiceNotice> notices = log.takeNotices();
    REQUIRE(notices.size() == 2);
    CHECK(noticeText(notices[0]) == "Ana will remember that.");
    CHECK(noticeText(notices[1]) == "Ben won't forget this.");
    CHECK(log.takeNotices().empty());

    Localization es;
    es.setLanguage("es");
    es.set("es", "choice.remembers", "{name} lo recordará.");
    es.set("es", "ben.grudge", "{name} no lo olvidará.");
    CHECK(noticeText(notices[0], &es) == "Ana lo recordará.");
    CHECK(noticeText({"Ben", "ben.grudge"}, &es) == "Ben no lo olvidará.");

    // Skipped: it counts, but nobody says so
    CHECK(log.handleCommand({"choice", {"ticket", "ana"}}, true));
    CHECK(log.handleCommand({"remember", {"Ana"}}, true));
    CHECK(log.chose("ticket", "ana"));
    CHECK(log.takeNotices().empty());

    // Another dialogue knows what was chosen before
    DialogueRunner later(program);
    shareChoices(log, later);
    CHECK(later.get("choice_ticket").string == "ana");
}

TEST_CASE("choices: in the saves, also in those from before (#549)") {
    const ChapterManifest ch1 = chapter();
    const ChapterManifest same = *parseChapterManifest(chapterManifestToJson(ch1));
    REQUIRE(same.choices.size() == 2);
    CHECK(same.choices[0].options[0].when == ch1.choices[0].options[0].when);
    CHECK(same.choices[1].options[0].text == "ana"); // Without a text, the id

    const fs::path dir = fs::temp_directory_path() / "mge_choices_test";
    fs::create_directories(dir);
    const fs::path slot = dir / "slot.sav";
    const StorySave saves;
    ChapterState state;
    state.chapterId = "ch1";
    state.choices.beginChapter("ch1");
    state.choices.record("tell_ana", "lie");
    state.choices.remember("Ana");
    state.flags["ana_knows"] = true;
    REQUIRE(saves.writeCheckpoint(slot, state));
    StoryLoadResult r = saves.load(slot, {ch1});
    REQUIRE(r);
    CHECK(r.choicesBackfilled == 0); // What it says is what was chosen, whatever the flags are
    CHECK(r.state->choices.chose("tell_ana", "lie"));
    CHECK(r.state->choices.takeNotices().empty());
    r.state->choices.record("ticket", "ben");
    CHECK(r.state->choices.choices()[1].chapter == "ch1"); // It goes on in its chapter

    QuickSave quick;
    quick.checkpoint = state;
    REQUIRE(saves.writeQuickSave(slot, quick));
    r = saves.load(slot, {ch1});
    REQUIRE(r);
    CHECK(r.state->choices.chose("tell_ana", "lie"));

    // One from before choices were recorded: only its flags, exactly as that build wrote it
    json::Value::Object old;
    old["format"] = "mge-story-save";
    old["kind"] = "checkpoint";
    old["checkpoint"] = json::Value::Object{{"chapterId", "ch2"},
                                            {"beat", ""},
                                            {"protagonistId", ""},
                                            {"flags", json::Value::Object{{"ana_knows", true}}}};
    REQUIRE(writeSaveFile(slot, old, StorySave::kVersion));
    r = saves.load(slot, {ch1});
    REQUIRE(r);
    CHECK(r.choicesBackfilled == 1);
    CHECK(r.state->choices.chose("tell_ana", "truth"));
    CHECK(r.state->choices.choices()[0].chapter == "ch1");
    CHECK_FALSE(r.state->choices.made("ticket")); // Nothing tells

    // What the chapter supposes isn't what the player chose
    old["checkpoint"] = json::Value::Object{{"chapterId", "ch1"}};
    REQUIRE(writeSaveFile(slot, old, StorySave::kVersion));
    r = saves.load(slot, {ch1});
    REQUIRE(r);
    CHECK(r.backfilled == 1);
    CHECK(r.choicesBackfilled == 0);
    fs::remove_all(dir);
}

TEST_CASE("choices: a manifest with mistakes says where (#549)") {
    std::vector<std::string> errors;
    CHECK_FALSE(parseChapterManifest(*json::parse(R"({"format": "mge-chapter", "chapterId": "a", "choices": [
        {"text": "?", "options": [{"id": "x"}, {"id": "x"}]},
        {"id": "b", "options": [{"id": "x", "if": 3}, {}]},
        {"id": "b", "options": []}]})")
                                          .value,
                                     &errors));
    const std::vector<std::string> expected = {
        "/choices/0/id: missing id",
        "/choices/0/options/1/id: another option has the id \"x\"",
        "/choices/1/options/0/if: expected an object of flags",
        "/choices/1/options/1/id: missing id",
        "/choices/2/id: another choice has the id \"b\"",
        "/choices/2/options: expected two or more",
    };
    CHECK(errors == expected);
    errors.clear();
    CHECK_FALSE(parseChapterManifest(
        *json::parse(R"({"format": "mge-chapter", "chapterId": "a", "choices": {}})").value, &errors));
    CHECK(errors.size() == 1);
}

TEST_CASE("choices: what the other players did (#549)") {
    ChoiceStats all = stats(R"({"format": "mge-choice-stats", "players": 10,
        "choices": {"tell_ana": {"truth": 6, "lie": 2}}})");
    CHECK(*all.share("tell_ana", "truth") == doctest::Approx(0.75f)); // Of those who answered
    CHECK(*all.share("tell_ana", "silence") == 0.0f);
    CHECK_FALSE(all.share("ticket", "ana"));

    ChoiceLog log;
    log.record("tell_ana", "lie");
    log.record("ticket", "ben");
    all.add(log);
    CHECK(all.players() == 11.0);
    CHECK(all.count("tell_ana", "lie") == 3.0);
    CHECK(*all.share("ticket", "ben") == 1.0f);
    all.add(all);
    CHECK(all.players() == 22.0);
    CHECK(all.answers("tell_ana") == 18.0);
    const std::optional<ChoiceStats> again = ChoiceStats::parse(all.toJson());
    REQUIRE(again);
    CHECK(again->toJson() == all.toJson());

    std::vector<std::string> errors;
    CHECK_FALSE(ChoiceStats::parse(*json::parse(R"({"format": "mge-choice-stats", "players": -1,
        "choices": {"a": {"x": "many"}, "b": 3}})")
                                        .value,
                                   &errors));
    CHECK(errors.size() == 3);
    CHECK_FALSE(ChoiceStats::parse(json::Value(3)));
    CHECK_FALSE(ChoiceStats::load("no/such.stats.json"));
}

TEST_CASE("choices: the end of the chapter (#549)") {
    const ChoiceStats others = stats(R"({"format": "mge-choice-stats",
        "choices": {"tell_ana": {"truth": 3, "lie": 1}}})");
    ChoiceLog log;
    log.record("tell_ana", "lie");
    std::vector<ChoiceSummary> summary = summarizeChapter(chapter(), log, &others);
    REQUIRE(summary.size() == 2);
    CHECK(summary[0].made);
    CHECK_FALSE(summary[0].options[0].chosen);
    CHECK(summary[0].options[1].chosen);
    CHECK(*summary[0].options[1].share == doctest::Approx(0.25f));
    CHECK_FALSE(summary[1].made);
    CHECK_FALSE(summary[1].options[0].share);

    const ChoiceUi screen;
    ui::Context context;
    const auto frame = [&](bool confirm) {
        ui::UiInput input;
        input.navDown = !confirm;
        input.confirm = confirm;
        context.begin({1280.0f, 720.0f}, input);
        const bool next = screen.drawSummary(context, "Chapter one", summary, "Go on");
        context.end();
        return next;
    };
    CHECK_FALSE(frame(false));
    for (const char* text : {"Chapter one", "What did you tell Ana?", "The truth", "75%", "A lie", "25%",
                             "You didn't choose.", "Go on"})
        CHECK_MESSAGE(shows(context.drawList(), text), text);
    CHECK_FALSE(shows(context.drawList(), "Ben")); // Nobody knows about the ticket
    bool next = false;
    for (int i = 0; i < 4 && !next; ++i) next = frame(i % 2 == 1); // A gamepad needs no pointer
    CHECK(next);

    // Many choices don't leave the screen
    const ChoiceSummary one = summary[0];
    summary.assign(12, one);
    frame(false);
    frame(false);
    CHECK(shows(context.drawList(), "Go on"));
    for (const ui::DrawCommand& c : context.drawList())
        if (c.text == "Go on") CHECK(c.rect.pos.y < 700.0f);
}

TEST_CASE("choices: notices come, stay and go (#549)") {
    ChoiceUi screen;
    ChoiceLog log;
    ui::Context context;
    const auto draw = [&] {
        context.begin({1280.0f, 720.0f}, {});
        screen.draw(context);
        context.end();
        return context.drawList();
    };
    screen.update(0.1f, log);
    CHECK_FALSE(screen.showing());
    CHECK(draw().empty());
    for (const char* who : {"Ana", "Ben", "Cleo", "Dan"}) log.remember(who);
    screen.update(1.0f, log);
    CHECK(shows(draw(), "Ana will remember that."));
    CHECK(shows(draw(), "Cleo"));
    CHECK_FALSE(shows(draw(), "Dan")); // It waits
    const float before = draw().front().rect.pos.x;
    for (int i = 0; i < 28; ++i) screen.update(0.1f, log);
    CHECK(draw().front().rect.pos.x < before); // It leaves by where it came
    for (int i = 0; i < 4; ++i) screen.update(0.1f, log);
    CHECK_FALSE(shows(draw(), "Ana"));
    CHECK(shows(draw(), "Dan"));
    for (int i = 0; i < 50; ++i) screen.update(0.1f, log);
    CHECK_FALSE(screen.showing());

    // In any corner, inside the screen
    for (int corner = 0; corner < 9; ++corner) {
        screen.corner = static_cast<ui::Anchor>(corner);
        log.remember("Ana");
        log.remember("Ben");
        screen.update(1.0f, log);
        for (const ui::DrawCommand& c : draw()) {
            CHECK(c.rect.pos.x >= 0.0f);
            CHECK(c.rect.pos.y >= 0.0f);
            CHECK(c.rect.max().x <= 1280.0f);
            CHECK(c.rect.max().y <= 720.0f);
        }
        screen.clear();
    }
}
