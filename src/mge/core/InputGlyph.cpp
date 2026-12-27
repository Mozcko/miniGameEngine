#include <mge/core/InputGlyph.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <string_view>
#include <vector>

namespace mge {

    namespace {
        using Shape = InputGlyph::Shape;
        using Symbol = InputGlyph::Symbol;

        const glm::vec3 kWhite(1.0f);
        const glm::vec3 kGreen(0.45f, 0.85f, 0.4f);
        const glm::vec3 kRed(0.95f, 0.4f, 0.38f);
        const glm::vec3 kBlue(0.45f, 0.65f, 1.0f);
        const glm::vec3 kYellow(1.0f, 0.82f, 0.3f);
        const glm::vec3 kPink(0.95f, 0.6f, 0.8f);
        const glm::vec3 kTeal(0.35f, 0.85f, 0.75f);

        InputGlyph keyGlyph(Key key) {
            InputGlyph glyph;
            glyph.shape = Shape::Key;
            glyph.text = keyName(key);
            switch (key) {
            case Key::Unknown: glyph.shape = Shape::None; break;
            case Key::Left: glyph.symbol = Symbol::Left; break;
            case Key::Right: glyph.symbol = Symbol::Right; break;
            case Key::Up: glyph.symbol = Symbol::Up; break;
            case Key::Down: glyph.symbol = Symbol::Down; break;
            case Key::Escape: glyph.text = "Esc"; break;
            case Key::LeftShift:
            case Key::RightShift: glyph.text = "Shift"; break;
            case Key::LeftCtrl:
            case Key::RightCtrl: glyph.text = "Ctrl"; break;
            case Key::LeftAlt:
            case Key::RightAlt: glyph.text = "Alt"; break;
            default:
                if (key >= Key::Num0 && key <= Key::Num9)
                    glyph.text = std::string(1, char('0' + int(key) - int(Key::Num0)));
                break;
            }
            return glyph;
        }

        InputGlyph mouseGlyph(MouseButton button) {
            switch (button) {
            case MouseButton::Left: return {Shape::Mouse, Symbol::Left, "Left mouse", kWhite};
            case MouseButton::Right: return {Shape::Mouse, Symbol::Right, "Right mouse", kWhite};
            case MouseButton::Middle: return {Shape::Mouse, Symbol::None, "Middle mouse", kWhite};
            case MouseButton::X1: return {Shape::Key, Symbol::None, "Mouse 4", kWhite};
            case MouseButton::X2: return {Shape::Key, Symbol::None, "Mouse 5", kWhite};
            case MouseButton::Count: break;
            }
            return {};
        }

        InputGlyph buttonGlyph(GamepadButton button, GamepadStyle style) {
            const bool sony = style == GamepadStyle::PlayStation, nintendo = style == GamepadStyle::Nintendo;
            const auto face = [&](const InputGlyph& xbox, const InputGlyph& playStation, const char* other) {
                return sony       ? playStation
                       : nintendo ? InputGlyph{Shape::Button, Symbol::None, other, kWhite}
                                  : xbox;
            };
            const auto named = [&](Shape shape, const char* xbox, const char* playStation,
                                   const char* other) {
                return InputGlyph{shape, Symbol::None, sony ? playStation : nintendo ? other : xbox, kWhite};
            };
            switch (button) {
            case GamepadButton::South:
                return face({Shape::Button, Symbol::None, "A", kGreen},
                            {Shape::Button, Symbol::Cross, "Cross", kBlue}, "B");
            case GamepadButton::East:
                return face({Shape::Button, Symbol::None, "B", kRed},
                            {Shape::Button, Symbol::Circle, "Circle", kRed}, "A");
            case GamepadButton::West:
                return face({Shape::Button, Symbol::None, "X", kBlue},
                            {Shape::Button, Symbol::Square, "Square", kPink}, "Y");
            case GamepadButton::North:
                return face({Shape::Button, Symbol::None, "Y", kYellow},
                            {Shape::Button, Symbol::Triangle, "Triangle", kTeal}, "X");
            case GamepadButton::Back: return named(Shape::Shoulder, "View", "Create", "-");
            case GamepadButton::Guide: return named(Shape::Button, "Xbox", "PS", "Home");
            case GamepadButton::Start: return named(Shape::Shoulder, "Menu", "Options", "+");
            case GamepadButton::LeftStick: return named(Shape::Stick, "LS", "L3", "L");
            case GamepadButton::RightStick: return named(Shape::Stick, "RS", "R3", "R");
            case GamepadButton::LeftShoulder: return named(Shape::Shoulder, "LB", "L1", "L");
            case GamepadButton::RightShoulder: return named(Shape::Shoulder, "RB", "R1", "R");
            case GamepadButton::DpadUp: return {Shape::Dpad, Symbol::Up, "Up", kWhite};
            case GamepadButton::DpadDown: return {Shape::Dpad, Symbol::Down, "Down", kWhite};
            case GamepadButton::DpadLeft: return {Shape::Dpad, Symbol::Left, "Left", kWhite};
            case GamepadButton::DpadRight: return {Shape::Dpad, Symbol::Right, "Right", kWhite};
            case GamepadButton::Count: break;
            }
            return {};
        }
    } // namespace

    GamepadStyle gamepadStyle(const std::string& name) {
        std::string lower = name;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const auto has = [&](std::string_view word) { return lower.find(word) != std::string::npos; };
        // "Wireless Controller" is what the ones of PS4 and PS5 say, and also a part of the names of others
        if (has("playstation") || has("dualsense") || has("dualshock") || has("sony") || has("ps3") ||
            has("ps4") || has("ps5") || lower == "wireless controller")
            return GamepadStyle::PlayStation;
        if (has("nintendo") || has("switch") || has("joy-con") || lower == "pro controller")
            return GamepadStyle::Nintendo;
        return GamepadStyle::Xbox;
    }

    InputGlyph inputGlyph(const InputBinding& binding, GamepadStyle style) {
        switch (binding.type) {
        case InputBindingType::Key: return keyGlyph(binding.key);
        case InputBindingType::MouseButton: return mouseGlyph(binding.mouseButton);
        case InputBindingType::GamepadButton: return buttonGlyph(binding.gamepadButton, style);
        }
        return {};
    }

    InputGlyph inputGlyph(const ActionMap& actions, const InputState& input, const std::string& action) {
        return inputGlyph(actions.bindingsFor(action), input, action);
    }

    InputGlyph inputGlyph(const std::vector<InputBinding>& bindings, const InputState& input,
                          const std::string& action) {
        const InputDevice device = input.lastUsedDevice();
        if (device == InputDevice::Touch) return {Shape::Touch, Symbol::None, action, kWhite};
        const bool gamepad = device == InputDevice::Gamepad;
        const auto own = std::find_if(bindings.begin(), bindings.end(), [&](const InputBinding& binding) {
            return (binding.type == InputBindingType::GamepadButton) == gamepad;
        });
        const auto shown = own != bindings.end() ? own : bindings.begin();
        InputGlyph glyph;
        if (shown != bindings.end())
            glyph = inputGlyph(*shown, gamepadStyle(input.gamepadName(shown->gamepad)));
        if (glyph.shape == Shape::None) glyph.text = action;
        return glyph;
    }

} // namespace mge
