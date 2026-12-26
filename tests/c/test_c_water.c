#include "test_c.h"

/* Water and reflections (#526): waves, components and settings in a headless app; and on the GPU, with
 * MGE_CAPTURE=3:<directory>, a pool beside a floor like a mirror, whose picture is read back from there. */

#define WATER_SIZE 128

typedef struct water_state {
    mge_mesh* cube;
    mge_mesh* surface;
    mge_terrain* mirror;
    int result; /* -1: no GPU */
} water_state;

static int check_water(mge_app* app) {
    const float up[3] = {0.0f, 1.0f, 0.0f};
    mge_water water;
    mge_reflection_probe probe, got;
    mge_screen_reflections screen;
    float normal[3], highest = 0.0f;
    int i;
    const mge_entity e = mge_entity_create(app);

    mge_water_default(&water);
    TEST_ASSERT_EQ(water.struct_size, sizeof(water));
    TEST_ASSERT(water.reflection == 1.0f && water.screen_reflections && water.wave_height > 0.0f);
    water.wave_height = 0.5f;
    for (i = 0; i < 400; i++) {
        const float height = mge_water_height_at(&water, (float)i * 0.37f, 2.0f, 3.0);
        TEST_ASSERT(height <= 0.5f && height >= -0.5f);
        if (height > highest) highest = height;
    }
    TEST_ASSERT(highest > 0.15f);
    /* The normal agrees with the heights around it */
    mge_water_normal_at(&water, 4.0f, 2.0f, 3.0, normal);
    TEST_ASSERT(fabsf(-normal[0] / normal[1] - (mge_water_height_at(&water, 4.01f, 2.0f, 3.0) -
                                                mge_water_height_at(&water, 3.99f, 2.0f, 3.0)) /
                                                   0.02f) < 0.001f);
    TEST_ASSERT(mge_water_height_at(NULL, 4.0f, 2.0f, 3.0) != 0.0f); /* The default ones */
    water.wave_height = 0.0f;
    TEST_ASSERT(mge_water_height_at(&water, 4.0f, 2.0f, 3.0) == 0.0f);
    TEST_ASSERT_EQ(mge_renderer_draw_water(app, NULL, NULL, &water, 0.0), MGE_OK); /* Headless */
    TEST_ASSERT_EQ(mge_renderer_draw_water(NULL, NULL, NULL, &water, 0.0), MGE_ERROR_INVALID_ARGUMENT);
    water.struct_size = 0;
    TEST_ASSERT_EQ(mge_renderer_draw_water(app, NULL, NULL, &water, 0.0), MGE_ERROR_INVALID_ARGUMENT);
    mge_water_normal_at(&water, 4.0f, 2.0f, 3.0, normal);
    TEST_ASSERT(memcmp(normal, up, sizeof(up)) == 0);

    mge_reflection_probe_default(&probe);
    TEST_ASSERT(probe.enabled && probe.box_projection && probe.layers == 0xffffffffu);
    TEST_ASSERT(!mge_reflection_probe_has(app, e));
    TEST_ASSERT_EQ(mge_reflection_probe_get(app, e, &got), MGE_ERROR_NOT_FOUND);
    probe.size[1] = 3.0f;
    probe.offset[2] = -1.0f;
    probe.diffuse = 0.25f;
    probe.layers = 5;
    probe.revision = 7;
    TEST_ASSERT_EQ(mge_reflection_probe_set(app, e, &probe), MGE_OK);
    TEST_ASSERT_EQ(mge_reflection_probe_get(app, e, &got), MGE_OK);
    TEST_ASSERT(got.size[1] == 3.0f && got.offset[2] == -1.0f && got.diffuse == 0.25f);
    TEST_ASSERT(got.layers == 5 && got.revision == 7 && got.box_projection && got.enabled);
    TEST_ASSERT(mge_reflection_probe_has(app, e));
    mge_reflection_probe_remove(app, e);
    TEST_ASSERT(!mge_reflection_probe_has(app, e));
    TEST_ASSERT_EQ(mge_reflection_probe_set(app, MGE_NULL_ENTITY, &probe), MGE_ERROR_INVALID_HANDLE);
    TEST_ASSERT_EQ(mge_reflection_probe_set(app, e, NULL), MGE_ERROR_INVALID_ARGUMENT);
    mge_renderer_refresh_probes(app);

    mge_screen_reflections_default(&screen);
    TEST_ASSERT(screen.enabled && screen.steps == 40);
    TEST_ASSERT_EQ(mge_renderer_set_screen_reflections(app, &screen), MGE_OK);
    TEST_ASSERT_EQ(mge_renderer_set_screen_reflections(app, NULL), MGE_OK);
    screen.struct_size = 0;
    TEST_ASSERT_EQ(mge_renderer_set_screen_reflections(app, &screen), MGE_ERROR_INVALID_ARGUMENT);
    return 0;
}

