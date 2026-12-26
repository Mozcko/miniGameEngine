#include "test_c.h"

/* Particles, tweens, sequences, events and camera rigs (#379) in a headless app. */

typedef struct FxState {
    mge_particle_emitter* sparks;
    mge_particle_emitter* custom;
    mge_sequence* sequence;
    mge_tween_id tween;
    mge_tween_id forever;
    mge_subscription sub;
    mge_subscription other;
    float lastTweenValue;
    float valueAtComplete;
    int tweenUpdates;
    int tweenCompletes;
    int sequenceCalls;
    float duringLastT;
    int duringCalls;
    bool gateOpen;
    int gateCalls;
    int events;
    int otherEvents;
    int lastPayload;
    size_t lastSize;
    size_t peakAlive;
    bool stoppedSparks;
    bool sparksFinished;
    int failures;
} FxState;

#define FX_CHECK(state, cond)                                                                                \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            fprintf(stderr, "FAIL at %s:%d: %s\n", __FILE__, __LINE__, #cond);                               \
            (state)->failures++;                                                                             \
        }                                                                                                    \
    } while (0)

static void on_tween_update(float value, void* user_data) {
    FxState* s = (FxState*)user_data;
    s->lastTweenValue = value;
    s->tweenUpdates++;
}

static void on_tween_complete(void* user_data) {
    FxState* s = (FxState*)user_data;
    s->valueAtComplete = s->lastTweenValue; /* on_complete comes after the final on_update */
    s->tweenCompletes++;
}

static void on_sequence_call(void* user_data) {
    ((FxState*)user_data)->sequenceCalls++;
}

static void on_during(float t, void* user_data) {
    FxState* s = (FxState*)user_data;
    s->duringLastT = t;
    s->duringCalls++;
}

static bool gate(void* user_data) {
    FxState* s = (FxState*)user_data;
    s->gateCalls++;
    return s->gateOpen;
}

static void on_event(uint32_t type, const void* payload, size_t size, void* user_data) {
    FxState* s = (FxState*)user_data;
    if (type == 7) s->events++;
    s->lastSize = size;
    if (payload && size == sizeof(int)) memcpy(&s->lastPayload, payload, sizeof(int));
}

static void on_other_event(uint32_t type, const void* payload, size_t size, void* user_data) {
    FxState* s = (FxState*)user_data;
    (void)type;
    (void)payload;
    (void)size;
    s->otherEvents++;
}

static bool fx_init(mge_app* app, void* user_data) {
    FxState* s = (FxState*)user_data;

    s->sparks = mge_particles_create_preset(app, MGE_PARTICLES_SPARKS);
    if (!s->sparks) return false;
    const float origin[3] = {1.0f, 2.0f, 3.0f};
    mge_particles_set_position(s->sparks, origin);

    mge_particle_params params;
    mge_particle_params_preset(&params, MGE_PARTICLES_SMOKE);
    if (params.struct_size != sizeof(params)) return false;
    params.capacity = 8;
    params.rate = 1000.0f; /* Saturates the pool */
    params.color_start[0] = 0.5f;
    params.size_end = 3.0f;
    s->custom = mge_particles_create(app, &params);
    if (!s->custom) return false;

    mge_tween_desc tween;
    memset(&tween, 0, sizeof(tween));
    tween.struct_size = sizeof(tween);
    tween.from = 2.0f;
    tween.to = 4.0f;
    tween.duration = 0.05f;
    tween.ease = MGE_EASE_OUT_QUAD;
    tween.on_update = on_tween_update;
    tween.on_complete = on_tween_complete;
    tween.user_data = s;
    s->tween = mge_tween_play(app, &tween);
    if (s->tween == MGE_INVALID_TWEEN || !mge_tween_is_active(app, s->tween)) return false;

    tween.plays = -1;
    tween.yoyo = true;
    tween.on_complete = NULL;
    tween.on_update = NULL;
    s->forever = mge_tween_play(app, &tween);

    s->sequence = mge_sequence_create(app);
    mge_sequence_call(s->sequence, on_sequence_call, s);
    mge_sequence_wait(s->sequence, 0.02f);
    mge_sequence_during(s->sequence, 0.03f, on_during, s);
    mge_sequence_wait_until(s->sequence, gate, s);
    mge_sequence_call(s->sequence, on_sequence_call, s);
    mge_sequence_play(s->sequence);

    s->sub = mge_event_subscribe(app, 7, on_event, s);
    s->other = mge_event_subscribe(app, 9, on_other_event, s);
    if (s->sub == 0 || s->other == 0) return false;
    const int value = 42;
    mge_event_publish(app, 7, &value, sizeof(value)); /* Delivered now */
    return s->events == 1 && s->lastPayload == 42 && s->otherEvents == 0;
}

