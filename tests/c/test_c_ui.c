#include "test_c.h"

/* --- UI toolkit, driven headless with an injected gamepad --- */

typedef struct ui_state {
    int frame;
    int play_clicks;
    bool sound;
    int sound_changes;
    float volume;
    size_t commands;
    bool outside_ignored;
    int result;
} ui_state;

static void press(mge_app* app, const char* button, int frame, int on_frame) {
    mge_test_inject_gamepad_button(app, 0, button, frame == on_frame);
}

static void on_update_ui(mge_app* app, float dt, void* user_data) {
    ui_state* s = (ui_state*)user_data;
    (void)dt;
    if (s->frame == 0) mge_test_inject_gamepad(app, 0, true, "Test Pad");
    /* Frame 1: focus the first widget; 2: confirm it; 3: move to the toggle; 4: confirm it */
    press(app, "DpadDown", s->frame, 1);
    if (s->frame == 3) mge_test_inject_gamepad_button(app, 0, "DpadDown", true);
    press(app, "South", s->frame, s->frame == 2 || s->frame == 4 ? s->frame : -1);
}

static void on_render_ui(mge_app* app, void* user_data) {
    ui_state* s = (ui_state*)user_data;
    /* Widgets outside begin/end do nothing */
    if (mge_ui_button(app, "Outside")) s->outside_ignored = false;

    mge_ui_begin(app, 320.0f, 240.0f);
    mge_ui_begin_panel_anchored(app, "menu", MGE_UI_CENTER, 200.0f, 0.0f);
    mge_ui_label(app, "Main menu");
    if (mge_ui_button(app, "Play")) s->play_clicks++;
    if (mge_ui_toggle(app, "Sound", &s->sound)) s->sound_changes++;
    mge_ui_slider(app, "Volume", &s->volume, 0.0f, 1.0f, 0.1f);
    mge_ui_begin_row(app);
    mge_ui_progress_bar(app, 0.5f, "50%");
    mge_ui_end_layout(app);
    mge_ui_end_panel(app);
    mge_ui_end(app);
    s->commands = mge_ui_command_count(app);
    s->frame++;
}

static int test_ui(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    config.max_frames = 6;

    ui_state state;
    memset(&state, 0, sizeof(state));
    state.outside_ignored = true;
    state.volume = 0.5f;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_update = on_update_ui;
    callbacks.on_render = on_render_ui;
    callbacks.user_data = &state;
    TEST_ASSERT_EQ(mge_app_run(&config, &callbacks), 0);

    TEST_ASSERT_EQ(state.frame, 6);
    TEST_ASSERT(state.commands > 4); /* Panel, label, button, toggle, slider, bar */
    TEST_ASSERT_EQ(state.play_clicks, 1);
    TEST_ASSERT_EQ(state.sound_changes, 1);
    TEST_ASSERT(state.sound);
    TEST_ASSERT(state.outside_ignored);
    return 0;
}

/* --- Localization --- */

static int test_localization(void) {
    mge_localization* loc = mge_localization_create();
    TEST_ASSERT(loc != NULL);
    TEST_ASSERT(mge_localization_load_csv(loc, "key,en,es\n"
                                               "hello,Hello,Hola\n"
                                               "apples.one,{n} apple,{n} manzana\n"
                                               "apples.other,{n} apples,{n} manzanas\n"
                                               "line_greet,Good evening,Buenas noches\n"));
    TEST_ASSERT_STR_EQ(mge_tr(loc, "hello"), "Hello");
    TEST_ASSERT_STR_EQ(mge_tr(loc, "missing"), "missing");
    TEST_ASSERT_STR_EQ(mge_tr_plural(loc, "apples", 1), "1 apple");
    TEST_ASSERT_STR_EQ(mge_tr_plural(loc, "apples", 3), "3 apples");
    mge_localization_set_language(loc, "es");
    TEST_ASSERT_STR_EQ(mge_localization_language(loc), "es");
    TEST_ASSERT_STR_EQ(mge_tr(loc, "hello"), "Hola");
    TEST_ASSERT(!mge_localization_load_csv(loc, "key,en\n\"unterminated,x\n"));
    TEST_ASSERT(strlen(mge_last_error()) > 0);
    mge_localization_destroy(loc);
    return 0;
}

/* --- Dialogue --- */

static const char* kScript = "title: Start\n"
                             "---\n"
                             "<<set $gold to 5>>\n"
                             "Guard: Halt! Who goes there? #line:line_greet\n"
                             "<<shake 0.5 \"hard hit\">>\n"
                             "-> Bribe him <<if $gold >= 10>>\n"
                             "    Guard: Fine, pass.\n"
                             "-> Talk\n"
                             "    Guard: Nice try, {$name}.\n"
                             "    <<jump End>>\n"
                             "===\n"
                             "title: End\n"
                             "---\n"
                             "The gate stays shut.\n"
                             "===\n";

