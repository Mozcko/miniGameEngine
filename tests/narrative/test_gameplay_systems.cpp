// Investigation gameplay systems (#412): clue journal, acoustic stealth and contextual action prompts. Time
// comes from a ManualClock so every run is identical.
#include <doctest/doctest.h>

#include <mge/core/Clock.h>
#include <mge/narrative/AcousticStealth.h>
#include <mge/narrative/ActionPrompt.h>
#include <mge/narrative/ClueJournal.h>

#include <algorithm>
#include <cmath>

using namespace mge;
using namespace mge::narrative;

namespace {
    // Steps a ManualClock by 1/60 s and returns the dt it measured
    struct Stepper {
        ManualClock clock{1.0 / 60.0};
        double last = clock.now();
        float step() {
            const double now = clock.now();
            const float dt = float(now - last);
            last = now;
            return dt;
        }
    };

    ClueJournal makeJournal() {
        ClueJournal journal;
        journal.defineClue({"ashtray", "Ashtray", "Two brands of cigarettes", ""});
        journal.defineClue({"ticket", "Train ticket", "Tuesday, 23:10", ""});
        journal.defineClue({"badge", "Police badge", "Rivas' old number", "rivas"});
        journal.defineDeduction({"visitor", "A second visitor", {"ticket", "ashtray"}, ""});
        journal.defineDeduction({"insider", "Someone from the precinct", {"badge", "ticket"}, "rivas"});
        return journal;
    }
} // namespace

TEST_CASE("ClueJournal: discovery, protagonist filters and order-independent deductions (#412)") {
    ClueJournal journal = makeJournal();
    journal.setProtagonist("david");
    CHECK(journal.discover("ashtray"));
    CHECK_FALSE(journal.discover("ashtray")); // Already known
    CHECK_FALSE(journal.discover("missing"));
    CHECK_FALSE(journal.discover("badge"));              // Rivas only
    CHECK_FALSE(journal.combine({"ashtray", "ticket"})); // Ticket not found yet
    CHECK(journal.discover("ticket"));
    CHECK(journal.availableDeductions() == std::vector<std::string>{"visitor"});
    CHECK(journal.combine({"ticket", "ashtray"}) == std::optional<std::string>("visitor"));
    CHECK(journal.combine({"ashtray", "ticket", "ticket"}) == std::optional<std::string>("visitor"));
    CHECK(journal.deductions() == std::vector<std::string>{"visitor"});
    CHECK_FALSE(journal.combine({"ashtray"})); // Subsets don't match
    CHECK(journal.availableDeductions().empty());

    journal.setProtagonist("rivas");
    CHECK(journal.discover("badge"));
    CHECK(journal.combine({"badge", "ticket"}) == std::optional<std::string>("insider"));
    CHECK(journal.discovered() == std::vector<std::string>{"ashtray", "ticket", "badge"});
}

TEST_CASE("ClueJournal: progress round-trips through JSON (#412)") {
    ClueJournal journal = makeJournal();
    journal.setProtagonist("rivas");
    journal.discover("badge");
    journal.discover("ticket");
    journal.combine({"ticket", "badge"});
    const std::string text = json::write(journal.toJson());

    ClueJournal restored = makeJournal();
    const json::ParseResult parsed = json::parse(text);
    REQUIRE(parsed);
    CHECK(restored.fromJson(*parsed.value));
    CHECK(restored.protagonist() == "rivas");
    CHECK(restored.discovered() == journal.discovered());
    CHECK(restored.deductions() == journal.deductions());
    CHECK(json::write(restored.toJson()) == text);
    CHECK_FALSE(restored.fromJson(json::Value("nope")));

    // Unknown ids from an older build are dropped
    json::Value old = journal.toJson();
    old.object()["clues"].array().push_back("removed_clue");
    ClueJournal fresh = makeJournal();
    CHECK(fresh.fromJson(old));
    CHECK(fresh.discovered().size() == 2);
}

