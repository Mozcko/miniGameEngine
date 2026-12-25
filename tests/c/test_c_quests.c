#include <stdio.h>

#include "test_c.h"

/* Quests and objectives (#516) */

static const char* const k_quests =
    "{\"format\": \"mge-quests\", \"version\": 1, \"quests\": {\"wolves\": {"
    " \"title\": \"Wolves at the gate\", \"data\": {\"gold\": 50}, \"objectives\": ["
    "  {\"name\": \"hunt\", \"title\": \"Kill the wolves\", \"timeLimit\": 60,"
    "   \"count\": {\"event\": \"killed\", \"of\": \"wolf\", \"times\": 3},"
    "   \"failWhen\": [{\"variable\": \"shepherd_dead\"}]},"
    "  {\"name\": \"reward\", \"after\": [\"hunt\"], \"data\": \"map\"},"
    "  {\"name\": \"revenge\", \"afterFailed\": [\"hunt\"], \"optional\": false}]},"
    " \"race\": {\"objectives\": [{\"name\": \"run\", \"timeLimit\": 0.05}]}}}";

typedef struct {
    int result;
    int events[5];
    char last[64];
} quests_test;

#define CHECK(cond, code)                                                                                    \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            test->result = (code);                                                                           \
            return false;                                                                                    \
        }                                                                                                    \
    } while (0)

static void on_quest_event(const mge_quest_event* event, void* user_data) {
    quests_test* test = (quests_test*)user_data;
    ++test->events[event->kind];
    if (event->kind == MGE_QUEST_EVENT_PROGRESS &&
        (strcmp(event->quest, "wolves") != 0 || strcmp(event->objective, "hunt") != 0 || event->times != 3)) {
        test->result = 90;
    }
    snprintf(test->last, sizeof(test->last), "%s.%s", event->quest, event->objective);
}

