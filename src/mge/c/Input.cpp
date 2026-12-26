// NOLINTBEGIN(readability-identifier-naming)
#include <mge/c/mge_c_internal.h>

#include <algorithm>
#include <optional>
#include <string>

namespace {

    // Sets the last error when no key or mouse button has this name
    std::optional<mge::InputBinding> parseKeyName(const char* name) {
        std::optional<mge::InputBinding> binding = mge::keyOrMouseFromName(name);
        if (!binding) mge::c_impl::setLastError(std::string("unknown key '") + name + "'");
        return binding;
    }

    // checkType: 0 = down, 1 = pressed, 2 = released
    bool checkKey(mge_app* app, const mge::InputBinding& key, int checkType) {
        const mge::InputState& input = app->input();
        if (checkType == 0) return input.isDown(key);
        return checkType == 1 ? input.wasPressed(key) : input.wasReleased(key);
    }

    bool checkGamepadAction(mge_app* app, const std::string& action, int checkType) {
        const auto it = app->gamepadActionBindings.find(action);
        if (it == app->gamepadActionBindings.end()) return false;
        const mge::InputState& input = app->input();
        for (const auto& binding : it->second) {
            if (checkType == 0 && input.isDown(binding.button, binding.gamepad)) return true;
            if (checkType == 1 && input.wasPressed(binding.button, binding.gamepad)) return true;
            if (checkType == 2 && input.wasReleased(binding.button, binding.gamepad)) return true;
        }
        return false;
    }

    bool checkAction(mge_app* app, const char* action, int checkType) {
        if (!app || !action) return false;
        const auto it = app->actionBindings.find(action);
        if (it != app->actionBindings.end() && checkKey(app, it->second, checkType)) return true;
        return checkGamepadAction(app, action, checkType);
    }

    bool validSlot(int gamepad) {
        return gamepad >= 0 && gamepad < MGE_MAX_GAMEPADS;
    }

    mge::GamepadButton buttonFromName(const char* name) {
        return name ? mge::gamepadButtonFromName(name) : mge::GamepadButton::Count;
    }

    mge::GamepadAxis axisFromName(const char* name) {
        return name ? mge::gamepadAxisFromName(name) : mge::GamepadAxis::Count;
    }

} // namespace