static void fx_update(mge_app* app, float dt, void* user_data) {
    FxState* s = (FxState*)user_data;
    (void)dt;
    const uint64_t frame = mge_time_frame_count(app);

    if (frame == 2) {
        mge_particles_burst(s->sparks, 10);
        const int value = 5;
        mge_event_emit(app, 7, &value, sizeof(value)); /* Queued: delivered after this update */
        FX_CHECK(s, s->events == 1);
    }
    if (frame == 3) {
        FX_CHECK(s, s->events == 2);
        FX_CHECK(s, s->lastPayload == 5);
        FX_CHECK(s, mge_event_unsubscribe(app, s->sub));
        mge_event_emit(app, 7, NULL, 0);
        mge_event_emit(app, 9, NULL, 0);
    }
    if (frame == 4) {
        FX_CHECK(s, s->events == 2);
        FX_CHECK(s, s->otherEvents == 1);
    }

    const size_t alive = mge_particles_alive(s->sparks);
    if (alive > s->peakAlive) s->peakAlive = alive;
    if (frame >= 3 && !s->stoppedSparks) {
        mge_particles_stop(s->sparks);
        s->stoppedSparks = true;
    }
    if (s->stoppedSparks && mge_particles_finished(s->sparks)) s->sparksFinished = true;

    if (mge_time_elapsed(app) > 0.1 && !s->gateOpen) s->gateOpen = true;

    const bool done = s->sparksFinished && s->tweenCompletes == 1 && mge_sequence_finished(s->sequence);
    if (done || mge_time_elapsed(app) > 5.0) mge_app_request_stop(app);
}

static int test_camera_rigs(void) {
    /* Third person: defaults, then follows a target from behind (yaw -90 looks towards -Z) */
    mge_third_person_config config;
    mge_third_person_config_default(&config);
    TEST_ASSERT_EQ(config.struct_size, sizeof(config));
    TEST_ASSERT(fabsf(config.distance - 5.0f) < 1e-6f);
    config.follow_smoothing = 0.0f;
    config.rotation_smoothing = 0.0f;
    mge_third_person_camera* rig = mge_third_person_camera_create(&config, -90.0f, 0.0f);
    TEST_ASSERT(rig != NULL);
    const float target[3] = {0.0f, 0.0f, 0.0f};
    mge_third_person_camera_snap(rig, target);
    float pos[3];
    mge_third_person_camera_position(rig, pos);
    TEST_ASSERT(pos[2] > 4.0f); /* Behind the target, on +Z */
    TEST_ASSERT(fabsf(pos[1] - 1.5f) < 0.5f);
    float forward[3], right[3];
    mge_third_person_camera_flat_forward(rig, forward);
    mge_third_person_camera_right(rig, right);
    TEST_ASSERT(forward[2] < -0.99f);
    TEST_ASSERT(right[0] > 0.99f);
    float view[16];
    mge_third_person_camera_view(rig, view);
    /* The view matrix moves the camera position to the origin */
    const float vx = view[0] * pos[0] + view[4] * pos[1] + view[8] * pos[2] + view[12];
    const float vy = view[1] * pos[0] + view[5] * pos[1] + view[9] * pos[2] + view[13];
    const float vz = view[2] * pos[0] + view[6] * pos[1] + view[10] * pos[2] + view[14];
    TEST_ASSERT(fabsf(vx) < 1e-3f && fabsf(vy) < 1e-3f && fabsf(vz) < 1e-3f);
    mge_third_person_camera_destroy(rig);
    rig = mge_third_person_camera_create(NULL, -90.0f, -15.0f);
    TEST_ASSERT(rig != NULL);
    mge_third_person_camera_destroy(rig);

    /* 2D: world ↔ screen round trip, zoom, bounds and follow */
    mge_camera2d* cam = mge_camera2d_create(800.0f, 600.0f);
    TEST_ASSERT(cam != NULL);
    mge_camera2d_set_position(cam, 100.0f, 50.0f);
    float sx, sy;
    mge_camera2d_world_to_screen(cam, 100.0f, 50.0f, &sx, &sy);
    TEST_ASSERT(fabsf(sx - 400.0f) < 1e-3f && fabsf(sy - 300.0f) < 1e-3f);
    mge_camera2d_set_zoom(cam, 2.0f);
    mge_camera2d_world_to_screen(cam, 110.0f, 50.0f, &sx, &sy);
    TEST_ASSERT(fabsf(sx - 420.0f) < 1e-3f);
    float wx, wy;
    mge_camera2d_screen_to_world(cam, sx, sy, &wx, &wy);
    TEST_ASSERT(fabsf(wx - 110.0f) < 1e-3f && fabsf(wy - 50.0f) < 1e-3f);
    mge_camera2d_set_follow(cam, 0.0f, 0.0f, 0.0f);
    mge_camera2d_follow(cam, 300.0f, 200.0f, 1.0f / 60.0f);
    float px, py;
    mge_camera2d_get_position(cam, &px, &py);
    TEST_ASSERT(fabsf(px - 300.0f) < 1e-3f && fabsf(py - 200.0f) < 1e-3f);
    mge_camera2d_set_bounds(cam, true, 0.0f, 0.0f, 1000.0f, 1000.0f);
    mge_camera2d_follow(cam, -500.0f, -500.0f, 1.0f / 60.0f);
    mge_camera2d_get_position(cam, &px, &py);
    TEST_ASSERT(px >= 199.0f && py >= 149.0f); /* Half the view (400×300 units at zoom 2) stays inside */
    mge_camera2d_shake(cam, 5.0f, 0.2f, 3u);
    mge_camera2d_update(cam, 0.05f);
    mge_camera2d_destroy(cam);
    return 0;
}

