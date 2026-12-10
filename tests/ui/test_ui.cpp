// Immediate-mode UI (#207): text wrap, layout rects, anchors, hit testing, focus navigation, widgets, draw
// list
#include <doctest/doctest.h>
#include <mge/ui/TextLayout.h>
#include <mge/ui/Ui.h>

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

TEST_CASE("UI layout: anchors inside the safe area; content-sized anchored panels") {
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

TEST_CASE("UI input: a click is a press and a release on the same widget; panels capture the mouse") {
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
