#include <math.h>
#include <stdio.h>

#include "test_c.h"

/* Strategy toolkit (#517): fog of war, selection and group orders */

typedef struct {
    int result;
    int step;
    mge_fog* fog;
    mge_group_orders* orders;
    mge_entity units[4];
} strategy_test;

#define CHECK(cond, code)                                                                                    \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            test->result = (code);                                                                           \
            return false;                                                                                    \
        }                                                                                                    \
    } while (0)

static bool same(mge_entity a, mge_entity b) {
    return memcmp(&a, &b, sizeof(a)) == 0;
}

static bool test_fog(strategy_test* test) {
    const mge_fog_viewer scout = {3.0f, 0, 0.0f}, flier = {9.0f, 1, MGE_FOG_WALL}, nobody = {3.0f, 8, 0.0f};
    char saved[256];
    mge_fog* fog = mge_fog_create(6, 1);
    CHECK(fog && !mge_fog_create(0, 5), 1);
    mge_fog_set_height(fog, 2, 0, MGE_FOG_WALL);
    CHECK(mge_fog_look(fog, 1, 0, 0, &scout) && !mge_fog_look(fog, 1, 0, 0, &nobody), 2);
    CHECK(mge_fog_get_state(fog, 2, 0, 0) == MGE_FOG_VISIBLE, 3);
    CHECK(mge_fog_get_state(fog, 3, 0, 0) == MGE_FOG_HIDDEN, 4);
    CHECK(mge_fog_look(fog, 2, 0, 0, &flier) && mge_fog_get_state(fog, 5, 0, 1) == MGE_FOG_VISIBLE, 5);
    mge_fog_share_sight(fog, 1, 0, true);
    CHECK(mge_fog_get_state(fog, 5, 0, 0) == MGE_FOG_VISIBLE, 6);
    mge_fog_share_sight(fog, 1, 0, false);
    CHECK(!mge_fog_pixels(fog, 0) && mge_fog_update_picture(fog, 0, 0.0f), 7);
    CHECK(mge_fog_pixels(fog, 0)[3] == 0 && mge_fog_pixels(fog, 0)[5 * 4 + 3] == 255, 8);
    CHECK(!mge_fog_update_picture(fog, 0, 0.0f) && !mge_fog_update_picture(fog, 8, 0.0f), 9);
    mge_fog_forget(fog, 1);
    CHECK(mge_fog_get_state(fog, 0, 0, 0) == MGE_FOG_EXPLORED, 10);
    snprintf(saved, sizeof(saved), "%s", mge_fog_save(fog));
    mge_fog_destroy(fog);

    fog = mge_fog_create(6, 1);
    CHECK(!mge_fog_load(fog, "{") && !mge_fog_load(fog, "{}") && mge_fog_load(fog, saved), 11);
    CHECK(mge_fog_get_state(fog, 2, 0, 0) == MGE_FOG_EXPLORED, 12);
    CHECK(mge_fog_get_state(fog, 3, 0, 0) == MGE_FOG_HIDDEN, 13);
    mge_fog_explore(fog, 3, 0, 0);
    CHECK(mge_fog_get_state(fog, 3, 0, 0) == MGE_FOG_EXPLORED, 14);
    CHECK(mge_fog_get_state(fog, 4, 0, 0) == MGE_FOG_HIDDEN, 15);
    mge_fog_explore_all(fog, 0);
    CHECK(mge_fog_get_state(fog, 4, 0, 0) == MGE_FOG_EXPLORED, 16);
    mge_fog_destroy(fog);
    return true;
}

