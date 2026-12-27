#include <mge/ui/TouchGamepad.h>

namespace mge::ui {

    bool TouchGamepad::update(Context& ui, InputState& input, const TouchGamepadOptions& options,
                              std::size_t gamepad) {
        m_look = glm::vec2(0.0f);
        const bool wasVisible = m_visible;
        m_visible = input.lastUsedDevice() == InputDevice::Touch;
        if (!m_visible) {
            if (wasVisible) release(input, options, gamepad);
            return false;
        }
        const Rect safe = ui.safeArea();
        const glm::vec2 end = safe.pos + safe.size;
        const glm::vec2 stickSize{safe.size.x * options.stickWidth, safe.size.y * options.stickHeight};
        const glm::vec2 stick =
            ui.touchStick("##touch gamepad", {{safe.pos.x, end.y - stickSize.y}, stickSize}, options.stick);
        input.setGamepadAxis(gamepad, GamepadAxis::LeftX, stick.x);
        input.setGamepadAxis(gamepad, GamepadAxis::LeftY, stick.y);

        for (const TouchGamepadButton& button : options.buttons) {
            const glm::vec2 corner{end.x, button.position.y > 0.0f ? safe.pos.y : end.y};
            const glm::vec2 size(button.size * ui.scale());
            const TouchButton touched =
                ui.touchButton(button.label, {corner + button.position * ui.scale() - size * 0.5f, size});
            const bool down = touched.down || touched.pressed; // A quick tap lasts one frame
            input.setGamepadButton(gamepad, button.button, down);
            input.setGamepadAxis(gamepad, button.axis, down ? 1.0f : 0.0f);
        }
        for (const Touch& touch : input.touches())
            if (!ui.wantsTouch(touch)) m_look += glm::vec2(touch.delta.x, touch.delta.y) / ui.scale();
        return true;
    }

    void TouchGamepad::release(InputState& input, const TouchGamepadOptions& options, std::size_t gamepad) {
        input.setGamepadAxis(gamepad, GamepadAxis::LeftX, 0.0f);
        input.setGamepadAxis(gamepad, GamepadAxis::LeftY, 0.0f);
        for (const TouchGamepadButton& button : options.buttons) {
            input.setGamepadButton(gamepad, button.button, false);
            input.setGamepadAxis(gamepad, button.axis, 0.0f);
        }
    }

} // namespace mge::ui
