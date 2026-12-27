// Immediate-mode UI (#207): text wrap, layout rects, anchors, hit testing, focus navigation, widgets, draw
// list
#include <doctest/doctest.h>
#include <mge/core/dialogue/Dialogue.h>
#include <mge/ui/DialogueBox.h>
#include <mge/ui/TextLayout.h>
#include <mge/ui/Ui.h>

#include <algorithm>
#include <functional>

using namespace mge;
using namespace mge::ui;

namespace {
    const glm::vec2 kScreen{800.0f, 600.0f};

    // Runs one frame of `build` with the given input
    void frame(Context& ui, const UiInput& input, const std::function<void()>& build,
               const Insets& safe = {}) {
        ui.begin(kScreen, input, safe);
        build();
        ui.end();
    }
    UiInput mouseAt(glm::vec2 p, bool down = false, bool pressed = false, bool released = false) {
        UiInput in;
        in.mouse = p;
        in.mouseDown = down;
        in.mousePressed = pressed;
        in.mouseReleased = released;
        return in;
    }
} // namespace

TEST_CASE("UI text: wrapping at spaces, long words, explicit breaks, measurement") {
    const Font font = Font::builtin(); // 8 px advance at scale 1
    CHECK(lineWidth(font, "abc") == 24.0f);
    CHECK(wrapText(font, "the quick brown fox", 80.0f) == std::vector<std::string>{"the quick", "brown fox"});
    CHECK(wrapText(font, "the quick brown fox", 0.0f) == std::vector<std::string>{"the quick brown fox"});
    CHECK(wrapText(font, "line one\nline two", 0.0f) == std::vector<std::string>{"line one", "line two"});
    CHECK(wrapText(font, "abcdefghij xy", 32.0f) == std::vector<std::string>{"abcd", "efgh", "ij", "xy"});
    CHECK(wrapText(font, "", 50.0f) == std::vector<std::string>{""});
    const glm::vec2 size = measureText(font, "the quick brown fox", 80.0f, 2.0f);
    CHECK(size == glm::vec2(80.0f, 4 * 20.0f)); // Scale 2: 5 glyphs per line → "the", "quick", "brown", "fox"
    for (const std::string& line : wrapText(font, "a fairly long sentence that has to wrap", 100.0f))
        CHECK(lineWidth(font, line) <= 100.0f);
}

TEST_CASE("UI layout: panels stack widgets with padding and spacing and grow to fit") {
    Context ui;
    Style& s = ui.style();
    Rect a, b, c, panel;
    frame(ui, {}, [&] {
        ui.beginPanel("menu", Rect{{10.0f, 20.0f}, {200.0f, 0.0f}});
        ui.button("One");
        a = ui.lastRect();
        ui.button("Two");
        b = ui.lastRect();
        ui.label("Text");
        c = ui.lastRect();
        ui.endPanel();
        panel = ui.lastRect();
    });
    const float lineH = ui.lineHeight();
    CHECK(lineH == 20.0f); // Built-in font: 10 px line × 2
    CHECK(a.pos == glm::vec2(10.0f + s.padding, 20.0f + s.padding));
    CHECK(a.size == glm::vec2(200.0f - 2.0f * s.padding, lineH + 2.0f * s.framePadding));
    CHECK(b.pos.y == a.max().y + s.spacing);
    CHECK(c.pos.y == b.max().y + s.spacing);
    CHECK(c.size.y == lineH);
    CHECK(panel.size == glm::vec2(200.0f, c.max().y - 20.0f + s.padding));
    // The panel's background is drawn before its widgets
    REQUIRE_FALSE(ui.drawList().empty());
    CHECK(ui.drawList()[0].kind == DrawCommand::Kind::Rect);
    CHECK(ui.drawList()[0].rect == panel);
}

TEST_CASE("UI layout: rows, fixed, percent and fill sizes, spacers, scale") {
    Context ui;
    ui.style().padding = 0.0f;
    ui.style().spacing = 10.0f;
    Rect r1, r2, r3, after, row;
    frame(ui, {}, [&] {
        ui.beginPanel("p", Rect{{0, 0}, {400, 300}});
        ui.beginRow();
        ui.nextSize(Size::fixed(100), Size::autoSize());
        ui.button("A");
        r1 = ui.lastRect();
        ui.nextSize(Size::percent(0.25f), Size::autoSize());
        ui.button("B");
        r2 = ui.lastRect();
        ui.nextSize(Size::fill(), Size::autoSize());
        ui.button("C");
        r3 = ui.lastRect();
        ui.endLayout();
        row = ui.lastRect();
        ui.spacer(30);
        ui.label("after");
        after = ui.lastRect();
        ui.endPanel();
    });
    CHECK(r1.pos == glm::vec2(0, 0));
    CHECK(r1.size.x == 100.0f);
    CHECK(r2.pos.x == 110.0f);
    CHECK(r2.size.x == 100.0f); // 25 % of 400
    CHECK(r3.pos.x == 220.0f);
    CHECK(r3.size.x == 180.0f); // The rest
    CHECK(row.size == glm::vec2(400.0f, r1.size.y));
    CHECK(after.pos.y == row.max().y + 10.0f + 30.0f + 10.0f);

    // UI scale multiplies style sizes and fixed sizes
    Context big;
    big.setScale(2.0f);
    Rect fixed;
    frame(big, {}, [&] {
        big.nextSize(Size::fixed(50), Size::fixed(10));
        big.button("X");
        fixed = big.lastRect();
    });
    CHECK(fixed.size == glm::vec2(100.0f, 20.0f));
    CHECK(big.lineHeight() == 40.0f);
}

