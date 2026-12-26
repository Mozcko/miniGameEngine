#include "test_c.h"

/* Decals (#524): the component in a headless app; and on the GPU, with MGE_CAPTURE=3:<directory>, a floor
 * seen from above whose picture is read back from there. */

#define DECAL_SIZE 128

typedef struct decal_state {
    mge_mesh* cube;
    mge_entity sign;
    mge_entity shot;
    bool ended;
    int result; /* -1: no GPU */
} decal_state;

static int check_components(mge_app* app, decal_state* s) {
    const float point[3] = {1.0f, 2.0f, 3.0f}, up[3] = {0.0f, 1.0f, 0.0f};
    mge_decal_material material;
    mge_decal decal, got;
    mge_transform transform;
    const mge_entity e = mge_entity_create(app);
    mge_decal_material_default(&material);
    TEST_ASSERT_EQ(material.struct_size, sizeof(material));
    TEST_ASSERT(material.roughness == 1.0f && material.albedo_strength == 1.0f && material.emissive == 0.0f);
    TEST_ASSERT_EQ(mge_decal_material_set(app, "sign", &material), MGE_OK);
    TEST_ASSERT_EQ(mge_decal_material_set(app, "sign", NULL), MGE_OK);
    TEST_ASSERT_EQ(mge_decal_material_set(app, NULL, NULL), MGE_ERROR_INVALID_ARGUMENT);
    material.struct_size = 0;
    TEST_ASSERT_EQ(mge_decal_material_set(app, "sign", &material), MGE_ERROR_INVALID_ARGUMENT);

    mge_decal_default(&decal);
    TEST_ASSERT(decal.enabled && decal.color[3] == 1.0f && decal.lifetime == 0.0f);
    TEST_ASSERT_STR_EQ(decal.material, "");
    TEST_ASSERT(!mge_decal_has(app, e));
    decal.material = "sign";
    decal.order = -4;
    decal.size[0] = 2.0f;
    TEST_ASSERT_EQ(mge_decal_set(app, e, &decal), MGE_OK);
    TEST_ASSERT_EQ(mge_decal_get(app, e, &got), MGE_OK);
    TEST_ASSERT_STR_EQ(got.material, "sign");
    TEST_ASSERT(got.order == -4 && got.size[0] == 2.0f);
    TEST_ASSERT_EQ(mge_decal_set(app, e, &got), MGE_OK); /* With its own string */
    TEST_ASSERT_EQ(mge_decal_get(app, e, &got), MGE_OK);
    TEST_ASSERT_STR_EQ(got.material, "sign");
    mge_decal_remove(app, e);
    TEST_ASSERT_EQ(mge_decal_get(app, e, &got), MGE_ERROR_NOT_FOUND);
    TEST_ASSERT_EQ(mge_decal_set(app, MGE_NULL_ENTITY, &decal), MGE_ERROR_INVALID_HANDLE);
    decal.material = NULL;
    TEST_ASSERT_EQ(mge_decal_set(app, e, &decal), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT(mge_decal_place(app, &decal, point, up, 0.0f) == MGE_NULL_ENTITY);

    decal.material = "sign";
    s->sign = mge_decal_place(app, &decal, point, up, 0.0f);
    TEST_ASSERT_EQ(mge_transform_get(app, s->sign, &transform), MGE_OK);
    TEST_ASSERT(transform.position[2] == 3.0f);
    decal.lifetime = 0.02f;
    s->shot = mge_decal_place(app, &decal, point, up, 0.0f);
    TEST_ASSERT(mge_decal_has(app, s->shot));
    return 0;
}

static bool init_components(mge_app* app, void* user) {
    decal_state* s = (decal_state*)user;
    s->result = check_components(app, s);
    return s->result == 0;
}

static void update_components(mge_app* app, float dt, void* user) {
    decal_state* s = (decal_state*)user;
    mge_decal decal;
    (void)dt;
    if (mge_decal_has(app, s->shot)) return;
    s->ended = true;
    if (mge_decal_get(app, s->sign, &decal) != MGE_OK || decal.age < 0.02f) s->result = 3;
    mge_app_request_stop(app);
}

int test_c_decals(void) {
    mge_app_config config;
    mge_app_callbacks callbacks;
    decal_state state;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.max_frames = 10000000; /* It stops when the short one has ended */
    config.headless = true;
    memset(&state, 0, sizeof(state));
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = init_components;
    callbacks.on_update = update_components;
    callbacks.user_data = &state;
    TEST_ASSERT_EQ(mge_app_run(&config, &callbacks), 0);
    TEST_ASSERT_EQ(state.result, 0);
    TEST_ASSERT(state.ended);
    return 0;
}

static bool init_decals(mge_app* app, void* user) {
    /* From the top: red and green, then blue and nothing */
    static const uint8_t pixels[16] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 0};
    const float point[3] = {0.0f, 0.0f, 0.0f}, up[3] = {0.0f, 1.0f, 0.0f};
    decal_state* s = (decal_state*)user;
    mge_lighting bright;
    mge_decal_material material;
    mge_decal decal;
    mge_texture* texture;
    s->cube = mge_mesh_create_cube(app, 1.0f);
    memset(&bright, 0, sizeof(bright));
    bright.sun_dir[1] = -1.0f;
    bright.sky_ambient[0] = bright.sky_ambient[1] = bright.sky_ambient[2] = 1.0f;
    mge_renderer_set_lighting(app, &bright);
    mge_sky_set_enabled(app, false);
    texture = mge_texture_create_rgba(app, 2, 2, pixels);
    mge_decal_material_default(&material);
    material.albedo = texture;
    s->result = mge_decal_material_set(app, "corners", &material) == MGE_OK ? 0 : 1;
    mge_texture_destroy(texture); /* It was copied */
    if (mge_decal_material_set(app, "paint", NULL) != MGE_OK) s->result = 2;
    mge_decal_default(&decal);
    decal.material = "corners";
    decal.size[0] = decal.size[1] = 4.0f;
    mge_decal_place(app, &decal, point, up, 0.0f);
    decal.material = "paint";
    decal.order = 1;
    decal.size[0] = decal.size[1] = 1.0f;
    decal.color[1] = 0.0f;
    mge_decal_place(app, &decal, point, up, 0.0f);
    return true;
}

