#include <doctest/doctest.h>

#include <mge/core/InputGlyph.h>

using mge::InputGlyph;
using Shape = mge::InputGlyph::Shape;
using Symbol = mge::InputGlyph::Symbol;

TEST_CASE("input glyph: every control has a shape and a text") {
    for (int i = 1; i < int(mge::Key::Count); ++i) {
        const InputGlyph glyph = mge::inputGlyph(mge::InputBinding::fromKey(static_cast<mge::Key>(i)));
        CAPTURE(i);
        CHECK(glyph.shape == Shape::Key);
        CHECK_FALSE(glyph.text.empty());
    }
    for (const mge::GamepadStyle style :
         {mge::GamepadStyle::Xbox, mge::GamepadStyle::PlayStation, mge::GamepadStyle::Nintendo})
        for (int i = 0; i < int(mge::GamepadButton::Count); ++i) {
            const InputGlyph glyph = mge::inputGlyph(
                mge::InputBinding::fromGamepad(static_cast<mge::GamepadButton>(i)), style);
            CAPTURE(i);
            CHECK(glyph.shape != Shape::None);
            CHECK_FALSE(glyph.text.empty());
        }
    CHECK(mge::inputGlyph(mge::InputBinding::fromKey(mge::Key::Num7)).text == "7");
    CHECK(mge::inputGlyph(mge::InputBinding::fromKey(mge::Key::Left)).symbol == Symbol::Left);
    CHECK(mge::inputGlyph(mge::InputBinding::fromKey(mge::Key::Unknown)).shape == Shape::None);
}

TEST_CASE("input glyph: the buttons of a gamepad are named as they are on it") {
    const auto south = [](mge::GamepadStyle style) {
        return mge::inputGlyph(mge::InputBinding::fromGamepad(mge::GamepadButton::South), style);
    };
    CHECK(south(mge::GamepadStyle::Xbox).text == "A");
    CHECK(south(mge::GamepadStyle::PlayStation).symbol == Symbol::Cross);
    CHECK(south(mge::GamepadStyle::Nintendo).text == "B");

    CHECK(mge::gamepadStyle("Sony Interactive Entertainment DualSense Wireless Controller") ==
          mge::GamepadStyle::PlayStation);
    CHECK(mge::gamepadStyle("PS4 Controller") == mge::GamepadStyle::PlayStation);
    CHECK(mge::gamepadStyle("Nintendo Switch Pro Controller") == mge::GamepadStyle::Nintendo);
    CHECK(mge::gamepadStyle("Xbox Series X Wireless Controller") == mge::GamepadStyle::Xbox);
    CHECK(mge::gamepadStyle("") == mge::GamepadStyle::Xbox);
}

TEST_CASE("input glyph: an action shows the control of the device used last") {
    mge::ActionMap actions;
    actions.bind("Use", mge::Key::E);
    actions.bind("Use", mge::GamepadButton::West);
    actions.bind("Map", mge::Key::M);
    mge::InputState input;
    CHECK(mge::inputGlyph(actions, input, "Use").text == "E");
    CHECK(mge::inputGlyph(actions, input, "Fly").shape == Shape::None);
    CHECK(mge::inputGlyph(actions, input, "Fly").text == "Fly");

    input.setGamepadConnected(0, true, "DualSense Wireless Controller");
    input.beginFrame();
    input.setGamepadButton(0, mge::GamepadButton::South, true);
    CHECK(mge::inputGlyph(actions, input, "Use").symbol == Symbol::Square);
    CHECK(mge::inputGlyph(actions, input, "Map").text == "M"); // It has no other

    input.beginFrame();
    input.setKey(mge::Key::W, true);
    CHECK(mge::inputGlyph(actions, input, "Use").text == "E");

    input.beginFrame();
    input.setTouch(1, 10.0f, 10.0f);
    CHECK(mge::inputGlyph(actions, input, "Use").shape == Shape::Touch);
    CHECK(mge::inputGlyph(actions, input, "Use").text == "Use");
}