TEST_CASE("UI layout: anchors inside the safe area, content-sized anchored panels") {
    Context ui;
    const Insets safe{20.0f, 10.0f, 30.0f, 40.0f};
    Rect centered, corner, panel;
    for (int i = 0; i < 2; ++i) {
        frame(
            ui, {},
            [&] {
                centered = ui.anchored(Anchor::Center, {100, 50});
                corner = ui.anchored(Anchor::BottomRight, {100, 50}, {-5, -5});
                ui.beginPanel("auto", Anchor::Center, {200, 0});
                ui.button("Only");
                ui.endPanel();
                panel = ui.lastRect();
            },
            safe);
    }
    CHECK(ui.safeArea().pos == glm::vec2(20, 10));
    CHECK(ui.safeArea().size == glm::vec2(750, 550));
    CHECK(centered.pos == glm::vec2(20 + 325, 10 + 250));
    CHECK(corner.max() == glm::vec2(800 - 30 - 5, 600 - 40 - 5));
    // Second frame: the auto-height panel is centred using its measured height
    CHECK(panel.center().y == doctest::Approx(10.0f + 550.0f / 2.0f));
}

TEST_CASE("UI input: a click is a press and a release on the same widget, panels capture the mouse") {
    Context ui;
    Rect button;
    bool clicked = false;
    auto build = [&] {
        ui.beginPanel("p", Rect{{0, 0}, {200, 0}});
        clicked = ui.button("Play");
        button = ui.lastRect();
        ui.endPanel();
    };
    frame(ui, {}, build);
    const glm::vec2 inside = button.center();
    frame(ui, mouseAt(inside, true, true), build);
    CHECK_FALSE(clicked);
    CHECK(ui.wantsMouse());
    ui.pushId("p");
    CHECK(ui.focused() == ui.idOf("Play")); // Pressing a widget focuses it (IDs are scoped by the panel)
    ui.popId();
    frame(ui, mouseAt(inside, false, false, true), build);
    CHECK(clicked);
    // Press inside, release outside: no click
    frame(ui, mouseAt(inside, true, true), build);
    frame(ui, mouseAt({500, 500}, false, false, true), build);
    CHECK_FALSE(clicked);
    CHECK_FALSE(ui.wantsMouse());
}

TEST_CASE("UI focus: arrows / D-pad move between widgets spatially, confirm activates") {
    Context ui;
    bool a = false, b = false, c = false, d = false;
    auto build = [&] {
        ui.beginPanel("menu", Rect{{0, 0}, {300, 0}});
        a = ui.button("Resume");
        b = ui.button("Settings");
        ui.beginRow();
        c = ui.button("Left");
        d = ui.button("Right");
        ui.endLayout();
        ui.endPanel();
    };
    UiInput none;
    UiInput down;
    down.navDown = true;
    UiInput up;
    up.navUp = true;
    UiInput right;
    right.navRight = true;
    UiInput confirm;
    confirm.confirm = true;
    frame(ui, none, build);
    REQUIRE(ui.focusTargets().size() == 4);
    ui.pushId("menu"); // IDs inside the panel
    const WidgetId resume = ui.idOf("Resume"), settings = ui.idOf("Settings"), left = ui.idOf("Left"),
                   rightId = ui.idOf("Right");
    ui.popId();
    CHECK(ui.focusTargets()[0].id == resume);
    CHECK(ui.focused() == 0);
    frame(ui, down, build); // Nothing focused: the first widget
    CHECK(ui.focused() == resume);
    frame(ui, down, build);
    CHECK(ui.focused() == settings);
    frame(ui, down, build); // The closest widget below: "Right" is nearer the centre of "Settings"
    CHECK(ui.focused() == rightId);
    UiInput leftNav;
    leftNav.navLeft = true;
    frame(ui, leftNav, build);
    CHECK(ui.focused() == left);
    frame(ui, down, build); // Nothing below: stays
    CHECK(ui.focused() == left);
    frame(ui, up, build);
    CHECK(ui.focused() == settings);
    frame(ui, confirm, build);
    CHECK(b);
    CHECK_FALSE(a);
    CHECK_FALSE(c);
    CHECK_FALSE(d);
    frame(ui, none, build);
    CHECK_FALSE(b); // Only on the confirm frame
    // A widget that disappears loses focus
    frame(ui, none, [&] { ui.button("Other"); });
    frame(ui, none, [&] { ui.button("Other"); });
    CHECK(ui.focused() == 0);
}

TEST_CASE("UI widgets: sliders take left/right when focused, toggles flip, drags set values") {
    Context ui;
    float volume = 0.5f;
    bool fullscreen = false;
    Rect slider;
    auto build = [&] {
        ui.slider("Volume", volume, 0.0f, 1.0f, 0.1f);
        slider = ui.lastRect();
        ui.toggle("Fullscreen", fullscreen);
    };
    UiInput none, down, right, left, confirm;
    down.navDown = true;
    right.navRight = true;
    left.navLeft = true;
    confirm.confirm = true;
    frame(ui, none, build);
    frame(ui, down, build); // Focus the slider
    frame(ui, right, build);
    CHECK(volume == doctest::Approx(0.6f));
    frame(ui, left, build);
    frame(ui, left, build);
    CHECK(volume == doctest::Approx(0.4f));
    CHECK(ui.focused() == ui.idOf("Volume")); // Left/right didn't move focus away
    frame(ui, down, build);
    frame(ui, confirm, build);
    CHECK(fullscreen);
    // Drag to the far right of the track: clamped to the maximum
    frame(ui, mouseAt(slider.center(), true, true), build);
    frame(ui, mouseAt({slider.max().x + 100.0f, slider.center().y}, true), build);
    CHECK(volume == doctest::Approx(1.0f));
    frame(ui, mouseAt({slider.max().x + 100.0f, slider.center().y}, false, false, true), build);
}

