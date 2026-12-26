#include "test_c.h"

/* Terrain (#525): heights, edits, layers and standing on it without a window; and on the GPU, with
 * MGE_CAPTURE=3:<directory>, a flat one seen from above whose picture is read back from there. */

#define TERRAIN_SIZE 128

typedef struct terrain_state {
    mge_terrain* ground;
    mge_physics_world* physics;
    mge_entity ball;
    int result; /* -1: no GPU */
} terrain_state;

static int check_heights(mge_app* app) {
    const float origin[3] = {-16.0f, 5.0f, -16.0f}, moved[3] = {0.0f, 0.0f, 0.0f};
    const float eye[3] = {0.5f, 50.0f, 0.5f}, down[3] = {0.0f, -2.0f, 0.0f};
    static float heights[33 * 33];
    float point[3], normal[3];
    mge_terrain_noise noise;
    int32_t width = 0, depth = 0;
    size_t i;
    mge_terrain* t = mge_terrain_create(app, 33, 33, 1.0f, origin);
    TEST_ASSERT(t != NULL);
    TEST_ASSERT(mge_terrain_create(app, 1, 33, 1.0f, NULL) == NULL);
    TEST_ASSERT(mge_terrain_create(app, 33, 33, 0.0f, NULL) == NULL);
    TEST_ASSERT(mge_terrain_create_from_png(app, "no/such/file.png", 0.0f, 1.0f, 1.0f, NULL) == NULL);
    mge_terrain_get_size(t, &width, &depth);
    TEST_ASSERT(width == 33 && depth == 33);
    TEST_ASSERT(mge_terrain_height_at(t, 3.0f, 4.0f) == 5.0f);

    mge_terrain_raise(t, 0.0f, 0.0f, 6.0f, 3.0f);
    TEST_ASSERT(mge_terrain_height_at(t, 0.0f, 0.0f) == 8.0f && mge_terrain_height_at(t, 9.0f, 0.0f) == 5.0f);
    TEST_ASSERT(mge_terrain_raycast(t, eye, down, 100.0f, point, normal));
    TEST_ASSERT(point[1] > 7.0f && point[1] < 8.0f && normal[1] > 0.5f);
    TEST_ASSERT(!mge_terrain_raycast(t, eye, down, 10.0f, NULL, NULL));
    mge_terrain_normal_at(t, 3.0f, 0.0f, normal);
    TEST_ASSERT(normal[0] > 0.1f);
    mge_terrain_smooth(t, 0.0f, 0.0f, 0.0f, 2.0f);
    TEST_ASSERT(mge_terrain_height_at(t, 0.0f, 0.0f) < 8.0f);
    mge_terrain_flatten(t, 0.0f, 0.0f, 8.0f, 6.0f, 1.0f);
    TEST_ASSERT(mge_terrain_height_at(t, 0.0f, 0.0f) == 6.0f);

    TEST_ASSERT_EQ(mge_terrain_get_heights(t, heights, 12), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT_EQ(mge_terrain_get_heights(t, heights, 33 * 33), MGE_OK);
    TEST_ASSERT(heights[16 * 33 + 16] == 1.0f && heights[0] == 0.0f);
    for (i = 0; i < 33 * 33; i++) heights[i] = (float)(i % 33);
    TEST_ASSERT_EQ(mge_terrain_set_heights(t, heights, 33 * 33), MGE_OK);
    TEST_ASSERT_EQ(mge_terrain_set_heights(t, heights, 33), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT(mge_terrain_height_at(t, -6.0f, 2.0f) == 15.0f);

    mge_terrain_noise_default(&noise);
    noise.height = 4.0f;
    noise.size = 20.0f;
    noise.bend = 3.0f;
    TEST_ASSERT_EQ(mge_terrain_add_noise(t, &noise), MGE_OK);
    TEST_ASSERT(mge_terrain_height_at(t, -6.0f, 2.0f) != 15.0f);
    TEST_ASSERT(fabsf(mge_terrain_height_at(t, -6.0f, 2.0f) - 15.0f) <= 4.0f);
    noise.ridged = true;
    TEST_ASSERT_EQ(mge_terrain_add_noise(t, &noise), MGE_OK);
    noise.octaves = 0;
    TEST_ASSERT_EQ(mge_terrain_add_noise(t, &noise), MGE_ERROR_INVALID_ARGUMENT);

    mge_terrain_set_origin(t, moved);
    TEST_ASSERT_EQ(mge_terrain_get_heights(t, heights, 33 * 33), MGE_OK);
    TEST_ASSERT(mge_terrain_height_at(t, 2.0f, 1.0f) == heights[33 + 2]);
    mge_terrain_destroy(t);
    mge_terrain_destroy(NULL);
    return 0;
}

static int check_layers(mge_app* app) {
    mge_terrain_rule rules[2];
    mge_terrain_settings settings;
    mge_terrain_layer layer;
    mge_terrain* t = mge_terrain_create(app, 65, 65, 1.0f, NULL);
    TEST_ASSERT_EQ(mge_terrain_layer_at(t, 20.0f, 20.0f), 0);
    mge_terrain_raise(t, 32.0f, 32.0f, 20.0f, 30.0f);
    mge_terrain_rule_default(&rules[0]);
    mge_terrain_rule_default(&rules[1]);
    rules[0].layer = 1;
    rules[0].min_slope = 35.0f;
    rules[1].layer = 2;
    rules[1].min_height = 26.0f;
    TEST_ASSERT_EQ(mge_terrain_apply_rules(t, rules, 2), MGE_OK);
    TEST_ASSERT_EQ(mge_terrain_layer_at(t, 2.0f, 2.0f), 0);
    TEST_ASSERT_EQ(mge_terrain_layer_at(t, 22.0f, 32.0f), 1);
    TEST_ASSERT_EQ(mge_terrain_layer_at(t, 32.0f, 32.0f), 2);
    mge_terrain_paint(t, 2.0f, 2.0f, 4.0f, 5, 1.0f);
    TEST_ASSERT_EQ(mge_terrain_layer_at(t, 2.0f, 2.0f), 5);
    rules[1].layer = 8;
    TEST_ASSERT_EQ(mge_terrain_apply_rules(t, rules, 2), MGE_ERROR_INVALID_ARGUMENT);

    mge_terrain_settings_default(&settings);
    TEST_ASSERT(settings.detail == 128.0f && settings.texture_size == 512 && settings.receives_decals);
    settings.pbr = true;
    TEST_ASSERT_EQ(mge_terrain_set_settings(t, &settings), MGE_OK);
    settings.struct_size = 0;
    TEST_ASSERT_EQ(mge_terrain_set_settings(t, &settings), MGE_ERROR_INVALID_ARGUMENT);
    mge_terrain_layer_default(&layer);
    TEST_ASSERT(layer.tile_size == 4.0f && layer.color[0] == 1.0f);
    TEST_ASSERT_EQ(mge_terrain_set_layer(t, 0, &layer), MGE_OK);
    TEST_ASSERT_EQ(mge_terrain_set_layer(t, 8, &layer), MGE_ERROR_INVALID_ARGUMENT);
    mge_renderer_draw_terrain(app, t); /* Nothing without a GPU */
    mge_terrain_destroy(t);
    return 0;
}

static int check_walk(void) {
    const float start[3] = {8.0f, 0.0f, 32.0f}, step[3] = {0.1f, -0.05f, 0.0f};
    mge_terrain_move move;
    int i;
    mge_terrain* t = mge_terrain_create(NULL, 65, 65, 1.0f, NULL);
    mge_terrain_raise(t, 32.0f, 32.0f, 20.0f, 6.0f);
    memset(&move, 0, sizeof(move));
    memcpy(move.feet, start, sizeof(start));
    for (i = 0; i < 480; i++) {
        TEST_ASSERT_EQ(mge_terrain_move_capsule(t, move.feet, 0.3f, 1.8f, step, 45.0f, move.grounded, &move),
                       MGE_OK);
        TEST_ASSERT(fabsf(move.feet[1] - mge_terrain_height_at(t, move.feet[0], move.feet[2])) < 0.2f);
    }
    TEST_ASSERT(move.grounded && move.feet[0] > 50.0f);
    TEST_ASSERT_EQ(mge_terrain_move_capsule(t, start, 0.0f, 1.8f, step, 45.0f, false, &move),
                   MGE_ERROR_INVALID_ARGUMENT);
    mge_terrain_destroy(t);
    return 0;
}

static bool init_terrain(mge_app* app, void* user) {
    terrain_state* s = (terrain_state*)user;
    const mge_entity ground = mge_entity_create(app);
    mge_transform transform;
    mge_rigid_body_desc ball;
    s->result = check_heights(app);
    if (s->result == 0) s->result = check_layers(app);
    if (s->result == 0) s->result = check_walk();

    /* A ball that rolls into a hole, which is deeper a second later */
    s->ground = mge_terrain_create(app, 33, 33, 1.0f, NULL);
    mge_terrain_raise(s->ground, 16.0f, 16.0f, 8.0f, -3.0f);
    s->physics = mge_physics_world_create(NULL);
    memset(&transform, 0, sizeof(transform));
    transform.rotation[3] = transform.scale[0] = transform.scale[1] = transform.scale[2] = 1.0f;
    mge_transform_set(app, ground, &transform);
    if (mge_rigid_body_set_terrain(app, ground, s->ground) != MGE_OK) s->result = 2;
    s->ball = mge_entity_create(app);
    transform.position[0] = 12.0f;
    transform.position[1] = 1.0f;
    transform.position[2] = 16.0f;
    mge_transform_set(app, s->ball, &transform);
    mge_rigid_body_desc_default(&ball, MGE_BODY_SPHERE);
    ball.radius = 0.4f;
    ball.angular_damping = 2.0f;
    mge_rigid_body_set_desc(app, s->ball, &ball);
    return s->result == 0;
}

static void update_terrain(mge_app* app, float dt, void* user) {
    terrain_state* s = (terrain_state*)user;
    mge_transform transform;
    int i;
    (void)dt;
    for (i = 0; i < 600; i++) {
        if (i == 300) {
            mge_terrain_raise(s->ground, 16.0f, 16.0f, 8.0f, -2.0f);
            mge_rigid_body_wake(app, s->ball);
        }
        mge_physics_world_step(s->physics, app, NULL, 1.0f / 60.0f);
    }
    mge_transform_get(app, s->ball, &transform);
    if (fabsf(transform.position[0] - 16.0f) > 1.5f || fabsf(transform.position[1] + 4.6f) > 0.3f) {
        printf("The ball is at %.2f, %.2f\n", (double)transform.position[0], (double)transform.position[1]);
        s->result = 3;
    }
    mge_app_request_stop(app);
}

int test_c_terrain(void) {
    mge_app_config config;
    mge_app_callbacks callbacks;
    terrain_state state;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.max_frames = 5;
    config.headless = true;
    memset(&state, 0, sizeof(state));
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = init_terrain;
    callbacks.on_update = update_terrain;
    callbacks.user_data = &state;
    TEST_ASSERT_EQ(mge_app_run(&config, &callbacks), 0);
    TEST_ASSERT_EQ(state.result, 0);
    /* It outlives the app */
    TEST_ASSERT(mge_terrain_height_at(state.ground, 16.0f, 16.0f) == -5.0f);
    mge_physics_world_destroy(state.physics);
    mge_terrain_destroy(state.ground);
    return 0;
}

static bool init_drawn(mge_app* app, void* user) {
    static const uint8_t blue[4] = {0, 0, 255, 255};
    const float origin[3] = {-16.0f, 0.0f, -16.0f};
    terrain_state* s = (terrain_state*)user;
    mge_lighting bright;
    mge_terrain_layer layer;
    mge_texture* texture;
    memset(&bright, 0, sizeof(bright));
    bright.sun_dir[1] = -1.0f;
    bright.sky_ambient[0] = bright.sky_ambient[1] = bright.sky_ambient[2] = 1.0f;
    mge_renderer_set_lighting(app, &bright);
    mge_sky_set_enabled(app, false);
    s->ground = mge_terrain_create(app, 33, 33, 1.0f, origin);
    mge_terrain_layer_default(&layer);
    layer.color[1] = layer.color[2] = 0.0f;
    s->result = mge_terrain_set_layer(s->ground, 0, &layer) == MGE_OK ? 0 : 1;
    mge_terrain_layer_default(&layer);
    texture = mge_texture_create_rgba(app, 1, 1, blue);
    layer.albedo = texture;
    if (mge_terrain_set_layer(s->ground, 3, &layer) != MGE_OK) s->result = 2;
    mge_texture_destroy(texture); /* It was copied */
    return true;
}

static void render_drawn(mge_app* app, void* user) {
    terrain_state* s = (terrain_state*)user;
    /* From above, 8 m wide: x right, z down */
    const float view[16] = {1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, -20, 1};
    float proj[16] = {0};
    proj[0] = proj[5] = 0.25f;
    proj[10] = -1.0f / 40.0f;
    proj[15] = 1.0f;
    mge_renderer_set_camera(app, view, proj);
    if (mge_time_frame_count(app) == 1) mge_terrain_paint(s->ground, -2.0f, -2.0f, 1.5f, 3, 1.0f);
    mge_renderer_draw_terrain(app, s->ground);
}

static bool is_colour(const uint8_t* pixels, float x, float z, int r, int g, int b) {
    const int column = (int)((x + 4.0f) / 8.0f * TERRAIN_SIZE), row = (int)((z + 4.0f) / 8.0f * TERRAIN_SIZE);
    const uint8_t* p = pixels + (row * TERRAIN_SIZE + column) * 4;
    if (abs(p[0] - r) <= 4 && abs(p[1] - g) <= 4 && abs(p[2] - b) <= 4) return true;
    printf("at %.1f, %.1f: %d %d %d\n", (double)x, (double)z, p[0], p[1], p[2]);
    return false;
}

int test_c_terrain_gpu(void) {
    const char* capture = getenv("MGE_CAPTURE");
    mge_app_config config;
    mge_app_callbacks callbacks;
    terrain_state state;
    char path[1024];
    uint8_t* pixels;
    int code, width = 0, height = 0;
    bool right;
    TEST_ASSERT(capture != NULL && strncmp(capture, "3:", 2) == 0);
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.width = config.height = TERRAIN_SIZE;
    config.max_frames = 4;
    config.modules = MGE_MODULE_PLATFORM | MGE_MODULE_GPU | MGE_MODULE_GRAPHICS;
    memset(&state, 0, sizeof(state));
    state.result = -1;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = init_drawn;
    callbacks.on_render = render_drawn;
    callbacks.user_data = &state;
    code = mge_app_run(&config, &callbacks);
    if (state.result == -1) return 77; /* No GPU */
    TEST_ASSERT_EQ(code, 0);
    TEST_ASSERT_EQ(state.result, 0);
    mge_terrain_destroy(state.ground);

    snprintf(path, sizeof(path), "%s/frame_3.png", capture + 2);
    pixels = testReadPng(path, &width, &height);
    TEST_ASSERT(pixels != NULL);
    TEST_ASSERT(width == TERRAIN_SIZE && height == TERRAIN_SIZE);
    right = is_colour(pixels, -2.0f, -2.0f, 0, 0, 255) && is_colour(pixels, 2.0f, 2.0f, 255, 0, 0);
    free(pixels);
    TEST_ASSERT(right);
    return 0;
}
