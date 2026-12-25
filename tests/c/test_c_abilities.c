#include <stdio.h>

#include "test_c.h"

/* Abilities, effects and tags (#514) */

static const char* const k_spells =
    "{\"format\": \"mge-abilities\", \"version\": 1,"
    " \"effects\": {"
    "  \"burning\": {\"duration\": 1, \"period\": 0.05, \"tags\": [\"status.burning\"], \"stacking\": "
    "\"stack\","
    "              \"changes\": [{\"attribute\": \"health\", \"by\": -1}], \"blockedBy\": [\"immune.fire\"]},"
    "  \"shield\": {\"permanent\": true, \"modifiers\": [{\"attribute\": \"armor\", \"value\": 5}]}},"
    " \"abilities\": {"
    "  \"fireball\": {\"costs\": {\"mana\": 20}, \"cooldown\": 30, \"castTime\": 0.1, \"effects\": "
    "[\"burning\"]},"
    "  \"guard\": {\"selfEffects\": [\"shield\"], \"cooldown\": 5, \"charges\": 2}}}";

typedef struct {
    int result;
    mge_entity hero;
    mge_entity enemy;
    int events[6];
    mge_ability_check reason;
} abilities_test;

#define CHECK(cond, code)                                                                                    \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            test->result = (code);                                                                           \
            return false;                                                                                    \
        }                                                                                                    \
    } while (0)

static void on_ability_event(const mge_ability_event* event, void* user_data) {
    abilities_test* test = (abilities_test*)user_data;
    ++test->events[event->kind];
    if (event->kind == MGE_ABILITY_CAST_CANCELLED) test->reason = event->reason;
    if (event->kind == MGE_ABILITY_USED && strcmp(event->name, "fireball") == 0 &&
        (event->entity != test->hero || event->other != test->enemy)) {
        test->result = 90;
    }
}

static mge_entity fighter(mge_app* app) {
    mge_entity entity = mge_entity_create(app);
    mge_attribute attribute;
    mge_attribute_default(&attribute);
    attribute.base = 100.0f;
    attribute.name = "health";
    mge_attributes_define(app, entity, &attribute);
    attribute.name = "mana";
    mge_attributes_define(app, entity, &attribute);
    attribute.name = "armor";
    attribute.base = 0.0f;
    mge_attributes_define(app, entity, &attribute);
    return entity;
}