TEST_CASE("UI drawing: nine-slice panels, progress bars and wrapped, aligned labels") {
    Context ui;
    int texture = 0; // Any pointer works as a texture handle
    ui.style().panelImage = NineSlice{&texture, {32, 32}, {8, 8, 8, 8}};
    frame(ui, {}, [&] {
        ui.beginPanel("p", Rect{{0, 0}, {100, 60}});
        ui.endPanel();
    });
    int images = 0;
    for (const DrawCommand& cmd : ui.drawList())
        if (cmd.kind == DrawCommand::Kind::Image) {
            ++images;
            CHECK(cmd.texture == &texture);
        }
    CHECK(images == 9);
    const DrawCommand& topLeft = ui.drawList()[0];
    CHECK(topLeft.rect == Rect{{0, 0}, {8, 8}});
    CHECK(topLeft.uvMin.y == doctest::Approx(1.0f - 8.0f / 32.0f));
    CHECK(topLeft.uvMax.y == doctest::Approx(1.0f));

    Context text;
    text.style().padding = 0.0f;
    frame(text, {}, [&] {
        text.beginPanel("t", Rect{{0, 0}, {160, 0}});
        TextOptions wrap;
        wrap.wrap = true;
        wrap.align = Align::Right;
        text.label("one two three four", wrap); // 16 px per glyph: 10 glyphs per line
        text.progressBar(0.25f, "25%");
        text.endPanel();
    });
    int lines = 0;
    for (const DrawCommand& cmd : text.drawList())
        if (cmd.kind == DrawCommand::Kind::Text && cmd.text != "25%") {
            ++lines;
            CHECK(cmd.rect.pos.x + lineWidth(text.font(), cmd.text, text.textScale()) ==
                  doctest::Approx(160.0f));
        }
    CHECK(lines == 2);
    bool fill = false;
    for (const DrawCommand& cmd : text.drawList())
        if (cmd.kind == DrawCommand::Kind::Rect && cmd.color == text.style().accent) {
            fill = true;
            CHECK(cmd.rect.size.x == doctest::Approx(160.0f * 0.25f));
        }
    CHECK(fill);
}

TEST_CASE("UI input from the engine's InputState") {
    InputState input;
    input.beginFrame();
    input.setMousePosition(12, 34);
    input.setMouseButton(MouseButton::Left, true);
    input.setKey(Key::Down, true);
    input.setGamepadConnected(0, true);
    input.setGamepadButton(0, GamepadButton::South, true);
    const UiInput ui = uiInputFrom(input);
    CHECK(ui.mouse == glm::vec2(12, 34));
    CHECK(ui.mouseDown);
    CHECK(ui.mousePressed);
    CHECK(ui.navDown);
    CHECK(ui.confirm);
    CHECK_FALSE(ui.back);
}

// --- Part 2 (#207): rich text, text fields, scrolling, grids, drag & drop, modals, tooltips, world-space ---

TEST_CASE("UI rich text: colour and bold spans, wrapping across spans") {
    const std::vector<RichSpan> spans =
        parseRichText("Take the {#ff3030}red key{/} to the {b}north{/b} door {{ok}");
    REQUIRE(spans.size() == 5);
    CHECK(spans[0].text == "Take the ");
    CHECK(spans[1].text == "red key");
    CHECK(spans[1].color == glm::vec4(1.0f, 48.0f / 255.0f, 48.0f / 255.0f, 1.0f));
    CHECK(spans[3].text == "north");
    CHECK(spans[3].bold);
    CHECK(spans[4].text == " door {ok}");
    CHECK(parseRichText("{nope} {#12}")[0].text == "{nope} {#12}"); // Not tags: kept

    const Font font = Font::builtin();
    glm::vec2 size{0.0f};
    const std::vector<RichRun> runs = layoutRichText(font, spans, 13 * 8.0f, 1.0f, &size);
    // "Take the red" fits 13 glyphs ("Take the " + "red" = 12): the coloured span continues on line 1
    CHECK(runs[0].text == "Take the");
    CHECK(runs[1].text == "red");
    CHECK(runs[1].pos == glm::vec2(9 * 8.0f, 0.0f));
    CHECK(runs[2].text == "key");
    CHECK(runs[2].pos.y == 10.0f); // Wrapped to the second line
    for (const RichRun& run : runs) CHECK(run.pos.x + lineWidth(font, run.text) <= 13 * 8.0f);
    CHECK(size.x <= 13 * 8.0f);
}

TEST_CASE("UI text field: typing, backspace (UTF-8), length limit, focus and text-input requests") {
    Context ui;
    std::string name = "Ash";
    bool changed = false;
    Rect field;
    auto build = [&] {
        changed = ui.textField("Name", name, 6);
        field = ui.lastRect();
    };
    frame(ui, {}, build);
    CHECK_FALSE(ui.wantsTextInput());
    UiInput typing = mouseAt(field.center(), true, true);
    frame(ui, typing, build); // Click focuses it
    UiInput text;
    text.text = "é!";
    frame(ui, text, build);
    CHECK(changed);
    CHECK(name == "Ashé!");
    CHECK(ui.wantsTextInput());
    UiInput more;
    more.text = "xyz";
    frame(ui, more, build);
    CHECK(name == "Ashé!x"); // 6 characters max
    UiInput erase;
    erase.backspace = true;
    frame(ui, erase, build);
    frame(ui, erase, build);
    CHECK(name == "Ashé");
    frame(ui, erase, build);
    CHECK(name == "Ash"); // The two-byte é removed at once
    // Left/right don't move focus away from a text field; space typed is not "confirm"
    UiInput space;
    space.text = " ";
    space.confirm = true;
    space.navRight = true;
    frame(ui, space, build);
    CHECK(name == "Ash ");
    CHECK(ui.wantsTextInput());
}