extern "C" {

mge_result mge_input_bind_action(mge_app* app, const char* action, const char* key_name) {
    if (!app || !action || !key_name) return MGE_ERROR_INVALID_ARGUMENT;
    const std::optional<mge::InputBinding> key = parseKeyName(key_name);
    if (!key) return MGE_ERROR_INVALID_ARGUMENT;
    app->actionBindings[action] = *key;
    return MGE_OK;
}

mge_result mge_input_bind_axis(mge_app* app, const char* axis, const char* negative_key,
                               const char* positive_key) {
    if (!app || !axis || !negative_key || !positive_key) return MGE_ERROR_INVALID_ARGUMENT;
    const std::optional<mge::InputBinding> negative = parseKeyName(negative_key);
    const std::optional<mge::InputBinding> positive = parseKeyName(positive_key);
    if (!negative || !positive) return MGE_ERROR_INVALID_ARGUMENT;
    app->axisBindings[axis] = {*negative, *positive};
    return MGE_OK;
}

bool mge_input_is_action_pressed(mge_app* app, const char* action) {
    return checkAction(app, action, 1);
}

bool mge_input_is_action_down(mge_app* app, const char* action) {
    return checkAction(app, action, 0);
}

bool mge_input_is_action_released(mge_app* app, const char* action) {
    return checkAction(app, action, 2);
}

float mge_input_get_axis(mge_app* app, const char* axis) {
    if (!app || !axis) return 0.0f;
    float val = 0.0f;
    auto it = app->axisBindings.find(axis);
    if (it != app->axisBindings.end()) {
        if (app->input().isDown(it->second.positive)) val += 1.0f;
        if (app->input().isDown(it->second.negative)) val -= 1.0f;
    }
    const auto padIt = app->gamepadAxisBindings.find(axis);
    if (padIt != app->gamepadAxisBindings.end()) {
        for (const auto& binding : padIt->second) {
            val += app->input().gamepadAxis(binding.axis, binding.gamepad) * binding.scale;
        }
    }
    return std::clamp(val, -1.0f, 1.0f);
}

void mge_input_mouse_delta(mge_app* app, float* dx, float* dy) {
    const mge::Vec2f delta = app ? app->input().mouseDelta() : mge::Vec2f{};
    if (dx) *dx = delta.x;
    if (dy) *dy = delta.y;
}

void mge_input_set_cursor_lock(mge_app* app, bool locked) {
    if (!app || !app->platform) return;
    app->platform->setCursorLocked(locked);
}

void mge_test_inject_key(mge_app* app, const char* key_name, bool down) {
    if (!app || !key_name) return;
    if (const std::optional<mge::InputBinding> key = parseKeyName(key_name)) app->input().setDown(*key, down);
}

int mge_input_gamepad_count(mge_app* app) {
    return app ? static_cast<int>(app->input().connectedGamepadCount()) : 0;
}

bool mge_input_gamepad_connected(mge_app* app, int gamepad) {
    return app && validSlot(gamepad) && app->input().isGamepadConnected(static_cast<std::size_t>(gamepad));
}

const char* mge_input_gamepad_name(mge_app* app, int gamepad) {
    if (!app || !validSlot(gamepad)) return "";
    return app->input().gamepadName(static_cast<std::size_t>(gamepad)).c_str();
}

bool mge_input_gamepad_button_down(mge_app* app, int gamepad, const char* button) {
    if (!app || !validSlot(gamepad)) return false;
    return app->input().isDown(buttonFromName(button), static_cast<std::size_t>(gamepad));
}

bool mge_input_gamepad_button_pressed(mge_app* app, int gamepad, const char* button) {
    if (!app || !validSlot(gamepad)) return false;
    return app->input().wasPressed(buttonFromName(button), static_cast<std::size_t>(gamepad));
}

bool mge_input_gamepad_button_released(mge_app* app, int gamepad, const char* button) {
    if (!app || !validSlot(gamepad)) return false;
    return app->input().wasReleased(buttonFromName(button), static_cast<std::size_t>(gamepad));
}

float mge_input_gamepad_axis(mge_app* app, int gamepad, const char* axis) {
    if (!app || !validSlot(gamepad)) return 0.0f;
    return app->input().gamepadAxis(axisFromName(axis), static_cast<std::size_t>(gamepad));
}

void mge_input_gamepad_stick(mge_app* app, int gamepad, bool left, float* x, float* y) {
    mge::Vec2f stick;
    if (app && validSlot(gamepad)) stick = app->input().gamepadStick(left, static_cast<std::size_t>(gamepad));
    if (x) *x = stick.x;
    if (y) *y = stick.y;
}

bool mge_input_gamepad_rumble(mge_app* app, int gamepad, float low_frequency, float high_frequency,
                              uint32_t duration_ms) {
    if (!app || !app->platform || !validSlot(gamepad)) return false;
    return app->platform->rumbleGamepad(static_cast<std::size_t>(gamepad), low_frequency, high_frequency,
                                        duration_ms);
}

mge_input_device mge_input_last_device(mge_app* app) {
    switch (app ? app->input().lastUsedDevice() : mge::InputDevice::KeyboardMouse) {
    case mge::InputDevice::KeyboardMouse: break;
    case mge::InputDevice::Gamepad: return MGE_INPUT_DEVICE_GAMEPAD;
    case mge::InputDevice::Touch: return MGE_INPUT_DEVICE_TOUCH;
    }
    return MGE_INPUT_DEVICE_KEYBOARD_MOUSE;
}

int mge_input_last_gamepad(mge_app* app) {
    return app ? static_cast<int>(app->input().lastUsedGamepad()) : 0;
}

mge_result mge_input_bind_action_gamepad(mge_app* app, const char* action, int gamepad, const char* button) {
    if (!app || !action || !validSlot(gamepad)) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::GamepadButton parsed = buttonFromName(button);
    if (parsed == mge::GamepadButton::Count) {
        mge::c_impl::setLastError(std::string("unknown gamepad button '") + (button ? button : "") + "'");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    app->gamepadActionBindings[action].push_back({static_cast<std::size_t>(gamepad), parsed});
    return MGE_OK;
}

mge_result mge_input_bind_axis_gamepad(mge_app* app, const char* axis, int gamepad, const char* gamepad_axis,
                                       float scale) {
    if (!app || !axis || !validSlot(gamepad)) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::GamepadAxis parsed = axisFromName(gamepad_axis);
    if (parsed == mge::GamepadAxis::Count) {
        mge::c_impl::setLastError(std::string("unknown gamepad axis '") + (gamepad_axis ? gamepad_axis : "") +
                                  "'");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    app->gamepadAxisBindings[axis].push_back({static_cast<std::size_t>(gamepad), parsed, scale});
    return MGE_OK;
}

void mge_test_inject_gamepad(mge_app* app, int gamepad, bool connected, const char* name) {
    if (!app || !validSlot(gamepad)) return;
    app->input().setGamepadConnected(static_cast<std::size_t>(gamepad), connected, name ? name : "");
}

void mge_test_inject_gamepad_button(mge_app* app, int gamepad, const char* button, bool down) {
    if (!app || !validSlot(gamepad)) return;
    app->input().setGamepadButton(static_cast<std::size_t>(gamepad), buttonFromName(button), down);
}

void mge_test_inject_gamepad_axis(mge_app* app, int gamepad, const char* axis, float value) {
    if (!app || !validSlot(gamepad)) return;
    app->input().setGamepadAxis(static_cast<std::size_t>(gamepad), axisFromName(axis), value);
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
