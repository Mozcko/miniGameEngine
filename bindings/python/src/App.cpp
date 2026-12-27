#include "App.h"
#include "Fx.h"
#include "Audio.h"

#include <mge/gameplay/Attributes.h>
#include <mge/core/Clock.h>

#include <nanobind/stl/optional.h>
#include <nanobind/stl/variant.h>

#include <algorithm>
#include <optional>
#include <string>

namespace mge::python {

    namespace {

        PyApplication* sActiveApp = nullptr;

        // A mge.Key, a mge.MouseButton or a name
        mge::InputBinding toBinding(const InputState::KeyArg& key) {
            if (const auto* k = std::get_if<mge::Key>(&key)) return mge::InputBinding::fromKey(*k);
            if (const auto* b = std::get_if<mge::MouseButton>(&key)) return mge::InputBinding::fromMouse(*b);
            const std::string& name = std::get<std::string>(key);
            const std::optional<mge::InputBinding> binding = mge::keyOrMouseFromName(name);
            if (!binding) throw nanobind::value_error(("unknown key '" + name + "'").c_str());
            return *binding;
        }

        // "LeftShift" → "LEFT_SHIFT"
        std::string upperSnakeName(const std::string& name) {
            std::string out;
            for (const char c : name) {
                const bool upper = c >= 'A' && c <= 'Z';
                if (upper && !out.empty()) out += '_';
                out += c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
            }
            return out;
        }

        mge::MouseButton toMouseButton(const InputState::MouseArg& button) {
            if (const auto* b = std::get_if<mge::MouseButton>(&button)) return *b;
            const int i = std::get<int>(button);
            if (i < 0 || i >= static_cast<int>(mge::MouseButton::Count))
                throw nanobind::value_error("mouse buttons are 0 (left), 1 (middle), 2 (right), 3 and 4");
            return static_cast<mge::MouseButton>(i);
        }

    } // namespace

    PyApplication* PyApplication::activeApp() {
        return sActiveApp;
    }

    // --- InputState ---
    void InputState::bindAction(const std::string& action, const KeyArg& key) {
        m_actionBindings[action] = toBinding(key);
    }

    void InputState::bindAxis(const std::string& axis, const KeyArg& negative, const KeyArg& positive) {
        m_axisBindings[axis] = {toBinding(negative), toBinding(positive)};
    }

    mge::InputGlyph InputState::glyph(const std::string& action) const {
        std::vector<mge::InputBinding> bindings;
        if (const auto key = m_actionBindings.find(action); key != m_actionBindings.end())
            bindings.push_back(key->second);
        if (const auto pad = m_gamepadActions.find(action); pad != m_gamepadActions.end())
            for (const GamepadButtonBinding& bound : pad->second)
                bindings.push_back(mge::InputBinding::fromGamepad(bound.button, bound.gamepad));
        return mge::inputGlyph(bindings, state(), action);
    }

    bool InputState::isActionDown(const std::string& action) const {
        const auto it = m_actionBindings.find(action);
        return (it != m_actionBindings.end() && state().isDown(it->second)) || gamepadAction(action, 0);
    }

    bool InputState::isActionPressed(const std::string& action) const {
        const auto it = m_actionBindings.find(action);
        return (it != m_actionBindings.end() && state().wasPressed(it->second)) || gamepadAction(action, 1);
    }

    bool InputState::isActionReleased(const std::string& action) const {
        const auto it = m_actionBindings.find(action);
        return (it != m_actionBindings.end() && state().wasReleased(it->second)) || gamepadAction(action, 2);
    }

    float InputState::getAxis(const std::string& axis) const {
        float value = 0.0f;
        const auto it = m_axisBindings.find(axis);
        if (it != m_axisBindings.end()) {
            if (state().isDown(it->second.positive)) value += 1.0f;
            if (state().isDown(it->second.negative)) value -= 1.0f;
        }
        const auto padIt = m_gamepadAxes.find(axis);
        if (padIt != m_gamepadAxes.end()) {
            for (const GamepadAxisBinding& b : padIt->second)
                value += state().gamepadAxis(b.axis, b.gamepad) * b.scale;
        }
        return std::clamp(value, -1.0f, 1.0f);
    }