TEST_CASE("UI scroll lists: clipped, wheel-scrolled, and focus is kept visible") {
    Context ui;
    ui.style().padding = 0.0f;
    std::vector<Rect> rects(20);
    Rect view;
    bool hovered9 = false;
    auto build = [&] {
        ui.beginPanel("p", Rect{{0, 0}, {200, 300}});
        ui.beginScroll("list", 100);
        for (int i = 0; i < 20; ++i) {
            if (ui.button("Item " + std::to_string(i))) hovered9 = true;
            rects[std::size_t(i)] = ui.lastRect();
        }
        ui.endScroll();
        view = ui.lastRect();
        ui.endPanel();
    };
    frame(ui, {}, build);
    CHECK(view.size.y == 100.0f);
    CHECK(rects[0].pos.y == 0.0f);
    int clips = 0;
    for (const DrawCommand& cmd : ui.drawList())
        if (cmd.kind == DrawCommand::Kind::PushClip) {
            ++clips;
            CHECK(cmd.rect == view);
        }
    CHECK(clips == 1);
    // Items below the view can't be clicked through the clip
    frame(ui, mouseAt({50, 150}, true, true), build);
    frame(ui, mouseAt({50, 150}, false, false, true), build);
    CHECK_FALSE(hovered9);
    // Navigating down scrolls so the focused item is visible
    UiInput down;
    down.navDown = true;
    for (int i = 0; i < 9; ++i) frame(ui, down, build);
    frame(ui, {}, build);
    ui.pushId("p");
    ui.pushId("list");
    const WidgetId item8 = ui.idOf("Item 8");
    ui.popId();
    ui.popId();
    CHECK(ui.focused() == item8);
    CHECK(rects[8].max().y <= view.max().y + 0.01f);
    CHECK(rects[0].pos.y < 0.0f);
    // Wheel up scrolls back (clamped at the top)
    UiInput wheel = mouseAt(view.center());
    wheel.wheel = 50.0f;
    frame(ui, wheel, build);
    frame(ui, {}, build);
    CHECK(rects[0].pos.y == 0.0f);
}

TEST_CASE("UI grids and drag & drop with the mouse and with the gamepad") {
    Context ui;
    ui.style().padding = 0.0f;
    ui.style().spacing = 4.0f;
    std::vector<int> slots = {7, -1, -1, 3, -1, -1}; // Item ids, -1 = empty
    std::vector<Rect> cells(6);
    auto build = [&] {
        ui.beginGrid("bag", 3, {40, 40});
        for (int i = 0; i < 6; ++i) {
            ui.imageButton("slot" + std::to_string(i), nullptr, {28, 28});
            cells[std::size_t(i)] = ui.lastRect();
            if (slots[std::size_t(i)] >= 0) ui.dragSource("item", i);
            int from = -1;
            if (ui.dropTarget("item", from) && from != i)
                std::swap(slots[std::size_t(from)], slots[std::size_t(i)]);
        }
        ui.endGrid();
    };
    frame(ui, {}, build);
    CHECK(cells[0] == Rect{{0, 0}, {40, 40}});
    CHECK(cells[2] == Rect{{88, 0}, {40, 40}});
    CHECK(cells[3] == Rect{{0, 44}, {40, 40}});

    // Mouse: press on slot 0, move, release on slot 5
    frame(ui, mouseAt(cells[0].center(), true, true), build);
    CHECK_FALSE(ui.isDragging());
    frame(ui, mouseAt(cells[0].center() + glm::vec2(30, 30), true), build);
    CHECK(ui.isDragging("item"));
    CHECK(ui.dragValue() == 0);
    frame(ui, mouseAt(cells[5].center(), false, false, true), build);
    CHECK(slots == std::vector<int>{-1, -1, -1, 3, -1, 7});
    CHECK_FALSE(ui.isDragging());
    // Released outside every slot: cancelled
    frame(ui, mouseAt(cells[3].center(), true, true), build);
    frame(ui, mouseAt({300, 300}, true), build);
    frame(ui, mouseAt({300, 300}, false, false, true), build);
    CHECK_FALSE(ui.isDragging());
    CHECK(slots[3] == 3);

    // Gamepad: focus slot 3, confirm picks it up, move right, confirm drops
    ui.pushId("bag");
    ui.setFocus(ui.idOf("slot3"));
    ui.popId();
    UiInput confirm, right;
    confirm.confirm = true;
    right.navRight = true;
    frame(ui, {}, build);
    frame(ui, confirm, build);
    CHECK(ui.isDragging("item"));
    frame(ui, right, build);
    frame(ui, confirm, build);
    CHECK(slots == std::vector<int>{-1, -1, -1, -1, 3, 7});
    // Back cancels a gamepad drag
    frame(ui, confirm, build);
    CHECK(ui.isDragging());
    UiInput back;
    back.back = true;
    frame(ui, back, build);
    CHECK_FALSE(ui.isDragging());
}

