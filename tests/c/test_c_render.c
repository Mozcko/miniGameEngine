/* Rendering setup in the C API (#381): settings defaults, light components, shadows, sky, asset packs and
 * asynchronous loads (headless: no GPU, so loads fail cleanly and settings are only stored). */
#include "test_c.h"

typedef struct {
    int result;
    const char* pack_path;
} render_state;

static void put_u32(FILE* f, uint32_t v) {
    for (int i = 0; i < 4; ++i) fputc((int)((v >> (8 * i)) & 0xFF), f);
}

static void put_u64(FILE* f, uint64_t v) {
    for (int i = 0; i < 8; ++i) fputc((int)((v >> (8 * i)) & 0xFF), f);
}

/* One-file asset pack, as mge pack writes it: magic, count, {path, offset, size}, data */
static bool write_pack(const char* path) {
    FILE* f = fopen(path, "wb");
    const char* name = "text/hello.txt";
    const char* data = "hello";
    const uint32_t name_length = (uint32_t)strlen(name);
    if (!f) return false;
    fwrite("MGEPAK\x01\x00", 1, 8, f);
    put_u32(f, 1);
    put_u32(f, name_length);
    fwrite(name, 1, name_length, f);
    put_u64(f, 8 + 4 + 4 + name_length + 16);
    put_u64(f, 5);
    fwrite(data, 1, 5, f);
    return fclose(f) == 0;
}

