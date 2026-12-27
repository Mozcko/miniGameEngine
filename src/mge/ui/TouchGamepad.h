#pragma once

#include <mge/core/Input.h>
#include <mge/ui/Ui.h>

#include <glm/glm.hpp>

#include <string>
#include <vector>

// A gamepad drawn on the screen of a phone (#387): what the thumbs do goes to a gamepad of InputState, so the
// actions that a game has for a gamepad work without one.
//
//     ui.begin(screen, uiInputFrom(platform->input()));          // At the start of the update
//     m_pad.update(ui, platform->input());                       // Before asking for the actions
//     controller.look(m_pad.look().x * 0.2f, -m_pad.look().y * 0.2f);
//     ui.end();                                                  // Its draw list is for the frame that comes
namespace mge::ui {

    struct TouchGamepadButton {
        GamepadButton button = GamepadButton::South; // Count = none
        std::string label;                           // With "##x" after it if another one says the same
        // Its middle, from the bottom right corner of the safe area (the top right one with a positive y),
        // and its diameter: × the scale of the UI
        glm::vec2 position{-80.0f, -80.0f};
        float size = 64.0f;
        GamepadAxis axis = GamepadAxis::Count; // Also fully pushes this one, such as a trigger
    };

    struct TouchGamepadOptions {
        std::vector<TouchGamepadButton> buttons = {
            {GamepadButton::South, "A", {-110.0f, -60.0f}},
            {GamepadButton::East, "B", {-50.0f, -120.0f}},
            {GamepadButton::West, "X", {-170.0f, -120.0f}},
            {GamepadButton::North, "Y", {-110.0f, -180.0f}},
        };
        TouchStickOptions stick;  // The left one, where the thumb lands
        float stickWidth = 0.4f;  // Part of the screen, from the left…
        float stickHeight = 0.7f; // …and from the bottom
    };

    class TouchGamepad {
    public:
        // Between ui.begin and ui.end. Draws nothing until a finger touches the screen, nor after a key, a
        // mouse or a real gamepad: then it lets go of everything. Returns whether it is there.
        bool update(Context& ui, InputState& input, const TouchGamepadOptions& options = {},
                    std::size_t gamepad = 0);
        bool visible() const { return m_visible; }
        // How far the fingers moved this frame, those that aren't on the controls: to look around. In units
        // of the UI (its scale already taken off), y pointing down
        glm::vec2 look() const { return m_look; }

    private:
        void release(InputState& input, const TouchGamepadOptions& options, std::size_t gamepad);

        glm::vec2 m_look{0.0f};
        bool m_visible = false;
    };

} // namespace mge::ui
