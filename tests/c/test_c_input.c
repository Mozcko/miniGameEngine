#include "test_c.h"

static bool on_init_input(mge_app* app, void* user_data) {
    int* result = (int*)user_data;

    // 1. Bind actions and axes by key names
    if (mge_input_bind_action(app, "Jump", "Space") != MGE_OK) {
        *result = 1;
        return false;
    }
    if (mge_input_bind_axis(app, "Horizontal", "A", "D") != MGE_OK) {
        *result = 2;
        return false;
    }

    // Initially not pressed
    if (mge_input_is_action_down(app, "Jump")) {
        *result = 3;
        return false;
    }
    if (mge_input_get_axis(app, "Horizontal") != 0.0f) {
        *result = 4;
        return false;
    }

    // 2. Key injection via mge_test_inject_key
    mge_test_inject_key(app, "Space", true);
    if (!mge_input_is_action_down(app, "Jump")) {
        *result = 5;
        return false;
    }
    if (!mge_input_is_action_pressed(app, "Jump")) {
        *result = 6;
        return false;
    }

    // 3. Horizontal axis with injected D key
    mge_test_inject_key(app, "D", true);
    if (mge_input_get_axis(app, "Horizontal") != 1.0f) {
        *result = 7;
        return false;
    }

    // 4. Release injected keys
    mge_test_inject_key(app, "Space", false);
    mge_test_inject_key(app, "D", false);
    if (mge_input_is_action_down(app, "Jump")) {
        *result = 8;
        return false;
    }
    if (mge_input_get_axis(app, "Horizontal") != 0.0f) {
        *result = 9;
        return false;
    }

    // 5. Inject A (negative)
    mge_test_inject_key(app, "A", true);
    if (mge_input_get_axis(app, "Horizontal") != -1.0f) {
        *result = 10;
        return false;
    }
    mge_test_inject_key(app, "A", false);

    // 6. Every key has a name, in any case; mouse buttons too. Unknown ones are errors
    static const char* const kNames[] = {"F1",        "f12",         "Backspace", "RightShift",
                                         "left_alt",  "7",           "Left",      "Return",
                                         "MouseLeft", "mouse_right", "Shift",     "MouseMiddle"};
    for (size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); ++i) {
        if (mge_input_bind_action(app, "Any", kNames[i]) != MGE_OK || mge_input_is_action_down(app, "Any")) {
            *result = 11;
            return false;
        }
        mge_test_inject_key(app, kNames[i], true);
        if (!mge_input_is_action_down(app, "Any")) {
            *result = 12;
            return false;
        }
        mge_test_inject_key(app, kNames[i], false);
    }
    if (mge_input_bind_action(app, "Any", "Banana") != MGE_ERROR_INVALID_ARGUMENT ||
        strstr(mge_last_error(), "Banana") == NULL ||
        mge_input_bind_axis(app, "Any", "A", "Banana") != MGE_ERROR_INVALID_ARGUMENT) {
        *result = 13;
        return false;
    }
    mge_test_inject_key(app, "Banana", true); // Ignored

    *result = 100; // The frames check the edges
    return true;
}

static void on_update_input(mge_app* app, float dt, void* user_data) {
    (void)dt;
    int* result = (int*)user_data;
    const uint64_t frame = mge_time_frame_count(app);
    if (frame == 1) {
        mge_test_inject_key(app, "Space", true);
        if (!mge_input_is_action_pressed(app, "Jump")) *result = 14;
    } else if (frame == 2) {
        // Held: pressed lasts one frame
        if (!mge_input_is_action_down(app, "Jump") || mge_input_is_action_pressed(app, "Jump")) *result = 15;
        mge_test_inject_key(app, "Space", false);
        if (!mge_input_is_action_released(app, "Jump")) *result = 16;
    } else if (frame == 3) {
        if (mge_input_is_action_released(app, "Jump")) *result = 17;
        if (*result == 100) *result = 0;
        mge_app_request_stop(app);
    }
}

int test_c_input(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    config.max_frames = 6;

    int testResult = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_input;
    callbacks.on_update = on_update_input;
    callbacks.user_data = &testResult;

    mge_app_run(&config, &callbacks);
    TEST_ASSERT_EQ(testResult, 0);
    return 0;
}

