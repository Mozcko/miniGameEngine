// A gamepad on the screen (#387): touches → the gamepad of InputState → the actions of the game
#include <doctest/doctest.h>
#include <mge/ui/TouchGamepad.h>

#include <algorithm>

using namespace mge;
using namespace mge::ui;

namespace {
    const glm::vec2 kScreen{800.0f, 600.0f};

    struct Game {
        InputState input;
        Context ui;
        TouchGamepad pad;
        TouchGamepadOptions options;
        Insets notch;

        template <typename Fingers> bool frame(Fingers fingers) {
            input.beginFrame();
            fingers(input);
            ui.begin(kScreen, uiInputFrom(input), notch);
            const bool there = pad.update(ui, input, options);
            ui.end();
            return there;
        }
        bool frame() {
            return frame([](InputState&) {});
        }
    };
}

TEST_CASE("UI touch gamepad: the fingers are a stick and buttons, and the rest looks around") {
    Game game;
    CHECK_FALSE(game.frame()); // Nobody has touched the screen
    CHECK(game.ui.drawList().empty());

    CHECK(game.frame([](InputState& in) {
        in.setTouch(1, 200, 400);
        in.setTouch(2, 690, 540); // A: 110 and 60 from the corner
        in.setTouch(3, 500, 200);
    }));
    CHECK(game.input.wasPressed(GamepadButton::South));
    CHECK_FALSE(game.input.isDown(GamepadButton::East));
    CHECK(game.pad.look() == glm::vec2(0.0f));

    ActionMap actions;
    actions.bind("Jump", GamepadButton::South);
    actions.bindAxis("Right", GamepadAxis::LeftX);
    CHECK(actions.wasPressed(game.input, "Jump"));

    game.frame([](InputState& in) {
        in.setTouch(1, 260, 400);
        in.setTouch(3, 510, 180);
    });
    CHECK(game.input.gamepadAxisRaw(GamepadAxis::LeftX) == doctest::Approx(1.0f));
    CHECK(actions.axis(game.input, "Right") == doctest::Approx(1.0f));
    CHECK(game.input.isDown(GamepadButton::South));
    CHECK_FALSE(game.input.wasPressed(GamepadButton::South));
    CHECK(game.pad.look() == glm::vec2(10.0f, -20.0f)); // Neither the stick nor the button
    CHECK(game.input.lastUsedDevice() == InputDevice::Touch);

    game.frame([](InputState& in) {
        in.endTouch(1);
        in.endTouch(2);
        in.endTouch(3);
    });
    CHECK(game.input.wasReleased(GamepadButton::South));
    CHECK(game.input.gamepadAxisRaw(GamepadAxis::LeftX) == 0.0f);
    CHECK(game.frame()); // It stays on the screen
    CHECK(game.input.lastUsedDevice() == InputDevice::Touch);
}

TEST_CASE("UI touch gamepad: a quick tap is a press, and a button can push a trigger") {
    Game game;
    game.options.buttons = {{GamepadButton::Count, "Gas", {-50.0f, 50.0f}, 64.0f, GamepadAxis::RightTrigger}};
    game.notch = {0.0f, 20.0f, 100.0f, 0.0f};
    game.frame([](InputState& in) {
        in.setTouch(1, 650, 70); // From the top right corner, and out of the notch
        in.endTouch(1);
    });
    CHECK(game.input.gamepadAxisRaw(GamepadAxis::RightTrigger) == 1.0f);
    game.frame();
    CHECK(game.input.gamepadAxisRaw(GamepadAxis::RightTrigger) == 0.0f);

    game.ui.setScale(2.0f); // Larger, and farther from the corner
    game.frame([](InputState& in) { in.setTouch(2, 600, 120); });
    CHECK(game.input.gamepadAxisRaw(GamepadAxis::RightTrigger) == 1.0f);
    game.frame([](InputState& in) { in.setTouch(3, 400, 300); });
    game.frame([](InputState& in) { in.setTouch(3, 420, 300); });
    CHECK(game.pad.look() == glm::vec2(10.0f, 0.0f));
}

TEST_CASE("UI touch gamepad: it goes away with a key or a real gamepad, and lets go") {
    Game game;
    game.frame([](InputState& in) {
        in.setTouch(1, 200, 400);
        in.setTouch(2, 690, 540);
    });
    game.frame([](InputState& in) { in.setTouch(1, 260, 400); });
    CHECK(game.input.isDown(GamepadButton::South));
    CHECK_FALSE(game.frame([](InputState& in) { in.setKey(Key::W, true); }));
    CHECK_FALSE(game.input.isDown(GamepadButton::South));
    CHECK(game.input.gamepadAxisRaw(GamepadAxis::LeftX) == 0.0f);
    CHECK(game.ui.drawList().empty());

    game.frame([](InputState& in) {
        in.endTouch(1);
        in.endTouch(2);
    });
    CHECK_FALSE(game.frame([](InputState& in) { in.setGamepadButton(1, GamepadButton::East, true); }));
    CHECK(game.input.lastUsedDevice() == InputDevice::Gamepad);

    // What a phone starts with
    game.input.setLastUsedDevice(InputDevice::Touch);
    CHECK(game.frame());
}