static bool init_water(mge_app* app, void* user) {
    water_state* s = (water_state*)user;
    s->result = check_water(app);
    return s->result == 0;
}

int test_c_water(void) {
    mge_app_config config;
    mge_app_callbacks callbacks;
    water_state state;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.max_frames = 1;
    config.headless = true;
    memset(&state, 0, sizeof(state));
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = init_water;
    callbacks.user_data = &state;
    TEST_ASSERT_EQ(mge_app_run(&config, &callbacks), 0);
    TEST_ASSERT_EQ(state.result, 0);
    return 0;
}

/* All light comes evenly from everywhere, so that the colours are those of the meshes */
static bool init_pool(mge_app* app, void* user) {
    const float origin[3] = {0.0f, 0.0f, -4.0f};
    water_state* s = (water_state*)user;
    mge_lighting even;
    mge_terrain_settings look;
    mge_terrain_layer steel;
    mge_post_settings post;
    mge_reflection_probe probe;
    mge_transform transform;
    const mge_entity e = mge_entity_create(app);
    s->result = 0;
    memset(&even, 0, sizeof(even));
    even.sun_dir[1] = -1.0f;
    even.sky_ambient[0] = even.sky_ambient[1] = even.sky_ambient[2] = 1.0f;
    even.ground_ambient[0] = even.ground_ambient[1] = even.ground_ambient[2] = 1.0f;
    mge_renderer_set_lighting(app, &even);
    mge_sky_set_enabled(app, false);
    mge_post_settings_default(&post); /* Every effect off */
    if (mge_renderer_set_post(app, &post) != MGE_OK) s->result = 5;
    s->cube = mge_mesh_create_cube(app, 1.0f);
    s->surface = mge_mesh_create_grid(app, 4.0f, 8.0f, 4, 8);

    /* On the right a floor like a mirror */
    s->mirror = mge_terrain_create(app, 9, 9, 1.0f, origin);
    mge_terrain_settings_default(&look);
    look.pbr = true;
    if (mge_terrain_set_settings(s->mirror, &look) != MGE_OK) s->result = 1;
    mge_terrain_layer_default(&steel);
    steel.metallic = 1.0f;
    steel.roughness = 0.0f;
    if (mge_terrain_set_layer(s->mirror, 0, &steel) != MGE_OK) s->result = 2;

    memset(&transform, 0, sizeof(transform));
    transform.rotation[3] = transform.scale[0] = transform.scale[1] = transform.scale[2] = 1.0f;
    transform.position[0] = 2.0f;
    transform.position[1] = 2.0f;
    mge_transform_set(app, e, &transform);
    mge_reflection_probe_default(&probe);
    probe.size[0] = 4.0f;
    probe.size[1] = 4.2f;
    probe.size[2] = 10.0f;
    probe.blend = 0.0f;
    if (mge_reflection_probe_set(app, e, &probe) != MGE_OK) s->result = 3;
    return true;
}

