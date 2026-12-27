// Pictures of keys and buttons (#548)
#include <mge/ui/Ui.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>

using namespace mge;
using namespace mge::ui;
using Kind = DrawCommand::Kind;
using Shape = InputGlyph::Shape;
using Symbol = InputGlyph::Symbol;

namespace {
    std::ptrdiff_t count(const Context& ui, Kind kind) {
        return std::count_if(ui.drawList().begin(), ui.drawList().end(),
                             [&](const DrawCommand& command) { return command.kind == kind; });
    }
} // namespace

TEST_CASE("Glyphs: a key is as wide as its name, a button is round") {
    Context ui;
    ui.begin({400.0f, 300.0f}, {});
    ui.beginPanel("panel", Rect{{0.0f, 0.0f}, {300.0f, 200.0f}});
    ui.beginRow();
    ui.glyph(inputGlyph(InputBinding::fromKey(Key::E)), 32.0f);
    const Rect small = ui.lastRect();
    ui.glyph(inputGlyph(InputBinding::fromKey(Key::Space)), 32.0f);
    const Rect wide = ui.lastRect();
    ui.glyph(inputGlyph(InputBinding::fromGamepad(GamepadButton::South)), 32.0f);
    const Rect button = ui.lastRect();
    ui.endLayout();
    ui.endPanel();
    ui.end();
    CHECK(small.size == glm::vec2(32.0f));
    CHECK(wide.size.x > 40.0f);
    CHECK(wide.size.y == 32.0f);
    CHECK(wide.pos.x >= small.pos.x + small.size.x); // They have their places in the layout
    CHECK(button.size == glm::vec2(32.0f));
    CHECK(count(ui, Kind::Circle) == 2); // Edge and face
    CHECK(count(ui, Kind::Text) == 3);
}

TEST_CASE("Glyphs: everything stays inside of its size, and arrows point where they say") {
    Context ui;
    const glm::vec2 center(100.0f, 100.0f);
    for (int style = 0; style < 3; ++style)
        for (int i = 0; i < int(GamepadButton::Count); ++i) {
            const InputGlyph glyph = inputGlyph(InputBinding::fromGamepad(static_cast<GamepadButton>(i)),
                                                static_cast<GamepadStyle>(style));
            ui.begin({400.0f, 300.0f}, {});
            ui.drawGlyph(center, 64.0f, glyph);
            ui.end();
            const glm::vec2 half = ui.glyphSize(glyph, 64.0f) * 0.5f + 1.0f;
            CAPTURE(glyph.text);
            CHECK_FALSE(ui.drawList().empty());
            for (const DrawCommand& command : ui.drawList()) {
                const glm::vec2 last = command.rect.pos + command.rect.size - center;
                CHECK(command.rect.pos.x >= center.x - half.x);
                CHECK(command.rect.pos.y >= center.y - half.y);
                CHECK(last.x <= half.x);
                CHECK(last.y <= half.y);
            }
        }
    ui.begin({400.0f, 300.0f}, {});
    ui.drawGlyph(center, 64.0f, {Shape::Dpad, Symbol::Left, "Left", glm::vec3(1.0f)});
    ui.end();
    REQUIRE(count(ui, Kind::Triangle) == 1);
    CHECK(ui.drawList().back().uvMin == glm::vec2(-1.0f, 0.0f));
    CHECK(ui.drawList().back().rect.center().x < center.x);
}

TEST_CASE("Glyphs: they can fade") {
    Context ui;
    ui.begin({400.0f, 300.0f}, {});
    ui.drawGlyph({100.0f, 100.0f}, 64.0f, {Shape::Button, Symbol::Cross, "Cross", glm::vec3(1.0f)}, 0.0f);
    ui.end();
    for (const DrawCommand& command : ui.drawList()) CHECK(command.color.a == 0.0f);
}
