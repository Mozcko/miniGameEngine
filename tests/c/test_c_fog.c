/* Volumetric fog (#527) */
#include "test_c.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FOG_SIZE 64

typedef struct fog_state {
    mge_mesh* cube;
    int result;
} fog_state;

static int check_fog(mge_app* app) {
    mge_volumetric_fog fog;
    mge_volumetric_fog_default(&fog);
    TEST_ASSERT(fog.enabled && fog.density > 0.0f && fog.color[2] == 1.0f);
    TEST_ASSERT(fog.cells[0] == 160 && fog.cells[2] == 64 && fog.samples == 2);
    TEST_ASSERT_EQ(mge_renderer_set_volumetric_fog(app, &fog), MGE_OK);
    TEST_ASSERT_EQ(mge_renderer_set_volumetric_fog(app, NULL), MGE_OK);
    TEST_ASSERT_EQ(mge_renderer_set_volumetric_fog(NULL, &fog), MGE_ERROR_INVALID_ARGUMENT);
    fog.struct_size = 0;
    TEST_ASSERT_EQ(mge_renderer_set_volumetric_fog(app, &fog), MGE_ERROR_INVALID_ARGUMENT);
    return 0;
}

static bool init_fog(mge_app* app, void* user) {
    fog_state* s = (fog_state*)user;
    s->result = check_fog(app);
    return s->result == 0;
}

int test_c_fog(void) {
    mge_app_config config;
    mge_app_callbacks callbacks;
    fog_state state;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.max_frames = 1;
    config.headless = true;
    memset(&state, 0, sizeof(state));
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = init_fog;
    callbacks.user_data = &state;
    TEST_ASSERT_EQ(mge_app_run(&config, &callbacks), 0);
    TEST_ASSERT_EQ(state.result, 0);
    return 0;
}

/* White boxes in even light and black smoke that takes half of it every 10 m */
static bool init_smoke(mge_app* app, void* user) {
    fog_state* s = (fog_state*)user;
    mge_lighting even;
    mge_volumetric_fog fog;
    s->result = 0;
    memset(&even, 0, sizeof(even));
    even.sun_dir[1] = -1.0f;
    even.sky_ambient[0] = even.sky_ambient[1] = even.sky_ambient[2] = 1.0f;
    even.ground_ambient[0] = even.ground_ambient[1] = even.ground_ambient[2] = 1.0f;
    mge_renderer_set_lighting(app, &even);
    mge_sky_set_enabled(app, false);
    s->cube = mge_mesh_create_cube(app, 1.0f);
    mge_volumetric_fog_default(&fog);
    fog.density = 0.06931f;
    memset(fog.color, 0, sizeof(fog.color));
    fog.distance = 40.0f;
    fog.cells[0] = fog.cells[1] = 8;
    if (mge_renderer_set_volumetric_fog(app, &fog) != MGE_OK) s->result = 1;
    return true;
}

static void render_smoke(mge_app* app, void* user) {
    fog_state* s = (fog_state*)user;
    const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    /* Their fronts are 10 m and 20 m away from the camera, which looks along -z */
    const float close[16] = {8, 0, 0, 0, 0, 8, 0, 0, 0, 0, 1, 0, -4, 0, -10.5f, 1};
    const float away[16] = {16, 0, 0, 0, 0, 16, 0, 0, 0, 0, 1, 0, 8, 0, -20.5f, 1};
    const float view[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float proj[16] = {0};
    proj[0] = proj[5] = 2.25f;
    proj[10] = -100.0f / 99.0f;
    proj[11] = -1.0f;
    proj[14] = -100.0f / 99.0f;
    mge_renderer_set_camera(app, view, proj);
    mge_renderer_draw_mesh(app, s->cube, close, white);
    mge_renderer_draw_mesh(app, s->cube, away, white);
}

int test_c_fog_gpu(void) {
    const char* capture = getenv("MGE_CAPTURE");
    mge_app_config config;
    mge_app_callbacks callbacks;
    fog_state state;
    char path[1024];
    uint8_t* pixels;
    int code, width = 0, height = 0, half, quarter;
    TEST_ASSERT(capture != NULL && strncmp(capture, "3:", 2) == 0);
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.width = config.height = FOG_SIZE;
    config.max_frames = 4;
    config.modules = MGE_MODULE_PLATFORM | MGE_MODULE_GPU | MGE_MODULE_GRAPHICS;
    memset(&state, 0, sizeof(state));
    state.result = -1;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = init_smoke;
    callbacks.on_render = render_smoke;
    callbacks.user_data = &state;
    code = mge_app_run(&config, &callbacks);
    if (state.result == -1) return 77; /* No GPU */
    TEST_ASSERT_EQ(code, 0);
    TEST_ASSERT_EQ(state.result, 0);
    mge_mesh_destroy(state.cube);

    snprintf(path, sizeof(path), "%s/frame_3.png", capture + 2);
    pixels = testReadPng(path, &width, &height);
    TEST_ASSERT(pixels != NULL);
    TEST_ASSERT(width == FOG_SIZE && height == FOG_SIZE);
    half = pixels[(32 * FOG_SIZE + 26) * 4];
    quarter = pixels[(32 * FOG_SIZE + 38) * 4];
    free(pixels);
    printf("behind 10 m of smoke: %d, 20 m: %d\n", half, quarter);
    TEST_ASSERT(abs(half - 127) <= 3 && abs(quarter - 64) <= 3);
    return 0;
}
