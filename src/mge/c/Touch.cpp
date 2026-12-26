// NOLINTBEGIN(readability-identifier-naming)
// C API: fingers on the screen, gestures and controls for the thumbs (#536)
#include <mge/c/mge_c_internal.h>

#include <mge/ui/Ui.h>

extern "C" {

void mge_test_inject_touch(mge_app* app, uint64_t id, float x, float y, bool down) {
    if (!app) return;
    if (down || app->input().touch(id)) app->input().setTouch(id, x, y);
    if (!down) app->input().endTouch(id);
}

int mge_input_touch_count(mge_app* app) {
    return app ? static_cast<int>(app->input().touches().size()) : 0;
}

bool mge_input_touch_get(mge_app* app, int index, mge_touch* out) {
    if (!out || index < 0 || index >= mge_input_touch_count(app)) return false;
    const mge::Touch& touch = app->input().touches()[static_cast<std::size_t>(index)];
    *out = {touch.id,      touch.position.x, touch.position.y, touch.start.x, touch.start.y,  touch.delta.x,
            touch.delta.y, touch.pressure,   touch.began,      touch.ended,   touch.cancelled};
    return true;
}

void mge_input_set_mouse_touch(mge_app* app, bool on) {
    if (app && app->platform) app->platform->setMouseTouch(on);
}

int mge_gesture_count(mge_app* app) {
    return app ? static_cast<int>(app->gestures.events().size()) : 0;
}

bool mge_gesture_get(mge_app* app, int index, mge_gesture* out) {
    if (!out || index < 0 || index >= mge_gesture_count(app)) return false;
    const mge::Gesture& gesture = app->gestures.events()[static_cast<std::size_t>(index)];
    *out = {};
    switch (gesture.type) {
    case mge::GestureType::Tap: out->type = MGE_GESTURE_TAP; break;
    case mge::GestureType::LongPress: out->type = MGE_GESTURE_LONG_PRESS; break;
    case mge::GestureType::Swipe: {
        out->type = MGE_GESTURE_SWIPE;
        out->direction_x = gesture.direction().x;
        out->direction_y = gesture.direction().y;
        out->velocity_x = gesture.velocity().x;
        out->velocity_y = gesture.velocity().y;
        break;
    }
    }
    out->taps = gesture.taps;
    out->touch = gesture.touch;
    out->x = gesture.position.x;
    out->y = gesture.position.y;
    out->start_x = gesture.start.x;
    out->start_y = gesture.start.y;
    out->seconds = gesture.seconds;
    return true;
}

void mge_gesture_get_transform(mge_app* app, mge_touch_transform* out) {
    if (!out) return;
    const mge::TouchTransform now = app ? app->gestures.transform() : mge::TouchTransform{};
    *out = {now.fingers, now.center.x, now.center.y, now.pan.x, now.pan.y, now.scale, now.rotation};
}

void mge_gesture_get_settings(mge_app* app, mge_gesture_settings* out) {
    if (!out) return;
    const mge::GestureSettings s = app ? app->gestures.settings : mge::GestureSettings{};
    *out = {s.slop,
            s.rotationSlop,
            s.tapSeconds,
            s.doubleTapSeconds,
            s.doubleTapDistance,
            s.longPressSeconds,
            s.swipeDistance,
            s.swipeSeconds};
}

void mge_gesture_set_settings(mge_app* app, const mge_gesture_settings* settings) {
    if (!app || !settings) return;
    mge::GestureSettings& s = app->gestures.settings;
    s.slop = settings->slop;
    s.rotationSlop = settings->rotation_slop;
    s.tapSeconds = settings->tap_seconds;
    s.doubleTapSeconds = settings->double_tap_seconds;
    s.doubleTapDistance = settings->double_tap_distance;
    s.longPressSeconds = settings->long_press_seconds;
    s.swipeDistance = settings->swipe_distance;
    s.swipeSeconds = settings->swipe_seconds;
}

void mge_ui_touch_stick(mge_app* app, const char* id, float x, float y, float width, float height,
                        float radius, float* out_x, float* out_y) {
    glm::vec2 stick(0.0f);
    if (app && app->ui && app->uiOpen) {
        mge::ui::TouchStickOptions options;
        if (radius > 0.0f) options.radius = radius;
        stick = app->ui->touchStick(id ? id : "", {{x, y}, {width, height}}, options);
    }
    if (out_x) *out_x = stick.x;
    if (out_y) *out_y = stick.y;
}

mge_touch_button mge_ui_touch_button(mge_app* app, const char* label, float x, float y, float width,
                                     float height) {
    if (!app || !app->ui || !app->uiOpen) return {};
    const mge::ui::TouchButton button = app->ui->touchButton(label ? label : "", {{x, y}, {width, height}});
    return {button.down, button.pressed, button.released};
}

bool mge_ui_wants_touch(mge_app* app, const mge_touch* touch) {
    if (!app || !app->ui || !touch) return false;
    mge::Touch asked;
    asked.start = {touch->start_x, touch->start_y};
    return app->ui->wantsTouch(asked);
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