static bool test_selection(strategy_test* test, mge_app* app) {
    /* From above: 100 pixels for a unit, x to the right and z down */
    const float view[16] = {1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, -50, 1};
    const float projection[16] = {0.25f, 0, 0, 0, 0, 0.25f, 0, 0, 0, 0, -0.01f, 0, 0, 0, 0, 1};
    const float first[2] = {150, 150}, second[2] = {250, 150}, nothing[2] = {700, 700};
    const float low[2] = {100, 100}, high[2] = {300, 300};
    mge_screen_view screen;
    mge_selectable it = {0.4f, 0, 0, 1, true}, back;
    mge_entity chosen[4];
    float point[2], radius, place[3];
    mge_selection* selection = mge_selection_create(0);
    int i;

    mge_renderer_set_camera(app, view, projection);
    CHECK(mge_screen_view_get(app, &screen), 20);
    screen.width = screen.height = 800.0f;
    place[0] = 1.0f;
    place[1] = 0.0f;
    place[2] = -2.0f;
    CHECK(mge_screen_view_project(&screen, place, 0.5f, point, &radius), 21);
    CHECK(fabsf(point[0] - 500.0f) < 0.1f && fabsf(point[1] - 200.0f) < 0.1f, 22);
    CHECK(fabsf(radius - 50.0f) < 0.1f, 23);
    CHECK(mge_screen_view_ground(&screen, point, 0.0f, place), 24);
    CHECK(fabsf(place[0] - 1.0f) < 0.001f && fabsf(place[2] + 2.0f) < 0.001f, 25);

    /* The units stand at 150, 250, … pixels */
    for (i = 0; i < 4; ++i) {
        it.kind = i % 2;
        it.team = i == 3 ? 1 : 0;
        CHECK(mge_selectable_set(app, test->units[i], &it) == MGE_OK, 26);
    }
    CHECK(mge_selectable_get(app, test->units[1], &back) && back.kind == 1 && !back.selected, 27);
    CHECK(mge_selection_click(selection, app, &screen, first, MGE_SELECT_REPLACE) == 1, 28);
    CHECK(mge_selectable_get(app, test->units[0], &back) && back.selected, 29);
    CHECK(mge_selection_click(selection, app, &screen, second, MGE_SELECT_ADD) == 2, 30);
    CHECK(mge_selection_entities(selection, app, chosen, 1) == 2, 31);
    CHECK(same(chosen[0], test->units[0]), 32);
    mge_selection_store(selection, app, 4);
    CHECK(mge_selection_click(selection, app, &screen, second, MGE_SELECT_TOGGLE) == 1, 33);
    CHECK(mge_selection_click(selection, app, &screen, nothing, MGE_SELECT_REPLACE) == 0, 34);
    CHECK(mge_selection_recall(selection, app, 5, MGE_SELECT_REPLACE) == 0, 35);
    CHECK(mge_selection_recall(selection, app, 4, MGE_SELECT_REPLACE) == 2, 36);
    CHECK(mge_selection_kind_at(selection, app, &screen, first, MGE_SELECT_REPLACE) == 2, 37);
    CHECK(mge_selection_box(selection, app, &screen, high, low, MGE_SELECT_REPLACE) == 2, 38);
    CHECK(mge_selection_set(selection, app, test->units, 4, MGE_SELECT_REPLACE) == 3,
          39); /* One isn't ours */
    CHECK(mge_selection_set(selection, app, NULL, 0, MGE_SELECT_REPLACE) == 0, 40);
    CHECK(same(mge_screen_view_entity_at(&screen, app, first, 4.0f), test->units[0]), 41);
    CHECK(!mge_entity_is_valid(app, mge_screen_view_entity_at(&screen, app, nothing, 4.0f)), 42);
    CHECK(mge_selectable_set(app, test->units[0], NULL) == MGE_OK, 43);
    CHECK(!mge_selectable_get(app, test->units[0], &back), 44);
    CHECK(mge_selectable_set(app, MGE_NULL_ENTITY, &it) == MGE_ERROR_INVALID_ARGUMENT, 45);
    mge_selection_destroy(selection);
    return true;
}