static void render_pool(mge_app* app, void* user) {
    water_state* s = (water_state*)user;
    const float yellow[4] = {1.0f, 1.0f, 0.0f, 1.0f}, red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    /* The bottom of the pool is 1 m below the surface at y = 0; the ceiling is above the camera */
    const float bottom[16] = {4, 0, 0, 0, 0, 1, 0, 0, 0, 0, 12, 0, -2, -1.5f, 0, 1};
    const float ceiling[16] = {40, 0, 0, 0, 0, 1, 0, 0, 0, 0, 40, 0, 0, 20.5f, 0, 1};
    const float level[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -2, 0, 0, 1};
    /* From 10 m above, x right and z down; 8 m are 90 % of the view */
    const float view[16] = {1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, -10, 1};
    float proj[16] = {0};
    mge_water water;
    proj[0] = proj[5] = 2.25f;
    proj[10] = -100.0f / 99.0f;
    proj[11] = -1.0f;
    proj[14] = -100.0f / 99.0f;
    mge_renderer_set_camera(app, view, proj);
    mge_renderer_draw_mesh(app, s->cube, bottom, yellow);
    mge_renderer_draw_mesh(app, s->cube, ceiling, red);
    mge_renderer_draw_terrain(app, s->mirror);
    mge_water_default(&water);
    water.wave_height = water.ripples = water.foam = water.reflection = 0.0f;
    memset(water.color, 0, sizeof(water.color));
    water.absorption[0] = 0.6931f; /* Half of the red light arrives */
    water.absorption[1] = 0.0f;
    if (mge_renderer_draw_water(app, s->surface, level, &water, mge_time_elapsed(app)) != MGE_OK)
        s->result = 4;
}

static bool has_colour(const uint8_t* pixels, float x, float z, int r, int g, int b) {
    const int column = (int)((0.5f + x * 0.1125f) * WATER_SIZE),
              row = (int)((0.5f + z * 0.1125f) * WATER_SIZE);
    const uint8_t* p = pixels + (row * WATER_SIZE + column) * 4;
    if (abs(p[0] - r) <= 4 && abs(p[1] - g) <= 4 && abs(p[2] - b) <= 4) return true;
    printf("at %.1f, %.1f: %d %d %d\n", (double)x, (double)z, p[0], p[1], p[2]);
    return false;
}

int test_c_water_gpu(void) {
    const char* capture = getenv("MGE_CAPTURE");
    mge_app_config config;
    mge_app_callbacks callbacks;
    water_state state;
    char path[1024];
    uint8_t* pixels;
    int code, width = 0, height = 0;
    bool right;
    TEST_ASSERT(capture != NULL && strncmp(capture, "3:", 2) == 0);
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.width = config.height = WATER_SIZE;
    config.max_frames = 4;
    config.modules = MGE_MODULE_PLATFORM | MGE_MODULE_GPU | MGE_MODULE_GRAPHICS;
    memset(&state, 0, sizeof(state));
    state.result = -1;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = init_pool;
    callbacks.on_render = render_pool;
    callbacks.user_data = &state;
    code = mge_app_run(&config, &callbacks);
    if (state.result == -1) return 77; /* No GPU */
    TEST_ASSERT_EQ(code, 0);
    TEST_ASSERT_EQ(state.result, 0);
    mge_mesh_destroy(state.cube);
    mge_mesh_destroy(state.surface);
    mge_terrain_destroy(state.mirror);

    snprintf(path, sizeof(path), "%s/frame_3.png", capture + 2);
    pixels = testReadPng(path, &width, &height);
    TEST_ASSERT(pixels != NULL);
    TEST_ASSERT(width == WATER_SIZE && height == WATER_SIZE);
    /* Half of the red light of the bottom, and red from the ceiling that only the probe can see */
    right = has_colour(pixels, -0.5f, 0.0f, 128, 255, 0) && has_colour(pixels, 1.0f, 0.5f, 255, 0, 0);
    free(pixels);
    TEST_ASSERT(right);
    return 0;
}
