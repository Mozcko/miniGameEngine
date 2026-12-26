#include "test_c.h"

/* A few hundred lights (#520), each on its own part of the floor. Needs a GPU, and MGE_CAPTURE=2:<directory>:
 * the picture is read back from there. */

#define SIDE 14
#define SPACING 4.0f
#define SIZE 256

typedef struct lights_state {
    mge_mesh* cube;
    int result;
} lights_state;

static float place(int i) {
    return ((float)i - (float)(SIDE - 1) * 0.5f) * SPACING;
}

static bool on_init_lights(mge_app* app, void* user_data) {
    lights_state* state = (lights_state*)user_data;
    mge_lighting dark;
    int x, z;
    state->cube = mge_mesh_create_cube(app, 1.0f);
    memset(&dark, 0, sizeof(dark));
    dark.sun_dir[1] = -1.0f;
    mge_renderer_set_lighting(app, &dark);
    mge_sky_set_enabled(app, false);
    state->result = 0;
    for (z = 0; z < SIDE; z++) {
        for (x = 0; x < SIDE; x++) {
            const mge_entity entity = mge_entity_create(app);
            mge_transform transform;
            mge_point_light light;
            memset(&transform, 0, sizeof(transform));
            transform.position[0] = place(x);
            transform.position[1] = 0.5f;
            transform.position[2] = place(z);
            transform.rotation[3] = 1.0f;
            transform.scale[0] = transform.scale[1] = transform.scale[2] = 1.0f;
            mge_point_light_default(&light);
            memset(light.color, 0, sizeof(light.color));
            light.color[(x + z) % 3] = 1.0f;
            light.intensity = 1.0f;
            light.range = 1.8f;
            if (mge_transform_set(app, entity, &transform) != MGE_OK) state->result = 1;
            if (mge_point_light_set(app, entity, &light) != MGE_OK) state->result = 2;
        }
    }
    return true;
}

static void on_render_lights(mge_app* app, void* user_data) {
    const lights_state* state = (const lights_state*)user_data;
    const float floor_model[16] = {60, 0, 0, 0, 0, 1, 0, 0, 0, 0, 60, 0, 0, -0.5f, 0, 1};
    /* From above, 56 m wide: x right, z down */
    const float view[16] = {1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, -20, 1};
    const float half = SPACING * SIDE * 0.5f;
    float proj[16] = {0};
    proj[0] = proj[5] = 1.0f / half;
    proj[10] = -1.0f / 40.0f;
    proj[15] = 1.0f;
    mge_renderer_set_camera(app, view, proj);
    mge_renderer_draw_mesh(app, state->cube, floor_model, NULL);
}

int test_c_lights_gpu(void) {
    const char* capture = getenv("MGE_CAPTURE");
    mge_app_config config;
    mge_app_callbacks callbacks;
    lights_state state;
    char path[1024];
    uint8_t* pixels;
    int code, x, z, c, width = 0, height = 0, wrong = 0;
    TEST_ASSERT(capture != NULL && strncmp(capture, "2:", 2) == 0);
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.width = SIZE;
    config.height = SIZE;
    config.max_frames = 3;
    config.modules = MGE_MODULE_PLATFORM | MGE_MODULE_GPU | MGE_MODULE_GRAPHICS;
    memset(&state, 0, sizeof(state));
    state.result = -1;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_lights;
    callbacks.on_render = on_render_lights;
    callbacks.user_data = &state;
    code = mge_app_run(&config, &callbacks);
    if (state.result == -1) return 77; /* No GPU */
    TEST_ASSERT_EQ(code, 0);
    TEST_ASSERT_EQ(state.result, 0);
    mge_mesh_destroy(state.cube);

    snprintf(path, sizeof(path), "%s/frame_2.png", capture + 2);
    pixels = testReadPng(path, &width, &height);
    TEST_ASSERT(pixels != NULL);
    TEST_ASSERT(width == SIZE && height == SIZE);
    for (z = 0; z < SIDE; z++) {
        for (x = 0; x < SIDE; x++) { /* Below the lamp, and the dark corner of its square */
            const float step = (float)SIZE / SIDE;
            const int px = (int)(((float)x + 0.5f) * step), pz = (int)(((float)z + 0.5f) * step);
            const uint8_t* lit = pixels + (pz * SIZE + px) * 4;
            const uint8_t* corner = pixels + ((int)((float)z * step) * SIZE + (int)((float)x * step)) * 4;
            for (c = 0; c < 3; c++) {
                if (c == (x + z) % 3 ? lit[c] < 200 : lit[c] > 5) wrong++;
                if (corner[c] > 5) wrong++;
            }
        }
    }
    free(pixels);
    TEST_ASSERT_EQ(wrong, 0);
    return 0;
}
