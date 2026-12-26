/* Colour vision, contrast, size of the text and subtitles (#535), headless */
#include "test_c.h"

#include <stdio.h>
#include <string.h>

typedef struct accessibility_test {
    int frame;
    int result; /* 0: everything as expected */
    size_t commands;
    mge_subtitle_track* track;
} accessibility_test;

#define CHECK_ACCESS(condition)                                                                              \
    do {                                                                                                     \
        if (!(condition) && test->result == 0) test->result = __LINE__;                                      \
    } while (0)

static const char* const kTrack = "1\n00:00:01,000 --> 00:00:02,000\nANA: Hello\n\n"
                                  "2\n00:00:03,000 --> 00:00:04,000\n[Thunder]\n";

static void on_update_accessibility(mge_app* app, float dt, void* user_data) {
    accessibility_test* test = (accessibility_test*)user_data;
    mge_subtitle_settings settings;
    mge_subtitle subtitle;
    mge_color_vision vision = {MGE_COLOR_DEFICIENCY_DEUTAN, false, 1.0f};
    (void)dt;
    switch (test->frame++) {
    case 0:
        CHECK_ACCESS(mge_set_color_vision(app, &vision) == MGE_OK &&
                     mge_set_color_vision(app, NULL) == MGE_OK);
        mge_ui_set_text_scale(app, 2.0f);
        mge_ui_set_high_contrast(app, true);
        mge_subtitle_settings_default(&settings);
        CHECK_ACCESS(settings.enabled && settings.lines == 2 && settings.text_scale == 1.0f);
        settings.captions = false;
        CHECK_ACCESS(mge_subtitle_set_settings(app, &settings) == MGE_OK);
        settings.struct_size = 0;
        CHECK_ACCESS(mge_subtitle_set_settings(app, &settings) == MGE_ERROR_INVALID_ARGUMENT);
        CHECK_ACCESS(mge_subtitle_count(app) == 0 && !mge_subtitle_get(app, 0, &subtitle));
        CHECK_ACCESS(mge_subtitle_say(app, "Ana", "Hello", 60.0f, 0.0f) == MGE_OK);
        CHECK_ACCESS(mge_subtitle_say(app, NULL, "Later", 0.0f, 60.0f) == MGE_OK);
        CHECK_ACCESS(mge_subtitle_caption(app, "Door creaks", 0.0f, 0.0f) == MGE_OK);
        CHECK_ACCESS(mge_subtitle_say(app, "Ana", NULL, 0.0f, 0.0f) == MGE_ERROR_INVALID_ARGUMENT);
        break;
    case 1:
        CHECK_ACCESS(mge_subtitle_count(app) == 1); /* Captions are off */
        CHECK_ACCESS(mge_subtitle_get(app, 0, &subtitle) && strcmp(subtitle.speaker, "Ana") == 0);
        CHECK_ACCESS(strcmp(subtitle.text, "Hello") == 0 && !subtitle.caption);
        mge_subtitle_set_speaker_color(app, "Ana", 1.0f, 0.5f, 0.0f);
        break;
    case 2:
        CHECK_ACCESS(test->commands > 0); /* Drawn */
        mge_subtitle_clear(app);
        CHECK_ACCESS(mge_subtitle_count(app) == 0);
        mge_subtitle_follow(app, test->track, 1.5f);
        CHECK_ACCESS(mge_subtitle_get(app, 0, &subtitle) && strcmp(subtitle.text, "Hello") == 0);
        /* The app keeps it */
        mge_subtitle_track_destroy(test->track);
        test->track = NULL;
        CHECK_ACCESS(mge_subtitle_get(app, 0, &subtitle) && strcmp(subtitle.text, "Hello") == 0);
        mge_subtitle_follow(app, NULL, 0.0f);
        CHECK_ACCESS(mge_subtitle_count(app) == 0);
        break;
    default: mge_app_request_stop(app); break;
    }
}

static void on_render_accessibility(mge_app* app, void* user_data) {
    accessibility_test* test = (accessibility_test*)user_data;
    mge_ui_begin(app, 800.0f, 600.0f);
    mge_subtitle_draw(app, 0.0f);
    mge_ui_end(app);
    if (test->frame == 2) test->commands = mge_ui_command_count(app);
}

int test_c_accessibility(void) {
    const float white[3] = {1.0f, 1.0f, 1.0f};
    const float black[3] = {0.0f, 0.0f, 0.0f};
    const float orange[3] = {0.9f, 0.5f, 0.1f};
    float out[3];
    mge_color_vision vision = {MGE_COLOR_DEFICIENCY_ACHROMAT, true, 1.0f};
    accessibility_test test;
    mge_app_config config;
    mge_app_callbacks callbacks;

    memset(&test, 0, sizeof(test));
    TEST_ASSERT(mge_contrast_ratio(white, black) > 20.9f && mge_contrast_ratio(white, white) == 1.0f);
    TEST_ASSERT(mge_color_vision_apply(&vision, orange, out) == MGE_OK);
    TEST_ASSERT(out[0] - out[2] < 0.01f && out[0] - out[2] > -0.01f); /* Grey */
    TEST_ASSERT(mge_color_vision_apply(NULL, orange, out) == MGE_OK && out[0] > 0.899f && out[0] < 0.901f);
    TEST_ASSERT(mge_color_vision_apply(&vision, NULL, out) == MGE_ERROR_INVALID_ARGUMENT);

    test.track = mge_subtitle_track_parse(kTrack);
    TEST_ASSERT(test.track && mge_subtitle_track_count(test.track) == 2);
    TEST_ASSERT(!mge_subtitle_track_parse("no subtitles") && strlen(mge_last_error()) > 0);
    TEST_ASSERT(!mge_subtitle_track_load("missing.srt"));

    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.headless = true;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_update = on_update_accessibility;
    callbacks.on_render = on_render_accessibility;
    callbacks.user_data = &test;
    TEST_ASSERT(mge_app_run(&config, &callbacks) == 0);
    if (test.result != 0) printf("Check of line %d failed\n", test.result);
    TEST_ASSERT(test.result == 0);
    return 0;
}
