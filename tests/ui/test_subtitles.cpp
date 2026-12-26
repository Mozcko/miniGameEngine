// Subtitles, text size and high contrast (#535)
#include <mge/core/ColorVision.h>
#include <mge/ui/Subtitles.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

using namespace mge;
using namespace mge::ui;

namespace {
    std::vector<std::string> shown(const Subtitles& subtitles) {
        std::vector<std::string> texts;
        for (const SubtitleCue* cue : subtitles.visible()) texts.push_back(cue->text);
        return texts;
    }
    using Texts = std::vector<std::string>;
} // namespace

TEST_CASE("Subtitles: a line stays as long as its voice, or as it takes to read") {
    Subtitles subtitles;
    subtitles.say("Ash", "Come in.", {2.5f});
    CHECK(shown(subtitles) == Texts{"Come in."}); // At once
    CHECK(subtitles.visible()[0]->speaker == "Ash");
    subtitles.update(2.4f);
    CHECK(shown(subtitles).size() == 1);
    subtitles.update(0.2f);
    CHECK(shown(subtitles).empty());

    subtitles.say("Ash", "No.");
    subtitles.update(1.1f); // Short ones have a minimum
    CHECK(shown(subtitles).size() == 1);
    subtitles.update(0.2f);
    CHECK(shown(subtitles).empty());

    subtitles.say("Ash", std::string(34, 'a')); // 17 characters per second
    subtitles.update(1.9f);
    CHECK(shown(subtitles).size() == 1);
    subtitles.update(0.2f);
    CHECK(shown(subtitles).empty());
}

TEST_CASE("Subtitles: another line of the same speaker ends the one before, others speak together") {
    Subtitles subtitles;
    subtitles.say("Ash", "One", {5.0f});
    subtitles.say("Bo", "Two", {5.0f});
    subtitles.caption("Thunder", {5.0f});
    CHECK(shown(subtitles) == Texts{"One", "Two", "Thunder"});
    subtitles.update(1.0f);
    subtitles.say("Ash", "Three", {5.0f});
    CHECK(shown(subtitles) == Texts{"Two", "Thunder", "Three"});
    // For later: the line that is said goes on until then
    subtitles.say("Bo", "Four", {1.0f, 2.0f});
    CHECK(shown(subtitles) == Texts{"Two", "Thunder", "Three"});
    subtitles.update(2.1f);
    CHECK(shown(subtitles) == Texts{"Thunder", "Three", "Four"});
    subtitles.settings.captions = false;
    CHECK(shown(subtitles) == Texts{"Three", "Four"});
    subtitles.clear();
    CHECK(shown(subtitles).empty());
}

TEST_CASE("Subtitles: the last one stays while the voice speaks") {
    Subtitles subtitles;
    bool speaking = true;
    SubtitleTiming timing;
    timing.whileTrue = [&] { return speaking; };
    subtitles.say("Ash", "Well...", timing);
    for (int i = 0; i < 10; ++i) subtitles.update(1.0f);
    CHECK(shown(subtitles).size() == 1);
    speaking = false;
    subtitles.update(0.01f);
    CHECK(shown(subtitles).empty());
}

TEST_CASE("Subtitles: long lines come in parts, each with its share of the time") {
    const std::string text = "I waited for you at the station until the last train had left. Nobody came. "
                             "So I walked home in the rain and thought about what you had said that night.";
    const std::vector<std::string> parts = splitSubtitle(text, 42, 2);
    REQUIRE(parts.size() == 2);
    CHECK(parts[0] == "I waited for you at the station until the last train had left. Nobody came.");
    CHECK(parts[1] == "So I walked home in the rain and thought about what you had said that night.");

    Subtitles subtitles;
    subtitles.settings.speakerNames = false;
    subtitles.say("", text, {10.0f});
    CHECK(shown(subtitles) == Texts{parts[0]});
    subtitles.update(4.7f); // 75 of 151 characters
    CHECK(shown(subtitles) == Texts{parts[0]});
    subtitles.update(0.3f);
    CHECK(shown(subtitles) == Texts{parts[1]});
    subtitles.update(4.9f);
    CHECK(shown(subtitles) == Texts{parts[1]});
    subtitles.update(0.2f);
    CHECK(shown(subtitles).empty());
}