static bool on_init_quests(mge_app* app, void* user_data) {
    quests_test* test = (quests_test*)user_data;
    mge_quest_info info;
    mge_quest_objective part;
    char saved[1024];
    info.struct_size = sizeof(info);
    part.struct_size = sizeof(part);

    /* The data */
    CHECK(mge_quests_add(app, "{\"format\": \"mge-quests\", \"quests\": {\"x\": {\"objectives\": []}}}") ==
              MGE_ERROR_INVALID_ARGUMENT,
          1);
    CHECK(strstr(mge_last_error(), "/quests/x/objectives: ") != NULL, 2);
    CHECK(mge_quests_load(app, "there/is/no/such.quests.json") == MGE_ERROR_NOT_FOUND, 3);
    CHECK(mge_quests_add(app, k_quests) == MGE_OK, 4);
    CHECK(mge_quest_get_info(app, "wolves", &info) == MGE_OK, 5);
    CHECK(strcmp(info.title, "Wolves at the gate") == 0 && strcmp(info.data, "{\"gold\":50}") == 0, 6);
    CHECK(info.state == MGE_QUEST_INACTIVE && info.objective_count == 3, 7);
    CHECK(mge_quest_get_info(app, "dragons", &info) == MGE_ERROR_NOT_FOUND, 8);
    CHECK(mge_quest_get_objective(app, "wolves", 0, &part) == MGE_OK, 9);
    CHECK(strcmp(part.name, "hunt") == 0 && strcmp(part.title, "Kill the wolves") == 0, 10);
    CHECK(part.state == MGE_QUEST_INACTIVE && part.count == 0 && part.times == 3 && part.left == 0.0f, 11);
    CHECK(mge_quest_get_objective(app, "wolves", 3, &part) == MGE_ERROR_NOT_FOUND, 12);
    CHECK(mge_quest_get_objective(app, "wolves", -1, &part) == MGE_ERROR_NOT_FOUND, 13);

    /* From the start to the end */
    CHECK(mge_quests_on_event(app, on_quest_event, test) != 0, 14);
    CHECK(mge_quests_count(app) == 0 && mge_quests_name(app, 0) == NULL, 15);
    CHECK(mge_quest_can_start(app, "wolves") && mge_quest_start(app, "wolves"), 16);
    CHECK(!mge_quest_can_start(app, "wolves") && !mge_quest_start(app, "wolves"), 17);
    CHECK(mge_quests_count(app) == 1 && strcmp(mge_quests_name(app, 0), "wolves") == 0, 18);
    CHECK(mge_quests_report(app, "killed", "bear", 1) == 0 && mge_quests_report(app, "killed", NULL, 1) == 0,
          19);
    CHECK(mge_quests_report(app, "killed", "wolf.white", 2) == 1, 20);
    CHECK(mge_quest_get_objective(app, "wolves", 0, &part) == MGE_OK, 21);
    CHECK(part.state == MGE_QUEST_ACTIVE && part.count == 2 && part.left == 60.0f && !part.optional, 22);
    snprintf(saved, sizeof(saved), "%s", mge_quests_save(app));
    CHECK(mge_quests_report(app, "killed", "wolf", 1) == 1, 23);
    CHECK(mge_quest_get_state(app, "wolves", "hunt") == MGE_QUEST_DONE, 24);
    CHECK(mge_quest_get_state(app, "wolves", "revenge") == MGE_QUEST_SKIPPED, 25);
    CHECK(mge_quest_complete(app, "wolves", "reward"), 26);
    CHECK(mge_quest_get_state(app, "wolves", NULL) == MGE_QUEST_DONE, 27);
    CHECK(!mge_quest_complete(app, "wolves", NULL), 28);

    /* From the save, the other way */
    CHECK(!mge_quests_restore(app, "{") && !mge_quests_restore(app, "{}"), 29);
    CHECK(strstr(mge_last_error(), "mge_quests_restore") != NULL, 30);
    CHECK(mge_quests_restore(app, saved), 31);
    CHECK(mge_quest_get_state(app, "wolves", "hunt") == MGE_QUEST_ACTIVE, 32);
    mge_quests_set_bool(app, "shepherd_dead", true);
    CHECK(mge_quest_get_state(app, "wolves", "hunt") == MGE_QUEST_FAILED, 33);
    CHECK(mge_quest_get_state(app, "wolves", "revenge") == MGE_QUEST_ACTIVE, 34);
    CHECK(mge_quest_fail(app, "wolves", "revenge"), 35);
    CHECK(mge_quest_get_state(app, "wolves", NULL) == MGE_QUEST_FAILED, 36);
    CHECK(mge_quest_reset(app, "wolves") && !mge_quest_reset(app, "wolves"), 37);

    /* Variables */
    CHECK(mge_quests_get_bool(app, "shepherd_dead") && !mge_quests_get_bool(app, "nothing"), 38);
    mge_quests_set_number(app, "level", 2.5);
    mge_quests_set_string(app, "name", "Ana");
    CHECK(mge_quests_get_number(app, "level") == 2.5 && mge_quests_get_number(app, "nothing") == 0.0, 39);
    CHECK(strcmp(mge_quests_get_string(app, "name"), "Ana") == 0, 40);
    CHECK(strcmp(mge_quests_get_string(app, "nothing"), "") == 0, 41);
    mge_quests_set_bool(app, "shepherd_dead", false);

    /* In a dialogue */
    mge_dialogue* talk = mge_dialogue_create("title: A\n---\n"
                                             "<<if $quest_wolves == \"inactive\">>\n"
                                             "<<set $rude to true>>\n<<quest start wolves>>\n<<endif>>\n"
                                             "Shepherd: It is {$quest_wolves_hunt}.\n<<wave>>\n===\n");
    CHECK(talk != NULL, 42);
    mge_quests_share_with_dialogue(app, talk);
    CHECK(!mge_quests_run_command(app, talk), 43);
    mge_dialogue_start(talk, "A");
    CHECK(mge_dialogue_advance(talk) == MGE_DIALOGUE_COMMAND && mge_quests_run_command(app, talk), 44);
    CHECK(mge_quests_get_bool(app, "rude"), 45);
    CHECK(mge_quest_get_state(app, "wolves", NULL) == MGE_QUEST_ACTIVE, 46);
    CHECK(mge_dialogue_advance(talk) == MGE_DIALOGUE_LINE, 47);
    CHECK(strcmp(mge_dialogue_line_text(talk), "It is active.") == 0, 48);
    CHECK(mge_dialogue_advance(talk) == MGE_DIALOGUE_COMMAND && !mge_quests_run_command(app, talk), 49);
    mge_dialogue_destroy(talk);

    /* What isn't there */
    CHECK(!mge_quest_start(app, "dragons") && !mge_quest_start(app, NULL) && !mge_quest_start(NULL, "race"),
          50);
    CHECK(mge_quests_save(NULL) == NULL && !mge_quests_restore(app, NULL), 51);
    CHECK(mge_quests_count(NULL) == 0 && mge_quests_get_number(NULL, "level") == 0.0, 52);
    mge_quests_set_number(app, NULL, 1.0);
    mge_quests_share_with_dialogue(app, NULL);
    CHECK(!mge_quests_run_command(app, NULL) && mge_quests_on_event(app, NULL, NULL) == 0, 53);
    CHECK(mge_quest_get_info(app, "wolves", NULL) == MGE_ERROR_INVALID_ARGUMENT, 54);

    CHECK(mge_quest_start(app, "race"), 55); /* Its time runs out while the app runs */
    return true;
}

/* The race ends when its time is over, and its events come a frame later */
static void on_update_quests(mge_app* app, float dt, void* user_data) {
    quests_test* test = (quests_test*)user_data;
    (void)dt;
    if (test->result == -1 && strcmp(test->last, "race.") == 0) {
        bool good = test->events[MGE_QUEST_EVENT_STARTED] == 8 &&
                    test->events[MGE_QUEST_EVENT_PROGRESS] == 2 && test->events[MGE_QUEST_EVENT_DONE] == 3 &&
                    test->events[MGE_QUEST_EVENT_FAILED] == 5 && test->events[MGE_QUEST_EVENT_SKIPPED] == 0 &&
                    mge_quest_get_state(app, "race", NULL) == MGE_QUEST_FAILED &&
                    mge_quest_get_state(app, "wolves", NULL) == MGE_QUEST_ACTIVE;
        if (!good) {
            printf("  %d started, %d progress, %d done, %d failed, %d skipped\n", test->events[0],
                   test->events[1], test->events[2], test->events[3], test->events[4]);
        }
        test->result = good ? 0 : 91;
    }
    if (test->result != -1 || mge_time_frame_count(app) > 100000) mge_app_request_stop(app);
}

int test_c_quests(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;

    quests_test test;
    memset(&test, 0, sizeof(test));
    test.result = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_quests;
    callbacks.on_update = on_update_quests;
    callbacks.user_data = &test;

    mge_app_run(&config, &callbacks);
    if (test.result != 0) printf("  check %d\n", test.result);
    TEST_ASSERT_EQ(test.result, 0);
    return 0;
}