    // --- Gamepad ---
    namespace {
        std::size_t checkedSlot(int gamepad) {
            if (gamepad < 0 || gamepad >= static_cast<int>(mge::InputState::kMaxGamepads))
                throw nanobind::index_error("gamepad slot must be in 0..3");
            return static_cast<std::size_t>(gamepad);
        }
        mge::GamepadButton checkedButton(const std::string& name) {
            const mge::GamepadButton button = mge::gamepadButtonFromName(name);
            if (button == mge::GamepadButton::Count)
                throw nanobind::value_error(("unknown gamepad button '" + name + "'").c_str());
            return button;
        }
        mge::GamepadAxis checkedAxis(const std::string& name) {
            const mge::GamepadAxis axis = mge::gamepadAxisFromName(name);
            if (axis == mge::GamepadAxis::Count)
                throw nanobind::value_error(("unknown gamepad axis '" + name + "'").c_str());
            return axis;
        }
    }

    mge::InputState& InputState::state() {
        return (m_app && m_app->platform()) ? m_app->platform()->input() : m_headless;
    }
    const mge::InputState& InputState::state() const {
        return (m_app && m_app->platform()) ? m_app->platform()->input() : m_headless;
    }

    bool InputState::gamepadAction(const std::string& action, int checkType) const {
        auto it = m_gamepadActions.find(action);
        if (it == m_gamepadActions.end()) return false;
        for (const GamepadButtonBinding& b : it->second) {
            if (checkType == 0 && state().isDown(b.button, b.gamepad)) return true;
            if (checkType == 1 && state().wasPressed(b.button, b.gamepad)) return true;
            if (checkType == 2 && state().wasReleased(b.button, b.gamepad)) return true;
        }
        return false;
    }

    int InputState::gamepadCount() const {
        return static_cast<int>(state().connectedGamepadCount());
    }
    bool InputState::gamepadConnected(int gamepad) const {
        return state().isGamepadConnected(checkedSlot(gamepad));
    }
    std::string InputState::gamepadName(int gamepad) const {
        return state().gamepadName(checkedSlot(gamepad));
    }
    bool InputState::gamepadButtonDown(int gamepad, const std::string& button) const {
        return state().isDown(checkedButton(button), checkedSlot(gamepad));
    }
    bool InputState::gamepadButtonPressed(int gamepad, const std::string& button) const {
        return state().wasPressed(checkedButton(button), checkedSlot(gamepad));
    }
    bool InputState::gamepadButtonReleased(int gamepad, const std::string& button) const {
        return state().wasReleased(checkedButton(button), checkedSlot(gamepad));
    }
    float InputState::gamepadAxis(int gamepad, const std::string& axis) const {
        return state().gamepadAxis(checkedAxis(axis), checkedSlot(gamepad));
    }
    glm::vec2 InputState::gamepadStick(int gamepad, bool left) const {
        const mge::Vec2f stick = state().gamepadStick(left, checkedSlot(gamepad));
        return {stick.x, stick.y};
    }
    bool InputState::rumble(int gamepad, float lowFrequency, float highFrequency, std::uint32_t durationMs) {
        const std::size_t slot = checkedSlot(gamepad);
        if (!m_app || !m_app->platform()) return false;
        return m_app->platform()->rumbleGamepad(slot, lowFrequency, highFrequency, durationMs);
    }
    std::string InputState::lastDevice() const {
        switch (state().lastUsedDevice()) {
        case mge::InputDevice::KeyboardMouse: break;
        case mge::InputDevice::Gamepad: return "gamepad";
        case mge::InputDevice::Touch: return "touch";
        }
        return "keyboard_mouse";
    }
    int InputState::lastGamepad() const {
        return static_cast<int>(state().lastUsedGamepad());
    }
    void InputState::bindActionGamepad(const std::string& action, int gamepad, const std::string& button) {
        m_gamepadActions[action].push_back({checkedSlot(gamepad), checkedButton(button)});
    }
    void InputState::bindAxisGamepad(const std::string& axis, int gamepad, const std::string& gamepadAxis,
                                     float scale) {
        m_gamepadAxes[axis].push_back({checkedSlot(gamepad), checkedAxis(gamepadAxis), scale});
    }
    void InputState::injectText(const std::string& text) {
        state().addTextInput(text);
    }
    void InputState::injectGamepad(int gamepad, bool connected, const std::string& name) {
        state().setGamepadConnected(checkedSlot(gamepad), connected, name);
    }
    void InputState::injectGamepadButton(int gamepad, const std::string& button, bool down) {
        state().setGamepadButton(checkedSlot(gamepad), checkedButton(button), down);
    }
    void InputState::injectGamepadAxis(int gamepad, const std::string& axis, float value) {
        state().setGamepadAxis(checkedSlot(gamepad), checkedAxis(axis), value);
    }
    void InputState::injectTouch(std::uint64_t id, float x, float y, bool down) {
        if (down || state().touch(id)) state().setTouch(id, x, y);
        if (!down) state().endTouch(id);
    }
    void InputState::setMouseTouch(bool on) {
        if (m_app && m_app->platform()) m_app->platform()->setMouseTouch(on);
    }
    void InputState::updateGestures(float dt) {
        m_gestures.update(state(), dt, [this](const mge::Touch& touch) {
            return m_app && m_app->ui().context().wantsTouch(touch);
        });
    }
    void InputState::endFrame(float dt) {
        if (m_app && m_app->platform()) return;
        updateGestures(dt);
        m_headless.beginFrame();
    }

