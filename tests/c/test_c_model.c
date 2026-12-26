#if defined(_WIN32)
#define _CRT_SECURE_NO_WARNINGS /* fopen */
#elif !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* getcwd */
#endif

#include "test_c.h"

#ifdef _WIN32
#include <direct.h>
#define getcwd _getcwd
#else
#include <unistd.h>
#endif

/* glTF models, animation players and the Animator (#377) in a headless app: no GPU data, but the node tree,
 * skins and clips work the same. */

/* A skinned triangle (node "Body", skin with one joint "Bone") and two 1-second clips: "Spin" and "Idle". */
static const char kSkinnedGltf[] =
    "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":224,\"uri\":\"data:application/"
    "octet-stream;base64,"
    "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAA"
    "AAAAgD8AAAAAAAAAAAAAAAAAAIA/AAAAAAAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAIA/AAAAAAAAAADzBDU/8wQ1PwAA"
    "AAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAAAAAAIA/AAAAAAAAAAAAAAAAAAAAAAAAgD8="
    "\"}],\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,"
    "\"byteLeng"
    "th\":24},{\"buffer\":0,\"byteOffset\":60,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":108,"
    "\"byteLength\":8},{\""
    "buffer\":0,\"byteOffset\":116,\"byteLength\":32},{\"buffer\":0,\"byteOffset\":160,\"byteLength\":64}],"
    "\"accessor"
    "s\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,"
    "1,0]},{\"buff"
    "erView\":1,\"componentType\":5123,\"count\":3,\"type\":\"VEC4\"},{\"bufferView\":2,\"componentType\":"
    "5126,\"count\""
    ":3,\"type\":\"VEC4\"},{\"bufferView\":3,\"componentType\":5126,\"count\":2,\"type\":\"SCALAR\",\"min\":["
    "0],\"max\":[1]"
    "},{\"bufferView\":4,\"componentType\":5126,\"count\":2,\"type\":\"VEC4\"},{\"bufferView\":5,"
    "\"componentType\":5126"
    ",\"count\":1,\"type\":\"MAT4\"}],\"meshes\":[{\"name\":\"Tri\",\"primitives\":[{\"attributes\":{"
    "\"POSITION\":0,\"JOINTS"
    "_0\":1,\"WEIGHTS_0\":2}}]}],\"nodes\":[{\"name\":\"Body\",\"mesh\":0,\"skin\":0},{\"name\":\"Bone\"}],"
    "\"skins\":[{\"join"
    "ts\":[1],\"inverseBindMatrices\":5}],\"animations\":[{\"name\":\"Spin\",\"samplers\":[{\"input\":3,"
    "\"output\":4}],\""
    "channels\":[{\"sampler\":0,\"target\":{\"node\":1,\"path\":\"rotation\"}}]},{\"name\":\"Idle\","
    "\"samplers\":[{\"input\""
    ":3,\"output\":4,\"interpolation\":\"STEP\"}],\"channels\":[{\"sampler\":0,\"target\":{\"node\":1,"
    "\"path\":\"rotation\""
    "}}]}],\"scenes\":[{\"nodes\":[0,1]}],\"scene\":0}";

const char* test_c_skinned_gltf(void) {
    return kSkinnedGltf;
}

typedef struct ModelState {
    mge_model* model;
    mge_model* fromFile;
    mge_entity root;
    mge_entity second;
    mge_entity third; /* Destroyed by its root: its nodes must follow */
    mge_entity thirdBody;
    mge_animator_controller* controller;
    int phase;
    int frames;
    float lastTime;
    bool timeAdvanced;
    bool sawRun;
    bool sawIdleAgain;
    int steps;
    int failures;
} ModelState;

#define MODEL_CHECK(state, cond)                                                                             \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            fprintf(stderr, "FAIL at %s:%d: %s\n", __FILE__, __LINE__, #cond);                               \
            (state)->failures++;                                                                             \
        }                                                                                                    \
    } while (0)

static bool write_file(const char* path) {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    const size_t n = strlen(kSkinnedGltf);
    const bool ok = fwrite(kSkinnedGltf, 1, n, f) == n;
    fclose(f);
    return ok;
}