TEST_CASE("splitSubtitle: words, tags and letters of more than one byte") {
    CHECK(splitSubtitle("one two three", 7, 1) == Texts{"one two", "three"});
    CHECK(splitSubtitle("one two three", 7, 2) == Texts{"one two three"});
    CHECK(splitSubtitle("extraordinary", 5, 1) == Texts{"extraordinary"}); // Not inside of a word
    CHECK(splitSubtitle("a\nb\nc", 10, 2) == Texts{"a\nb", "c"});
    CHECK(splitSubtitle("", 10, 2).empty());
    CHECK(splitSubtitle("ñandú ñandú", 5, 1) == Texts{"ñandú", "ñandú"});
    // Open tags go on in the next part, the pauses of the typewriter go away
    CHECK(splitSubtitle("{b}one two{p=0.5} three{/b} four", 7, 1) ==
          Texts{"{b}one two{/b}", "{b}three{/b}", "four"});
    CHECK(splitSubtitle("{#ff0000}red red red{/}", 7, 1) ==
          Texts{"{#ff0000ff}red red{/}", "{#ff0000ff}red{/}"});
    CHECK(splitSubtitle("a {{ b", 20, 1) == Texts{"a {{ b"});
}

TEST_CASE("SubtitleTrack: .srt and .vtt") {
    std::string error;
    const auto srt = SubtitleTrack::parse(
        "\xEF\xBB\xBF"
        "1\r\n00:00:01,500 --> 00:00:03,000\r\nASH: Come in.\r\n\r\n"
        "2\r\n00:01:00,000 --> 00:01:02,000\r\n<i>Two</i> <b>lines</b>\r\n12:30, no {more}\r\n\r\n"
        "3\r\n01:00:00,000 --> 01:00:01,000\r\n[Door creaks]\r\n",
        &error);
    REQUIRE_MESSAGE(srt, error);
    REQUIRE(srt->cues.size() == 3);
    CHECK(srt->cues[0].speaker == "ASH");
    CHECK(srt->cues[0].text == "Come in.");
    CHECK(srt->cues[0].start == doctest::Approx(1.5f));
    CHECK(srt->cues[0].end == doctest::Approx(3.0f));
    CHECK(srt->cues[1].speaker.empty());
    CHECK(srt->cues[1].text == "Two {b}lines{/b}\n12:30, no {{more}");
    CHECK(srt->cues[2].caption);
    CHECK(srt->cues[2].text == "Door creaks");
    CHECK(srt->cues[2].start == doctest::Approx(3600.0f));

    const auto vtt = SubtitleTrack::parse(
        "WEBVTT\n\nNOTE Something\n\nintro\n00:02.000 --> 00:04.000 line:0\n<v Bo Diaz>Tom &amp; me\n\n"
        "00:01.000 --> 00:03.000\n<v.loud Ash>Hey",
        &error);
    REQUIRE_MESSAGE(vtt, error);
    REQUIRE(vtt->cues.size() == 2);
    CHECK(vtt->cues[0].speaker == "Ash"); // By time
    CHECK(vtt->cues[1].speaker == "Bo Diaz");
    CHECK(vtt->cues[1].text == "Tom & me");

    CHECK_FALSE(SubtitleTrack::parse("", &error));
    CHECK_FALSE(SubtitleTrack::parse("1\n00:00:xx,000 --> 00:00:02,000\nHi\n", &error));
    CHECK(error.find("line 2") == 0);
    CHECK_FALSE(SubtitleTrack::parse("00:03.000 --> 00:02.000\nHi\n", &error));
    CHECK_FALSE(SubtitleTrack::load("subtitles/not there.srt"));
}

TEST_CASE("Subtitles: a track follows the time of the video, also backwards") {
    const auto track =
        SubtitleTrack::parse("00:01.000 --> 00:03.000\n<v Ash>One\n\n00:02.000 --> 00:04.000\n<v Bo>Two\n");
    REQUIRE(track);
    Subtitles subtitles;
    subtitles.follow(&*track, 0.5f);
    CHECK(shown(subtitles).empty());
    subtitles.follow(&*track, 2.5f);
    CHECK(shown(subtitles) == Texts{"One", "Two"});
    subtitles.follow(&*track, 3.5f);
    CHECK(shown(subtitles) == Texts{"Two"});
    subtitles.follow(&*track, 1.0f);
    CHECK(shown(subtitles) == Texts{"One"});
    subtitles.follow(nullptr, 1.0f);
    CHECK(shown(subtitles).empty());
}