    bool InputState::isKeyDown(const KeyArg& key) const {
        return state().isDown(toBinding(key));
    }
    bool InputState::isKeyPressed(const KeyArg& key) const {
        return state().wasPressed(toBinding(key));
    }
    bool InputState::isKeyReleased(const KeyArg& key) const {
        return state().wasReleased(toBinding(key));
    }

    glm::vec2 InputState::mousePos() const {
        const mge::Vec2f p = state().mousePosition();
        return {p.x, p.y};
    }

    glm::vec2 InputState::mouseDelta() const {
        const mge::Vec2f d = state().mouseDelta();
        return {d.x, d.y};
    }

    bool InputState::isMouseDown(const MouseArg& button) const {
        return state().isDown(toMouseButton(button));
    }
    bool InputState::isMousePressed(const MouseArg& button) const {
        return state().wasPressed(toMouseButton(button));
    }
    bool InputState::isMouseReleased(const MouseArg& button) const {
        return state().wasReleased(toMouseButton(button));
    }

    void InputState::setRelativeMouse(bool locked) {
        if (m_app && m_app->platform()) {
            m_app->platform()->setCursorLocked(locked);
        }
    }

    bool InputState::isRelativeMouse() const {
        if (m_app && m_app->platform()) {
            return m_app->platform()->isCursorLocked();
        }
        return false;
    }

    void InputState::injectKey(const KeyArg& key, bool down) {
        state().setDown(toBinding(key), down);
    }

    // --- PyApplication ---
    PyApplication::PyApplication(const std::string& title, int width, int height, bool headless, int modules,
                                 int tickRate, int maxFrames, bool vsync)
        : PyApplication(
              [&]() {
                  mge::ApplicationConfig cfg;
                  cfg.title = title;
                  cfg.width = width;
                  cfg.height = height;
                  cfg.headless = headless;
                  cfg.tickRate = static_cast<double>(tickRate);
                  cfg.maxFrames = static_cast<std::uint64_t>(maxFrames);
                  cfg.vsync = vsync;
                  return cfg;
              }(),
              static_cast<uint32_t>(modules)) {}