static bool model_init(mge_app* app, void* user_data) {
    ModelState* s = (ModelState*)user_data;

    s->model = mge_model_load_memory(app, kSkinnedGltf, strlen(kSkinnedGltf));
    if (!s->model) return false;
    MODEL_CHECK(s, mge_model_node_count(s->model) == 2);
    MODEL_CHECK(s, mge_model_mesh_count(s->model) == 1);
    MODEL_CHECK(s, mge_model_clip_count(s->model) == 2);
    MODEL_CHECK(s, strcmp(mge_model_clip_name(s->model, 0), "Spin") == 0);
    MODEL_CHECK(s, mge_model_find_clip(s->model, "Idle") == 1);
    MODEL_CHECK(s, mge_model_find_clip(s->model, "Jump") == -1);
    MODEL_CHECK(s, mge_model_clip_name(s->model, 2) == NULL);
    MODEL_CHECK(s, fabsf(mge_model_clip_duration(s->model, 0) - 1.0f) < 1e-6f);

    /* From disk (relative paths resolve against the asset root, absolute ones as they are) */
    char cwd[900];
    char path[1024];
    if (!getcwd(cwd, sizeof(cwd))) return false;
    snprintf(path, sizeof(path), "%s/mge_c_test_model.gltf", cwd);
    if (!write_file(path)) return false;
    s->fromFile = mge_model_load(app, path);
    remove(path);
    MODEL_CHECK(s, s->fromFile != NULL);
    MODEL_CHECK(s, mge_model_load(app, "does/not/exist.glb") == NULL);
    MODEL_CHECK(s, mge_model_load_memory(app, "not gltf", 8) == NULL);

    s->root = mge_model_instantiate(app, s->model);
    if (s->root == MGE_NULL_ENTITY) return false;
    const mge_entity body = mge_model_find_node(app, s->root, "Body");
    const mge_entity bone = mge_model_find_node(app, s->root, "Bone");
    MODEL_CHECK(s, body != MGE_NULL_ENTITY && bone != MGE_NULL_ENTITY && body != bone);
    MODEL_CHECK(s, mge_model_find_node(app, s->root, "Nope") == MGE_NULL_ENTITY);

    /* The root moves the whole instance */
    mge_transform t;
    MODEL_CHECK(s, mge_transform_get(app, s->root, &t) == MGE_OK);
    t.position[0] = 3.0f;
    MODEL_CHECK(s, mge_transform_set(app, s->root, &t) == MGE_OK);

    /* Only skinned / morphed nodes animate */
    const mge_entity plain = mge_entity_create(app);
    MODEL_CHECK(s, mge_animation_play(app, plain, 0, true, 1.0f) == MGE_ERROR_NOT_FOUND);
    MODEL_CHECK(s, mge_animation_play(app, s->root, -1, true, 1.0f) == MGE_ERROR_INVALID_ARGUMENT);
    MODEL_CHECK(s, mge_animation_play(app, s->root, 0, true, 2.0f) == MGE_OK);

    /* Animator: Idle → Run while speed > 0.5 (instant), back when it drops; "step" halfway through Run */
    s->controller = mge_animator_controller_create();
    MODEL_CHECK(s, mge_animator_add_parameter(s->controller, "speed", MGE_ANIMATOR_FLOAT) == MGE_OK);
    MODEL_CHECK(s, mge_animator_add_parameter(s->controller, "speed", MGE_ANIMATOR_BOOL) != MGE_OK);
    MODEL_CHECK(s, mge_animator_add_parameter(s->controller, "hit", MGE_ANIMATOR_TRIGGER) == MGE_OK);
    MODEL_CHECK(s, mge_animator_attach(app, s->root, s->controller) ==
                       MGE_ERROR_INVALID_ARGUMENT); /* No states */
    const int32_t idle =
        mge_animator_add_state(s->controller, "Idle", 1, mge_model_clip_duration(s->model, 1), 1.0f, true);
    const int32_t run = mge_animator_add_state(s->controller, "Run", 0, 0.1f, 1.0f, true);
    MODEL_CHECK(s, idle == 0 && run == 1);
    MODEL_CHECK(s, mge_animator_add_state(s->controller, "Bad", 0, 0.0f, 1.0f, true) == -1);
    MODEL_CHECK(s, mge_animator_add_event(s->controller, run, 0.05f, "step") == MGE_OK);
    const int32_t toRun = mge_animator_add_transition(s->controller, idle, run, 0.0f, -1.0f);
    const int32_t toIdle = mge_animator_add_transition(s->controller, run, idle, 0.0f, -1.0f);
    MODEL_CHECK(s, toRun == 0 && toIdle == 1);
    MODEL_CHECK(s, mge_animator_add_transition(s->controller, run, run, 0.0f, -1.0f) == -1);
    MODEL_CHECK(s, mge_animator_add_condition(s->controller, toRun, "speed", MGE_ANIMATOR_GREATER, 0.5f) ==
                       MGE_OK);
    MODEL_CHECK(s, mge_animator_add_condition(s->controller, toIdle, "speed", MGE_ANIMATOR_LESS, 0.5f) ==
                       MGE_OK);
    MODEL_CHECK(s, mge_animator_add_condition(s->controller, toIdle, "nope", MGE_ANIMATOR_IS_TRUE, 0.0f) ==
                       MGE_ERROR_NOT_FOUND);

    /* A second instance, animated by the controller from the start */
    s->second = mge_model_instantiate(app, s->model);
    MODEL_CHECK(s, mge_animator_attach(app, s->second, s->controller) == MGE_OK);
    MODEL_CHECK(s, mge_animator_current_state(app, s->second) == idle);
    MODEL_CHECK(s, strcmp(mge_animator_current_state_name(app, s->second), "Idle") == 0);
    MODEL_CHECK(s, mge_animator_current_state(app, s->root) == -1); /* Plays a clip, no animator */

    s->third = mge_model_instantiate(app, s->model);
    s->thirdBody = mge_model_find_node(app, s->third, "Body");
    MODEL_CHECK(s, mge_entity_is_valid(app, s->thirdBody));
    mge_entity_destroy(app, s->third);
    return s->failures == 0;
}

