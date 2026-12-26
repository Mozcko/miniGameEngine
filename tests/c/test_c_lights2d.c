/* Sprites and 2D lights (#529) */
#include "test_c.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIT_SIZE 64

typedef struct lit_state {
    mge_lighting2d* lighting;
    mge_texture* white;
    mge_texture* slope;
    int result;
} lit_state;

static bool about(float a, float b) {
    return fabsf(a - b) < 0.01f;
}

int test_c_lights2d(void) {
    mge_lighting2d* l = mge_lighting2d_create();
    mge_light2d light;
    mge_sprite sprite;
    const float dark[3] = {0.0f, 0.1f, 0.0f};
    const float low[2] = {0.0f, 0.0f};
    const float high[2] = {200.0f, 100.0f};
    const float wall[4] = {60.0f, 0.0f, 60.0f, 45.0f};
    const float tile[2] = {10.0f, 10.0f};
    const float origin[2] = {30.0f, 70.0f};
    const uint8_t solid[3] = {1, 0, 1};
    float out[3] = {0.0f, 0.0f, 0.0f};

    mge_sprite_default(&sprite);
    TEST_ASSERT(sprite.pivot[0] == 0.5f && sprite.uv_max[1] == 1.0f && sprite.tint[3] == 1.0f);
    mge_light2d_default(&light);
    TEST_ASSERT(light.outer_angle == 180.0f && light.casts_shadow && light.range == 200.0f);
    light.color[0] = light.color[1] = light.color[2] = 1.0f;
    light.range = 100.0f;
    light.height = 0.0f;
    light.softness = 0.0f;
    TEST_ASSERT_EQ(mge_lighting2d_set_ambient(l, dark), MGE_OK);
    TEST_ASSERT_EQ(mge_lighting2d_set_depth(l, 0.0f), MGE_OK);
    TEST_ASSERT_EQ(mge_lighting2d_add_light(l, &light, 40.0f, 40.0f, 0.0f), MGE_OK);
    TEST_ASSERT_EQ(mge_lighting2d_add_occluder(l, wall, 2, false), MGE_OK);
    TEST_ASSERT_EQ(mge_lighting2d_add_tiles(l, solid, 3, 1, tile, origin), MGE_OK);
    TEST_ASSERT_EQ(mge_lighting2d_build(l, low, high), MGE_OK);
    TEST_ASSERT_EQ(mge_lighting2d_light_at(l, 44.0f, 90.0f, out), MGE_OK); /* Between the tiles */
    TEST_ASSERT(about(out[0], 0.5582f) && about(out[1], out[0] + 0.1f));
    TEST_ASSERT_EQ(mge_lighting2d_light_at(l, 34.0f, 90.0f, out), MGE_OK); /* Behind the first tile */
    TEST_ASSERT(about(out[0], 0.0f) && about(out[1], 0.1f));
    TEST_ASSERT_EQ(mge_lighting2d_light_at(l, 90.0f, 40.0f, out), MGE_OK); /* Behind the wall */
    TEST_ASSERT(about(out[0], 0.0f));

    /* A spot to the left */
    mge_lighting2d_clear(l);
    light.inner_angle = 30.0f;
    light.outer_angle = 40.0f;
    TEST_ASSERT_EQ(mge_lighting2d_add_light(l, &light, 100.0f, 50.0f, 3.14159f), MGE_OK);
    TEST_ASSERT_EQ(mge_lighting2d_build(l, low, high), MGE_OK);
    mge_lighting2d_light_at(l, 50.0f, 50.0f, out);
    TEST_ASSERT(about(out[0], 0.5625f));
    mge_lighting2d_light_at(l, 150.0f, 50.0f, out);
    TEST_ASSERT(about(out[0], 0.0f));

    TEST_ASSERT_EQ(mge_lighting2d_add_light(l, NULL, 0, 0, 0), MGE_ERROR_INVALID_ARGUMENT);
    light.struct_size = 0;
    TEST_ASSERT_EQ(mge_lighting2d_add_light(l, &light, 0, 0, 0), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT_EQ(mge_lighting2d_add_occluder(l, wall, 1, true), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT_EQ(mge_lighting2d_add_tiles(l, solid, 0, 1, tile, NULL), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT_EQ(mge_lighting2d_set_depth(l, -1.0f), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT_EQ(mge_lighting2d_light_at(NULL, 0, 0, out), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT_EQ(mge_ui_set_lighting2d(NULL, l, NULL), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT_EQ(mge_ui_sprite(NULL, NULL, &sprite), MGE_ERROR_INVALID_ARGUMENT);
    mge_ui_set_lit(NULL, false);
    mge_lighting2d_destroy(l);
    mge_lighting2d_destroy(NULL);
    return 0;
}

static bool init_lit(mge_app* app, void* user) {
    lit_state* s = (lit_state*)user;
    uint8_t white[8 * 8 * 4];
    uint8_t ramp[8 * 8 * 4];
    int i;
    const float dark[3] = {0.2f, 0.2f, 0.2f};
    s->result = 0;
    memset(white, 255, sizeof(white));
    memset(ramp, 255, sizeof(ramp));
    for (i = 0; i < 64; i++) ramp[i * 4] = ramp[i * 4 + 1] = ramp[i * 4 + 2] = (uint8_t)((i % 8) * 32);
    s->white = mge_texture_create_rgba(app, 8, 8, white);
    s->slope = mge_texture_create_normal_map(app, 8, 8, ramp, 8.0f); /* Rises to the right */
    s->lighting = mge_lighting2d_create();
    if (!s->white || !s->slope || mge_lighting2d_set_ambient(s->lighting, dark) != MGE_OK) s->result = 1;
    return true;
}

static void render_lit(mge_app* app, void* user) {
    lit_state* s = (lit_state*)user;
    const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    mge_light2d light;
    mge_sprite sprite;
    mge_camera2d* camera = mge_camera2d_create(LIT_SIZE, LIT_SIZE);
    mge_camera2d_set_position(camera, 1032.0f, 32.0f);
    mge_light2d_default(&light);
    light.color[0] = light.color[1] = light.color[2] = 0.5f;
    light.range = 1000.0f;
    light.height = 20.0f;
    mge_lighting2d_clear(s->lighting);
    mge_lighting2d_add_light(s->lighting, &light, 1032.0f, 32.0f, 0.0f);
    if (mge_ui_set_lighting2d(app, s->lighting, camera) != MGE_OK) s->result = 2;
    mge_camera2d_destroy(camera);
    mge_ui_rect(app, 0, 0, LIT_SIZE, LIT_SIZE, white);
    mge_sprite_default(&sprite);
    sprite.size[0] = sprite.size[1] = 16.0f;
    sprite.normal_map = s->slope;
    sprite.position[0] = 12.0f; /* Its slope looks away from the light in the middle, the other's to it */
    sprite.position[1] = 32.0f;
    if (mge_ui_sprite(app, s->white, &sprite) != MGE_OK) s->result = 3;
    sprite.position[0] = 52.0f;
    if (mge_ui_sprite(app, s->white, &sprite) != MGE_OK) s->result = 3;
    mge_ui_set_lit(app, false);
    mge_ui_rect(app, 0, 0, 8, 8, white);
}

int test_c_lights2d_gpu(void) {
    const char* capture = getenv("MGE_CAPTURE");
    mge_app_config config;
    mge_app_callbacks callbacks;
    lit_state state;
    char path[1024];
    uint8_t* pixels;
    int code, width = 0, height = 0, middle, left, right, hud;
    TEST_ASSERT(capture != NULL && strncmp(capture, "3:", 2) == 0);
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.width = config.height = LIT_SIZE;
    config.max_frames = 4;
    config.modules = MGE_MODULE_PLATFORM | MGE_MODULE_GPU | MGE_MODULE_GRAPHICS;
    memset(&state, 0, sizeof(state));
    state.result = -1;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = init_lit;
    callbacks.on_render = render_lit;
    callbacks.user_data = &state;
    code = mge_app_run(&config, &callbacks);
    if (state.result == -1) return 77; /* No GPU */
    TEST_ASSERT_EQ(code, 0);
    TEST_ASSERT_EQ(state.result, 0);
    mge_texture_destroy(state.white);
    mge_texture_destroy(state.slope);
    mge_lighting2d_destroy(state.lighting);

    snprintf(path, sizeof(path), "%s/frame_3.png", capture + 2);
    pixels = testReadPng(path, &width, &height);
    TEST_ASSERT(pixels != NULL);
    TEST_ASSERT(width == LIT_SIZE && height == LIT_SIZE);
    middle = pixels[(32 * LIT_SIZE + 32) * 4];
    left = pixels[(32 * LIT_SIZE + 12) * 4];
    right = pixels[(32 * LIT_SIZE + 52) * 4];
    hud = pixels[(3 * LIT_SIZE + 3) * 4];
    free(pixels);
    printf("under the light %d, slope away %d, slope to it %d, HUD %d\n", middle, left, right, hud);
    TEST_ASSERT(abs(middle - 178) <= 3); /* 0.2 + 0.5 */
    /* The normal (-1, 0, 1) / sqrt(2), and light from (1, 0, 1) / sqrt(2) or (-1, 0, 1) / sqrt(2) */
    TEST_ASSERT(abs(left - 51) <= 6 && abs(right - 178) <= 6);
    TEST_ASSERT(hud == 255);
    return 0;
}