static void render_decals(mge_app* app, void* user) {
    decal_state* s = (decal_state*)user;
    const float floor_model[16] = {8, 0, 0, 0, 0, 1, 0, 0, 0, 0, 8, 0, 0, -0.5f, 0, 1};
    /* From above, 8 m wide: x right, z down */
    const float view[16] = {1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, -20, 1};
    float proj[16] = {0};
    proj[0] = proj[5] = 0.25f;
    proj[10] = -1.0f / 40.0f;
    proj[15] = 1.0f;
    mge_renderer_set_camera(app, view, proj);
    mge_renderer_draw_mesh(app, s->cube, floor_model, NULL);
}

static bool has_colour(const uint8_t* pixels, float x, float z, int r, int g, int b) {
    const int column = (int)((x + 4.0f) / 8.0f * DECAL_SIZE), row = (int)((z + 4.0f) / 8.0f * DECAL_SIZE);
    const uint8_t* p = pixels + (row * DECAL_SIZE + column) * 4;
    if (abs(p[0] - r) <= 4 && abs(p[1] - g) <= 4 && abs(p[2] - b) <= 4) return true;
    printf("at %.1f, %.1f: %d %d %d\n", (double)x, (double)z, p[0], p[1], p[2]);
    return false;
}

int test_c_decals_gpu(void) {
    const char* capture = getenv("MGE_CAPTURE");
    mge_app_config config;
    mge_app_callbacks callbacks;
    decal_state state;
    char path[1024];
    uint8_t* pixels;
    int code, width = 0, height = 0;
    bool right;
    TEST_ASSERT(capture != NULL && strncmp(capture, "3:", 2) == 0);
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.width = config.height = DECAL_SIZE;
    config.max_frames = 4;
    config.modules = MGE_MODULE_PLATFORM | MGE_MODULE_GPU | MGE_MODULE_GRAPHICS;
    memset(&state, 0, sizeof(state));
    state.result = -1;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = init_decals;
    callbacks.on_render = render_decals;
    callbacks.user_data = &state;
    code = mge_app_run(&config, &callbacks);
    if (state.result == -1) return 77; /* No GPU */
    TEST_ASSERT_EQ(code, 0);
    TEST_ASSERT_EQ(state.result, 0);
    mge_mesh_destroy(state.cube);

    snprintf(path, sizeof(path), "%s/frame_3.png", capture + 2);
    pixels = testReadPng(path, &width, &height);
    TEST_ASSERT(pixels != NULL);
    TEST_ASSERT(width == DECAL_SIZE && height == DECAL_SIZE);
    right = has_colour(pixels, -1.5f, -1.5f, 255, 0, 0) && has_colour(pixels, 1.5f, -1.5f, 0, 255, 0) &&
            has_colour(pixels, -1.5f, 1.5f, 0, 0, 255) && has_colour(pixels, 1.5f, 1.5f, 255, 255, 255) &&
            has_colour(pixels, 0.1f, 0.1f, 255, 0, 255) && has_colour(pixels, 3.0f, 0.0f, 255, 255, 255);
    free(pixels);
    TEST_ASSERT(right);
    return 0;
}