TEST_CASE("AcousticStealth: a TV masks footsteps that would otherwise alert the guard (#412)") {
    AcousticStealth stealth;
    AcousticSensor guard;
    guard.name = "guard";
    guard.position = {0, 0, 0};
    guard.suspicionGain = 0.1f;
    const int g = stealth.addSensor(guard);
    const int tv = stealth.addMasker({{1, 0, 0}, 70.0f, false});

    // 50 dB footsteps 4 m away: 50 − 12 = 38 dB at the guard, room tone 25 dB + 3 dB margin → heard
    stealth.emit({4, 0, 0}, 50.0f);
    const auto& events = stealth.update(1.0f / 60.0f);
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == StealthEventType::Heard);
    CHECK(events[0].sensor == g);
    CHECK(events[0].excess ==
          doctest::Approx(50.0f - 20.0f * std::log10(4.0f) - (25.0f + 3.0f)).epsilon(0.01));

    // Turn the TV on (70 dB 1 m away): the same steps are masked
    stealth.masker(tv).enabled = true;
    stealth.resetSuspicion();
    CHECK(stealth.thresholdFor(g, {4, 0, 0}) > 50.0f);
    Stepper time;
    for (int i = 0; i < 300; ++i) {
        stealth.emit({4, 0, 0}, 50.0f);
        CHECK(stealth.update(time.step()).empty());
    }
    CHECK(stealth.suspicion(g) == 0.0f);

    // TV off: holding the steps builds suspicion until an alert, then it calms down in silence
    stealth.masker(tv).enabled = false;
    bool alerted = false, calmed = false;
    for (int i = 0; i < 600 && !alerted; ++i) {
        stealth.emit({4, 0, 0}, 50.0f);
        for (const StealthEvent& e : stealth.update(time.step()))
            alerted |= e.type == StealthEventType::Alert;
    }
    CHECK(alerted);
    CHECK(stealth.alerted(g));
    for (int i = 0; i < 600 && !calmed; ++i)
        for (const StealthEvent& e : stealth.update(time.step()))
            calmed |= e.type == StealthEventType::Calmed;
    CHECK(calmed);
    CHECK_FALSE(stealth.alerted(g));

    // A wall between the noise and the guard (occlusion) hides it too
    stealth.setOcclusion([](const glm::vec3&, const glm::vec3&) { return 20.0f; });
    stealth.emit({4, 0, 0}, 50.0f);
    CHECK(stealth.update(1.0f / 60.0f).empty());
}

TEST_CASE("ActionPrompt: press, hold and mash prompts with deterministic outcomes (#412)") {
    ActionPrompt prompt;
    CHECK(prompt.idle());

    // Press inside the window
    ActionPromptDesc press;
    press.windowSeconds = 1.0f;
    prompt.start(press);
    CHECK(prompt.active());
    Stepper time;
    CHECK(prompt.update(time.step(), {}) == PromptOutcome::None);
    CHECK(prompt.update(time.step(), {true, true}) == PromptOutcome::Success);
    CHECK(prompt.succeeded());

    // Missing the window fails
    prompt.start(press);
    PromptOutcome outcome = PromptOutcome::None;
    int steps = 0;
    while (outcome == PromptOutcome::None && steps < 200) {
        outcome = prompt.update(time.step(), {});
        ++steps;
    }
    CHECK(outcome == PromptOutcome::Failed);
    CHECK(steps == 60); // 1 s at 60 Hz

    // Hold: releasing early resets the meter; holding 0.5 s succeeds
    ActionPromptDesc hold;
    hold.kind = PromptKind::Hold;
    hold.holdSeconds = 0.5f;
    hold.windowSeconds = 3.0f;
    prompt.start(hold);
    for (int i = 0; i < 15; ++i) prompt.update(time.step(), {false, true});
    CHECK(prompt.progress() == doctest::Approx(0.5f).epsilon(0.05));
    prompt.update(time.step(), {});
    CHECK(prompt.progress() == 0.0f);
    outcome = PromptOutcome::None;
    for (int i = 0; i < 40 && outcome == PromptOutcome::None; ++i)
        outcome = prompt.update(time.step(), {false, true});
    CHECK(outcome == PromptOutcome::Success);

    // Mash with decay and one retry: too slow fails once, then a fast attempt succeeds
    ActionPromptDesc mash;
    mash.kind = PromptKind::Mash;
    mash.mashCount = 6;
    mash.mashDecay = 2.0f;
    mash.windowSeconds = 1.0f;
    mash.retries = 1;
    mash.retryDelay = 0.25f;
    prompt.start(mash);
    CHECK(prompt.attempt() == 1);
    outcome = PromptOutcome::None;
    for (int i = 0; i < 120 && outcome == PromptOutcome::None; ++i)
        outcome = prompt.update(time.step(), {i % 30 == 0, false}); // 2 presses per second < decay
    CHECK(outcome == PromptOutcome::Retry);
    CHECK(prompt.retrying());
    CHECK(prompt.attemptsLeft() == 0);
    outcome = PromptOutcome::None;
    for (int i = 0; i < 60 && outcome != PromptOutcome::Started; ++i)
        outcome = prompt.update(time.step(), {});
    CHECK(outcome == PromptOutcome::Started);
    CHECK(prompt.attempt() == 2);
    outcome = PromptOutcome::None;
    for (int i = 0; i < 60 && outcome == PromptOutcome::None; ++i)
        outcome = prompt.update(time.step(), {i % 4 == 0, false}); // 15 presses per second
    CHECK(outcome == PromptOutcome::Success);
    CHECK(std::string(prompt.stateName()) == "Success");

    prompt.start(mash);
    prompt.cancel();
    CHECK(prompt.idle());
}
