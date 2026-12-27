// Dialogue runtime (#221): Yarn-subset parsing, branching, variables, commands, localization, save/restore
#include <doctest/doctest.h>
#include <mge/core/Localization.h>
#include <mge/core/dialogue/Dialogue.h>

#include <string>
#include <vector>

using namespace mge;

namespace {
    const char* kScript = R"(
title: Gate
tags: demo
---
<<declare $gold = 5>>
// The guard stops you
Guard: Halt! Who goes there? #line:gate_1
-> A traveller. #line:gate_opt1
    <<set $friendly to true>>
    Guard: Welcome, {$name}. #line:gate_2
-> Someone with gold. <<if $gold >= 10>> #line:gate_opt2
    <<give_item gold -10>>
    <<jump Inside>>
-> Nobody.
    Guard: Then leave.
    <<stop>>
<<if $friendly>>
    Guard: Mind the dogs.
<<elseif $gold > 3>>
    Guard: Nice purse.
<<else>>
    Guard: Move along.
<<endif>>
<<jump Inside>>
===
title: Inside
---
You have {$gold} gold.
<<if visited("Inside") and visited_count("Gate") == 1>>
First time inside.
<<endif>>
<<play_sound "door creak">>
===
)";

    DialogueProgram program() {
        DialogueProgram p;
        std::string error;
        REQUIRE_MESSAGE(p.parse(kScript, &error), error);
        return p;
    }
} // namespace

TEST_CASE("Dialogue: lines, speakers, tags, options and the first branch") {
    const DialogueProgram p = program();
    CHECK(p.nodeNames() == std::vector<std::string>{"Gate", "Inside"});
    DialogueRunner r(p);
    r.set("name", "Ash");
    REQUIRE(r.start("Gate"));
    CHECK(r.running());
    REQUIRE(r.advance() == DialogueRunner::Step::Line);
    CHECK(r.line().speaker == "Guard");
    CHECK(r.line().text == "Halt! Who goes there?");
    CHECK(r.line().id == "gate_1");
    CHECK(r.nodeSpeakers() == std::vector<std::string>{"Guard"});
    REQUIRE(r.advance() == DialogueRunner::Step::Options);
    REQUIRE(r.options().size() == 3);
    CHECK(r.options()[0].text == "A traveller.");
    CHECK(r.options()[1].text == "Someone with gold.");
    CHECK_FALSE(r.options()[1].available); // $gold is 5
    CHECK(r.options()[2].available);
    CHECK(r.advance() == DialogueRunner::Step::Options); // Waits for a choice
    r.choose(1);                                         // Unavailable: ignored
    CHECK(r.step() == DialogueRunner::Step::Options);
    r.choose(0);
    REQUIRE(r.advance() == DialogueRunner::Step::Line);
    CHECK(r.line().text == "Welcome, Ash.");
    REQUIRE(r.advance() == DialogueRunner::Step::Line);
    CHECK(r.line().text == "Mind the dogs.");
    CHECK(r.get("friendly").truthy());
    REQUIRE(r.advance() == DialogueRunner::Step::Line); // Jumped to Inside
    CHECK(r.currentNode() == "Inside");
    CHECK(r.nodeSpeakers().empty());
    CHECK(r.line().speaker.empty());
    CHECK(r.line().text == "You have 5 gold.");
    REQUIRE(r.advance() == DialogueRunner::Step::Line);
    CHECK(r.line().text == "First time inside.");
    REQUIRE(r.advance() == DialogueRunner::Step::Command);
    CHECK(r.command().name == "play_sound");
    CHECK(r.command().args == std::vector<std::string>{"door creak"});
    CHECK(r.advance() == DialogueRunner::Step::End);
    CHECK_FALSE(r.running());
}

TEST_CASE("Dialogue: game variables enable options, commands, elseif / else, stop") {
    const DialogueProgram p = program();
    DialogueRunner rich(p);
    rich.set("gold", 12);
    rich.start("Gate");
    rich.advance();
    rich.advance();
    REQUIRE(rich.options()[1].available);
    rich.choose(1);
    REQUIRE(rich.advance() == DialogueRunner::Step::Command);
    CHECK(rich.command().name == "give_item");
    CHECK(rich.command().args == std::vector<std::string>{"gold", "-10"});
    rich.set("gold", 2); // The game applies the command
    REQUIRE(rich.advance() == DialogueRunner::Step::Line);
    CHECK(rich.line().text == "You have 2 gold.");

    DialogueRunner leave(p);
    leave.start("Gate");
    leave.advance();
    leave.advance();
    leave.choose(2);
    REQUIRE(leave.advance() == DialogueRunner::Step::Line);
    CHECK(leave.line().text == "Then leave.");
    CHECK(leave.advance() == DialogueRunner::Step::End); // <<stop>>

    // elseif: not friendly and gold 5 > 3 → "Nice purse"; a second visit changes visited_count
    const char* small =
        "title: A\n---\n<<if $x == 1>>\none\n<<elseif $x == 2>>\ntwo\n<<else>>\nother\n<<endif>>\n===\n";
    DialogueProgram q;
    REQUIRE(q.parse(small));
    for (int x = 1; x <= 3; ++x) {
        DialogueRunner r(q);
        r.set("x", x);
        r.start("A");
        REQUIRE(r.advance() == DialogueRunner::Step::Line);
        CHECK(r.line().text == (x == 1 ? "one" : x == 2 ? "two" : "other"));
        CHECK(r.advance() == DialogueRunner::Step::End);
    }
}

