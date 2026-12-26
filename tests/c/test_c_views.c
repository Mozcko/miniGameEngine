#include "test_c.h"

#include <math.h>

/* Views (#528): split screen, minimaps and mirrors */

static bool near_to(float a, float b) {
    return fabsf(a - b) < 1e-4f;
}

static int check_views(mge_app* app) {
    mge_view view;
    int32_t width = -1, height = -1;
    const float eye[3] = {0.4f, 1.5f, 3.0f}, behind[3] = {0.0f, 1.0f, -3.0f};
    const float center[3] = {0.0f, 1.0f, 0.0f}, right[3] = {1.0f, 0.0f, 0.0f}, up[3] = {0.0f, 1.0f, 0.0f};
    mge_entity camera;

    mge_view_default(&view);
    TEST_ASSERT_EQ(view.struct_size, sizeof(mge_view));
    TEST_ASSERT(view.rect[0] == 0.0f && view.rect[2] == 1.0f && view.rect[3] == 1.0f);
    TEST_ASSERT(view.view[0] == 1.0f && view.view[1] == 0.0f && view.proj[15] == 1.0f);
    TEST_ASSERT(view.layers == UINT32_MAX && view.sky && view.shadows && !view.mirrored);

    mge_view_set_split(&view, 2, 1, false);
    TEST_ASSERT(view.rect[0] == 0.5f && view.rect[1] == 0.0f && view.rect[2] == 0.5f && view.rect[3] == 1.0f);
    mge_view_set_split(&view, 2, 1, true);
    TEST_ASSERT(view.rect[0] == 0.0f && view.rect[1] == 0.5f && view.rect[2] == 1.0f && view.rect[3] == 0.5f);
    mge_view_size(app, &view, &width, &height);
    TEST_ASSERT(width > 0 && height > 0); /* The size the config asks for */
    mge_view_size(app, NULL, &width, NULL);
    TEST_ASSERT_EQ(width, 0);

    /* The mirror: the eye on its other side */
    TEST_ASSERT(!mge_view_set_mirror(&view, behind, center, right, up, 100.0f));
    TEST_ASSERT(!view.mirrored && view.view[14] == 0.0f);
    TEST_ASSERT(mge_view_set_mirror(&view, eye, center, right, up, 100.0f));
    TEST_ASSERT(view.mirrored);
    /* view * reflected eye = 0; right is swapped */
    TEST_ASSERT(near_to(view.view[0] * 0.4f + view.view[8] * -3.0f + view.view[12], 0.0f));
    TEST_ASSERT(near_to(view.view[5] * 1.5f + view.view[13], 0.0f));
    TEST_ASSERT(near_to(view.view[0], -1.0f));

    camera = mge_entity_create(app);
    TEST_ASSERT_EQ(mge_view_set_entity(app, &view, camera), MGE_ERROR_NOT_FOUND);
    TEST_ASSERT_EQ(mge_view_set_entity(app, &view, MGE_NULL_ENTITY), MGE_ERROR_NOT_FOUND);
    TEST_ASSERT_EQ(mge_view_set_entity(app, NULL, camera), MGE_ERROR_INVALID_ARGUMENT);

    TEST_ASSERT_EQ(mge_renderer_add_view(app, &view), MGE_OK); /* Without a GPU: nothing */
    view.struct_size = 0;
    TEST_ASSERT_EQ(mge_renderer_add_view(app, &view), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT_EQ(mge_renderer_add_view(NULL, &view), MGE_ERROR_INVALID_ARGUMENT);
    mge_renderer_set_draw_layers(app, 3);
    TEST_ASSERT(mge_render_texture_create(app, 0, 16, false) == NULL);
    TEST_ASSERT(mge_render_texture_create(app, 16, 16, false) == NULL);
    TEST_ASSERT(strstr(mge_last_error(), "headless") != NULL);
    return 0;
}

static bool on_init_views(mge_app* app, void* user_data) {
    *(int*)user_data = check_views(app);
    mge_app_request_stop(app);
    return true;
}

int test_c_views(void) {
    mge_app_config config;
    mge_app_callbacks callbacks;
    int result = -1;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    config.max_frames = 1;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_views;
    callbacks.user_data = &result;
    TEST_ASSERT_EQ(mge_app_run(&config, &callbacks), 0);
    TEST_ASSERT_EQ(result, 0);
    return 0;
}

/* With a GPU: two players, a map in the corner and a mirror. MGE_CAPTURE shows them. */

typedef struct views_state {
    mge_mesh* cube;
    mge_texture* map;
    mge_texture* glass;
    int frame;
    int result;
} views_state;

static const float IDENTITY[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

/* From the side at (x, 1.5, z), looking to -z */
static void camera_at(mge_view* view, float x, float z, float aspect) {
    const float far_plane = 60.0f, near_plane = 0.1f, focal = 1.5f;
    memcpy(view->view, IDENTITY, sizeof(view->view));
    view->view[12] = -x;
    view->view[13] = -1.5f;
    view->view[14] = -z;
    memset(view->proj, 0, sizeof(view->proj));
    view->proj[0] = focal / aspect;
    view->proj[5] = focal;
    view->proj[10] = far_plane / (near_plane - far_plane);
    view->proj[11] = -1.0f;
    view->proj[14] = near_plane * far_plane / (near_plane - far_plane);
}

static bool on_init_views_gpu(mge_app* app, void* user_data) {
    views_state* state = (views_state*)user_data;
    mge_shadow_settings shadows;
    uint8_t white[4] = {255, 255, 255, 255};
    mge_texture* plain = mge_texture_create_rgba(app, 1, 1, white);
    mge_view view;
    state->cube = mge_mesh_create_cube(app, 1.0f);
    state->map = mge_render_texture_create(app, 160, 160, false);
    state->glass = mge_render_texture_create(app, 256, 192, true);
    mge_shadow_settings_default(&shadows);
    shadows.resolution = 512;
    mge_renderer_set_shadows(app, &shadows);
    mge_view_default(&view);
    view.target = plain; /* Not one to draw into */
    state->result =
        state->map && state->glass && mge_renderer_add_view(app, &view) == MGE_ERROR_INVALID_ARGUMENT ? 0 : 1;
    mge_texture_destroy(plain);
    return true;
}

static void box(mge_app* app, const views_state* state, float x, float y, float z, float w, float h, float d,
                float r, float g, float b) {
    const float model[16] = {w, 0, 0, 0, 0, h, 0, 0, 0, 0, d, 0, x, y, z, 1};
    const float color[4] = {r, g, b, 1.0f};
    mge_renderer_draw_mesh(app, state->cube, model, color);
}

static void on_render_views_gpu(mge_app* app, void* user_data) {
    views_state* state = (views_state*)user_data;
    const float mirror[16] = {4, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0.02f, 0, 0, 1.5f, -4.01f, 1};
    const float center[3] = {0.0f, 1.5f, -4.0f}, right[3] = {2.0f, 0, 0}, up[3] = {0, 1.5f, 0};
    const float eye[3] = {-1.5f, 1.5f, 3.0f};
    const float marker[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    int32_t width = 0, height = 0;
    mge_view view;
    int i;

    state->frame++;
    if (state->frame == 3) { /* From here on the scene is HDR: the textures follow */
        mge_post_settings post;
        mge_post_settings_modern(&post);
        mge_renderer_set_post(app, &post);
    }
    /* The same image from here on (#521) */
    if (state->frame == 7 && mge_renderer_set_gpu_driven(app, true) != MGE_OK) state->result = 8;
    box(app, state, 0.0f, -0.1f, 0.0f, 12.0f, 0.2f, 12.0f, 0.5f, 0.55f, 0.45f);
    box(app, state, -1.0f, 0.5f, -1.0f, 1.0f, 1.0f, 1.0f, 0.9f, 0.2f, 0.1f);
    box(app, state, 1.6f, 1.0f, -2.0f, 0.6f, 2.0f, 0.6f, 0.1f, 0.6f, 0.9f);
    mge_renderer_set_draw_layers(app, 2); /* Only on the map */
    box(app, state, 0.0f, 3.0f, 2.0f, 2.0f, 0.2f, 2.0f, 1.0f, 0.9f, 0.1f);
    mge_renderer_set_draw_layers(app, 4); /* Not in the mirror itself, nor on the map */
    mge_renderer_draw_textured(app, state->cube, mirror, state->glass);

    for (i = 0; i < 2; i++) {
        mge_view_default(&view);
        mge_view_set_split(&view, 2, i, false);
        mge_view_size(app, &view, &width, &height);
        if (width != 160 || height != 200) state->result = 2;
        camera_at(&view, i == 0 ? eye[0] : 1.5f, 3.0f, (float)width / (float)height);
        view.layers = 1 | 4;
        if (mge_renderer_add_view(app, &view) != MGE_OK) state->result = 3;
    }
    mge_view_default(&view);
    view.target = state->glass;
    view.layers = 1;
    if (!mge_view_set_mirror(&view, eye, center, right, up, 50.0f)) state->result = 4;
    if (mge_renderer_add_view(app, &view) != MGE_OK) state->result = 5;
    mge_view_default(&view); /* From above, 12 m wide: x right, z down */
    view.target = state->map;
    view.layers = 1 | 2;
    view.sky = false;
    memset(view.view, 0, sizeof(view.view));
    view.view[0] = 1.0f;  /* x' = x */
    view.view[9] = -1.0f; /* y' = -z */
    view.view[6] = 1.0f;  /* z' = y - 20 */
    view.view[14] = -20.0f;
    view.view[15] = 1.0f;
    view.proj[0] = view.proj[5] = 1.0f / 6.0f;
    view.proj[10] = -1.0f / 30.0f;
    if (mge_renderer_add_view(app, &view) != MGE_OK) state->result = 6;
    mge_ui_image(app, state->map, 120.0f, 10.0f, 80.0f, 80.0f, marker);
    mge_texture_size(state->map, &width, &height);
    if (width != 160 || height != 160) state->result = 7;

    if (state->frame == 4) { /* Destroyed with a view of it in the frame */
        mge_texture* gone = mge_render_texture_create(app, 32, 32, false);
        view.target = gone;
        mge_renderer_add_view(app, &view);
        mge_texture_destroy(gone);
    }
}

int test_c_views_gpu(void) {
    mge_app_config config;
    mge_app_callbacks callbacks;
    views_state state;
    const char* capture = getenv("MGE_CAPTURE");
    char path[1024];
    uint8_t *cpu, *gpu;
    int code, width = 0, height = 0, i, different = 0;
    TEST_ASSERT(capture != NULL && strncmp(capture, "5,8:", 4) == 0);
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.width = 320;
    config.height = 200;
    config.max_frames = 9;
    config.modules = MGE_MODULE_PLATFORM | MGE_MODULE_GPU | MGE_MODULE_GRAPHICS;
    memset(&state, 0, sizeof(state));
    state.result = -1;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_views_gpu;
    callbacks.on_render = on_render_views_gpu;
    callbacks.user_data = &state;
    code = mge_app_run(&config, &callbacks);
    if (state.result == -1) return 77; /* No GPU */
    TEST_ASSERT_EQ(code, 0);
    TEST_ASSERT_EQ(state.result, 0);
    TEST_ASSERT_EQ(state.frame, 9);
    mge_texture_destroy(state.map); /* After the app: inert */
    mge_texture_destroy(state.glass);
    mge_mesh_destroy(state.cube);

    snprintf(path, sizeof(path), "%s/frame_5.png", capture + 4);
    cpu = testReadPng(path, &width, &height);
    TEST_ASSERT(cpu != NULL && width == 320 && height == 200);
    snprintf(path, sizeof(path), "%s/frame_8.png", capture + 4);
    gpu = testReadPng(path, &width, &height);
    TEST_ASSERT(gpu != NULL && width == 320 && height == 200);
    for (i = 0; i < 320 * 200 * 4; i++) {
        if (abs((int)cpu[i] - (int)gpu[i]) > 1) different++;
    }
    free(cpu);
    free(gpu);
    TEST_ASSERT_EQ(different, 0);
    return 0;
}