TEST_CASE("UI modals take input and focus, tooltips follow hover and focus") {
    Context ui;
    bool showModal = false;
    bool behind = false, yes = false;
    Rect behindRect;
    auto build = [&] {
        ui.beginPanel("main", Rect{{0, 0}, {300, 0}});
        behind = ui.button("Delete save");
        behindRect = ui.lastRect();
        ui.tooltip("Removes the save permanently");
        ui.endPanel();
        if (showModal) {
            ui.beginModal("confirm", "Are you sure?");
            yes = ui.button("Yes");
            ui.button("No");
            ui.endModal();
        }
    };
    frame(ui, mouseAt(behindRect.center()), build);
    frame(ui, mouseAt(behindRect.center()), build);
    bool tooltip = false;
    for (const DrawCommand& cmd : ui.drawList())
        tooltip = tooltip || cmd.text.rfind("Removes the", 0) == 0; // Wrapped at 320 px
    CHECK(tooltip);
    CHECK(ui.drawList().back().kind == DrawCommand::Kind::Text); // Drawn last, on top

    showModal = true;
    frame(ui, {}, build);
    CHECK(ui.modalOpen() == false); // From the next frame
    frame(ui, mouseAt(behindRect.center(), true, true), build);
    CHECK(ui.modalOpen());
    frame(ui, mouseAt(behindRect.center(), false, false, true), build);
    CHECK_FALSE(behind); // Blocked by the modal
    UiInput down, confirm;
    down.navDown = true;
    confirm.confirm = true;
    frame(ui, down, build);
    ui.pushId("confirm");
    CHECK(ui.focused() == ui.idOf("Yes")); // Only the modal's widgets take focus
    ui.popId();
    frame(ui, confirm, build);
    CHECK(yes);
    showModal = false;
    frame(ui, {}, build);
    frame(ui, mouseAt(behindRect.center(), true, true), build);
    frame(ui, mouseAt(behindRect.center(), false, false, true), build);
    CHECK(behind);
}

TEST_CASE("UI world space: projection, health bars and floating damage numbers") {
    const glm::mat4 viewProj = glm::mat4(1.0f); // NDC = world
    const std::optional<glm::vec2> centre = worldToScreen(viewProj, {0, 0, 0.5f}, {800, 600});
    REQUIRE(centre);
    CHECK(*centre == glm::vec2(400, 300));
    CHECK(*worldToScreen(viewProj, {-1, 1, 0}, {800, 600}) == glm::vec2(0, 0)); // Top-left, y down
    glm::mat4 behind(1.0f);
    behind[3][3] = -1.0f;
    CHECK_FALSE(worldToScreen(behind, {0, 0, 0}, {800, 600}));

    Context ui;
    DamageNumbers numbers;
    numbers.add({0, 0, 0.5f}, "-12");
    numbers.add({0.5f, 0, 0.5f}, "+5", {0.3f, 1, 0.3f, 1}, 0.5f);
    numbers.update(0.25f);
    CHECK(numbers.size() == 2);
    ui.begin({800, 600}, {});
    ui.healthBar({400, 280}, 0.5f, {60, 6});
    numbers.draw(ui, viewProj, {800, 600});
    ui.end();
    int texts = 0;
    float y12 = 0.0f;
    for (const DrawCommand& cmd : ui.drawList())
        if (cmd.kind == DrawCommand::Kind::Text && cmd.text == "-12" && cmd.color.r > 0.5f) {
            ++texts;
            y12 = cmd.rect.pos.y;
        }
    CHECK(texts == 1);
    CHECK(y12 < 300.0f - ui.lineHeight()); // Risen above its anchor
    bool half = false;
    for (const DrawCommand& cmd : ui.drawList())
        half = half || (cmd.kind == DrawCommand::Kind::Rect && cmd.rect.size == glm::vec2(30, 6));
    CHECK(half);
    numbers.update(0.3f); // "+5" expired
    CHECK(numbers.size() == 1);
}

TEST_CASE("UI dialogue box: typewriter, confirm completes then advances, options by gamepad") {
    DialogueProgram program;
    REQUIRE(program.parse("title: A\n---\nGuard: Hello there.\n-> Yes\n    Guard: Good.\n-> No\n===\n"));
    DialogueRunner runner(program);
    runner.start("A");
    runner.advance();
    Context ui;
    DialogueBox box;
    box.charactersPerSecond = 10.0f;
    auto texts = [&] {
        std::vector<std::string> out;
        for (const DrawCommand& cmd : ui.drawList())
            if (cmd.kind == DrawCommand::Kind::Text) out.push_back(cmd.text);
        return out;
    };
    auto run = [&](const UiInput& input) {
        ui.begin(kScreen, input);
        box.draw(ui, runner);
        ui.end();
    };
    UiInput none, confirm;
    confirm.confirm = true;
    run(none); // Starts typing
    box.update(0.5f);
    run(none);
    std::vector<std::string> shown = texts();
    CHECK(std::find(shown.begin(), shown.end(), "Guard") != shown.end());
    CHECK(std::find(shown.begin(), shown.end(), "Hello") != shown.end()); // 5 characters after 0.5 s
    CHECK_FALSE(box.lineComplete());
    run(confirm); // Completes the line
    run(none);
    shown = texts();
    CHECK(std::find(shown.begin(), shown.end(), "Hello there.") != shown.end());
    CHECK(box.lineComplete());
    run(confirm); // Advances to the options
    CHECK(runner.step() == DialogueRunner::Step::Options);
    run(none); // Options drawn, the first one focused
    run(confirm);
    CHECK(runner.step() == DialogueRunner::Step::Line);
    CHECK(runner.line().text == "Good.");
    run(none); // The box sees the new line
    box.skipTypewriter();
    run(none);
    run(confirm);
    CHECK_FALSE(runner.running());
    ui.begin(kScreen, none);
    CHECK_FALSE(box.draw(ui, runner));
    ui.end();
}

