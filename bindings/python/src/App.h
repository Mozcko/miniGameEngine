#pragma once

#include "Common.h"
#include "Ecs.h"
#include "Models.h"
#include "Particles.h"
#include "Render.h"
#include "RenderSetup.h"
#include "Ui.h"

#include <mge/core/Replay.h>
#include <mge/core/Touch.h>
#include <mge/gameplay/Abilities.h>
#include <mge/gameplay/Inventory.h>
#include <mge/gameplay/Quests.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace mge::python {

    class PyAudio;
    class PySequence;
    class PyVideo; // Videos.cpp

    class InputState {
    public:
        using KeyArg = std::variant<mge::Key, mge::MouseButton, std::string>;
        using MouseArg = std::variant<mge::MouseButton, int>;

        explicit InputState(PyApplication* app) : m_app(app) {}

        void bindAction(const std::string& action, const KeyArg& key);
        void bindAxis(const std::string& axis, const KeyArg& negative, const KeyArg& positive);

        bool isActionDown(const std::string& action) const;
        mge::InputGlyph glyph(const std::string& action) const;
        bool isActionPressed(const std::string& action) const;
        bool isActionReleased(const std::string& action) const;
        float getAxis(const std::string& axis) const;

        bool isKeyDown(const KeyArg& key) const;
        bool isKeyPressed(const KeyArg& key) const;
        bool isKeyReleased(const KeyArg& key) const;

        glm::vec2 mousePos() const;
        glm::vec2 mouseDelta() const;

        bool isMouseDown(const MouseArg& button) const;
        bool isMousePressed(const MouseArg& button) const;
        bool isMouseReleased(const MouseArg& button) const;

        void setRelativeMouse(bool locked);
        bool isRelativeMouse() const;

        void injectKey(const KeyArg& key, bool down);

        // Gamepad (#206): state with deadzones, bindings by name, rumble, last used device
        int gamepadCount() const;
        bool gamepadConnected(int gamepad) const;
        std::string gamepadName(int gamepad) const;
        bool gamepadButtonDown(int gamepad, const std::string& button) const;
        bool gamepadButtonPressed(int gamepad, const std::string& button) const;
        bool gamepadButtonReleased(int gamepad, const std::string& button) const;
        float gamepadAxis(int gamepad, const std::string& axis) const;
        glm::vec2 gamepadStick(int gamepad, bool left) const;
        bool rumble(int gamepad, float lowFrequency, float highFrequency, std::uint32_t durationMs);
        std::string lastDevice() const; // "keyboard_mouse" or "gamepad"
        int lastGamepad() const;
        void bindActionGamepad(const std::string& action, int gamepad, const std::string& button);
        void bindAxisGamepad(const std::string& axis, int gamepad, const std::string& gamepadAxis,
                             float scale);
        void injectText(const std::string& text);
        void injectGamepad(int gamepad, bool connected, const std::string& name);
        void injectGamepadButton(int gamepad, const std::string& button, bool down);
        void injectGamepadAxis(int gamepad, const std::string& axis, float value);
        void injectTouch(std::uint64_t id, float x, float y, bool down);
        void setMouseTouch(bool on);
        mge::Gestures& gestures() { return m_gestures; }
        void updateGestures(float dt); // Before on_update; headless, after it

        // Starts the next input frame when there is no platform module (headless)
        void endFrame(float dt);
        // The engine state behind it: the platform module's, or a headless one fed by the inject_* methods
        mge::InputState& state();
        const mge::InputState& state() const;

    private:
        PyApplication* m_app = nullptr;
        std::unordered_map<std::string, mge::InputBinding> m_actionBindings;
        struct AxisBinding {
            mge::InputBinding negative;
            mge::InputBinding positive;
        };
        std::unordered_map<std::string, AxisBinding> m_axisBindings;
        struct GamepadButtonBinding {
            std::size_t gamepad = 0;
            mge::GamepadButton button = mge::GamepadButton::South;
        };
        struct GamepadAxisBinding {
            std::size_t gamepad = 0;
            mge::GamepadAxis axis = mge::GamepadAxis::LeftX;
            float scale = 1.0f;
        };
        std::unordered_map<std::string, std::vector<GamepadButtonBinding>> m_gamepadActions;
        std::unordered_map<std::string, std::vector<GamepadAxisBinding>> m_gamepadAxes;
        mge::InputState m_headless;
        mge::Gestures m_gestures;
        bool gamepadAction(const std::string& action, int checkType) const;
    };

    // Application.abilities (#514, Abilities.cpp)
    struct PyAbilities {
        PyApplication* app;
        std::unique_ptr<mge::AbilitySystem> system;

        explicit PyAbilities(PyApplication* owner);
        ~PyAbilities();
        void update(float dt);
    };

    // Application.items (#515, Items.cpp)
    struct PyItems {
        PyApplication* app;
        std::unique_ptr<mge::ItemSystem> system;

        explicit PyItems(PyApplication* owner);
        ~PyItems();
        void update();
    };

    // Application.replay (#537, Replays.cpp)
    struct PyReplay {
        PyApplication* app;
        std::optional<mge::StateHash> state; // What add_state() got this frame
        mge::Replay& replay() const;
    };

    class PyApplication : public mge::Application {
    public:
        NB_TRAMPOLINE(mge::Application, 5);

        PyApplication(const std::string& title = "miniGameEngine", int width = 1280, int height = 720,
                      bool headless = false, int modules = 15, int tickRate = 60, int maxFrames = 0,
                      bool vsync = true);
        PyApplication(const mge::ApplicationConfig& config, uint32_t moduleFlags);
        ~PyApplication() override;

        bool onInit() override;
        void onFixedUpdate(float fixedDt) override;
        void onUpdate(float dt) override;
        void onRender() override;
        void onShutdown() override;

        void setManualClock(double autoStep = 1.0 / 60.0);

        PyRenderer& renderer() { return m_renderer; }
        PyWorld& world() { return *m_pyWorld; }
        PyAudio& audio() { return *m_pyAudio; }
        InputState& input() { return m_input; }

        mge::PlatformModule* platform() const { return m_platform; }
        mge::GpuModule* gpu() const { return m_gpu; }
        mge::AudioModule* audioModule() const { return m_audioModule; }

        mge::Renderer2D* uiRenderer() const { return m_uiRenderer.get(); }
        PyScenePass& scene() { return m_scene; } // Camera, lighting, draws of the 3D pass
        PyModels& models() { return m_models; }
        PyParticles& particles() { return m_particles; }
        PyUi& ui() { return m_ui; }
        PySubtitles& subtitles() { return m_subtitles; }
        PyAbilities& abilities() { // Created on first use
            if (!m_abilities) m_abilities = std::make_unique<PyAbilities>(this);
            return *m_abilities;
        }
        PyReplay& replays() { return m_replays; }
        PyItems& items() { // The same
            if (!m_items) m_items = std::make_unique<PyItems>(this);
            return *m_items;
        }
        mge::QuestLog& quests() { // The same (#516, Quests.cpp)
            if (!m_quests) m_quests = std::make_unique<mge::QuestLog>(&events());
            return *m_quests;
        }

        static PyApplication* activeApp();

        // Sequences (Fx.cpp) advanced after on_update; detached when the app goes away
        void addSequence(PySequence* sequence) { m_sequences.push_back(sequence); }
        void removeSequence(PySequence* sequence);
        void updateSequences(float dt);
        // Videos (Videos.cpp), closed when the app goes away
        void addVideo(PyVideo* video) { m_videos.push_back(video); }
        void removeVideo(PyVideo* video);
        void closeVideos();
        // First exception raised by a tween, sequence or event callback: stops the app, run() raises it
        void setCallbackError(nanobind::python_error& error);
        void raisePendingCallbackError();

    private:
        uint32_t m_moduleFlags = 0;
        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audioModule = nullptr;

        std::unique_ptr<mge::Renderer2D> m_uiRenderer;
        PyScenePass m_scene{this};
        PyModels m_models{this};
        PyParticles m_particles{this};
        PyUi m_ui{this};
        PySubtitles m_subtitles{this};
        std::unique_ptr<PyAbilities> m_abilities;
        std::unique_ptr<PyItems> m_items;
        PyReplay m_replays{this, {}};
        std::unique_ptr<mge::QuestLog> m_quests;

        PyRenderer m_renderer{this};
        InputState m_input{this};
        std::unique_ptr<PyWorld> m_pyWorld;
        std::unique_ptr<PyAudio> m_pyAudio;
        std::vector<PySequence*> m_sequences;
        std::vector<PyVideo*> m_videos;
        std::unique_ptr<nanobind::python_error> m_callbackError;
    };

    // Adds the asset loading members to Application (RenderSetup.cpp)
    void addAssetMethods(nanobind::class_<mge::Application, PyApplication>& cls);

} // namespace mge::python