static int check_render_setup(mge_app* app, const char* pack_path) {
    mge_post_settings post;
    mge_point_light point;
    mge_spot_light spot;
    mge_shadow_settings shadows;
    mge_lighting lighting;
    mge_asset_progress progress;
    mge_entity e = mge_entity_create(app);

    /* Post-processing: defaults are neutral, the preset turns effects on; headless stores nothing */
    mge_post_settings_default(&post);
    TEST_ASSERT_EQ(post.struct_size, sizeof(mge_post_settings));
    TEST_ASSERT(!post.bloom);
    TEST_ASSERT(post.exposure == 1.0f && post.saturation == 1.0f && post.render_scale == 1.0f);
    TEST_ASSERT(post.motion_blur == 0.0f);
    mge_post_settings_modern(&post);
    TEST_ASSERT(post.bloom && post.tonemap == MGE_TONEMAP_ACES && post.antialiasing == MGE_AA_FXAA);
    TEST_ASSERT_EQ(mge_renderer_set_post(app, &post), MGE_OK);
    TEST_ASSERT_EQ(mge_renderer_set_post(app, NULL), MGE_OK);
    TEST_ASSERT_EQ(mge_renderer_reset_history(app), MGE_OK);
    TEST_ASSERT_EQ(mge_renderer_reset_history(NULL), MGE_ERROR_INVALID_ARGUMENT);
    post.struct_size = 0;
    TEST_ASSERT_EQ(mge_renderer_set_post(app, &post), MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT(mge_renderer_set_post(NULL, NULL) == MGE_ERROR_INVALID_ARGUMENT);

    /* Lights are components */
    mge_point_light_default(&point);
    TEST_ASSERT(point.enabled && point.range > 0.0f && !point.cast_shadow);
    point.color[0] = 1.0f;
    point.color[1] = 0.5f;
    point.color[2] = 0.25f;
    point.range = 9.0f;
    point.cast_shadow = true;
    TEST_ASSERT(!mge_point_light_has(app, e));
    TEST_ASSERT_EQ(mge_point_light_set(app, e, &point), MGE_OK);
    TEST_ASSERT(mge_point_light_has(app, e));
    memset(&point, 0, sizeof(point));
    TEST_ASSERT_EQ(mge_point_light_get(app, e, &point), MGE_OK);
    TEST_ASSERT(point.color[1] == 0.5f && point.range == 9.0f && point.cast_shadow);
    mge_point_light_remove(app, e);
    TEST_ASSERT(!mge_point_light_has(app, e));
    TEST_ASSERT_EQ(mge_point_light_get(app, e, &point), MGE_ERROR_NOT_FOUND);

    mge_spot_light_default(&spot);
    TEST_ASSERT(spot.inner_angle < spot.outer_angle);
    spot.outer_angle = 45.0f;
    TEST_ASSERT_EQ(mge_spot_light_set(app, e, &spot), MGE_OK);
    memset(&spot, 0, sizeof(spot));
    TEST_ASSERT_EQ(mge_spot_light_get(app, e, &spot), MGE_OK);
    TEST_ASSERT(spot.outer_angle == 45.0f && spot.enabled);
    TEST_ASSERT(mge_spot_light_has(app, e));
    mge_spot_light_remove(app, e);
    TEST_ASSERT(!mge_spot_light_has(app, e));
    TEST_ASSERT_EQ(mge_spot_light_set(app, MGE_NULL_ENTITY, &spot), MGE_ERROR_INVALID_HANDLE);

    /* Shadows */
    mge_shadow_settings_default(&shadows);
    TEST_ASSERT(shadows.enabled && shadows.cascade_count >= 1 && shadows.resolution >= 256);
    shadows.cascade_count = 9; /* Clamped */
    TEST_ASSERT_EQ(mge_renderer_set_shadows(app, &shadows), MGE_OK);
    TEST_ASSERT_EQ(mge_renderer_set_shadows(app, NULL), MGE_OK);
    TEST_ASSERT_EQ(mge_renderer_set_gpu_driven(app, true), MGE_OK);
    TEST_ASSERT_EQ(mge_renderer_set_gpu_driven(NULL, true), MGE_ERROR_INVALID_ARGUMENT);
    shadows.struct_size = 1;
    TEST_ASSERT_EQ(mge_renderer_set_shadows(app, &shadows), MGE_ERROR_INVALID_ARGUMENT);

    /* Sky and day/night: auto lighting follows the hour */
    mge_sky_set_time_of_day(app, 12.0f);
    TEST_ASSERT(fabsf(mge_sky_get_time_of_day(app) - 12.0f) < 1e-4f);
    mge_sky_set_auto_lighting(app, true);
    mge_renderer_get_lighting(app, &lighting);
    {
        const float noon = lighting.sun_intensity;
        mge_sky_set_time_of_day(app, 0.0f);
        mge_renderer_get_lighting(app, &lighting);
        TEST_ASSERT(lighting.sun_intensity < noon);
    }
    mge_sky_set_time_of_day(app, 23.0f);
    mge_sky_advance_time(app, 1.5f); /* Hours, wrapping at midnight */
    TEST_ASSERT(fabsf(mge_sky_get_time_of_day(app) - 0.5f) < 1e-3f);
    mge_sky_set_auto_lighting(app, false);
    mge_sky_set_day_length(app, 24.0f); /* One game hour per second: advanced every frame */
    mge_sky_set_enabled(app, false);
    mge_sky_set_enabled(app, true);

    /* Asset packs */
    TEST_ASSERT(!mge_asset_exists("text/hello.txt"));
    TEST_ASSERT_EQ(mge_asset_pack_mount("does/not/exist.pak"), MGE_ERROR_NOT_FOUND);
    TEST_ASSERT_EQ(mge_asset_pack_mount(pack_path), MGE_OK);
    TEST_ASSERT(mge_asset_exists("text/hello.txt"));
    mge_asset_packs_unmount_all();
    TEST_ASSERT(!mge_asset_exists("text/hello.txt"));

    /* Loads without a GPU fail cleanly; progress still counts them */
    TEST_ASSERT(mge_texture_load(app, "textures/missing.png") == NULL);
    {
        mge_texture* async = mge_texture_load_async(app, "textures/missing.png");
        int32_t w = -1, h = -1;
        TEST_ASSERT(async != NULL);
        TEST_ASSERT_EQ(mge_texture_state(async), MGE_ASSET_FAILED);
        mge_texture_size(async, &w, &h);
        TEST_ASSERT(w == 0 && h == 0);
        progress = mge_assets_progress(app);
        TEST_ASSERT(progress.requested == 1 && progress.completed == 1 && progress.failed == 1);
        TEST_ASSERT(progress.fraction == 1.0f);
        mge_assets_finish_all(app);
        mge_texture_destroy(async);
    }
    mge_assets_reset_progress(app);
    progress = mge_assets_progress(app);
    TEST_ASSERT(progress.requested == 0 && progress.fraction == 1.0f);
    TEST_ASSERT_EQ(mge_texture_state(NULL), MGE_ASSET_FAILED);
    return 0;
}

static bool on_init_render(mge_app* app, void* user_data) {
    render_state* state = (render_state*)user_data;
    state->result = check_render_setup(app, state->pack_path);
    return true;
}

static void on_update_render(mge_app* app, float dt, void* user_data) {
    (void)dt;
    (void)user_data;
    mge_app_request_stop(app);
}

int test_c_render(void) {
    mge_app_config config;
    mge_app_callbacks callbacks;
    render_state state;
    const char* pack_path = "mge_c_test_render.pak";
    TEST_ASSERT(write_pack(pack_path));

    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    config.max_frames = 3;

    state.result = -1;
    state.pack_path = pack_path;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_render;
    callbacks.on_update = on_update_render;
    callbacks.user_data = &state;

    TEST_ASSERT_EQ(mge_app_run(&config, &callbacks), 0);
    remove(pack_path);
    TEST_ASSERT_EQ(state.result, 0);
    return 0;
}

/* --- TAA and motion blur (#523) --- */

#define MOTION_SIZE 128

typedef struct MotionState {
    mge_mesh* box;
    int frame;
    int result; /* -1: no GPU */
} MotionState;

static bool motion_init(mge_app* app, void* user_data) {
    MotionState* s = (MotionState*)user_data;
    mge_post_settings post;
    mge_lighting white;
    int i;
    s->box = mge_mesh_create_cube(app, 1.0f);
    s->result = s->box ? 0 : 1;
    mge_post_settings_default(&post);
    post.antialiasing = MGE_AA_TAA;
    post.motion_blur = 1.0f;
    if (mge_renderer_set_post(app, &post) != MGE_OK) s->result = 2;
    memset(&white, 0, sizeof(white));
    white.sun_dir[1] = -1.0f;
    for (i = 0; i < 3; i++) white.sky_ambient[i] = white.ground_ambient[i] = 1.0f;
    mge_renderer_set_lighting(app, &white);
    mge_sky_set_enabled(app, false);
    return true;
}

/* 0.25 to the right in each frame: 4 pixels */
static void motion_render(mge_app* app, void* user_data) {
    MotionState* s = (MotionState*)user_data;
    const float view[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -10, 1};
    const float proj[16] = {0.25f, 0, 0, 0, 0, 0.25f, 0, 0, 0, 0, -0.05f, 0, 0, 0, 0, 1};
    float model[16] = {2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1};
    model[12] = -1.5f + 0.25f * (float)s->frame;
    if (++s->frame == 7) mge_renderer_reset_history(app);
    mge_renderer_set_camera(app, view, proj);
    mge_renderer_draw_mesh(app, s->box, model, NULL);
}

/* Pixels of the middle row that are neither the box nor the background */
static int between(const char* directory, int frame, int* inside) {
    char path[1024];
    int x, width = 0, height = 0, count = 0;
    uint8_t* pixels;
    snprintf(path, sizeof(path), "%s/frame_%d.png", directory, frame);
    pixels = testReadPng(path, &width, &height);
    if (!pixels || width != MOTION_SIZE || height != MOTION_SIZE) {
        free(pixels);
        return -1;
    }
    {
        const uint8_t* row = pixels + (MOTION_SIZE / 2) * MOTION_SIZE * 4;
        int low = 255, high = 0;
        for (x = 0; x < MOTION_SIZE; x++) {
            if (row[x * 4] < low) low = row[x * 4];
            if (row[x * 4] > high) high = row[x * 4];
        }
        *inside = 0;
        for (x = 0; x < MOTION_SIZE; x++) {
            if (row[x * 4] > low + 8 && row[x * 4] < high - 8) count++;
            if (row[x * 4] >= high - 8) (*inside)++;
        }
    }
    free(pixels);
    return count;
}

int test_c_motion_gpu(void) {
    const char* capture = getenv("MGE_CAPTURE");
    mge_app_config config;
    mge_app_callbacks callbacks;
    MotionState state;
    int code, moving, cut, inside[2];
    TEST_ASSERT(capture != NULL && strncmp(capture, "6,7:", 4) == 0);
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.width = MOTION_SIZE;
    config.height = MOTION_SIZE;
    config.max_frames = 9;
    config.modules = MGE_MODULE_PLATFORM | MGE_MODULE_GPU | MGE_MODULE_GRAPHICS;
    memset(&state, 0, sizeof(state));
    state.result = -1;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = motion_init;
    callbacks.on_render = motion_render;
    callbacks.user_data = &state;
    code = mge_app_run(&config, &callbacks);
    if (state.result == -1) return 77; /* No GPU */
    TEST_ASSERT_EQ(code, 0);
    mge_mesh_destroy(state.box);

    capture = strchr(capture, ':') + 1;
    moving = between(capture, 6, &inside[0]);
    cut = between(capture, 7, &inside[1]);
    printf("moving %d (%d) cut %d (%d)\n", moving, inside[0], cut, inside[1]);
    TEST_ASSERT(moving >= 3); /* Its left and right edges */
    TEST_ASSERT_EQ(cut, 0);   /* History forgotten: as if it didn't move */
    TEST_ASSERT(inside[1] > 10);
    return 0;
}