TEST_CASE("Dialogue: expressions") {
    DialogueProgram p;
    REQUIRE(p.parse(R"(title: E
---
<<set $a = 2 + 3 * 4>>
<<set $b to ($a - 4) / 2 % 4>>
<<set $c to "x" + $a>>
<<set $d to not ($a > 10 and $b is 1) or $missing>>
{$a} {$b} {$c} {$d} {-$a + 1} {$a >= 14 && $a lte 14}
===
)"));
    DialogueRunner r(p);
    r.start("E");
    REQUIRE(r.advance() == DialogueRunner::Step::Line);
    CHECK(r.line().text == "14 1 x14 false -13 true");
}

TEST_CASE("Dialogue: localization by #line:id with fallback to the script text") {
    const DialogueProgram p = program();
    const auto table = p.stringTable();
    REQUIRE(table.size() == 4);
    CHECK(table[0] == std::make_pair(std::string("gate_1"), std::string("Halt! Who goes there?")));
    Localization loc;
    REQUIRE(loc.loadCsv("key,en,es\ngate_1,Halt!,¡Alto! ¿Quién va?\ngate_opt1,A traveller.,Un viajero.\n"
                        "gate_2,\"Welcome, {$name}.\",\"Bienvenido, {$name}.\"\n"));
    loc.setLanguage("es");
    DialogueRunner r(p);
    r.setLocalization(&loc);
    r.set("name", "Ash");
    r.start("Gate");
    r.advance();
    CHECK(r.line().text == "¡Alto! ¿Quién va?");
    r.advance();
    CHECK(r.options()[0].text == "Un viajero.");
    CHECK(r.options()[2].text == "Nobody."); // No id: the script's text
    r.choose(0);
    r.advance();
    CHECK(r.line().text == "Bienvenido, Ash."); // Interpolated after translation
    loc.setLanguage("fr");                      // Missing language → fallback (en) via Localization
    r.advance();
    CHECK(r.line().text == "Mind the dogs."); // No id
}

TEST_CASE("Dialogue: save and restore mid-conversation") {
    const DialogueProgram p = program();
    DialogueRunner a(p);
    a.set("name", "Ash");
    a.start("Gate");
    a.advance();
    a.advance(); // On the options
    const json::Value atOptions = a.save();
    a.choose(0);
    a.advance(); // "Welcome, Ash."
    const json::Value atLine = a.save();

    DialogueRunner b(p);
    REQUIRE(b.load(atOptions));
    CHECK(b.step() == DialogueRunner::Step::Options);
    CHECK(b.options().size() == 3);
    b.choose(2);
    REQUIRE(b.advance() == DialogueRunner::Step::Line);
    CHECK(b.line().text == "Then leave.");

    DialogueRunner c(p);
    REQUIRE(c.load(json::parse(json::write(atLine)).value.value())); // Through JSON text
    CHECK(c.step() == DialogueRunner::Step::Line);
    CHECK(c.line().text == "Welcome, Ash."); // Re-presented
    CHECK(c.get("friendly").truthy());
    CHECK(c.get("name").string == "Ash");
    CHECK(c.visitCount("Gate") == 1);
    REQUIRE(c.advance() == DialogueRunner::Step::Line);
    CHECK(c.line().text == "Mind the dogs.");

    json::Value broken = atLine;
    broken.object()["node"] = "Nowhere";
    DialogueRunner d(p);
    CHECK_FALSE(d.load(broken));
    CHECK_FALSE(d.load(json::Value(3.0)));
}

TEST_CASE("Dialogue: syntax errors report the line") {
    DialogueProgram p;
    std::string error;
    CHECK_FALSE(p.parse("title: A\n---\n<<jump Nowhere>>\n===\n", &error));
    CHECK(error == "line 3: <<jump Nowhere>> to a node that doesn't exist");
    CHECK_FALSE(p.parse("title: A\n---\n<<if $x>>\nhello\n===\n", &error));
    CHECK(error.find("endif") != std::string::npos);
    CHECK_FALSE(p.parse("title: A\n---\n<<set $x to 1 +>>\n===\n", &error));
    CHECK(error.rfind("line 3:", 0) == 0);
    CHECK_FALSE(p.parse("title: A\n---\nno end\n", &error));
    CHECK(error.find("===") != std::string::npos);
    CHECK_FALSE(p.parse("---\nx\n===\n", &error));
    CHECK(p.nodeNames().empty()); // Failed parses add nothing
    DialogueRunner r(p);
    CHECK_FALSE(r.start("A"));
    CHECK(r.advance() == DialogueRunner::Step::End);
}