TEST_CASE("Subtitles: drawn at the bottom, inside of the safe area, without taking clicks") {
    Subtitles subtitles;
    subtitles.say("Ash", "I waited for you at the station until the last train had left.", {5.0f});
    subtitles.say("Bo", "Sorry.", {5.0f});
    Context ui;
    UiInput input;
    input.mouse = {400.0f, 520.0f};
    const Insets safe{20.0f, 20.0f, 20.0f, 20.0f};
    const auto draw = [&] {
        ui.begin({800.0f, 600.0f}, input, safe);
        subtitles.draw(ui);
        ui.end();
        Rect box{{1e9f, 1e9f}, {0.0f, 0.0f}};
        glm::vec2 end{0.0f};
        for (const DrawCommand& command : ui.drawList())
            if (command.kind == DrawCommand::Kind::Rect) {
                box.pos = glm::min(box.pos, command.rect.pos);
                end = glm::max(end, command.rect.max());
            }
        box.size = end - box.pos;
        return box;
    };
    const Rect box = draw();
    CHECK_FALSE(ui.wantsMouse());
    CHECK(box.pos.x >= 20.0f);
    CHECK(box.max().x <= 780.0f);
    CHECK(box.max().y <= 580.0f);
    CHECK(box.center().x == doctest::Approx(400.0f).epsilon(0.01));
    // The names have colours, and different ones
    CHECK(subtitles.speakerColor("Ash") != subtitles.speakerColor("Bo"));
    std::vector<std::string> names;
    for (const DrawCommand& command : ui.drawList())
        if (command.kind == DrawCommand::Kind::Text && command.color == subtitles.speakerColor("Ash"))
            names.push_back(command.text);
    REQUIRE_FALSE(names.empty());
    CHECK(names[0].find("Ash:") == 0);

    subtitles.settings.textScale = 1.5f;
    const Rect larger = draw();
    CHECK(larger.size.y > box.size.y);
    CHECK(larger.pos.x >= 20.0f);
    CHECK(larger.max().x <= 780.0f);

    subtitles.settings.enabled = false;
    draw();
    CHECK(ui.drawList().empty());
}

TEST_CASE("Subtitles: the colours of the speakers can be read, and told apart by the colour-blind") {
    Subtitles subtitles;
    std::vector<glm::vec4> colors;
    for (const char* name : {"A", "B", "C", "D"}) {
        subtitles.say(name, "Hi");
        colors.push_back(subtitles.speakerColor(name));
        CHECK(contrastRatio(glm::vec3(colors.back()), glm::vec3(0.0f)) > 7.0f);
    }
    for (const ColorDeficiency deficiency :
         {ColorDeficiency::None, ColorDeficiency::Protan, ColorDeficiency::Deutan, ColorDeficiency::Tritan})
        for (std::size_t i = 0; i < 2; ++i) { // Two that talk to each other
            const ColorVision vision{deficiency, true};
            const glm::vec3 a = applyColorVision(vision, glm::vec3(colors[0]));
            const glm::vec3 b = applyColorVision(vision, glm::vec3(colors[i + 1]));
            CAPTURE(int(deficiency));
            CAPTURE(i);
            CHECK(glm::length(a - b) > 0.15f);
        }
    subtitles.setSpeakerColor("A", {1.0f, 0.0f, 0.0f, 1.0f});
    CHECK(subtitles.speakerColor("A") == glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
}

TEST_CASE("Style: high contrast reaches 7 for text and 3 for what is a shape") {
    const Style style = Style::highContrast();
    const auto ratio = [](const glm::vec4& a, const glm::vec4& b) {
        return contrastRatio(glm::vec3(a), glm::vec3(b));
    };
    for (const glm::vec4& back : {style.panel, style.frame, style.frameHovered, style.frameActive}) {
        CHECK(back.a == 1.0f);
        CHECK(ratio(style.text, back) >= 7.0f);
        CHECK(ratio(style.textMuted, back) >= 7.0f);
        CHECK(ratio(style.focus, back) >= 3.0f);
    }
    CHECK(ratio(style.text, style.accent) >= 4.5f);
    CHECK(ratio(style.accent, style.frame) >= 3.0f);
    CHECK(ratio(style.frameBorder, style.panel) >= 3.0f);

    // Its boxes have outlines; those of the usual style don't
    Context ui;
    const auto outlines = [&] {
        bool on = true;
        ui.begin({400.0f, 300.0f}, {});
        ui.beginPanel("p", Rect{{10.0f, 10.0f}, {300.0f, 200.0f}});
        ui.toggle("On", on);
        ui.endPanel();
        ui.end();
        return std::count_if(ui.drawList().begin(), ui.drawList().end(), [](const DrawCommand& command) {
            return command.kind == DrawCommand::Kind::RectOutline;
        });
    };
    const auto usual = outlines();
    ui.style() = Style::highContrast(ui.style());
    CHECK(outlines() == usual + 1);
}

TEST_CASE("Context: the size of the text alone") {
    Context ui;
    const auto label = [&] {
        ui.begin({800.0f, 600.0f}, {});
        ui.beginPanel("p", Rect{{10.0f, 10.0f}, {300.0f, 0.0f}});
        TextOptions wrap;
        wrap.wrap = true;
        ui.label("Some words that need more than one line", wrap);
        const Rect rect = ui.lastRect();
        ui.endPanel();
        ui.end();
        return rect;
    };
    const Rect before = label();
    ui.setTextScale(1.5f);
    const Rect after = label();
    CHECK(ui.textScale() == doctest::Approx(1.5f * ui.style().fontScale));
    CHECK(after.size.x == before.size.x); // The panel stays
    CHECK(after.size.y > 1.4f * before.size.y);
    ui.setTextScale(0.0f); // Not a size
    CHECK(ui.textSizeScale() == 1.0f);
}
