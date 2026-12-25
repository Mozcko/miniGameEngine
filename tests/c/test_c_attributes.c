#include <math.h>

#include "test_c.h"

/* Attributes and modifiers (#513) */

typedef struct {
    int result;
    mge_entity hero;
    int calls;
    float health;
    float strength;
    mge_subscription subscription;
} attributes_test;

#define CHECK(cond, code)                                                                                    \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            test->result = (code);                                                                           \
            return false;                                                                                    \
        }                                                                                                    \
    } while (0)

static void on_attribute_change(mge_entity entity, const char* attribute, float before, float after,
                                void* user_data) {
    attributes_test* test = (attributes_test*)user_data;
    if (entity != test->hero || before == after) test->result = 90;
    ++test->calls;
    if (strcmp(attribute, "health") == 0) test->health = after;
    if (strcmp(attribute, "strength") == 0) test->strength = after;
}

static bool define(mge_app* app, mge_entity entity, const char* name, float base) {
    mge_attribute attribute;
    mge_attribute_default(&attribute);
    attribute.name = name;
    attribute.base = base;
    return mge_attributes_define(app, entity, &attribute) == MGE_OK;
}

static bool on_init_attributes(mge_app* app, void* user_data) {
    attributes_test* test = (attributes_test*)user_data;
    mge_entity hero = mge_entity_create(app);
    test->hero = hero;

    CHECK(mge_attributes_count(app, hero) == 0, 1);
    CHECK(define(app, hero, "maxHealth", 100.0f) && define(app, hero, "strength", 10.0f), 2);
    mge_attribute attribute;
    mge_attribute_default(&attribute);
    CHECK(isinf(attribute.min) && isinf(attribute.max) && !attribute.max_from, 3);
    attribute.name = "health";
    attribute.base = 100.0f;
    attribute.min = 0.0f;
    attribute.max_from = "maxHealth";
    CHECK(mge_attributes_define(app, hero, &attribute) == MGE_OK, 4);
    CHECK(mge_attributes_count(app, hero) == 3, 5);
    CHECK(mge_attributes_get(app, hero, 2, &attribute) == MGE_OK, 6);
    CHECK(strcmp(attribute.name, "health") == 0 && strcmp(attribute.max_from, "maxHealth") == 0, 7);
    CHECK(attribute.min == 0.0f && isinf(attribute.max) && attribute.base == 100.0f, 8);
    CHECK(mge_attributes_get(app, hero, 3, &attribute) == MGE_ERROR_NOT_FOUND, 9);
    CHECK(mge_attributes_get(app, hero, -1, &attribute) == MGE_ERROR_NOT_FOUND, 10);

    /* Modifiers: (10 + 5) * 1.2 * 2 */
    mge_modifier modifier;
    mge_modifier_default(&modifier);
    modifier.attribute = "strength";
    modifier.value = 5.0f;
    modifier.source = "sword";
    mge_modifier_id sword = mge_attributes_add_modifier(app, hero, &modifier);
    CHECK(sword != MGE_INVALID_MODIFIER, 11);
    modifier.op = MGE_MODIFIER_PERCENT;
    modifier.value = 0.2f;
    CHECK(mge_attributes_add_modifier(app, hero, &modifier) != sword, 12);
    modifier.op = MGE_MODIFIER_MULTIPLY;
    modifier.value = 2.0f;
    modifier.source = NULL;
    mge_modifier_id twice = mge_attributes_add_modifier(app, hero, &modifier);
    CHECK(mge_attributes_value(app, hero, "strength", -1.0f) == 36.0f, 13);
    CHECK(mge_attributes_base(app, hero, "strength", -1.0f) == 10.0f, 14);
    CHECK(mge_attributes_value(app, hero, "luck", -1.0f) == -1.0f, 15);
    CHECK(mge_attributes_modifier_count(app, hero) == 3, 16);
    CHECK(mge_attributes_get_modifier(app, hero, 1, &modifier) == MGE_OK, 17);
    CHECK(modifier.op == MGE_MODIFIER_PERCENT && strcmp(modifier.source, "sword") == 0, 18);
    CHECK(strcmp(modifier.attribute, "strength") == 0 && modifier.remaining == 0.0f, 19);
    CHECK(mge_attributes_get_modifier(app, hero, 3, &modifier) == MGE_ERROR_NOT_FOUND, 20);
    CHECK(mge_attributes_update_modifier(app, hero, twice, 3.0f, 0.0f) == MGE_OK, 21);
    CHECK(mge_attributes_value(app, hero, "strength", -1.0f) == 54.0f, 22);
    CHECK(mge_attributes_update_modifier(app, hero, twice, 3.0f, -1.0f) == MGE_ERROR_INVALID_ARGUMENT, 23);
    CHECK(mge_attributes_update_modifier(app, hero, 99, 3.0f, 0.0f) == MGE_ERROR_NOT_FOUND, 24);
    CHECK(mge_attributes_remove_modifiers(app, hero, "sword") == 2, 25);
    CHECK(mge_attributes_remove_modifier(app, hero, twice) == MGE_OK, 26);
    CHECK(mge_attributes_remove_modifier(app, hero, twice) == MGE_ERROR_NOT_FOUND, 27);
    CHECK(mge_attributes_value(app, hero, "strength", -1.0f) == 10.0f, 28);

    /* Damage */
    float changed = 1.0f;
    CHECK(mge_attributes_change(app, hero, "health", -120.0f, &changed) == MGE_OK && changed == -100.0f, 30);
    CHECK(mge_attributes_change(app, hero, "luck", 1.0f, &changed) == MGE_ERROR_NOT_FOUND, 31);
    CHECK(changed == 0.0f, 32);
    CHECK(mge_attributes_set_base(app, hero, "health", 500.0f) == MGE_OK, 33);
    CHECK(mge_attributes_value(app, hero, "health", -1.0f) == 100.0f, 34);

    /* What isn't valid */
    CHECK(!define(app, hero, NULL, 1.0f), 40);
    CHECK(!define(app, hero, "luck", NAN), 41);
    CHECK(mge_attributes_define(app, MGE_NULL_ENTITY, &attribute) == MGE_ERROR_INVALID_HANDLE, 42);
    CHECK(mge_attributes_set_base(app, hero, "health", NAN) == MGE_ERROR_INVALID_ARGUMENT, 43);
    CHECK(mge_attributes_change(app, hero, NULL, 1.0f, NULL) == MGE_ERROR_INVALID_ARGUMENT, 44);
    mge_modifier_default(&modifier);
    CHECK(mge_attributes_add_modifier(app, hero, &modifier) == MGE_INVALID_MODIFIER, 45);
    modifier.attribute = "strength";
    const int wrong = 7;
    memcpy(&modifier.op, &wrong, sizeof(wrong));
    CHECK(mge_attributes_add_modifier(app, hero, &modifier) == MGE_INVALID_MODIFIER, 46);
    modifier.op = MGE_MODIFIER_ADD;
    modifier.struct_size = 0;
    CHECK(mge_attributes_add_modifier(app, hero, &modifier) == MGE_INVALID_MODIFIER, 47);
    CHECK(mge_attributes_modifier_count(app, hero) == 0, 48);
    attribute.struct_size = 0;
    CHECK(mge_attributes_get(app, hero, 0, &attribute) == MGE_ERROR_INVALID_ARGUMENT, 49);
    CHECK(mge_attributes_value(NULL, hero, "health", -1.0f) == -1.0f, 50);

    /* Another entity: all of it goes away */
    mge_entity other = mge_entity_create(app);
    CHECK(define(app, other, "a", 1.0f) && define(app, other, "b", 1.0f), 51);
    CHECK(mge_attributes_remove(app, other, "a") == MGE_OK && mge_attributes_count(app, other) == 1, 52);
    CHECK(mge_attributes_remove(app, other, "a") == MGE_ERROR_NOT_FOUND, 53);
    CHECK(mge_attributes_remove(app, other, NULL) == MGE_OK && mge_attributes_count(app, other) == 0, 54);
    CHECK(mge_attributes_remove(app, other, NULL) == MGE_ERROR_NOT_FOUND, 55);

    CHECK(mge_attributes_on_change(app, NULL, NULL) == 0, 56);
    test->subscription = mge_attributes_on_change(app, on_attribute_change, test);
    CHECK(test->subscription != 0, 57);
    test->result = 60; /* On to the updates */
    return true;
}

