#include "test_c.h"

typedef struct LifecycleState {
    bool initCalled;
    int fixedUpdateCount;
    int updateCount;
    int renderCount;
    bool shutdownCalled;
    mge_result loopResult;
    int loopItems[1000];
} LifecycleState;

/* Runs on several threads: it only writes the items of its block */
static void count_items(size_t first, size_t last, void* user_data) {
    LifecycleState* s = (LifecycleState*)user_data;
    for (size_t i = first; i < last; ++i) s->loopItems[i]++;
}

static bool on_init(mge_app* app, void* user_data) {
    LifecycleState* s = (LifecycleState*)user_data;
    s->initCalled = true;
    mge_log_info("TestC", "on_init executed successfully");
    s->loopResult = mge_parallel_for(app, 999, 10, count_items, s);
    return true;
}

static void on_fixed_update(mge_app* app, float fixed_dt, void* user_data) {
    LifecycleState* s = (LifecycleState*)user_data;
    s->fixedUpdateCount++;
    (void)app;
    (void)fixed_dt;
}

static void on_update(mge_app* app, float dt, void* user_data) {
    LifecycleState* s = (LifecycleState*)user_data;
    s->updateCount++;
    (void)dt;

    if (mge_time_frame_count(app) >= 5) {
        mge_app_request_stop(app);
    }
}

static void on_render(mge_app* app, void* user_data) {
    LifecycleState* s = (LifecycleState*)user_data;
    s->renderCount++;
    (void)app;
}

static void on_shutdown(mge_app* app, void* user_data) {
    LifecycleState* s = (LifecycleState*)user_data;
    s->shutdownCalled = true;
    (void)app;
}

int test_c_lifecycle(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.title = "Test Lifecycle";
    config.headless = true;
    config.max_frames = 10;
    config.tick_rate = 60;

    LifecycleState state;
    memset(&state, 0, sizeof(state));
    state.loopResult = MGE_ERROR_INVALID_ARGUMENT;

    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init;
    callbacks.on_fixed_update = on_fixed_update;
    callbacks.on_update = on_update;
    callbacks.on_render = on_render;
    callbacks.on_shutdown = on_shutdown;
    callbacks.user_data = &state;

    const int exitCode = mge_app_run(&config, &callbacks);
    TEST_ASSERT_EQ(exitCode, 0);
    TEST_ASSERT(state.initCalled);
    TEST_ASSERT(state.updateCount >= 5);
    TEST_ASSERT(state.renderCount >= 5);
    TEST_ASSERT(state.shutdownCalled);

    // Every item once, on whatever thread, and no others
    TEST_ASSERT_EQ(state.loopResult, MGE_OK);
    for (int i = 0; i < 999; ++i) TEST_ASSERT_EQ(state.loopItems[i], 1);
    TEST_ASSERT_EQ(state.loopItems[999], 0);
    TEST_ASSERT_EQ(mge_parallel_for(NULL, 1, 1, count_items, &state), MGE_ERROR_INVALID_ARGUMENT);

    // Version check
    TEST_ASSERT_EQ(mge_c_api_version(), MGE_C_API_VERSION);
    TEST_ASSERT(mge_version_string() != NULL);

    // Validation of struct_size in config and callbacks (Item 5)
    mge_app_config zeroCfg = config;
    zeroCfg.struct_size = 0;
    TEST_ASSERT_EQ(mge_app_run(&zeroCfg, &callbacks), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT(strstr(mge_last_error(), "struct_size") != NULL);

    mge_app_config smallCfg = config;
    smallCfg.struct_size = sizeof(mge_app_config) - 1;
    TEST_ASSERT_EQ(mge_app_run(&smallCfg, &callbacks), MGE_ERROR_INVALID_ARGUMENT);

    mge_app_callbacks zeroCb = callbacks;
    zeroCb.struct_size = 0;
    TEST_ASSERT_EQ(mge_app_run(&config, &zeroCb), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT(strstr(mge_last_error(), "struct_size") != NULL);

    mge_app_callbacks smallCb = callbacks;
    smallCb.struct_size = sizeof(mge_app_callbacks) - 1;
    TEST_ASSERT_EQ(mge_app_run(&config, &smallCb), MGE_ERROR_INVALID_ARGUMENT);

    // Extended structs (struct_size > sizeof) should be accepted without error
    typedef struct ExtendedConfig {
        mge_app_config base;
        uint64_t future_fields[4];
    } ExtendedConfig;
    ExtendedConfig extCfg;
    memset(&extCfg, 0, sizeof(extCfg));
    extCfg.base = config;
    extCfg.base.struct_size = sizeof(ExtendedConfig);
    extCfg.base.max_frames = 2;

    typedef struct ExtendedCallbacks {
        mge_app_callbacks base;
        void (*future_hook)(void);
    } ExtendedCallbacks;
    ExtendedCallbacks extCb;
    memset(&extCb, 0, sizeof(extCb));
    extCb.base = callbacks;
    extCb.base.struct_size = sizeof(ExtendedCallbacks);
    extCb.base.on_update = NULL;

    TEST_ASSERT_EQ(mge_app_run(&extCfg.base, &extCb.base), MGE_OK);

    return 0;
}
