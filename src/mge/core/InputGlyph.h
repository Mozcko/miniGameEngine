#pragma once

#include <mge/core/Input.h>

#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace mge {

    // What to show for a control (#548): "Press [E]" with a keyboard, "Press (A)" with a gamepad, or its
    // cross with the one of a PlayStation. ui::Context::glyph draws it.
    //
    //     ui.glyph(inputGlyph(platform.actions(), platform.input(), "Use")); // Of the device used last
    struct InputGlyph {
        enum class Shape : std::uint8_t {
            None, // Nothing is bound to it: `text` is the name of the action
            Key,
            Mouse,    // `symbol` is the button: Left, Right, or None for the one in the middle
            Button,   // A round one of a gamepad
            Shoulder, // And its triggers
            Dpad,     // `symbol` is where
            Stick,    // The same, or None: press it
            Touch     // The screen
        };
        enum class Symbol : std::uint8_t {
            None, // Show the text
            Cross,
            Circle,
            Square,
            Triangle,
            Left,
            Right,
            Up,
            Down
        };
        Shape shape = Shape::None;
        Symbol symbol = Symbol::None;
        std::string text;      // Always, also to put it in a sentence: "E", "Space", "Cross", "Left mouse"
        glm::vec3 color{1.0f}; // Of the symbol or the text, as they are on the gamepad
    };

    enum class GamepadStyle : std::uint8_t {
        Xbox,
        PlayStation,
        Nintendo // A is on the right, and B below
    };
    GamepadStyle gamepadStyle(const std::string& name); // From InputState::gamepadName(). Xbox if unknown

    InputGlyph inputGlyph(const InputBinding& binding, GamepadStyle style = GamepadStyle::Xbox);
    // Of the first control of the action that is on the device used last; if there is none, of the first one
    InputGlyph inputGlyph(const ActionMap& actions, const InputState& input, const std::string& action);
    // The same, with bindings that aren't in an ActionMap
    InputGlyph inputGlyph(const std::vector<InputBinding>& bindings, const InputState& input,
                          const std::string& action);

} // namespace mge
