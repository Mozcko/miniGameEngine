#include <stdio.h>

#include "test_c.h"

/* Items, inventories and equipment (#515) */

static const char* const k_items =
    "{\"format\": \"mge-items\", \"version\": 1, \"items\": {"
    " \"potion\": {\"title\": \"Healing potion\", \"maxStack\": 5, \"weight\": 0.5,"
    "              \"use\": {\"effects\": [\"mending\"]}, \"data\": {\"price\": 3}},"
    " \"sword\": {\"tags\": [\"weapon.sword\"], \"weight\": 3,"
    "             \"equip\": {\"modifiers\": [{\"attribute\": \"power\", \"value\": 5}]}}}}";

typedef struct {
    int result;
    mge_entity hero;
    mge_entity chest;
    int events[5];
} items_test;

#define CHECK(cond, code)                                                                                    \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            test->result = (code);                                                                           \
            return false;                                                                                    \
        }                                                                                                    \
    } while (0)

static void on_item_event(const mge_item_event* event, void* user_data) {
    items_test* test = (items_test*)user_data;
    ++test->events[event->kind];
    if (event->kind == MGE_ITEM_EQUIPPED &&
        (event->entity != test->hero || strcmp(event->item, "sword") != 0 || event->slot != 4)) {
        test->result = 90;
    }
}

