#pragma once

#include "Common.h"

#include <mge/core/Sequence.h>

#include <memory>

namespace mge {
    class DialogueRunner;
}

namespace mge::python {

    class PyApplication;

    // A Python callable stored inside engine callbacks. The engine may copy or destroy those callbacks
    // without the GIL (tweens and events run while Application.run() has released it), so the reference
    // is dropped with the GIL held.
    struct PyCallback {
        explicit PyCallback(nanobind::object callable) : fn(std::move(callable)) {}
        ~PyCallback() {
            nanobind::gil_scoped_acquire gil;
            fn.reset();
        }
        PyCallback(const PyCallback&) = delete;
        PyCallback& operator=(const PyCallback&) = delete;
        nanobind::object fn;
    };
    using PyCallbackPtr = std::shared_ptr<PyCallback>;

    // A step list (wait / call / during / wait_until) advanced by its app every frame after on_update, or
    // by hand with update(dt) when it has no app
    class PySequence {
    public:
        explicit PySequence(PyApplication* app);
        ~PySequence();
        PySequence(const PySequence&) = delete;
        PySequence& operator=(const PySequence&) = delete;

        mge::Sequence& sequence() { return m_sequence; }
        PyApplication* app() const { return m_app; }
        void detach() { m_app = nullptr; }

        void play();
        void stop();
        bool finished() const { return m_sequence.finished(); }
        bool playing() const { return m_playing; }
        bool update(float dt);
        // Drops every step (and its Python callbacks)
        void clear() {
            m_sequence = mge::Sequence();
            m_playing = false;
        }

    private:
        PyApplication* m_app = nullptr;
        mge::Sequence m_sequence;
        bool m_playing = false;
    };

    // Calls a Python callback with the GIL; an exception stops the app and is raised again by run()
    // (without an app it is reported as unraisable)
    void reportCallbackError(PyApplication* app, nanobind::python_error& error);

    // Adds tween / event methods to Application (called from initApp)
    void addFxMethods(nanobind::class_<mge::Application, PyApplication>& cls);
    // Abilities.cpp (#514): abilities, on_ability_event
    void addAbilityMethods(nanobind::class_<mge::Application, PyApplication>& cls);
    // Items.cpp (#515): items, on_item_event
    void addItemMethods(nanobind::class_<mge::Application, PyApplication>& cls);
    // Quests.cpp (#516): quests, on_quest_event
    void addQuestMethods(nanobind::class_<mge::Application, PyApplication>& cls);
    void addReplayMethods(nanobind::class_<mge::Application, PyApplication>& cls);
    // Strategy.cpp (#517): screen_view
    void addStrategyMethods(nanobind::class_<mge::Application, PyApplication>& cls);
    // Of a Dialogue (Dialogue.cpp); a TypeError if it's something else
    mge::DialogueRunner& dialogueRunner(nanobind::handle dialogue);
    // Attributes.cpp (#513): on_attribute_change
    void addAttributeMethods(nanobind::class_<mge::Application, PyApplication>& cls);

} // namespace mge::python