static void on_update_attributes(mge_app* app, float dt, void* user_data) {
    attributes_test* test = (attributes_test*)user_data;
    (void)dt;
    if (test->result == 60 && mge_time_elapsed(app) > 0.05) {
        mge_modifier potion;
        mge_modifier_default(&potion);
        potion.attribute = "strength";
        potion.value = 7.0f;
        potion.duration = 0.1f;
        mge_attributes_add_modifier(app, test->hero, &potion);
        mge_attributes_change(app, test->hero, "health", -10.0f, NULL);
        mge_attributes_change(app, test->hero, "health", -10.0f, NULL);
        test->result = test->calls == 0 ? 61 : 91;
    } else if (test->result == 61 && test->calls >= 2) {
        test->result = test->health == 80.0f && test->strength == 17.0f ? 62 : 92;
    } else if (test->result == 62 && test->calls >= 3) { /* The potion is over */
        test->result = test->strength == 10.0f && mge_event_unsubscribe(app, test->subscription) ? 0 : 93;
        mge_app_request_stop(app);
    }
    if (mge_time_elapsed(app) > 10.0) mge_app_request_stop(app);
}

int test_c_attributes(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;

    attributes_test test;
    memset(&test, 0, sizeof(test));
    test.result = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_attributes;
    callbacks.on_update = on_update_attributes;
    callbacks.user_data = &test;

    mge_app_run(&config, &callbacks);
    if (test.result != 0) printf("  check %d\n", test.result);
    TEST_ASSERT_EQ(test.result, 0);
    return 0;
}
