#pragma once

#include <mge/core/Input.h>
#include <mge/core/Module.h>
#include <mge/core/Touch.h>
#include <mge/platform/Window.h>

#include <SDL3/SDL.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace mge {

    // Platform module: creates the window (with title/size from ApplicationConfig) and translates
    // SDL3 events into core input each frame. To render, add a GpuModule afterwards.
    class PlatformModule : public Module {
    public:
        using EventCallback = std::function<void(const SDL_Event&)>;

        const char* name() const override { return "Platform"; }

        bool onInit(Application& app) override;
        void onFrameBegin(Application& app) override;
        void onShutdown(Application& app) override;

        // Current frame input (SDL-independent) and game actions
        InputState& input() { return m_input; }
        const InputState& input() const { return m_input; }
        ActionMap& actions() { return m_actions; }
        const ActionMap& actions() const { return m_actions; }

        // Shortcuts: ActionMap action evaluated against the current input
        bool isActionDown(const std::string& action) const { return m_actions.isDown(m_input, action); }
        bool wasActionPressed(const std::string& action) const {
            return m_actions.wasPressed(m_input, action);
        }
        bool wasActionReleased(const std::string& action) const {
            return m_actions.wasReleased(m_input, action);
        }
        float axis(const std::string& axisName) const { return m_actions.axis(m_input, axisName); }

        // Gamepad rumble (intensities in [0, 1]). Returns false if the slot is not connected.
        bool rumbleGamepad(std::size_t gamepad, float lowFrequency, float highFrequency,
                           std::uint32_t durationMs);

        // To try a game for phones with the mouse: the left button is a finger and, with Ctrl held, there is
        // a second one on the other side of the middle (#536). MGE_MOUSE_TOUCH=1 turns it on, too.
        void setMouseTouch(bool on) { m_mouseTouchOn = on; }
        bool isMouseTouch() const { return m_mouseTouchOn; }

        // Whether the first finger on the screen is also the mouse (it is, until told otherwise), for what
        // was made for a mouse. A game with controls on the screen turns it off: a touch isn't a click there
        void setTouchMovesMouse(bool on);

        // Unicode text input mode (disabled by default; enable when a text field is focused)
        void startTextInput();
        void stopTextInput();
        // Starts or stops it only when that changes: call it every frame with ui.wantsTextInput()
        void setTextInputActive(bool active) {
            if (active != m_textInputActive) active ? startTextInput() : stopTextInput();
        }
        bool isTextInputActive() const { return m_textInputActive; }
        const std::string& textInput() const { return m_input.textInput(); }

        // Locked cursor: hidden, relative motion, and confined to the window (FPS cameras)
        void setCursorLocked(bool locked);
        bool isCursorLocked() const { return m_cursorLocked; }

        // How much of each side of the window the notch, the rounded corners or the bars of a phone take, in
        // the units of the mouse: for ui.begin(). Zero on computers.
        struct SafeArea {
            float left = 0.0f;
            float top = 0.0f;
            float right = 0.0f;
            float bottom = 0.0f;
        };
        SafeArea safeArea() const;

        // Phones: called with true when the player goes to another app, and with false on the way back. The
        // game stops in between, inside of the next onFrameBegin, and the system may close it: save in the
        // first call.
        using BackgroundCallback = std::function<void(bool background)>;
        void setBackgroundCallback(BackgroundCallback callback) {
            m_backgroundCallback = std::move(callback);
        }

        // Raw SDL events for non-input handling (e.g., window resize).
        // Called before updating input.
        void setEventCallback(EventCallback callback) { m_eventCallback = std::move(callback); }

        // Valid between onInit and onShutdown
        Window& getWindow() { return *m_window; }

    private:
        struct GamepadSlot {
            SDL_Gamepad* handle = nullptr;
            SDL_JoystickID id = 0;
        };

        static bool SDLCALL watchEvent(void* self, SDL_Event* event);
        void openGamepad(SDL_JoystickID id);
        void closeGamepad(SDL_JoystickID id);
        std::optional<std::size_t> findGamepadSlot(SDL_JoystickID id) const;

        std::unique_ptr<Window> m_window;
        EventCallback m_eventCallback;
        BackgroundCallback m_backgroundCallback;
        InputState m_input;
        ActionMap m_actions;
        std::array<GamepadSlot, InputState::kMaxGamepads> m_gamepads{};
        bool m_gamepadSubsystemInit = false;
        MouseTouch m_mouseTouch;
        bool m_mouseTouchOn = false;
        bool m_textInputActive = false;
        bool m_cursorLocked = false;
    };
}
