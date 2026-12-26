// Fingers and gestures for Python (#536): what Input.touches, gestures and touch_transform return
#include "App.h"

#include <mge/core/Touch.h>

#include <nanobind/stl/pair.h>

#include <utility>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        std::pair<float, float> pair(const mge::Vec2f& v) {
            return {v.x, v.y};
        }
    } // namespace

    void initTouch(nb::module_& m) {
        nb::class_<mge::Touch>(m, "Touch", "A finger on the screen, in pixels of the window like the mouse.")
            .def_ro("id", &mge::Touch::id, "The same until it is lifted.")
            .def_prop_ro("position", [](const mge::Touch& t) { return pair(t.position); })
            .def_prop_ro("start", [](const mge::Touch& t) { return pair(t.start); })
            .def_prop_ro(
                "delta", [](const mge::Touch& t) { return pair(t.delta); }, "Movement this frame.")
            .def_ro("pressure", &mge::Touch::pressure)
            .def_ro("began", &mge::Touch::began, "This frame. A quick tap begins and ends in the same one.")
            .def_ro("ended", &mge::Touch::ended, "This frame; it isn't there in the next one.")
            .def_ro("cancelled", &mge::Touch::cancelled, "Ended because the system took it: not a tap.");

        nb::enum_<mge::GestureType>(m, "GestureType")
            .value("TAP", mge::GestureType::Tap)
            .value("LONG_PRESS", mge::GestureType::LongPress)
            .value("SWIPE", mge::GestureType::Swipe);

        nb::class_<mge::Gesture>(m, "Gesture")
            .def_ro("type", &mge::Gesture::type)
            .def_ro("touch", &mge::Gesture::touch, "The id of the finger.")
            .def_prop_ro(
                "position", [](const mge::Gesture& g) { return pair(g.position); }, "Where it ended.")
            .def_prop_ro("start", [](const mge::Gesture& g) { return pair(g.start); })
            .def_ro("seconds", &mge::Gesture::seconds, "How long it was down.")
            .def_ro("taps", &mge::Gesture::taps,
                    "1, 2 for a double tap... The first one was told as a tap, too.")
            .def_prop_ro(
                "direction", [](const mge::Gesture& g) { return pair(g.direction()); },
                "Of a swipe: (1, 0) right, (-1, 0) left, (0, 1) down, (0, -1) up.")
            .def_prop_ro(
                "velocity", [](const mge::Gesture& g) { return pair(g.velocity()); }, "Pixels per second.");

        nb::class_<mge::TouchTransform>(m, "TouchTransform")
            .def_ro("fingers", &mge::TouchTransform::fingers)
            .def_prop_ro(
                "center", [](const mge::TouchTransform& t) { return pair(t.center); }, "Between them.")
            .def_prop_ro("pan", [](const mge::TouchTransform& t) { return pair(t.pan); })
            .def_ro("scale", &mge::TouchTransform::scale, "Pinch: multiply the zoom by it.")
            .def_ro("rotation", &mge::TouchTransform::rotation, "Radians, clockwise.");

        nb::class_<mge::GestureSettings>(
            m, "GestureSettings", "Input.gesture_settings, in pixels: on a phone, a finger covers about 40.")
            .def_rw("slop", &mge::GestureSettings::slop, "A finger that moved less than this is still.")
            .def_rw("rotation_slop", &mge::GestureSettings::rotationSlop, "Radians, before two fingers turn.")
            .def_rw("tap_seconds", &mge::GestureSettings::tapSeconds)
            .def_rw("double_tap_seconds", &mge::GestureSettings::doubleTapSeconds)
            .def_rw("double_tap_distance", &mge::GestureSettings::doubleTapDistance)
            .def_rw("long_press_seconds", &mge::GestureSettings::longPressSeconds)
            .def_rw("swipe_distance", &mge::GestureSettings::swipeDistance)
            .def_rw("swipe_seconds", &mge::GestureSettings::swipeSeconds);

        nb::class_<mge::ui::TouchButton>(m, "TouchButton",
                                         "What ui.touch_button returns. As a bool: pressed.")
            .def_ro("down", &mge::ui::TouchButton::down)
            .def_ro("pressed", &mge::ui::TouchButton::pressed, "This frame.")
            .def_ro("released", &mge::ui::TouchButton::released)
            .def("__bool__", [](const mge::ui::TouchButton& b) { return b.pressed; });
    }

} // namespace mge::python