TEST_CASE("UI text: truncation with ellipsis respects width, spaces, UTF-8 and font glyphs") {
    const Font font = Font::builtin(); // 8 px advance at scale 1, no U+2026 → "..."
    CHECK(truncateText(font, "Short", 80.0f) == "Short");
    CHECK(truncateText(font, "Hello world", 80.0f) == "Hello w..."); // 10 glyphs = 80 px
    CHECK(truncateText(font, "Hello world", 72.0f) == "Hello...");   // Trailing space trimmed before "..."
    CHECK(truncateText(font, "café latte", 56.0f) == "café...");     // 7 glyphs = 56 px, multi-byte é intact
    CHECK(truncateText(font, "Hello", 16.0f).empty());               // Narrower than "..." (24 px)
    CHECK(truncateText(font, "Hello", 0.0f).empty());
    CHECK(lineWidth(font, truncateText(font, "A very long string", 60.0f, 2.0f), 2.0f) <= 60.0f);

    // A font that provides U+2026 uses the single-character ellipsis "…"
    Glyph ellipsisGlyph;
    ellipsisGlyph.advance = 8.0f;
    Font withEllipsis(font.atlas(), std::vector<Glyph>(Font::kGlyphCount, ellipsisGlyph), font.lineHeight(),
                      true, {{U'\u2026', ellipsisGlyph}});
    CHECK(truncateText(withEllipsis, "Hello world", 64.0f) == "Hello w\xE2\x80\xA6");
}

TEST_CASE("UI button: wraps when requested and truncates with ellipsis otherwise (#397)") {
    const std::string longLabel = "A button label that is clearly much longer than three hundred pixels";

    // Default button (no wrap): truncates with ellipsis so text never spills past the button or panel
    Context clipped;
    Rect btnRect, panelRect;
    frame(clipped, {}, [&] {
        clipped.beginPanel("p", Anchor::Center, {300.0f, 0.0f});
        clipped.button(longLabel);
        btnRect = clipped.lastRect();
        clipped.endPanel();
        panelRect = clipped.lastRect();
    });
    const float pad = clipped.style().framePadding * clipped.scale();
    int textCmds = 0;
    for (const DrawCommand& cmd : clipped.drawList()) {
        if (cmd.kind != DrawCommand::Kind::Text) continue;
        ++textCmds;
        CHECK(cmd.text.size() >= 3);
        CHECK(cmd.text.substr(cmd.text.size() - 3) == "...");
        const float w = lineWidth(clipped.font(), cmd.text, cmd.scale);
        CHECK(cmd.rect.pos.x >= btnRect.pos.x + pad - 1.0f);
        CHECK(cmd.rect.pos.x + w <= btnRect.max().x - pad + 1.0f);
        CHECK(cmd.rect.pos.x + w <= panelRect.max().x);
    }
    CHECK(textCmds == 1);
    CHECK(btnRect.size.y == doctest::Approx(clipped.lineHeight() + 2.0f * pad));

    // Wrapped button: wraps into multiple lines and grows vertically to fit
    Context wrapped;
    Rect wrappedBtn, wrappedPanel;
    frame(wrapped, {}, [&] {
        wrapped.beginPanel("p", Anchor::Center, {300.0f, 0.0f});
        TextOptions opts;
        opts.wrap = true;
        opts.align = Align::Left;
        wrapped.button(longLabel, opts);
        wrappedBtn = wrapped.lastRect();
        wrapped.endPanel();
        wrappedPanel = wrapped.lastRect();
    });
    const float wPad = wrapped.style().framePadding * wrapped.scale();
    std::vector<std::string> drawnLines;
    for (const DrawCommand& cmd : wrapped.drawList()) {
        if (cmd.kind != DrawCommand::Kind::Text) continue;
        drawnLines.push_back(cmd.text);
        const float w = lineWidth(wrapped.font(), cmd.text, cmd.scale);
        CHECK(cmd.rect.pos.x == doctest::Approx(std::round(wrappedBtn.pos.x + wPad)));
        CHECK(cmd.rect.pos.x + w <= wrappedBtn.max().x - wPad + 1.0f);
        CHECK(cmd.rect.pos.x + w <= wrappedPanel.max().x);
    }
    REQUIRE(drawnLines.size() > 1);
    CHECK(wrappedBtn.size.y ==
          doctest::Approx(static_cast<float>(drawnLines.size()) * wrapped.lineHeight() + 2.0f * wPad));
    CHECK(wrappedPanel.size.x == doctest::Approx(300.0f));

    // Wrapped button with fixed height smaller than wrapped text pushes a clip to the button rect
    Context constrained;
    Rect fixedBtn;
    frame(constrained, {}, [&] {
        constrained.beginPanel("p", Rect{{0.0f, 0.0f}, {200.0f, 200.0f}});
        constrained.nextSize(Size::fill(), Size::fixed(24.0f));
        TextOptions opts;
        opts.wrap = true;
        opts.align = Align::Center;
        constrained.button(longLabel, opts);
        fixedBtn = constrained.lastRect();
        constrained.endPanel();
    });
    int pushClips = 0, popClips = 0;
    for (const DrawCommand& cmd : constrained.drawList()) {
        if (cmd.kind == DrawCommand::Kind::PushClip) {
            ++pushClips;
            CHECK(cmd.rect == fixedBtn);
        }
        if (cmd.kind == DrawCommand::Kind::PopClip) ++popClips;
    }
    CHECK(pushClips == 1);
    CHECK(popClips == 1);

    // Auto-width panel with wrap enabled does not wrap unnecessarily
    Context autoPanel;
    frame(autoPanel, {}, [&] {
        autoPanel.beginPanel("auto", Rect{{0.0f, 0.0f}, {0.0f, 0.0f}});
        TextOptions opts;
        opts.wrap = true;
        autoPanel.button("Single line label", opts);
        autoPanel.endPanel();
    });
    int autoLines = 0;
    for (const DrawCommand& cmd : autoPanel.drawList())
        if (cmd.kind == DrawCommand::Kind::Text) ++autoLines;
    CHECK(autoLines == 1);
}