    PyApplication::PyApplication(const mge::ApplicationConfig& config, uint32_t moduleFlags)
        : Application(config), m_moduleFlags(moduleFlags) {
        sActiveApp = this;
        m_pyWorld = std::make_unique<PyWorld>(&Application::world());
        m_pyAudio = std::make_unique<PyAudio>(this);

        if (!config.headless) {
#if defined(MGE_HAS_PLATFORM)
            if (m_moduleFlags & 1) { // Platform
                addModule<mge::PlatformModule>();
#if defined(MGE_HAS_GPU)
                if (m_moduleFlags & 2) { // GPU
                    addModule<mge::GpuModule>();
                }
#endif
#if defined(MGE_HAS_AUDIO)
                if (m_moduleFlags & 8) { // Audio
                    addModule<mge::AudioModule>();
                }
#endif
            }
#endif
        }
    }

    PyApplication::~PyApplication() {
        if (sActiveApp == this) {
            sActiveApp = nullptr;
        }
        for (PySequence* sequence : m_sequences) sequence->detach();
        m_sequences.clear();
        closeVideos();
    }

    void PyApplication::removeSequence(PySequence* sequence) {
        m_sequences.erase(std::remove(m_sequences.begin(), m_sequences.end(), sequence), m_sequences.end());
    }

    void PyApplication::updateSequences(float dt) {
        // Copy: a step may create or destroy sequences
        const std::vector<PySequence*> sequences = m_sequences;
        for (PySequence* sequence : sequences)
            if (std::find(m_sequences.begin(), m_sequences.end(), sequence) != m_sequences.end())
                sequence->update(dt);
    }

    void PyApplication::setCallbackError(nanobind::python_error& error) {
        if (!m_callbackError) m_callbackError = std::make_unique<nanobind::python_error>(std::move(error));
        requestStop();
    }

    void PyApplication::raisePendingCallbackError() {
        if (!m_callbackError) return;
        nanobind::python_error error = std::move(*m_callbackError);
        m_callbackError.reset();
        throw error;
    }

    bool PyApplication::onInit() {
        m_platform = getModule<mge::PlatformModule>();
        m_gpu = getModule<mge::GpuModule>();
        m_audioModule = getModule<mge::AudioModule>();
        if (!m_platform) replay().setInput(&m_input.state());

        if (m_gpu) {
            m_scene.init();
            m_uiRenderer = std::make_unique<mge::Renderer2D>(m_gpu->device(), m_gpu->swapchainFormat());
        }

        namespace nb = nanobind;
        nb::gil_scoped_acquire gil;
        nb::handle self = nb::detail::trampoline(this).base();
        if (self.is_valid()) {
            if (nb::hasattr(self, "on_init")) {
                nb::object ret = self.attr("on_init")();
                if (ret.is_none()) return true;
                return nb::cast<bool>(ret);
            }
            if (nb::hasattr(self, "onInit")) {
                nb::object ret = self.attr("onInit")();
                if (ret.is_none()) return true;
                return nb::cast<bool>(ret);
            }
        }
        return Application::onInit();
    }

    void PyApplication::onFixedUpdate(float fixedDt) {
        if (m_items) m_items->update();
        if (m_quests) m_quests->update(fixedDt);
        if (m_abilities) m_abilities->update(fixedDt);
        updateAttributes(world().registry(), &events(), fixedDt);
        namespace nb = nanobind;
        nb::gil_scoped_acquire gil;
        nb::handle self = nb::detail::trampoline(this).base();
        if (self.is_valid()) {
            if (nb::hasattr(self, "on_fixed_update")) {
                self.attr("on_fixed_update")(fixedDt);
                return;
            }
            if (nb::hasattr(self, "onFixedUpdate")) {
                self.attr("onFixedUpdate")(fixedDt);
                return;
            }
        }
        Application::onFixedUpdate(fixedDt);
    }

