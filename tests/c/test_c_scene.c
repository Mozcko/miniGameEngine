#include "test_c.h"

#include <stddef.h>

/* Scenes with runtime components (#208): a C struct described field by field round-trips through a scene file
   into another app, with its entity reference remapped. */
typedef struct Health {
    float current;
    int32_t armor;
    bool regenerating;
    float spawn[3];
    mge_entity lastAttacker;
} Health;

static const char* kScenePath = "mge_c_scene_test.json";

static bool describeHealth(mge_app* app, mge_component_id id) {
    return mge_component_add_field(app, id, "current", MGE_FIELD_F32, offsetof(Health, current)) &&
           mge_component_add_field(app, id, "armor", MGE_FIELD_I32, offsetof(Health, armor)) &&
           mge_component_add_field(app, id, "regenerating", MGE_FIELD_BOOL, offsetof(Health, regenerating)) &&
           mge_component_add_field(app, id, "spawn", MGE_FIELD_VEC3, offsetof(Health, spawn)) &&
           mge_component_add_field(app, id, "lastAttacker", MGE_FIELD_ENTITY, offsetof(Health, lastAttacker));
}

static bool on_init_save(mge_app* app, void* user_data) {
    int* result = (int*)user_data;
    const mge_component_id health = mge_component_register(app, "Health", sizeof(Health), 8);
    if (health == MGE_INVALID_COMPONENT_ID || !describeHealth(app, health)) {
        *result = 1;
        return false;
    }
    /* A field past the end of the component is refused */
    if (mge_component_add_field(app, health, "bad", MGE_FIELD_VEC4, sizeof(Health) - 4) ||
        strlen(mge_last_error()) == 0) {
        *result = 2;
        return false;
    }
    const mge_entity wolf = mge_entity_create(app);
    mge_transform t = {{4.0f, 0.0f, -2.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}};
    mge_transform_set(app, wolf, &t);
    const mge_entity hero = mge_entity_create(app);
    Health* h = (Health*)mge_component_add(app, hero, health);
    h->current = 63.5f;
    h->armor = 12;
    h->regenerating = true;
    h->spawn[0] = 1.0f;
    h->spawn[1] = 2.0f;
    h->spawn[2] = 3.0f;
    h->lastAttacker = wolf;
    if (mge_scene_save(app, kScenePath) != MGE_OK) {
        *result = 3;
        return false;
    }
    *result = 0;
    return true;
}

static bool on_init_load(mge_app* app, void* user_data) {
    int* result = (int*)user_data;
    /* Different ids than in the saving app: a component registered first, entities created first */
    mge_component_register(app, "Other", 4, 4);
    mge_entity_create(app);
    mge_entity_create(app);
    const mge_component_id health = mge_component_register(app, "Health", sizeof(Health), 8);
    if (!describeHealth(app, health)) {
        *result = 10;
        return false;
    }
    const int created = mge_scene_load(app, kScenePath);
    if (created != 2) {
        *result = 11;
        return false;
    }
    /* Find the loaded Health and check it */
    int found = 0;
    for (uint32_t index = 0; index < 8; ++index) {
        const mge_entity candidate = (mge_entity)index; /* generation 0 */
        if (!mge_entity_is_valid(app, candidate)) continue;
        const Health* h = (const Health*)mge_component_get(app, candidate, health);
        if (!h) continue;
        ++found;
        mge_transform attacker;
        if (h->current != 63.5f || h->armor != 12 || !h->regenerating || h->spawn[2] != 3.0f ||
            mge_transform_get(app, h->lastAttacker, &attacker) != MGE_OK || attacker.position[0] != 4.0f) {
            *result = 12;
            return false;
        }
    }
    if (found != 1 || mge_scene_load(app, "no_such_scene.json") != -1 || strlen(mge_last_error()) == 0) {
        *result = 13;
        return false;
    }
    *result = 0;
    return true;
}

static int runApp(bool (*on_init)(mge_app*, void*)) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    config.max_frames = 1;
    int result = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init;
    callbacks.user_data = &result;
    mge_app_run(&config, &callbacks);
    return result;
}

int test_c_scene(void) {
    TEST_ASSERT_EQ(runApp(on_init_save), 0);
    TEST_ASSERT_EQ(runApp(on_init_load), 0);
    remove(kScenePath);
    return 0;
}