TEST_CASE("UI labels, toggles and sliders truncate text that doesn't fit and report it (#403)") {
    const std::string longText = "A label line that is clearly much longer than three hundred pixels";
    Context ui;
    Rect panel;
    bool on = false;
    float value = 0.5f;
    frame(ui, {}, [&] {
        ui.beginPanel("p", Anchor::Center, {300.0f, 0.0f});
        TextOptions centered;
        centered.align = Align::Center;
        ui.label(longText, centered);
        ui.label("Fits");
        ui.toggle(longText + " (toggle)", on);
        ui.slider(longText + " (slider)", value, 0.0f, 1.0f);
        ui.endPanel();
        panel = ui.lastRect();
    });
    int texts = 0;
    for (const DrawCommand& cmd : ui.drawList()) {
        if (cmd.kind != DrawCommand::Kind::Text) continue;
        ++texts;
        const float w = lineWidth(ui.font(), cmd.text, cmd.scale);
        CHECK(cmd.rect.pos.x >= panel.pos.x - 1.0f);
        CHECK(cmd.rect.pos.x + w <= panel.max().x + 1.0f);
        if (cmd.text != "Fits") CHECK(cmd.text.substr(cmd.text.size() - 3) == "...");
    }
    CHECK(texts == 4);
    // Every truncated text is reported with its full string; the one that fits is not
    REQUIRE(ui.textOverflows().size() == 3);
    CHECK(ui.textOverflows()[0].text == longText);
    CHECK(ui.textOverflows()[1].text == longText + " (toggle)");
    CHECK(ui.textOverflows()[2].text == longText + " (slider)");
    // The slider keeps at least half its track (the widest thin rect is the track; the fill is half of it)
    const float pad = ui.style().framePadding * ui.scale();
    float track = 0.0f;
    for (const DrawCommand& cmd : ui.drawList())
        if (cmd.kind == DrawCommand::Kind::Rect && cmd.rect.size.y == doctest::Approx(pad))
            track = std::max(track, cmd.rect.size.x);
    CHECK(track >= ui.style().sliderWidth * ui.scale() * 0.5f - 1.0f);

    // A button that has to truncate is reported too; the next frame starts clean
    frame(ui, {}, [&] {
        ui.beginPanel("p", Anchor::Center, {300.0f, 0.0f});
        ui.button(longText);
        ui.endPanel();
    });
    REQUIRE(ui.textOverflows().size() == 1);
    CHECK(ui.textOverflows()[0].text == longText);
    frame(ui, {}, [&] {
        ui.beginPanel("p", Anchor::Center, {300.0f, 0.0f});
        ui.label("Short");
        ui.endPanel();
    });
    CHECK(ui.textOverflows().empty());
}

TEST_CASE(
    "UI typewriter: rich tags are never cut, {p=} pauses, UTF-8 and Spanish punctuation stay whole (#410)") {
    // 10 characters per second: one per 0.1 s
    TypewriterReveal r = typewriterReveal("{#ff0000}Hola{/} mundo", 0.25f, 10.0f);
    CHECK(r.text == "{#ff0000}Ho");
    CHECK(r.shown == 2);
    CHECK(r.total == 10);
    CHECK_FALSE(r.complete);
    r = typewriterReveal("{#ff0000}Hola{/} mundo", 0.4f, 10.0f);
    CHECK(r.text == "{#ff0000}Hola{/}"); // The closing tag comes with the last character before it
    r = typewriterReveal("{b}Sí{/b}", 10.0f, 10.0f);
    CHECK(r.text == "{b}Sí{/b}");
    CHECK(r.complete);

    // A pause holds the next character back; the marker never reaches the text
    r = typewriterReveal("Ah{p=0.5}...", 0.3f, 10.0f);
    CHECK(r.text == "Ah");
    r = typewriterReveal("Ah{p=0.5}...", 0.85f, 10.0f); // A 0.1, h 0.2, pause to 0.7, "." at 0.8
    CHECK(r.text == "Ah.");
    r = typewriterReveal("Ah{p=0.5}...", 2.0f, 10.0f);
    CHECK(r.text == "Ah...");
    CHECK(r.duration == doctest::Approx(1.0f));
    CHECK(r.complete);

    // {{ is one visible brace; unknown {tags} are literal characters
    r = typewriterReveal("a{{b", 0.2f, 10.0f);
    CHECK(r.text == "a{{");
    CHECK(typewriterReveal("{x}", 0.0f, 0.0f).total == 3);

    // Multi-byte characters: em dash (3 bytes) and guillemets (2 bytes) appear whole
    const std::string spanish = "\xC2\xAB"
                                "Ven"
                                "\xE2\x80\x94"
                                "dijo"
                                "\xC2\xBB"; // «Ven—dijo»
    r = typewriterReveal(spanish, 0.55f, 10.0f);
    CHECK(r.text == "\xC2\xAB"
                    "Ven"
                    "\xE2\x80\x94");
    CHECK(typewriterReveal(spanish, 0.0f, 0.0f).total == 10);

    // Plain mode: braces are text and there are no pauses
    r = typewriterReveal("{b}x", 0.0f, 0.0f, false);
    CHECK(r.text == "{b}x");
    CHECK(r.total == 4);
}