static bool on_init_strategy(mge_app* app, void* user_data) {
    strategy_test* test = (strategy_test*)user_data;
    const float target[3] = {2.5f, 0.0f, 0.5f};
    const mge_grid_mapping mapping = {-4.0f, -4.0f, 0.5f};
    mge_fog_viewer eyes = {4.0f, 2, 0.0f};
    mge_move_options options;
    mge_nav_agent agent;
    float costs[16 * 16], offsets[6];
    int i;
    for (i = 0; i < 4; ++i) {
        mge_transform transform = {{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}};
        transform.position[0] = -2.5f + (float)i;
        transform.position[2] = -2.5f;
        test->units[i] = mge_entity_create(app);
        CHECK(mge_transform_set(app, test->units[i], &transform) == MGE_OK, 50);
        CHECK(!mge_nav_agent_get(app, test->units[i], &agent), 51);
        mge_nav_agent_default(&agent);
        agent.max_speed = 4.0f;
        CHECK(mge_nav_agent_set(app, test->units[i], &agent) == MGE_OK, 52);
    }
    if (!test_fog(test) || !test_selection(test, app)) return false;

    for (i = 0; i < 16 * 16; ++i) costs[i] = 1.0f;
    CHECK(!mge_group_orders_create(0, 16, costs, NULL), 53);
    CHECK(mge_formation_offsets(MGE_FORMATION_WEDGE, 3, 2.0f, offsets) == MGE_OK, 54);
    CHECK(offsets[1] == 1.0f && offsets[2] == -1.0f && offsets[4] == 1.0f, 55);
    CHECK(mge_formation_offsets((mge_formation)5, 3, 2.0f, offsets) == MGE_ERROR_INVALID_ARGUMENT, 56);
    test->orders = mge_group_orders_create(16, 16, costs, &mapping);
    test->fog = mge_fog_create(16, 16);
    CHECK(test->orders && test->fog, 57);
    for (i = 0; i < 14; ++i)
        mge_group_orders_set_cost(test->orders, i, 6, 0.0f); /* A wall, open to the right */
    CHECK(mge_group_orders_move(test->orders, app, test->units, 4, NULL, NULL) == -1, 58);
    mge_move_options_default(&options);
    options.formation = (mge_formation)77;
    CHECK(mge_group_orders_move(test->orders, app, test->units, 4, target, &options) == -1, 59);
    options.formation = MGE_FORMATION_LINE;
    options.facing[1] = 1.0f;
    CHECK(mge_group_orders_move(test->orders, app, test->units, 4, target, &options) == 4, 60);
    CHECK(mge_unit_moves(app, test->units[0], offsets) == 1 && offsets[1] == 0.5f, 61);
    options.queue = true;
    CHECK(mge_group_orders_move(test->orders, app, test->units + 3, 1, target, &options) == 1, 62);
    CHECK(mge_unit_moves(app, test->units[3], NULL) == 2, 63);
    mge_group_orders_stop(test->orders, app, test->units + 3, 1);
    CHECK(mge_unit_moves(app, test->units[3], NULL) == 0, 64);
    CHECK(mge_unit_set_hold(app, test->units[2], true), 65);
    CHECK(!mge_unit_set_hold(app, MGE_NULL_ENTITY, true), 66);
    CHECK(mge_fog_viewer_set(app, test->units[0], &eyes) == MGE_OK, 67);
    eyes.team = -1;
    CHECK(mge_fog_viewer_set(app, test->units[0], &eyes) == MGE_ERROR_INVALID_ARGUMENT, 68);
    test->result = -1;
    return true;
}

static void on_fixed_update_strategy(mge_app* app, float dt, void* user_data) {
    strategy_test* test = (strategy_test*)user_data;
    const mge_grid_mapping mapping = {-4.0f, -4.0f, 0.5f};
    mge_transform at[4];
    mge_nav_agent agent;
    int i;
    mge_group_orders_step(test->orders, app, dt);
    mge_fog_update(test->fog, app, &mapping);
    if (++test->step == 1 && mge_fog_get_state(test->fog, 3, 3, 2) != MGE_FOG_VISIBLE) test->result = 70;
    if (test->step == 30 && (!mge_nav_agent_get(app, test->units[0], &agent) || agent.velocity[0] < 1.0f)) {
        test->result = 71;
    }
    if (test->step < 400) return;
    for (i = 0; i < 4; ++i) mge_transform_get(app, test->units[i], &at[i]);
    /* Two in the line, one that held and one that was stopped */
    if (test->result == -1) {
        test->result = 0;
        if (fabsf(at[0].position[2] - 0.5f) > 0.1f || at[0].position[0] < 1.0f) test->result = 72;
        if (fabsf(at[1].position[2] - 0.5f) > 0.1f || mge_unit_moves(app, test->units[1], NULL) != 0) {
            test->result = 73;
        }
        if (at[2].position[2] > -2.0f || mge_unit_moves(app, test->units[2], NULL) != 1) test->result = 74;
        if (at[3].position[2] > -2.0f) test->result = 75;
        if (mge_fog_get_state(test->fog, 3, 3, 2) != MGE_FOG_EXPLORED) test->result = 76;
        if (mge_fog_viewer_set(app, test->units[0], NULL) != MGE_OK) test->result = 77;
        mge_fog_update(test->fog, app, &mapping);
        if (mge_fog_get_state(test->fog, 13, 9, 2) != MGE_FOG_EXPLORED) test->result = 78;
    }
    mge_app_request_stop(app);
}

int test_c_strategy(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;

    strategy_test test;
    memset(&test, 0, sizeof(test));
    test.result = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_strategy;
    callbacks.on_fixed_update = on_fixed_update_strategy;
    callbacks.user_data = &test;

    mge_app_run(&config, &callbacks);
    mge_group_orders_destroy(test.orders);
    mge_fog_destroy(test.fog);
    if (test.result != 0) printf("  check %d\n", test.result);
    TEST_ASSERT_EQ(test.result, 0);
    return 0;
}