    void PyApplication::onUpdate(float dt) {

        namespace nb = nanobind;
        nb::gil_scoped_acquire gil;
        m_scene.update(dt);
        m_subtitles.subtitles.update(dt);
        if (m_platform) m_input.updateGestures(time().unscaledDelta());
        nb::handle self = nb::detail::trampoline(this).base();
        if (self.is_valid() && nb::hasattr(self, "on_update"))
            self.attr("on_update")(dt);
        else if (self.is_valid() && nb::hasattr(self, "onUpdate"))
            self.attr("onUpdate")(dt);
        else
            Application::onUpdate(dt);
        m_particles.update(dt);
        updateSequences(dt);
    }

    void PyApplication::onRender() {
        m_models.prepare(time().delta());

        if (m_gpu) {
            const auto* frame = m_gpu->frame();
            if (frame && m_uiRenderer) {
                m_uiRenderer->begin(frame->width, frame->height, frame->displayScale);
            }
        }

        {
            namespace nb = nanobind;
            nb::gil_scoped_acquire gil;
            nb::handle self = nb::detail::trampoline(this).base();
            if (self.is_valid()) {
                if (nb::hasattr(self, "on_render")) {
                    self.attr("on_render")();
                } else if (nb::hasattr(self, "onRender")) {
                    self.attr("onRender")();
                } else {
                    Application::onRender();
                }
            } else {
                Application::onRender();
            }
        }

        m_ui.endFrame();
        m_scene.endFrame();
        // Headless: injected gamepad edges last exactly one frame, and the gestures are told in the next one
        m_input.endFrame(time().unscaledDelta());

        if (m_gpu) {
            const auto* frame = m_gpu->frame();
            // vertexCount() is that of the last flush: flush skips an empty batch itself
            if (frame && m_uiRenderer) {
                m_uiRenderer->flush(*frame->cmd, frame->swapchain);
            }
        }
    }

    void PyApplication::setManualClock(double autoStep) {
        setClock(std::make_unique<mge::ManualClock>(autoStep));
    }

    void PyApplication::onShutdown() {
        {
            namespace nb = nanobind;
            nb::gil_scoped_acquire gil;
            nb::handle self = nb::detail::trampoline(this).base();
            if (self.is_valid()) {
                if (nb::hasattr(self, "on_shutdown")) {
                    self.attr("on_shutdown")();
                } else if (nb::hasattr(self, "onShutdown")) {
                    self.attr("onShutdown")();
                } else {
                    Application::onShutdown();
                }
            } else {
                Application::onShutdown();
            }
            m_pyWorld->clear();
            // Callbacks are often bound methods of the app: drop them so the app and its sequences can be
            // collected (the GC can't see references held in C++)
            tweens().clear();
            events().clear();
            for (PySequence* sequence : m_sequences) sequence->clear();
            m_particles.shutdown();
        }
        closeVideos();

        m_models.shutdown();
        m_scene.shutdown();
        if (m_gpu) {
            m_gpu->device().tracker().releaseAll();
        }
        m_uiRenderer.reset();
        m_gpu = nullptr; // Its device goes away, also for what is made while the app is still referenced
    }

