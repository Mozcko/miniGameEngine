/* Replays (#537) */
#include "test_c.h"

#include <stdio.h>
#include <string.h>

typedef struct replay_test {
    char path[512];
    bool play;
    int wrong; /* Playing: the fixed step where the state is made another, or -1 */
    uint64_t seed;
    uint64_t state;
    int steps;
    mge_result result;
    uint64_t frames, frame_count, diverged_at;
} replay_test;

static bool on_init_replay(mge_app* app, void* user_data) {
    replay_test* test = (replay_test*)user_data;
    test->result = mge_replay_play(app, "no such file", false);
    if (test->result == MGE_OK || mge_replay_get_mode(app) != MGE_REPLAY_OFF) return false;
    test->result = test->play ? mge_replay_play(app, test->path, false) : mge_replay_record(app, test->path);
    /* Another seed when it is played: the one that was recorded comes back */
    test->seed = mge_replay_value(app, "seed", test->play ? 1 : 1234567890123u);
    test->state = test->seed;
    return test->result == MGE_OK &&
           mge_replay_get_mode(app) == (test->play ? MGE_REPLAY_PLAYING : MGE_REPLAY_RECORDING);
}

static void on_fixed_update_replay(mge_app* app, float dt, void* user_data) {
    replay_test* test = (replay_test*)user_data;
    (void)app;
    (void)dt;
    test->state = test->state * 6364136223846793005u + 1442695040888963407u;
    if (test->steps++ == test->wrong) test->state++;
}

static void on_update_replay(mge_app* app, float dt, void* user_data) {
    replay_test* test = (replay_test*)user_data;
    (void)dt;
    mge_replay_add_state(app, &test->state, sizeof(test->state));
    mge_replay_add_state(app, &test->steps, sizeof(test->steps));
    if (!test->play && test->steps >= 5) mge_app_request_stop(app);
}

static void on_shutdown_replay(mge_app* app, void* user_data) {
    replay_test* test = (replay_test*)user_data;
    test->frames = mge_replay_frame(app);
    test->frame_count = mge_replay_frame_count(app);
    test->diverged_at = mge_replay_diverged_at(app);
}

static int run_replay(replay_test* test, bool play, int wrong) {
    mge_app_config config;
    mge_app_callbacks callbacks;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    test->play = play;
    test->wrong = wrong;
    test->steps = 0;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_replay;
    callbacks.on_fixed_update = on_fixed_update_replay;
    callbacks.on_update = on_update_replay;
    callbacks.on_shutdown = on_shutdown_replay;
    callbacks.user_data = test;
    return mge_app_run(&config, &callbacks);
}

int test_c_replays(void) {
    replay_test test;
    uint64_t frames, state;
    const char* folder = mge_user_data_path("miniGameEngine", "c_tests");
    memset(&test, 0, sizeof(test));
    TEST_ASSERT(folder != NULL);
    snprintf(test.path, sizeof(test.path), "%s/test.replay", folder);

    TEST_ASSERT_EQ(run_replay(&test, false, -1), 0);
    frames = test.frames;
    state = test.state;
    TEST_ASSERT(frames > 0);

    TEST_ASSERT_EQ(run_replay(&test, true, -1), 0);
    TEST_ASSERT(test.frame_count == frames && test.frames == frames);
    TEST_ASSERT(test.seed == 1234567890123u && test.state == state);
    TEST_ASSERT(test.diverged_at == 0);

    TEST_ASSERT_EQ(run_replay(&test, true, 2), 1);
    TEST_ASSERT(test.diverged_at > 0 && test.diverged_at <= frames);
    remove(test.path);

    TEST_ASSERT(mge_replay_record(NULL, "x") == MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT(mge_replay_value(NULL, "seed", 7) == 7);
    TEST_ASSERT(mge_replay_get_mode(NULL) == MGE_REPLAY_OFF);
    return 0;
}
