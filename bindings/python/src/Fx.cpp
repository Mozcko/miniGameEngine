// Tweens, easing, sequences and the event bus for Python (#383): mirrors the C API's Fx functions.
#include "Fx.h"

#include "App.h"

#include <mge/core/EventBus.h>
#include <mge/core/Tween.h>
#include <mge/core/math/Easing.h>

#include <algorithm>
#include <cstdint>
#include <string>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        // Payload of a Python event: a numeric type plus raw bytes, like mge_event_emit
        struct PyEvent {
            std::uint32_t type = 0;
            std::string bytes;
        };

        PyApplication& pyApp(mge::Application& app) {
            return static_cast<PyApplication&>(app);
        }

        std::string bytesOf(const nb::object& payload) {
            if (!payload.is_valid() || payload.is_none()) return {};
            if (nb::isinstance<nb::bytes>(payload)) {
                const auto b = nb::borrow<nb::bytes>(payload);
                return std::string(b.c_str(), b.size());
            }
            if (nb::isinstance<nb::str>(payload)) return nb::cast<std::string>(payload);
            // bytearray, memoryview, array…: anything bytes() accepts
            const nb::bytes b(nb::module_::import_("builtins").attr("bytes")(payload));
            return std::string(b.c_str(), b.size());
        }
    } // namespace

    void reportCallbackError(PyApplication* app, nb::python_error& error) {
        if (app) {
            app->setCallbackError(error);
            return;
        }
        error.discard_as_unraisable("mge callback");
    }

    PySequence::PySequence(PyApplication* app) : m_app(app) {
        if (m_app) m_app->addSequence(this);
    }

    PySequence::~PySequence() {
        if (m_app) m_app->removeSequence(this);
    }

    void PySequence::play() {
        m_sequence.restart();
        m_playing = true;
    }

    void PySequence::stop() {
        m_sequence.stop();
        m_playing = false;
    }

    bool PySequence::update(float dt) {
        if (!m_playing) return false;
        m_playing = m_sequence.update(dt);
        return m_playing;
    }

    void addFxMethods(nb::class_<mge::Application, PyApplication>& cls) {
        cls.def(
               "tween",
               [](mge::Application& app, float from, float to, float duration, nb::object onUpdate,
                  nb::object onComplete, mge::ease::Ease ease, float delay, int plays, bool yoyo,
                  bool unscaled) {
                   PyApplication* owner = &pyApp(app);
                   mge::Tween<float> tween(from, to, duration, ease);
                   tween.setDelay(delay);
                   tween.setLoops(plays == 0 ? 1 : plays,
                                  yoyo ? mge::TweenLoop::Yoyo : mge::TweenLoop::Restart);
                   PyCallbackPtr update =
                       onUpdate.is_none() ? nullptr : std::make_shared<PyCallback>(onUpdate);
                   PyCallbackPtr complete =
                       onComplete.is_none() ? nullptr : std::make_shared<PyCallback>(onComplete);
                   // on_complete runs after the final on_update (the core calls onComplete inside update())
                   auto completed = std::make_shared<bool>(false);
                   if (complete) tween.onComplete([completed] { *completed = true; });
                   std::function<void(const float&)> apply;
                   if (update || complete) {
                       apply = [owner, update, complete, completed](const float& value) {
                           nb::gil_scoped_acquire gil;
                           try {
                               if (update) update->fn(value);
                               if (complete && *completed) {
                                   *completed = false;
                                   complete->fn();
                               }
                           } catch (nb::python_error& e) {
                               reportCallbackError(owner, e);
                           }
                       };
                   }
                   return app.tweens().play(std::move(tween), std::move(apply),
                                            unscaled ? mge::TimeChannel::Unscaled : mge::TimeChannel::Scaled);
               },
               nb::arg("from_"), nb::arg("to"), nb::arg("duration"), nb::arg("on_update") = nb::none(),
               nb::arg("on_complete") = nb::none(), nb::arg("ease") = mge::ease::Ease::Linear,
               nb::arg("delay") = 0.0f, nb::arg("plays") = 1, nb::arg("yoyo") = false,
               nb::arg("unscaled") = false,
               "Starts a tween on the app clock and returns its id. on_update(value) runs every frame, "
               "on_complete() once after the last play (plays=-1 = forever).")
            .def(
                "cancel_tween",
                [](mge::Application& app, std::uint32_t id) { return app.tweens().cancel(id); },
                nb::arg("id"))
            .def(
                "tween_active",
                [](mge::Application& app, std::uint32_t id) { return app.tweens().isActive(id); },
                nb::arg("id"))
            .def_prop_ro("tween_count", [](mge::Application& app) { return app.tweens().count(); })
            .def(
                "subscribe",
                [](mge::Application& app, std::uint32_t type, nb::object callback) {
                    PyApplication* owner = &pyApp(app);
                    auto fn = std::make_shared<PyCallback>(std::move(callback));
                    return app.events().subscribe<PyEvent>([owner, type, fn](const PyEvent& event) {
                        if (event.type != type) return;
                        nb::gil_scoped_acquire gil;
                        try {
                            fn->fn(event.type, nb::bytes(event.bytes.data(), event.bytes.size()));
                        } catch (nb::python_error& e) {
                            reportCallbackError(owner, e);
                        }
                    });
                },
                nb::arg("type"), nb::arg("callback"),
                "Calls callback(type, payload: bytes) for every event of this type; returns the subscription "
                "id.")
            .def(
                "unsubscribe",
                [](mge::Application& app, std::uint64_t id) { return app.events().unsubscribe(id); },
                nb::arg("subscription"))
            .def(
                "emit",
                [](mge::Application& app, std::uint32_t type, nb::object payload) {
                    app.events().emit(PyEvent{type, bytesOf(payload)});
                },
                nb::arg("type"), nb::arg("payload") = nb::none(),
                "Queues an event, delivered after on_update this frame.")
            .def(
                "publish",
                [](mge::Application& app, std::uint32_t type, nb::object payload) {
                    app.events().publish(PyEvent{type, bytesOf(payload)});
                },
                nb::arg("type"), nb::arg("payload") = nb::none(),
                "Delivers an event to subscribers right away.");
    }

    void initFx(nb::module_& m) {
        nb::enum_<mge::ease::Ease>(m, "Ease")
            .value("LINEAR", mge::ease::Ease::Linear)
            .value("IN_QUAD", mge::ease::Ease::InQuad)
            .value("OUT_QUAD", mge::ease::Ease::OutQuad)
            .value("IN_OUT_QUAD", mge::ease::Ease::InOutQuad)
            .value("IN_CUBIC", mge::ease::Ease::InCubic)
            .value("OUT_CUBIC", mge::ease::Ease::OutCubic)
            .value("IN_OUT_CUBIC", mge::ease::Ease::InOutCubic)
            .value("IN_SINE", mge::ease::Ease::InSine)
            .value("OUT_SINE", mge::ease::Ease::OutSine)
            .value("IN_OUT_SINE", mge::ease::Ease::InOutSine)
            .value("IN_EXPO", mge::ease::Ease::InExpo)
            .value("OUT_EXPO", mge::ease::Ease::OutExpo)
            .value("IN_OUT_EXPO", mge::ease::Ease::InOutExpo)
            .value("IN_BACK", mge::ease::Ease::InBack)
            .value("OUT_BACK", mge::ease::Ease::OutBack)
            .value("IN_OUT_BACK", mge::ease::Ease::InOutBack)
            .value("IN_ELASTIC", mge::ease::Ease::InElastic)
            .value("OUT_ELASTIC", mge::ease::Ease::OutElastic)
            .value("IN_BOUNCE", mge::ease::Ease::InBounce)
            .value("OUT_BOUNCE", mge::ease::Ease::OutBounce)
            .value("IN_OUT_BOUNCE", mge::ease::Ease::InOutBounce);

        m.def(
            "ease", [](mge::ease::Ease curve, float t) { return mge::ease::apply(curve, t); },
            nb::arg("curve"), nb::arg("t"), "Applies an easing curve to t (clamped to [0, 1]).");

        nb::class_<PySequence>(m, "Sequence")
            .def(
                "__init__",
                [](PySequence* self, nb::object app) {
                    PyApplication* owner = nullptr;
                    if (!app.is_none()) owner = static_cast<PyApplication*>(nb::cast<mge::Application*>(app));
                    new (self) PySequence(owner);
                },
                nb::arg("app") = nb::none(),
                "With an app, it advances every frame after on_update; without one, call update(dt).")
            .def(
                "wait",
                [](PySequence& s, float seconds) -> PySequence& {
                    s.sequence().wait(seconds);
                    return s;
                },
                nb::arg("seconds"), nb::rv_policy::reference)
            .def(
                "call",
                [](PySequence& s, nb::object fn) -> PySequence& {
                    PyApplication* owner = s.app();
                    auto callback = std::make_shared<PyCallback>(std::move(fn));
                    s.sequence().call([owner, callback] {
                        nb::gil_scoped_acquire gil;
                        try {
                            callback->fn();
                        } catch (nb::python_error& e) {
                            if (!owner) throw; // update(dt) by hand: raise it there
                            reportCallbackError(owner, e);
                        }
                    });
                    return s;
                },
                nb::arg("fn"), nb::rv_policy::reference)
            .def(
                "during",
                [](PySequence& s, float seconds, nb::object fn) -> PySequence& {
                    PyApplication* owner = s.app();
                    auto callback = std::make_shared<PyCallback>(std::move(fn));
                    s.sequence().during(seconds, [owner, callback](float t) {
                        nb::gil_scoped_acquire gil;
                        try {
                            callback->fn(t);
                        } catch (nb::python_error& e) {
                            if (!owner) throw; // update(dt) by hand: raise it there
                            reportCallbackError(owner, e);
                        }
                    });
                    return s;
                },
                nb::arg("seconds"), nb::arg("fn"), nb::rv_policy::reference,
                "Calls fn(t) every frame for `seconds`, t going from 0 to 1.")
            .def(
                "wait_until",
                [](PySequence& s, nb::object condition) -> PySequence& {
                    PyApplication* owner = s.app();
                    auto callback = std::make_shared<PyCallback>(std::move(condition));
                    s.sequence().waitUntil([owner, callback] {
                        nb::gil_scoped_acquire gil;
                        try {
                            return nb::cast<bool>(callback->fn());
                        } catch (nb::python_error& e) {
                            if (!owner) throw; // update(dt) by hand: raise it there
                            reportCallbackError(owner, e);
                            return false;
                        }
                    });
                    return s;
                },
                nb::arg("condition"), nb::rv_policy::reference)
            .def(
                "set_loop",
                [](PySequence& s, bool loop) -> PySequence& {
                    s.sequence().setLoop(loop);
                    return s;
                },
                nb::arg("loop"), nb::rv_policy::reference)
            .def("play", &PySequence::play)
            .def("stop", &PySequence::stop)
            .def("update", &PySequence::update, nb::arg("dt"),
                 "Advances by dt (only needed without an app); returns True while it is playing.")
            .def_prop_ro("finished", &PySequence::finished)
            .def_prop_ro("playing", &PySequence::playing);
    }

} // namespace mge::python