TEST_CASE(
    "UI dialogue box: identical lines restart the typewriter, commands keep the line, transcript (#410)") {
    DialogueProgram program;
    REQUIRE(program.parse("title: A\n---\nGuard: Halt.\n<<shot close_up>>\nGuard: Halt.\n===\n"));
    DialogueRunner runner(program);
    runner.start("A");
    runner.advance();
    Context ui;
    DialogueBox box;
    box.charactersPerSecond = 10.0f;
    auto texts = [&] {
        std::vector<std::string> out;
        for (const DrawCommand& cmd : ui.drawList())
            if (cmd.kind == DrawCommand::Kind::Text) out.push_back(cmd.text);
        return out;
    };
    auto run = [&](const UiInput& input) {
        ui.begin(kScreen, input);
        box.draw(ui, runner);
        ui.end();
    };
    UiInput none, confirm;
    confirm.confirm = true;
    run(none);
    box.skipTypewriter();
    run(none);
    CHECK(box.lineComplete());
    run(confirm); // Advances to the command
    REQUIRE(runner.step() == DialogueRunner::Step::Command);
    run(none); // While the game handles the command, the line stays on screen
    std::vector<std::string> shown = texts();
    CHECK(std::find(shown.begin(), shown.end(), "Halt.") != shown.end());
    runner.advance(); // Command handled: the same text again
    REQUIRE(runner.step() == DialogueRunner::Step::Line);
    run(none);
    CHECK_FALSE(box.lineComplete()); // Restarted although node, speaker and text are identical
    shown = texts();
    CHECK(std::find(shown.begin(), shown.end(), "Halt.") == shown.end());

    REQUIRE(box.transcript().size() == 2);
    CHECK(box.transcript()[0].speaker == "Guard");
    CHECK(box.transcript()[1].text == "Halt.");
    box.transcriptCapacity = 1;
    box.skipTypewriter();
    run(none);
    run(confirm);
    CHECK_FALSE(runner.running());
}

TEST_CASE("UI dialogue box: timed choices pick the fallback deterministically when time runs out (#410)") {
    DialogueProgram program;
    REQUIRE(program.parse(
        "title: A\n---\n-> Talk\n    Guard: Speak.\n-> Stay silent #timeout\n    Guard: Nothing?\n===\n"));
    Context ui;
    UiInput none;
    auto runFor = [&](DialogueBox& box, DialogueRunner& runner, float seconds) {
        for (float t = 0.0f; t < seconds; t += 0.25f) {
            ui.begin(kScreen, none);
            box.draw(ui, runner);
            ui.end();
            box.update(0.25f);
        }
    };
    {
        DialogueRunner runner(program);
        runner.start("A");
        runner.advance();
        DialogueBox box;
        box.choiceTimeoutSeconds = 2.0f;
        runFor(box, runner, 1.0f);
        CHECK(runner.step() == DialogueRunner::Step::Options);
        CHECK(box.choiceTimeRemaining() == doctest::Approx(1.25f));
        runFor(box, runner, 1.5f);
        REQUIRE(runner.step() == DialogueRunner::Step::Line);
        CHECK(runner.line().text == "Nothing?"); // The #timeout option
        const auto choice = std::find_if(box.transcript().begin(), box.transcript().end(),
                                         [](const TranscriptEntry& e) { return e.choice; });
        REQUIRE(choice != box.transcript().end());
        CHECK(choice->text == "Stay silent");
    }
    {
        DialogueRunner runner(program);
        runner.start("A");
        runner.advance();
        DialogueBox box;
        box.choiceTimeoutSeconds = 0.5f;
        box.onChoiceTimeout = [](const std::vector<DialogueOption>&) { return std::size_t(0); };
        runFor(box, runner, 1.0f);
        REQUIRE(runner.step() == DialogueRunner::Step::Line);
        CHECK(runner.line().text == "Speak.");
    }
    {
        DialogueRunner runner(program);
        runner.start("A");
        runner.advance();
        DialogueBox box; // No timeout: waits forever
        runFor(box, runner, 10.0f);
        CHECK(runner.step() == DialogueRunner::Step::Options);
        CHECK(box.choiceTimeRemaining() == 0.0f);
    }
    // The script says how long (#551)
    REQUIRE(program.parse("title: B\n---\n-> Talk\n    Guard: Speak.\n-> Stay silent #timeout:2\n"
                          "    Guard: Nothing?\n===\n"));
    for (const float scale : {1.0f, 2.0f, 0.0f}) {
        DialogueRunner runner(program);
        runner.start("B");
        runner.advance();
        DialogueBox box;
        box.choiceTimeScale = scale;
        runFor(box, runner, 1.0f);
        CHECK(box.choiceTimeRemaining() == doctest::Approx(scale > 0.0f ? 2.0f * scale - 0.75f : 0.0f));
        runFor(box, runner, 1.5f);
        CHECK((runner.step() == DialogueRunner::Step::Line) == (scale == 1.0f));
        if (scale == 1.0f) CHECK(runner.line().text == "Nothing?");
    }
}