int test_c_fx(void) {
    /* Easing curves match the engine's */
    TEST_ASSERT(fabsf(mge_ease_apply(MGE_EASE_LINEAR, 0.25f) - 0.25f) < 1e-6f);
    TEST_ASSERT(fabsf(mge_ease_apply(MGE_EASE_IN_QUAD, 0.5f) - 0.25f) < 1e-6f);
    TEST_ASSERT(fabsf(mge_ease_apply(MGE_EASE_OUT_BOUNCE, 1.0f) - 1.0f) < 1e-5f);

    /* Preset parameters round-trip through mge_particle_params */
    mge_particle_params sparks;
    mge_particle_params_preset(&sparks, MGE_PARTICLES_SPARKS);
    TEST_ASSERT_EQ(sparks.capacity, 64u);
    TEST_ASSERT(sparks.additive);
    TEST_ASSERT_EQ(sparks.burst_count, 40);

    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.title = "Test FX";
    config.headless = true;
    config.tick_rate = 60;

    FxState state;
    memset(&state, 0, sizeof(state));

    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = fx_init;
    callbacks.on_update = fx_update;
    callbacks.user_data = &state;

    TEST_ASSERT_EQ(mge_app_run(&config, &callbacks), 0);
    TEST_ASSERT_EQ(state.failures, 0);

    /* Particles: the preset burst at start plus 10, then all died after stop() */
    TEST_ASSERT(state.peakAlive >= 40);
    TEST_ASSERT(state.sparksFinished);
    TEST_ASSERT(mge_particles_alive(state.custom) <= 8);

    /* Tween: eased values, exactly one completion, ends at `to` */
    TEST_ASSERT(state.tweenUpdates >= 2);
    TEST_ASSERT_EQ(state.tweenCompletes, 1);
    TEST_ASSERT(fabsf(state.lastTweenValue - 4.0f) < 1e-5f);
    TEST_ASSERT(fabsf(state.valueAtComplete - 4.0f) < 1e-5f);

    /* Sequence: call, wait, during (ends at t = 1), wait-until, call */
    TEST_ASSERT_EQ(state.sequenceCalls, 2);
    TEST_ASSERT(state.duringCalls >= 1);
    TEST_ASSERT(fabsf(state.duringLastT - 1.0f) < 1e-6f);
    TEST_ASSERT(state.gateCalls >= 1);
    TEST_ASSERT(mge_sequence_finished(state.sequence));

    /* Handles outlive the app: inert but safe, then destroyed */
    mge_particles_burst(state.sparks, 5);
    mge_sequence_play(state.sequence);
    mge_particles_destroy(state.sparks);
    mge_particles_destroy(state.custom);
    mge_sequence_destroy(state.sequence);

    /* NULL handles are ignored */
    mge_particles_destroy(NULL);
    mge_sequence_destroy(NULL);
    TEST_ASSERT(mge_particles_finished(NULL));
    TEST_ASSERT_EQ(mge_tween_play(NULL, NULL), MGE_INVALID_TWEEN);
    TEST_ASSERT_EQ(mge_event_subscribe(NULL, 1, on_event, NULL), 0u);

    return test_camera_rigs();
}

/* Particles on the GPU (#522): the same drops fall left and right on a floor, and only the left ones collide
 * with it. Needs a GPU, and MGE_CAPTURE=80:<directory>. */

#define RAIN_SIZE 256
#define RAIN_DROPS 3000

typedef struct RainState {
    mge_mesh* floor;
    mge_particle_emitter* emitters[2];
    size_t alive[2];
    int result;
} RainState;

