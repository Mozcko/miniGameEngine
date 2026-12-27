/* Fingers, gestures and controls on the screen (#536), headless: injected in one update, its gestures come in
 * the next one */
#include "test_c.h"

#include <stdio.h>
#include <string.h>

typedef struct touch_test {
    int frame;
    int result; /* 0: everything as expected */
    float stick_x;
    mge_touch_button jump;
} touch_test;

#define CHECK_TOUCH(condition)                                                                               \
    do {                                                                                                     \
        if (!(condition) && test->result == 0) test->result = __LINE__;                                      \
    } while (0)

static void on_update_touch(mge_app* app, float dt, void* user_data) {
    touch_test* test = (touch_test*)user_data;
    mge_touch touch;
    mge_gesture gesture;
    mge_touch_transform transform;
    (void)dt;
    switch (test->frame++) {
    case 0:
        CHECK_TOUCH(mge_input_touch_count(app) == 0 && !mge_input_touch_get(app, 0, &touch));
        /* What to press (#548): of the device that was used last */
        CHECK_TOUCH(mge_input_bind_action(app, "Jump", "Space") == MGE_OK);
        CHECK_TOUCH(mge_input_bind_action_gamepad(app, "Jump", 0, "South") == MGE_OK);
        CHECK_TOUCH(strcmp(mge_input_action_label(app, "Jump"), "Space") == 0);
        CHECK_TOUCH(strcmp(mge_input_action_label(app, "Fly"), "Fly") == 0);
        CHECK_TOUCH(mge_input_action_label(app, NULL)[0] == '\0');
        mge_test_inject_gamepad(app, 0, true, "DualSense Wireless Controller");
        mge_test_inject_gamepad_button(app, 0, "West", true);
        CHECK_TOUCH(strcmp(mge_input_action_label(app, "Jump"), "Cross") == 0);
        mge_test_inject_touch(app, 1, 500.0f, 100.0f, true);
        CHECK_TOUCH(mge_input_touch_get(app, 0, &touch) && touch.id == 1 && touch.began && touch.x == 500.0f);
        CHECK_TOUCH(mge_input_last_device(app) == MGE_INPUT_DEVICE_TOUCH);
        CHECK_TOUCH(strcmp(mge_input_action_label(app, "Jump"), "Jump") == 0);
        break;
    case 1:
        CHECK_TOUCH(mge_gesture_count(app) == 0);
        mge_gesture_get_transform(app, &transform);
        CHECK_TOUCH(transform.fingers == 1 && transform.center_x == 500.0f && transform.scale == 1.0f);
        mge_test_inject_touch(app, 1, 500.0f, 100.0f, false);
        CHECK_TOUCH(mge_input_touch_get(app, 0, &touch) && touch.ended && !touch.cancelled);
        break;
    case 2:
        CHECK_TOUCH(mge_input_touch_count(app) == 0);
        CHECK_TOUCH(mge_gesture_count(app) == 1 && mge_gesture_get(app, 0, &gesture));
        CHECK_TOUCH(gesture.type == MGE_GESTURE_TAP && gesture.taps == 1 && gesture.x == 500.0f);
        CHECK_TOUCH(!mge_gesture_get(app, 1, &gesture));
        /* The thumbs: a stick, and a button at the same time */
        mge_test_inject_touch(app, 2, 100.0f, 300.0f, true);
        mge_test_inject_touch(app, 3, 740.0f, 540.0f, true);
        break;
    case 3:
        CHECK_TOUCH(test->jump.pressed && test->jump.down);
        mge_test_inject_touch(app, 2, 300.0f, 300.0f, true);
        CHECK_TOUCH(mge_input_touch_get(app, 0, &touch) && touch.delta_x == 200.0f);
        CHECK_TOUCH(mge_ui_wants_touch(app, &touch));
        mge_test_inject_touch(app, 4, 500.0f, 100.0f, true);
        CHECK_TOUCH(mge_input_touch_get(app, 2, &touch) && !mge_ui_wants_touch(app, &touch));
        break;
    case 4:
        CHECK_TOUCH(test->stick_x > 0.99f);
        CHECK_TOUCH(test->jump.down && !test->jump.pressed);
        mge_gesture_get_transform(app, &transform); /* Those on the controls don't count */
        CHECK_TOUCH(transform.fingers == 1);
        mge_test_inject_touch(app, 4, 500.0f, 300.0f, true);
        mge_test_inject_touch(app, 4, 500.0f, 300.0f, false);
        mge_test_inject_touch(app, 2, 0.0f, 0.0f, false);
        break;
    default:
        CHECK_TOUCH(mge_gesture_count(app) == 1 && mge_gesture_get(app, 0, &gesture));
        CHECK_TOUCH(gesture.type == MGE_GESTURE_SWIPE && gesture.direction_y == 1.0f &&
                    gesture.velocity_y > 0.0f);
        CHECK_TOUCH(test->stick_x == 0.0f);
        mge_app_request_stop(app);
        break;
    }
}

static void on_render_touch(mge_app* app, void* user_data) {
    touch_test* test = (touch_test*)user_data;
    float y;
    mge_ui_begin(app, 800.0f, 600.0f);
    mge_ui_touch_stick(app, "move", 0.0f, 100.0f, 400.0f, 500.0f, 0.0f, &test->stick_x, &y);
    test->jump = mge_ui_touch_button(app, "A", 700.0f, 500.0f, 80.0f, 80.0f);
    mge_ui_begin_panel(app, "help", 600.0f, 0.0f, 100.0f, 40.0f);
    mge_ui_action_glyph(app, "Jump", 0.0f);
    mge_ui_end_panel(app);
    mge_ui_draw_action_glyph(app, "Jump", 400.0f, 300.0f, 64.0f, 0.5f);
    mge_ui_end(app);
}

static bool on_init_touch(mge_app* app, void* user_data) {
    touch_test* test = (touch_test*)user_data;
    mge_gesture_settings settings;
    mge_gesture_get_settings(app, &settings);
    CHECK_TOUCH(settings.tap_seconds == 0.3f && settings.swipe_distance == 50.0f);
    settings.swipe_seconds = 10.0f; /* However slow this machine is */
    settings.tap_seconds = 10.0f;
    settings.long_press_seconds = 20.0f;
    mge_gesture_set_settings(app, &settings);
    mge_input_set_mouse_touch(app, true); /* Nothing happens without a window */
    return true;
}

int test_c_touch(void) {
    mge_app_config config;
    mge_app_callbacks callbacks;
    touch_test test;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    memset(&test, 0, sizeof(test));
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_touch;
    callbacks.on_update = on_update_touch;
    callbacks.on_render = on_render_touch;
    callbacks.user_data = &test;
    TEST_ASSERT_EQ(mge_app_run(&config, &callbacks), 0);
    if (test.result != 0) printf("  line %d\n", test.result);
    TEST_ASSERT_EQ(test.result, 0);
    TEST_ASSERT(mge_input_touch_count(NULL) == 0);
    TEST_ASSERT(mge_gesture_count(NULL) == 0);
    TEST_ASSERT(!mge_ui_touch_button(NULL, "A", 0, 0, 1, 1).down);
    return 0;
}
