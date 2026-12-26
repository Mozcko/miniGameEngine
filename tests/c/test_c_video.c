/* Video files (#532), headless: opening, playing, jumping and the end */
#include "test_c.h"

#include <stdio.h>
#include <string.h>

typedef struct video_test {
    int frame;
    int result; /* 0: everything as expected */
    int pictures;
    mge_video* video;
} video_test;

#define CHECK_VIDEO(condition)                                                                               \
    do {                                                                                                     \
        if (!(condition) && test->result == 0) test->result = __LINE__;                                      \
    } while (0)

static void on_update_video(mge_app* app, float dt, void* user_data) {
    video_test* test = (video_test*)user_data;
    mge_video_params params;
    mge_video_info info;
    double seconds;
    int i;
    if (test->frame++ == 0) {
        mge_video_params_default(&params);
        CHECK_VIDEO(params.volume == 1.0f && !params.loop && !params.paused);
        CHECK_VIDEO(!mge_video_open(app, "videos/missing.mpg", &params) && strlen(mge_last_error()) > 0);
        CHECK_VIDEO(!mge_video_open(app, NULL, &params));
        params.struct_size = 0;
        CHECK_VIDEO(!mge_video_open(app, "videos/race.mpg", &params));
        mge_video_params_default(&params);
        params.paused = true;
        test->video = mge_video_open(app, "videos/race.mpg", &params);
        CHECK_VIDEO(test->video != NULL);
        CHECK_VIDEO(mge_video_get_info(test->video, &info));
        CHECK_VIDEO(info.width == 320 && info.height == 180 && info.frame_rate == 30.0 && info.has_audio);
        CHECK_VIDEO(info.seconds > 5.0 && info.seconds < 15.0);
        CHECK_VIDEO(!mge_video_is_playing(test->video) && !mge_video_ended(test->video));
        CHECK_VIDEO(mge_video_texture(test->video) == NULL); /* Headless there is none */
        mge_video_play(test->video);
        mge_video_set_volume(test->video, 0.5f);
        CHECK_VIDEO(mge_video_is_playing(test->video));
        return;
    }
    (void)dt;
    /* Other threads decode it, however fast this loop is */
    if (mge_video_update(test->video, 0.001f)) test->pictures++;
    if (test->pictures < 3 && !mge_video_ended(test->video)) return;

    CHECK_VIDEO(test->pictures == 3 && mge_video_pixels(test->video) != NULL);
    CHECK_VIDEO(mge_video_pixels(test->video)[3] == 255);
    mge_video_pause(test->video);
    seconds = mge_video_time(test->video);
    CHECK_VIDEO(seconds > 0.0);
    mge_video_update(test->video, 1.0f);
    CHECK_VIDEO(mge_video_time(test->video) == seconds);
    mge_video_seek(test->video, 3.0);
    CHECK_VIDEO(mge_video_time(test->video) == 3.0);
    mge_video_play(test->video);
    for (i = 0; i < 200 && !mge_video_ended(test->video); i++) mge_video_update(test->video, 0.1f);
    CHECK_VIDEO(mge_video_ended(test->video) && i > 20);
    mge_video_set_loop(test->video, true);
    mge_video_play(test->video);
    CHECK_VIDEO(mge_video_time(test->video) == 0.0);
    for (i = 0; i < 200; i++) mge_video_update(test->video, 0.1f);
    CHECK_VIDEO(mge_video_is_playing(test->video));
    mge_app_request_stop(app);
}

int test_c_video(void) {
    video_test test;
    mge_app_config config;
    mge_app_callbacks callbacks;

    memset(&test, 0, sizeof(test));
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.headless = true;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_update = on_update_video;
    callbacks.user_data = &test;
    TEST_ASSERT(mge_app_run(&config, &callbacks) == 0);
    if (test.result != 0) printf("Check of line %d failed\n", test.result);
    TEST_ASSERT(test.result == 0);
    /* It outlives the app, but there is nothing left */
    TEST_ASSERT(mge_video_ended(test.video) && !mge_video_update(test.video, 0.1f));
    mge_video_destroy(test.video);
    mge_video_destroy(NULL);
    return 0;
}