static bool on_init_gamepad(mge_app* app, void* user_data) {
    int* result = (int*)user_data;
    *result = 1;
    if (mge_input_gamepad_count(app) != 0 || mge_input_gamepad_connected(app, 0)) return false;
    if (mge_input_gamepad_name(app, 0)[0] != '\0') return false;

    mge_test_inject_gamepad(app, 1, true, "Test Pad");
    if (mge_input_gamepad_count(app) != 1 || !mge_input_gamepad_connected(app, 1)) return false;
    if (strcmp(mge_input_gamepad_name(app, 1), "Test Pad") != 0) return false;

    /* Bindings: unknown names are rejected */
    if (mge_input_bind_action(app, "Jump", "Space") != MGE_OK) return false;
    if (mge_input_bind_action_gamepad(app, "Jump", 1, "South") != MGE_OK) return false;
    if (mge_input_bind_action_gamepad(app, "Jump", 1, "Banana") != MGE_ERROR_INVALID_ARGUMENT) return false;
    if (mge_input_bind_action_gamepad(app, "Jump", 7, "South") != MGE_ERROR_INVALID_ARGUMENT) return false;
    if (mge_input_bind_axis(app, "MoveX", "A", "D") != MGE_OK) return false;
    if (mge_input_bind_axis_gamepad(app, "MoveX", 1, "LeftX", 1.0f) != MGE_OK) return false;
    if (mge_input_bind_axis_gamepad(app, "MoveX", 1, "Sideways", 1.0f) != MGE_ERROR_INVALID_ARGUMENT)
        return false;

    /* Button drives the action; last used device follows */
    if (mge_input_last_device(app) != MGE_INPUT_DEVICE_KEYBOARD_MOUSE) return false;
    mge_test_inject_gamepad_button(app, 1, "South", true);
    if (!mge_input_gamepad_button_down(app, 1, "South")) return false;
    if (!mge_input_gamepad_button_pressed(app, 1, "South")) return false;
    if (mge_input_gamepad_button_down(app, 0, "South")) return false;
    if (!mge_input_is_action_down(app, "Jump") || !mge_input_is_action_pressed(app, "Jump")) return false;
    if (mge_input_last_device(app) != MGE_INPUT_DEVICE_GAMEPAD || mge_input_last_gamepad(app) != 1)
        return false;

    /* Stick drift is removed by the deadzone; full tilt reaches the axis */
    mge_test_inject_gamepad_axis(app, 1, "LeftX", 0.05f);
    if (mge_input_gamepad_axis(app, 1, "LeftX") != 0.0f) return false;
    if (mge_input_get_axis(app, "MoveX") != 0.0f) return false;
    mge_test_inject_gamepad_axis(app, 1, "LeftX", -1.0f);
    if (mge_input_get_axis(app, "MoveX") != -1.0f) return false;
    /* Keys and the stick sum and clamp */
    mge_test_inject_key(app, "A", true);
    if (mge_input_get_axis(app, "MoveX") != -1.0f) return false;
    mge_test_inject_key(app, "A", false);
    float x = 0.0f;
    float y = 1.0f;
    mge_input_gamepad_stick(app, 1, true, &x, &y);
    if (x != -1.0f || y != 0.0f) return false;

    /* No window: rumble reports false instead of failing */
    if (mge_input_gamepad_rumble(app, 1, 0.5f, 0.5f, 100)) return false;
    /* Invalid slots and names read as nothing */
    if (mge_input_gamepad_axis(app, -1, "LeftX") != 0.0f) return false;
    if (mge_input_gamepad_button_down(app, 1, NULL)) return false;

    *result = 2; /* Next frame checks that edges expired */
    return true;
}

static void on_update_gamepad(mge_app* app, float dt, void* user_data) {
    (void)dt;
    int* result = (int*)user_data;
    if (*result == 2) {
        /* First frame: the press injected in on_init is still this frame's edge */
        *result = mge_input_gamepad_button_pressed(app, 1, "South") ? 3 : 1;
        return;
    }
    if (*result != 3) return;
    *result = 1;
    if (!mge_input_gamepad_button_down(app, 1, "South")) return;
    if (mge_input_gamepad_button_pressed(app, 1, "South")) return; /* Pressed lasts one frame */
    mge_test_inject_gamepad_button(app, 1, "South", false);
    if (!mge_input_gamepad_button_released(app, 1, "South")) return;
    if (!mge_input_is_action_released(app, "Jump")) return;
    mge_test_inject_gamepad(app, 1, false, NULL);
    if (mge_input_gamepad_count(app) != 0) return;
    *result = 0;
    mge_app_request_stop(app);
}

int test_c_gamepad(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    config.max_frames = 4;

    int testResult = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_gamepad;
    callbacks.on_update = on_update_gamepad;
    callbacks.user_data = &testResult;

    mge_app_run(&config, &callbacks);
    TEST_ASSERT_EQ(testResult, 0);
    return 0;
}