static bool rain_init(mge_app* app, void* user_data) {
    RainState* s = (RainState*)user_data;
    mge_lighting dark;
    mge_particle_params p;
    int i;
    memset(&dark, 0, sizeof(dark));
    dark.sun_dir[1] = -1.0f;
    mge_renderer_set_lighting(app, &dark);
    mge_sky_set_enabled(app, false);
    s->floor = mge_mesh_create_cube(app, 1.0f);
    s->result = s->floor ? 0 : 1;
    mge_particle_params_preset(&p, MGE_PARTICLES_RAIN);
    if (p.gpu || p.collide || p.collide_bounce <= 0.0f || p.collide_thickness <= 0.0f) s->result = 2;
    p.capacity = RAIN_DROPS;
    p.rate = 0.0f;
    p.shape = MGE_PARTICLE_SHAPE_BOX;
    p.box_half_extents[0] = p.box_half_extents[2] = 1.0f;
    p.box_half_extents[1] = 0.5f;
    p.life_min = p.life_max = 10.0f;
    p.speed_min = p.speed_max = 0.0f;
    p.size_min = p.size_max = 0.2f;
    p.gravity[0] = p.gravity[2] = 0.0f;
    p.gravity[1] = -10.0f;
    p.drag = 0.0f;
    for (i = 0; i < 4; i++) p.color_start[i] = p.color_end[i] = 1.0f;
    p.size_end = 1.0f;
    p.gpu = true;
    p.collide_bounce = 0.0f;
    for (i = 0; i < 2; i++) {
        const float position[3] = {i == 0 ? -2.0f : 2.0f, 3.0f, 0.0f};
        p.collide = i == 0;
        s->emitters[i] = mge_particles_create(app, &p);
        if (!s->emitters[i]) return false;
        mge_particles_set_position(s->emitters[i], position);
        mge_particles_burst(s->emitters[i], RAIN_DROPS);
    }
    return true;
}

static void rain_render(mge_app* app, void* user_data) {
    RainState* s = (RainState*)user_data;
    const float floor_model[16] = {8, 0, 0, 0, 0, 1, 0, 0, 0, 0, 8, 0, 0, -0.5f, 0, 1};
    /* From above at 45 degrees, 8 m wide */
    const float c = 0.70710678f;
    const float view[16] = {1, 0, 0, 0, 0, c, c, 0, 0, -c, c, 0, 0, 0, -10, 1};
    const float proj[16] = {0.25f, 0, 0, 0, 0, 0.25f, 0, 0, 0, 0, -0.05f, 0, 0, 0, 0, 1};
    int i;
    mge_renderer_set_camera(app, view, proj);
    mge_renderer_draw_mesh(app, s->floor, floor_model, NULL);
    for (i = 0; i < 2; i++) s->alive[i] = mge_particles_alive(s->emitters[i]);
}

int test_c_fx_gpu(void) {
    const char* capture = getenv("MGE_CAPTURE");
    mge_app_config config;
    mge_app_callbacks callbacks;
    RainState state;
    char path[1024];
    uint8_t* pixels;
    int code, i, x, y, width = 0, height = 0;
    int bright[2] = {0, 0};
    TEST_ASSERT(capture != NULL && strncmp(capture, "80:", 3) == 0);
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.width = RAIN_SIZE;
    config.height = RAIN_SIZE;
    config.max_frames = 81;
    config.modules = MGE_MODULE_PLATFORM | MGE_MODULE_GPU | MGE_MODULE_GRAPHICS;
    memset(&state, 0, sizeof(state));
    state.result = -1;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = rain_init;
    callbacks.on_render = rain_render;
    callbacks.user_data = &state;
    code = mge_app_run(&config, &callbacks);
    if (state.result == -1) return 77; /* No GPU */
    TEST_ASSERT_EQ(code, 0);
    TEST_ASSERT_EQ(state.result, 0);
    mge_mesh_destroy(state.floor);
    for (i = 0; i < 2; i++) {
        TEST_ASSERT_EQ(state.alive[i], (size_t)RAIN_DROPS);
        mge_particles_burst(state.emitters[i], 1); /* Inert, not a crash */
        mge_particles_stop(state.emitters[i]);
        mge_particles_destroy(state.emitters[i]);
    }

    snprintf(path, sizeof(path), "%s/frame_80.png", capture + 3);
    pixels = testReadPng(path, &width, &height);
    TEST_ASSERT(pixels != NULL);
    TEST_ASSERT(width == RAIN_SIZE && height == RAIN_SIZE);
    for (y = 0; y < 200; y++) /* Without the ones that come out under the near edge of the floor */
        for (x = 0; x < RAIN_SIZE; x++)
            if (pixels[(y * RAIN_SIZE + x) * 4] > 100) bright[x < RAIN_SIZE / 2 ? 0 : 1]++;
    free(pixels);
    /* They cover their 2 by 2 m of floor (64 by 45 pixels); on the right they are below it */
    TEST_ASSERT(bright[0] > 2000);
    TEST_ASSERT(bright[1] < 20);
    return 0;
}