static bool on_init_items(mge_app* app, void* user_data) {
    items_test* test = (items_test*)user_data;
    mge_entity hero = test->hero = mge_entity_create(app);
    mge_entity chest = test->chest = mge_entity_create(app);
    mge_attribute attribute;
    mge_attribute_default(&attribute);
    attribute.name = "health";
    attribute.base = 50.0f;
    mge_attributes_define(app, hero, &attribute);
    attribute.name = "power";
    attribute.base = 10.0f;
    mge_attributes_define(app, hero, &attribute);

    /* The data */
    CHECK(mge_items_add(app, "{\"format\": \"mge-items\", \"items\": {\"x\": {\"stack\": 1}}}") ==
              MGE_ERROR_INVALID_ARGUMENT,
          1);
    CHECK(strstr(mge_last_error(), "/items/x/stack: unknown member") != NULL, 2);
    CHECK(mge_items_load(app, "there/is/no/such.items.json") == MGE_ERROR_NOT_FOUND, 3);
    CHECK(mge_items_add(app, k_items) == MGE_OK, 4);
    CHECK(mge_abilities_add(app, "{\"format\": \"mge-abilities\", \"effects\": {\"mending\":"
                                 " {\"changes\": [{\"attribute\": \"health\", \"by\": 10}]}}}") == MGE_OK,
          5);
    mge_item_info info;
    info.struct_size = sizeof(info);
    CHECK(mge_item_get_info(app, "potion", &info) == MGE_OK, 6);
    CHECK(strcmp(info.title, "Healing potion") == 0 && info.max_stack == 5 && info.weight == 0.5f, 7);
    CHECK(strcmp(info.data, "{\"price\":3}") == 0, 8);
    CHECK(mge_item_get_info(app, "sword", &info) == MGE_OK && strcmp(info.data, "null") == 0, 9);
    CHECK(mge_item_get_info(app, "unicorn", &info) == MGE_ERROR_NOT_FOUND, 10);

    /* Slots */
    CHECK(mge_items_on_event(app, on_item_event, test) != 0, 11);
    CHECK(mge_inventory_add_slots(app, hero, 4, NULL) == 0, 12);
    CHECK(mge_inventory_add_equipment(app, hero, "hand", "weapon") == 4, 13);
    CHECK(mge_inventory_add_slots(app, chest, 1, NULL) == 0, 14);
    CHECK(mge_inventory_add_slots(app, chest, 0, NULL) == -1 && strstr(mge_last_error(), "count"), 15);
    CHECK(mge_inventory_add_equipment(app, chest, NULL, NULL) == -1 && strstr(mge_last_error(), "name"), 19);
    CHECK(mge_inventory_add_slots(app, MGE_NULL_ENTITY, 1, NULL) == -1, 16);
    CHECK(mge_inventory_slot_count(app, hero) == 5 && mge_inventory_find(app, hero, "hand") == 4, 17);
    CHECK(mge_inventory_find(app, hero, "head") == -1 && mge_inventory_slot_count(app, 999) == 0, 18);

    /* Giving, moving, taking */
    CHECK(mge_inventory_give(app, hero, "potion", 7) == 7, 20);
    CHECK(mge_inventory_count(app, hero, "potion") == 7 && mge_inventory_room(app, hero, "potion") == 13, 21);
    CHECK(mge_inventory_move(app, hero, 0, chest, 0, 3) == 3, 22);
    CHECK(mge_inventory_move(app, chest, 0, hero, 1, MGE_ALL_ITEMS) == 3, 23);
    CHECK(mge_inventory_split(app, hero, 1, 1) == 2, 24);
    CHECK(mge_inventory_discard(app, hero, 2, MGE_ALL_ITEMS) == 1, 25);
    CHECK(mge_inventory_take(app, hero, "potion", 100) == 6, 26);
    CHECK(mge_inventory_give(app, hero, "potion", 1) == 1, 27);

    /* Equipment */
    CHECK(mge_inventory_give(app, hero, "sword", 1) == 1 && mge_inventory_equip(app, hero, 1) == 4, 30);
    CHECK(mge_attributes_value(app, hero, "power", 0.0f) == 15.0f, 31);
    CHECK(mge_inventory_weight(app, hero) == 3.5f, 32);
    mge_inventory_slot slot;
    slot.struct_size = sizeof(slot);
    CHECK(mge_inventory_get_slot(app, hero, 4, &slot) == MGE_OK, 33);
    CHECK(strcmp(slot.item, "sword") == 0 && slot.count == 1 && slot.equips, 34);
    CHECK(strcmp(slot.name, "hand") == 0 && strcmp(slot.accepts, "weapon") == 0, 35);
    CHECK(slot.instance == MGE_NULL_ENTITY, 36);
    CHECK(mge_inventory_get_slot(app, hero, 5, &slot) == MGE_ERROR_NOT_FOUND, 37);
    CHECK(mge_inventory_unequip(app, hero, 4) == 1, 38);
    CHECK(mge_attributes_value(app, hero, "power", 0.0f) == 10.0f, 39);

    /* Using, and one that isn't like the others */
    CHECK(mge_inventory_use(app, hero, 0, MGE_NULL_ENTITY), 40);
    CHECK(mge_attributes_value(app, hero, "health", 0.0f) == 60.0f, 41);
    CHECK(mge_inventory_count(app, hero, "potion") == 0, 42);
    CHECK(!mge_inventory_use(app, hero, 1, MGE_NULL_ENTITY), 43); /* A sword */
    mge_inventory_sort(app, hero);
    CHECK(mge_inventory_give_instance(app, hero, "sword", chest), 44);
    CHECK(!mge_inventory_give_instance(app, hero, "sword", MGE_NULL_ENTITY), 45);
    CHECK(mge_inventory_get_slot(app, hero, 1, &slot) == MGE_OK && slot.instance == chest, 46);

    /* Without an app or a name */
    CHECK(mge_inventory_give(NULL, hero, "potion", 1) == 0 && mge_inventory_give(app, hero, NULL, 1) == 0,
          50);
    CHECK(mge_inventory_move(NULL, hero, 0, hero, 1, 1) == 0 && !mge_inventory_use(NULL, hero, 0, hero), 51);
    CHECK(mge_items_on_event(app, NULL, NULL) == 0, 52);
    return true;
}

static void on_update_items(mge_app* app, float dt, void* user_data) {
    items_test* test = (items_test*)user_data;
    (void)dt;
    if (mge_time_frame_count(app) < 3) return;
    if (test->result == -1) {
        bool good = test->events[MGE_ITEM_ADDED] == 6 && test->events[MGE_ITEM_REMOVED] == 6 &&
                    test->events[MGE_ITEM_EQUIPPED] == 1 && test->events[MGE_ITEM_UNEQUIPPED] == 1 &&
                    test->events[MGE_ITEM_USED] == 1;
        if (!good) printf("  %d added, %d removed\n", test->events[0], test->events[1]);
        test->result = good ? 0 : 91;
    }
    mge_app_request_stop(app);
}

int test_c_items(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;

    items_test test;
    memset(&test, 0, sizeof(test));
    test.result = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_items;
    callbacks.on_update = on_update_items;
    callbacks.user_data = &test;

    mge_app_run(&config, &callbacks);
    if (test.result != 0) printf("  check %d\n", test.result);
    TEST_ASSERT_EQ(test.result, 0);
    return 0;
}
