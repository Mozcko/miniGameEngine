/* Fonts, outlines and shadows of texts (#533), headless: loading, measuring and the font of the UI */
#include "test_c.h"

#include <stdio.h>
#include <string.h>

typedef struct fonts_test {
    int frame;
    int result; /* 0: everything as expected */
    mge_font* font;
} fonts_test;

#define CHECK_FONTS(condition)                                                                               \
    do {                                                                                                     \
        if (!(condition) && test->result == 0) test->result = __LINE__;                                      \
    } while (0)

static void on_update_fonts(mge_app* app, float dt, void* user_data) {
    fonts_test* test = (fonts_test*)user_data;
    mge_text_effects effects;
    mge_font* other;
    float width = 0.0f, height = 0.0f, twice = 0.0f, kerned = 0.0f, apart = 0.0f;
    (void)dt;
    if (test->frame++ > 0) {
        mge_app_request_stop(app);
        return;
    }
    mge_font_measure(NULL, "abc", 16.0f, &width, &height); /* Built-in */
    CHECK_FONTS(width == 48.0f && height == 20.0f);

    CHECK_FONTS(!mge_font_load(app, "fonts/missing.json", 0.0f) && strlen(mge_last_error()) > 0);
    CHECK_FONTS(!mge_font_load(app, "fonts/missing.ttf", 20.0f));
    CHECK_FONTS(!mge_font_load(app, NULL, 20.0f));
    test->font = mge_font_load(app, "fonts/inter.json", 0.0f);
    CHECK_FONTS(test->font != NULL);
    mge_font_measure(test->font, "Hello", 20.0f, &width, &height);
    mge_font_measure(test->font, "Hello", 40.0f, &twice, NULL);
    CHECK_FONTS(width > 40.0f && width < 60.0f && height > 20.0f);
    CHECK_FONTS(twice > width * 1.99f && twice < width * 2.01f);
    mge_font_measure(test->font, "AV", 100.0f, &kerned, NULL);
    mge_font_measure(test->font, "A", 100.0f, &width, NULL);
    mge_font_measure(test->font, "V", 100.0f, &apart, NULL);
    CHECK_FONTS(kerned < width + apart - 3.0f);

    mge_text_effects_default(&effects);
    CHECK_FONTS(effects.outline == 0.0f && effects.outline_color[3] == 1.0f);
    effects.outline = 2.0f;
    CHECK_FONTS(mge_ui_set_text_effects(app, &effects) == MGE_OK);
    CHECK_FONTS(mge_ui_set_text_effects(app, NULL) == MGE_OK);
    CHECK_FONTS(mge_ui_set_font(app, test->font, 20.0f) == MGE_OK);
    mge_ui_begin(app, 800.0f, 600.0f);
    mge_ui_label(app, "Hello");
    CHECK_FONTS(mge_ui_set_font(app, NULL, 0.0f) == MGE_ERROR);
    mge_ui_end(app);
    CHECK_FONTS(mge_ui_command_count(app) > 0);
    effects.struct_size = 0;
    CHECK_FONTS(mge_ui_set_text_effects(app, &effects) == MGE_ERROR_INVALID_ARGUMENT);

    /* The UI lets go of a font that is destroyed */
    other = mge_font_load(app, "fonts/inter.json", 0.0f);
    CHECK_FONTS(mge_ui_set_font(app, other, 20.0f) == MGE_OK);
    mge_font_destroy(other);
    mge_ui_begin(app, 800.0f, 600.0f);
    mge_ui_label(app, "Hello");
    mge_ui_end(app);
}

int test_c_fonts(void) {
    fonts_test test;
    mge_app_config config;
    mge_app_callbacks callbacks;
    float width = 0.0f;

    memset(&test, 0, sizeof(test));
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.headless = true;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_update = on_update_fonts;
    callbacks.user_data = &test;
    TEST_ASSERT(mge_app_run(&config, &callbacks) == 0);
    if (test.result != 0) printf("Check of line %d failed\n", test.result);
    TEST_ASSERT(test.result == 0);
    /* It outlives the app */
    mge_font_measure(test.font, "Hello", 20.0f, &width, NULL);
    TEST_ASSERT(width > 40.0f);
    mge_font_destroy(test.font);
    return 0;
}