    void initApp(nanobind::module_& m) {
        namespace nb = nanobind;

        // --- ModuleFlags ---
        enum class PyModuleFlags : uint32_t {
            NONE = 0,
            PLATFORM = 1,
            GPU = 2,
            GRAPHICS = 4,
            AUDIO = 8,
            DEFAULT = 15,
        };
        nb::enum_<PyModuleFlags>(m, "ModuleFlags")
            .value("NONE", PyModuleFlags::NONE)
            .value("PLATFORM", PyModuleFlags::PLATFORM)
            .value("GPU", PyModuleFlags::GPU)
            .value("GRAPHICS", PyModuleFlags::GRAPHICS)
            .value("AUDIO", PyModuleFlags::AUDIO)
            .value("DEFAULT", PyModuleFlags::DEFAULT)
            .export_values();

        // --- Key ---
        nb::enum_<mge::Key> key(m, "Key");
        // These are module constants too (mge.SPACE); the rest only live in the enum
        key.value("UNKNOWN", mge::Key::Unknown)
            .value("W", mge::Key::W)
            .value("A", mge::Key::A)
            .value("S", mge::Key::S)
            .value("D", mge::Key::D)
            .value("E", mge::Key::E)
            .value("Q", mge::Key::Q)
            .value("R", mge::Key::R)
            .value("F", mge::Key::F)
            .value("SPACE", mge::Key::Space)
            .value("ESCAPE", mge::Key::Escape)
            .value("ENTER", mge::Key::Enter)
            .value("TAB", mge::Key::Tab)
            .value("LEFT_SHIFT", mge::Key::LeftShift)
            .value("LEFT_CTRL", mge::Key::LeftCtrl)
            .value("UP", mge::Key::Up)
            .value("DOWN", mge::Key::Down)
            .value("LEFT", mge::Key::Left)
            .value("RIGHT", mge::Key::Right)
            .export_values();
        for (int i = 1; i < static_cast<int>(mge::Key::Count); ++i) {
            const std::string name = upperSnakeName(mge::keyName(static_cast<mge::Key>(i)));
            if (!nb::hasattr(key, name.c_str())) key.value(name.c_str(), static_cast<mge::Key>(i));
        }

        // --- MouseButton ---
        nb::enum_<mge::MouseButton>(m, "MouseButton")
            .value("LEFT", mge::MouseButton::Left)
            .value("RIGHT", mge::MouseButton::Right)
            .value("MIDDLE", mge::MouseButton::Middle)
            .export_values()
            .value("X1", mge::MouseButton::X1)
            .value("X2", mge::MouseButton::X2);

        // --- Time ---
        nb::class_<mge::Time>(m, "Time")
            .def_prop_ro("delta", &mge::Time::delta)
            .def_prop_ro("fixed_delta", &mge::Time::fixedDelta)
            .def_prop_ro("alpha", &mge::Time::alpha)
            .def_prop_ro("elapsed", &mge::Time::elapsed)
            .def_prop_ro("frame_count", &mge::Time::frameCount)
            .def_prop_ro("fps",
                         [](const mge::Time& t) {
                             return t.unscaledDelta() > 0.00001f ? (1.0f / t.unscaledDelta()) : 0.0f;
                         })
            .def_prop_rw("time_scale", &mge::Time::timeScale, &mge::Time::setTimeScale);

        // --- Input ---
        nb::class_<InputState>(m, "Input")
            .def("bind_action", &InputState::bindAction, nb::arg("action"), nb::arg("key_name"))
            .def("bind_axis", &InputState::bindAxis, nb::arg("axis"), nb::arg("neg_key"), nb::arg("pos_key"))
            .def("is_action_down", &InputState::isActionDown, nb::arg("action"))
            .def(
                "action_label",
                [](const InputState& input, const std::string& action) { return input.glyph(action).text; },
                nb::arg("action"),
                "The control of an action to put in a sentence, on the device that was used last: \"E\", "
                "\"Space\", \"A\", or \"Cross\" with a gamepad of PlayStation. ui.action_glyph() is the "
                "picture of it.")
            .def("action_down", &InputState::isActionDown, nb::arg("action"))
            .def("is_action_pressed", &InputState::isActionPressed, nb::arg("action"))
            .def("action_pressed", &InputState::isActionPressed, nb::arg("action"))
            .def("is_action_released", &InputState::isActionReleased, nb::arg("action"))
            .def("action_released", &InputState::isActionReleased, nb::arg("action"))
            .def("get_axis", &InputState::getAxis, nb::arg("axis"))
            .def("key_down", &InputState::isKeyDown, nb::arg("key"),
                 "A Key, a MouseButton or a name: \"A\", \"7\", \"F5\", \"Left\", \"LeftShift\", "
                 "\"MouseLeft\"… "
                 "(any case). An unknown name raises ValueError, here and in the bindings.")
            .def("key_pressed", &InputState::isKeyPressed, nb::arg("key"), "Went down this frame.")
            .def("key_released", &InputState::isKeyReleased, nb::arg("key"), "Went up this frame.")
            .def_prop_ro("mouse_pos", &InputState::mousePos)
            .def_prop_ro("mouse_delta", &InputState::mouseDelta)
            .def("mouse_down", &InputState::isMouseDown, nb::arg("button") = 0,
                 "A MouseButton, or 0 (left), 1 (middle), 2 (right).")
            .def("mouse_pressed", &InputState::isMousePressed, nb::arg("button") = 0)
            .def("mouse_released", &InputState::isMouseReleased, nb::arg("button") = 0)
            .def("set_relative_mouse", &InputState::setRelativeMouse, nb::arg("locked"))
            .def("is_relative_mouse", &InputState::isRelativeMouse)
            .def("inject_key", &InputState::injectKey, nb::arg("key"), nb::arg("down"),
                 "Presses or releases a key or mouse button, for tests (also headless). It reaches the UI "
                 "too.")
            // Gamepad (#206)
            .def_prop_ro("gamepad_count", &InputState::gamepadCount)
            .def("gamepad_connected", &InputState::gamepadConnected, nb::arg("gamepad") = 0)
            .def("gamepad_name", &InputState::gamepadName, nb::arg("gamepad") = 0)
            .def("gamepad_down", &InputState::gamepadButtonDown, nb::arg("gamepad"), nb::arg("button"))
            .def("gamepad_pressed", &InputState::gamepadButtonPressed, nb::arg("gamepad"), nb::arg("button"))
            .def("gamepad_released", &InputState::gamepadButtonReleased, nb::arg("gamepad"),
                 nb::arg("button"))
            .def("gamepad_axis", &InputState::gamepadAxis, nb::arg("gamepad"), nb::arg("axis"))
            .def("gamepad_stick", &InputState::gamepadStick, nb::arg("gamepad") = 0, nb::arg("left") = true)
            .def("rumble", &InputState::rumble, nb::arg("gamepad"), nb::arg("low_frequency"),
                 nb::arg("high_frequency"), nb::arg("duration_ms"))
            .def_prop_ro("last_device", &InputState::lastDevice)
            .def_prop_ro("last_gamepad", &InputState::lastGamepad)
            .def("bind_action_gamepad", &InputState::bindActionGamepad, nb::arg("action"), nb::arg("gamepad"),
                 nb::arg("button"))
            .def("bind_axis_gamepad", &InputState::bindAxisGamepad, nb::arg("axis"), nb::arg("gamepad"),
                 nb::arg("gamepad_axis"), nb::arg("scale") = 1.0f)
            .def("inject_text", &InputState::injectText, nb::arg("text"),
                 "Typed text for this frame, for tests of text fields.")
            .def("inject_gamepad", &InputState::injectGamepad, nb::arg("gamepad"), nb::arg("connected"),
                 nb::arg("name") = "")
            .def("inject_gamepad_button", &InputState::injectGamepadButton, nb::arg("gamepad"),
                 nb::arg("button"), nb::arg("down"))
            .def("inject_gamepad_axis", &InputState::injectGamepadAxis, nb::arg("gamepad"), nb::arg("axis"),
                 nb::arg("value"))
            .def("inject_touch", &InputState::injectTouch, nb::arg("id"), nb::arg("x"), nb::arg("y"),
                 nb::arg("down") = true,
                 "A finger that is there from now on or that moved, or with down=False one that is lifted.")
            .def_prop_ro(
                "touches", [](const InputState& self) { return self.state().touches(); },
                "Fingers on the screen, in the order in which they began, and those lifted this frame. The "
                "first "
                "one moves the mouse, too.")
            .def("set_mouse_touch", &InputState::setMouseTouch, nb::arg("on"),
                 "To try a game for phones: the left button of the mouse is a finger and, with Ctrl held, "
                 "there "
                 "is a second one on the other side of the middle. MGE_MOUSE_TOUCH=1 does the same.")
            .def_prop_ro(
                "gestures", [](InputState& self) { return self.gestures().events(); },
                "Taps, long presses and swipes of this frame. Fingers on the controls and panels of the UI "
                "don't count.")
            .def_prop_ro(
                "touch_transform", [](InputState& self) { return self.gestures().transform(); },
                "What the fingers did this frame, to move, zoom and turn something with them.")
            .def_prop_ro(
                "gesture_settings",
                [](InputState& self) -> mge::GestureSettings& { return self.gestures().settings; },
                nb::rv_policy::reference_internal);

        // --- Application ---
        auto application = nb::class_<mge::Application, PyApplication>(m, "Application");
        addFxMethods(application);
        addAbilityMethods(application);
        addItemMethods(application);
        addQuestMethods(application);
        addReplayMethods(application);
        addStrategyMethods(application);
        addAttributeMethods(application);
        addAssetMethods(application);
        application
            .def(nb::init<const std::string&, int, int, bool, int, int, int, bool>(),
                 nb::arg("title") = "miniGameEngine", nb::arg("width") = 1280, nb::arg("height") = 720,
                 nb::arg("headless") = false, nb::arg("modules") = 15, nb::arg("tick_rate") = 60,
                 nb::arg("max_frames") = 0, nb::arg("vsync") = true)
            .def("run",
                 [](mge::Application& app) {
                     int code = 0;
                     {
                         nb::gil_scoped_release release;
                         code = app.run();
                     }
                     static_cast<PyApplication&>(app).raisePendingCallbackError();
                     return code;
                 })
            .def("request_stop", &PyApplication::requestStop)
            .def(
                "set_manual_clock",
                [](mge::Application& baseApp, double autoStep) {
                    static_cast<PyApplication&>(baseApp).setManualClock(autoStep);
                },
                nb::arg("auto_step") = 1.0 / 60.0)
            .def_prop_ro("is_running", &mge::Application::isRunning)
            .def_prop_ro(
                "time", [](mge::Application& app) -> mge::Time& { return app.time(); },
                nb::rv_policy::reference_internal)
            .def_prop_ro(
                "input",
                [](mge::Application& baseApp) -> InputState& {
                    return static_cast<PyApplication&>(baseApp).input();
                },
                nb::rv_policy::reference_internal)
            .def_prop_ro(
                "world",
                [](mge::Application& baseApp) -> PyWorld& {
                    return static_cast<PyApplication&>(baseApp).world();
                },
                nb::rv_policy::reference_internal)
            .def_prop_ro(
                "audio",
                [](mge::Application& baseApp) -> PyAudio& {
                    return static_cast<PyApplication&>(baseApp).audio();
                },
                nb::rv_policy::reference_internal)
            .def_prop_ro(
                "renderer",
                [](mge::Application& baseApp) -> PyRenderer& {
                    return static_cast<PyApplication&>(baseApp).renderer();
                },
                nb::rv_policy::reference_internal)
            .def_prop_ro(
                "ui",
                [](mge::Application& baseApp) -> PyUi& { return static_cast<PyApplication&>(baseApp).ui(); },
                nb::rv_policy::reference_internal, "The immediate-mode UI, built in on_render.")
            .def_prop_ro(
                "subtitles",
                [](mge::Application& baseApp) -> PySubtitles& {
                    return static_cast<PyApplication&>(baseApp).subtitles();
                },
                nb::rv_policy::reference_internal,
                "Who says what; drawn with subtitles.draw() inside of the UI.")
            .def(
                "set_color_vision",
                [](mge::Application& baseApp, const std::optional<mge::ColorVision>& vision) {
                    mge::GpuModule* gpu = static_cast<PyApplication&>(baseApp).gpu();
                    if (gpu) gpu->setColorVision(vision.value_or(mge::ColorVision{})); // Headless: no image
                },
                nb::arg("vision").none(),
                "A filter over the whole image, also the UI, for or like somebody who is colour-blind; None "
                "turns it "
                "off. MGE_COLOR_VISION=deutan starts any game with it.")
            .def_prop_ro("viewport", [](mge::Application& app) {
                const auto vp = app.viewport();
                return nb::make_tuple(vp.x, vp.y);
            });
    }

} // namespace mge::python