static void model_update(mge_app* app, float dt, void* user_data) {
    ModelState* s = (ModelState*)user_data;
    (void)dt;
    s->frames++;
    if (s->frames == 2) {
        MODEL_CHECK(s, !mge_entity_is_valid(app, s->thirdBody));
        MODEL_CHECK(s, mge_model_find_node(app, s->third, "Body") == MGE_NULL_ENTITY);
        MODEL_CHECK(s, mge_entity_is_valid(app, mge_model_find_node(app, s->second, "Body")));
    }

    const float time = mge_animation_time(app, s->root);
    if (time > s->lastTime) s->timeAdvanced = true;
    s->lastTime = time;

    for (size_t i = 0; i < mge_animator_event_count(app, s->second); ++i)
        if (strcmp(mge_animator_event_name(app, s->second, i), "step") == 0) s->steps++;

    const int32_t state = mge_animator_current_state(app, s->second);
    if (s->phase == 0 && s->frames > 3) {
        mge_animator_set_float(app, s->second, "speed", 1.0f);
        s->phase = 1;
    } else if (s->phase == 1 && state == 1) {
        s->sawRun = true;
        if (s->steps >= 2) {
            mge_animator_set_float(app, s->second, "speed", 0.0f);
            s->phase = 2;
        }
    } else if (s->phase == 2 && state == 0) {
        s->sawIdleAgain = true;
        s->phase = 3;
    }

    if ((s->phase == 3 && s->timeAdvanced) || mge_time_elapsed(app) > 5.0) mge_app_request_stop(app);
}

int test_c_model(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.title = "Test models";
    config.headless = true;
    config.tick_rate = 60;

    ModelState state;
    memset(&state, 0, sizeof(state));

    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = model_init;
    callbacks.on_update = model_update;
    callbacks.user_data = &state;

    TEST_ASSERT_EQ(mge_app_run(&config, &callbacks), 0);
    TEST_ASSERT_EQ(state.failures, 0);
    TEST_ASSERT(state.timeAdvanced);
    TEST_ASSERT(state.sawRun);
    TEST_ASSERT(state.steps >= 2);
    TEST_ASSERT(state.sawIdleAgain);

    /* Models outlive the app as inert handles */
    TEST_ASSERT_EQ(mge_model_clip_count(state.model), 2);
    mge_model_destroy(state.model);
    mge_model_destroy(state.fromFile);
    mge_animator_controller_destroy(state.controller);
    mge_model_destroy(NULL);
    mge_animator_controller_destroy(NULL);
    TEST_ASSERT(mge_model_load(NULL, "x.glb") == NULL);
    TEST_ASSERT_EQ(mge_animator_current_state(NULL, 0), -1);
    return 0;
}