static bool on_init_abilities(mge_app* app, void* user_data) {
    abilities_test* test = (abilities_test*)user_data;
    mge_entity hero = test->hero = fighter(app);
    mge_entity enemy = test->enemy = fighter(app);

    /* The data */
    CHECK(mge_abilities_add(app, "{\"format\": \"mge-abilities\", \"abilities\": {\"x\": {\"cost\": 1}}}") ==
              MGE_ERROR_INVALID_ARGUMENT,
          1);
    CHECK(strstr(mge_last_error(), "/abilities/x/cost: unknown member") != NULL, 2);
    CHECK(mge_abilities_load(app, "there/is/no/such.abilities.json") == MGE_ERROR_NOT_FOUND, 3);
    CHECK(mge_abilities_add(app, k_spells) == MGE_OK, 6);

    /* What the hero can use */
    CHECK(mge_ability_cast(app, hero, "guard", MGE_NULL_ENTITY) == MGE_ABILITY_NOT_KNOWN, 10);
    CHECK(mge_ability_grant(app, hero, "fireball") == MGE_OK, 11);
    CHECK(mge_ability_grant(app, hero, "guard") == MGE_OK, 12);
    CHECK(mge_ability_grant(app, hero, "dance") == MGE_OK && mge_ability_count(app, hero) == 3, 13);
    CHECK(strcmp(mge_ability_name(app, hero, 1), "guard") == 0 && !mge_ability_name(app, hero, 3), 14);
    CHECK(mge_ability_cast(app, hero, "dance", MGE_NULL_ENTITY) == MGE_ABILITY_UNKNOWN, 15);
    CHECK(mge_ability_revoke(app, hero, "dance") == MGE_OK, 16);
    CHECK(mge_ability_revoke(app, hero, "dance") == MGE_ERROR_NOT_FOUND, 17);
    CHECK(mge_ability_grant(app, MGE_NULL_ENTITY, "guard") == MGE_ERROR_INVALID_HANDLE, 18);
    CHECK(mge_ability_grant(app, hero, "") == MGE_ERROR_INVALID_ARGUMENT, 19);

    mge_ability_status status;
    status.struct_size = sizeof(status);
    CHECK(mge_ability_can_cast(app, hero, "guard", MGE_NULL_ENTITY) == MGE_ABILITY_OK, 20);
    CHECK(mge_ability_cast(app, hero, "guard", MGE_NULL_ENTITY) == MGE_ABILITY_OK, 21);
    CHECK(mge_ability_get_status(app, hero, "guard", &status) == MGE_OK, 22);
    CHECK(status.charges == 1 && status.max_charges == 2 && status.check == MGE_ABILITY_OK, 23);
    CHECK(status.recharge == 5.0f && status.cooldown == 5.0f, 24);
    CHECK(mge_attributes_value(app, hero, "armor", -1.0f) == 5.0f, 25);
    status.struct_size = 0;
    CHECK(mge_ability_get_status(app, hero, "guard", &status) == MGE_ERROR_INVALID_ARGUMENT, 26);

    /* Effects */
    mge_active_effect effect;
    effect.struct_size = sizeof(effect);
    CHECK(mge_effect_count(app, hero) == 1 && mge_effect_get(app, hero, 0, &effect) == MGE_OK, 30);
    CHECK(strcmp(effect.effect, "shield") == 0 && effect.source == hero && effect.stacks == 1, 31);
    CHECK(effect.duration == 0.0f && effect.remaining == 0.0f, 32);
    CHECK(mge_effect_get(app, hero, 1, &effect) == MGE_ERROR_NOT_FOUND, 33);
    CHECK(!mge_effect_remove_id(app, hero, effect.id + 1) && mge_effect_remove_id(app, hero, effect.id), 34);
    CHECK(mge_attributes_value(app, hero, "armor", -1.0f) == 0.0f, 35);
    CHECK(mge_effect_apply(app, hero, "burning", MGE_NULL_ENTITY), 36);
    CHECK(mge_effect_apply(app, hero, "burning", MGE_NULL_ENTITY), 37);
    CHECK(mge_effect_get(app, hero, 0, &effect) == MGE_OK && effect.stacks == 2, 38);
    CHECK(effect.source == MGE_NULL_ENTITY && effect.remaining == 1.0f, 39);
    CHECK(mge_tag_has(app, hero, "status") && !mge_tag_has(app, hero, "status.wet"), 40);
    CHECK(mge_effect_remove_tagged(app, hero, "status.burning") == 1 && !mge_tag_has(app, hero, "status"),
          41);
    CHECK(mge_effect_remove(app, hero, "burning") == 0, 42);
    CHECK(mge_tag_add(app, hero, "immune.fire") == MGE_OK, 43);
    CHECK(!mge_effect_apply(app, hero, "burning", enemy), 44);
    CHECK(mge_tag_remove(app, hero, "immune.fire") && !mge_tag_remove(app, hero, "immune.fire"), 45);
    CHECK(!mge_effect_apply(app, hero, "poison", enemy) && !mge_effect_apply(app, hero, NULL, enemy), 46);

    /* Casting */
    float time = -1.0f;
    float left = -1.0f;
    CHECK(!mge_ability_casting(app, hero, &time, &left) && time == 0.0f && left == 0.0f, 50);
    CHECK(mge_ability_cast(app, hero, "fireball", MGE_NULL_ENTITY) == MGE_ABILITY_NO_TARGET, 51);
    CHECK(mge_ability_cast(app, hero, "fireball", enemy) == MGE_ABILITY_OK, 52);
    CHECK(strcmp(mge_ability_casting(app, hero, &time, &left), "fireball") == 0, 53);
    CHECK(time == 0.1f && left == 0.1f, 54);
    CHECK(mge_ability_cancel(app, hero) && !mge_ability_cancel(app, hero), 55);
    CHECK(mge_ability_cancel(NULL, hero) == false && mge_abilities_on_event(app, NULL, NULL) == 0, 56);

    CHECK(mge_abilities_on_event(app, on_ability_event, test) != 0, 57);
    test->reason = MGE_ABILITY_COST;
    CHECK(mge_ability_cast(app, hero, "fireball", enemy) == MGE_ABILITY_OK, 58);
    test->result = 60; /* On to the updates */
    return true;
}

static void on_update_abilities(mge_app* app, float dt, void* user_data) {
    abilities_test* test = (abilities_test*)user_data;
    (void)dt;
    if (test->result == 60 && test->events[MGE_EFFECT_ENDED] == 2 + 1) {
        const float health = mge_attributes_value(app, test->enemy, "health", -1.0f);
        const bool good =
            health == 80.0f && test->events[MGE_ABILITY_USED] == 2 &&
            test->events[MGE_ABILITY_CAST_STARTED] == 2 && test->events[MGE_ABILITY_CAST_CANCELLED] == 1 &&
            test->reason == MGE_ABILITY_OK && test->events[MGE_EFFECT_STARTED] == 3 &&
            test->events[MGE_EFFECT_AGAIN] == 1 &&
            mge_attributes_value(app, test->hero, "mana", -1.0f) == 80.0f &&
            mge_ability_can_cast(app, test->hero, "fireball", test->enemy) == MGE_ABILITY_COOLDOWN;
        test->result = good ? 0 : 91;
        mge_app_request_stop(app);
    }
    if (mge_time_elapsed(app) > 10.0) mge_app_request_stop(app);
}

int test_c_abilities(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;

    abilities_test test;
    memset(&test, 0, sizeof(test));
    test.result = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_abilities;
    callbacks.on_update = on_update_abilities;
    callbacks.user_data = &test;

    mge_app_run(&config, &callbacks);
    if (test.result != 0) printf("  check %d\n", test.result);
    TEST_ASSERT_EQ(test.result, 0);
    return 0;
}