static int test_dialogue(void) {
    TEST_ASSERT(mge_dialogue_create("title: Bad\n---\n<<if>>\n===\n") == NULL);
    TEST_ASSERT(strlen(mge_last_error()) > 0);

    mge_dialogue* d = mge_dialogue_create(kScript);
    TEST_ASSERT(d != NULL);
    TEST_ASSERT(mge_dialogue_has_node(d, "End"));
    TEST_ASSERT(!mge_dialogue_start(d, "Nowhere"));
    mge_dialogue_set_string(d, "name", "Ana");
    TEST_ASSERT(mge_dialogue_start(d, "Start"));

    TEST_ASSERT_EQ(mge_dialogue_advance(d), MGE_DIALOGUE_LINE);
    TEST_ASSERT_STR_EQ(mge_dialogue_line_speaker(d), "Guard");
    TEST_ASSERT_STR_EQ(mge_dialogue_line_text(d), "Halt! Who goes there?");
    TEST_ASSERT_STR_EQ(mge_dialogue_line_id(d), "line_greet");
    TEST_ASSERT(fabs(mge_dialogue_get_number(d, "gold") - 5.0) < 1e-9);

    TEST_ASSERT_EQ(mge_dialogue_advance(d), MGE_DIALOGUE_COMMAND);
    TEST_ASSERT_STR_EQ(mge_dialogue_command_name(d), "shake");
    TEST_ASSERT_EQ(mge_dialogue_command_arg_count(d), 2);
    TEST_ASSERT_STR_EQ(mge_dialogue_command_arg(d, 0), "0.5");

    TEST_ASSERT_EQ(mge_dialogue_advance(d), MGE_DIALOGUE_OPTIONS);
    TEST_ASSERT_EQ(mge_dialogue_current_step(d), MGE_DIALOGUE_OPTIONS);
    TEST_ASSERT_EQ(mge_dialogue_option_count(d), 2);
    TEST_ASSERT_STR_EQ(mge_dialogue_option_text(d, 0), "Bribe him");
    TEST_ASSERT(!mge_dialogue_option_available(d, 0));
    TEST_ASSERT(mge_dialogue_option_available(d, 1));

    /* Save here, choose, then restore and choose again */
    char saved[4096];
    strncpy(saved, mge_dialogue_save(d), sizeof(saved) - 1);
    saved[sizeof(saved) - 1] = '\0';
    TEST_ASSERT(strlen(saved) > 2);

    TEST_ASSERT_EQ(mge_dialogue_choose(d, 5), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT_EQ(mge_dialogue_choose(d, 1), MGE_OK);
    TEST_ASSERT_EQ(mge_dialogue_advance(d), MGE_DIALOGUE_LINE);
    TEST_ASSERT_STR_EQ(mge_dialogue_line_text(d), "Nice try, Ana.");
    TEST_ASSERT_EQ(mge_dialogue_advance(d), MGE_DIALOGUE_LINE);
    TEST_ASSERT_STR_EQ(mge_dialogue_line_text(d), "The gate stays shut.");
    TEST_ASSERT_STR_EQ(mge_dialogue_line_speaker(d), "");
    TEST_ASSERT_EQ(mge_dialogue_advance(d), MGE_DIALOGUE_END);
    TEST_ASSERT_EQ(mge_dialogue_visit_count(d, "End"), 1);

    TEST_ASSERT(mge_dialogue_restore(d, saved));
    TEST_ASSERT_EQ(mge_dialogue_current_step(d), MGE_DIALOGUE_OPTIONS);
    TEST_ASSERT(!mge_dialogue_restore(d, "{not json"));

    /* Localized lines by #line:id */
    mge_localization* loc = mge_localization_create();
    TEST_ASSERT(mge_localization_load_csv(loc, "key,en,es\nline_greet,Good evening,Buenas noches\n"));
    mge_localization_set_language(loc, "es");
    mge_dialogue_set_localization(d, loc);
    mge_dialogue_set_bool(d, "seen", true);
    TEST_ASSERT(mge_dialogue_get_bool(d, "seen"));
    TEST_ASSERT(mge_dialogue_start(d, "Start"));
    TEST_ASSERT_EQ(mge_dialogue_advance(d), MGE_DIALOGUE_LINE);
    TEST_ASSERT_STR_EQ(mge_dialogue_line_text(d), "Buenas noches");
    mge_dialogue_set_localization(d, NULL);
    mge_localization_destroy(loc);
    mge_dialogue_destroy(d);
    return 0;
}

int test_c_ui(void) {
    if (test_localization() != 0) return 1;
    if (test_dialogue() != 0) return 1;
    if (test_ui() != 0) return 1;
    return 0;
}
