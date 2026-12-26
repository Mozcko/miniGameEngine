/* Platform services (#538): the local ones, without a folder and in the current one */
#include "test_c.h"

#include <stdio.h>
#include <string.h>

int test_c_services(void) {
    static const char* const directory = "mge-c-services";
    mge_achievement achievements[2];
    mge_services_params params;
    mge_services* s;
    mge_service_event event;
    mge_score_entry entry;
    uint32_t request;
    size_t size = 0;
    int pass;

    memset(achievements, 0, sizeof(achievements));
    achievements[0].id = "first_win";
    achievements[1].id = "rich";
    achievements[1].stat = "coins";
    achievements[1].goal = 10.0;
    mge_services_params_default(&params);
    TEST_ASSERT(strcmp(params.player_name, "Player") == 0 && params.steam_app_id == 0);
    params.achievements = achievements;
    params.achievement_count = -1;
    TEST_ASSERT(mge_services_create(&params) == NULL && strlen(mge_last_error()) > 0);
    params.achievement_count = 2;
    params.player_name = "Ana";
    params.language = "es";

    for (pass = 0; pass < 2; pass++) { /* The second one finds what the first one left */
        params.directory = directory;
        s = mge_services_create(&params);
        TEST_ASSERT(s != NULL && strcmp(mge_services_backend(s), "local") == 0);
        TEST_ASSERT(!mge_services_has_overlay(s) && !mge_services_open_overlay(s, MGE_OVERLAY_FRIENDS));
        TEST_ASSERT(!mge_services_open_url(s, "https://example.com"));
        TEST_ASSERT(strcmp(mge_services_player_name(s), "Ana") == 0);
        TEST_ASSERT(strcmp(mge_services_player_id(s), "local") == 0);
        TEST_ASSERT(strcmp(mge_services_language(s), "es") == 0);
        if (pass == 0) mge_services_reset_progress(s); /* Of an earlier run */
        TEST_ASSERT(mge_services_unlocked(s, "rich") == (pass == 1));
        TEST_ASSERT(mge_services_stat(s, "coins") == (pass == 1 ? 12.0 : 0.0));
        if (pass == 1) break;

        TEST_ASSERT_EQ(mge_services_unlock(s, "first_win"), MGE_OK);
        TEST_ASSERT_EQ(mge_services_unlock(s, "missing"), MGE_ERROR_NOT_FOUND);
        TEST_ASSERT_EQ(mge_services_set_stat(s, "coins", 5.0), MGE_OK);
        TEST_ASSERT_EQ(mge_services_add_to_stat(s, "coins", 7.0), MGE_OK);
        TEST_ASSERT_EQ(mge_services_set_stat(s, "", 7.0), MGE_ERROR_INVALID_ARGUMENT);
        TEST_ASSERT_EQ(mge_services_event_count(s), 0);
        mge_services_update(s, 0.1f);
        TEST_ASSERT_EQ(mge_services_event_count(s), 2);
        TEST_ASSERT(mge_services_get_event(s, 1, &event));
        TEST_ASSERT(event.kind == MGE_SERVICE_ACHIEVEMENT_UNLOCKED && strcmp(event.name, "rich") == 0);
        TEST_ASSERT(!mge_services_get_event(s, 2, &event) && !mge_services_get_event(s, -1, &event));

        mge_services_set_player_name(s, "Eva");
        TEST_ASSERT(mge_services_submit_score(s, "race", 100, MGE_SCORE_HIGHER_IS_BETTER) != 0);
        mge_services_set_player_name(s, "Ana");
        TEST_ASSERT(mge_services_submit_score(s, "race", 50, MGE_SCORE_HIGHER_IS_BETTER) != 0);
        TEST_ASSERT(mge_services_submit_score(s, "", 50, MGE_SCORE_HIGHER_IS_BETTER) == 0);
        request = mge_services_request_scores(s, "race", MGE_SCORES_TOP, 10);
        mge_services_update(s, 0.1f);
        TEST_ASSERT_EQ(mge_services_event_count(s), 3);
        TEST_ASSERT(mge_services_get_event(s, 1, &event));
        TEST_ASSERT(event.kind == MGE_SERVICE_SCORE_SUBMITTED && event.ok && event.rank == 2);
        TEST_ASSERT(mge_services_get_event(s, 2, &event));
        TEST_ASSERT(event.kind == MGE_SERVICE_SCORES_RECEIVED && event.request == request);
        TEST_ASSERT(event.score_count == 2 && strcmp(event.name, "race") == 0);
        TEST_ASSERT(mge_services_get_score(s, 2, 1, &entry));
        TEST_ASSERT(entry.self && entry.rank == 2 && entry.score == 50 && strcmp(entry.player, "Ana") == 0);
        TEST_ASSERT(!mge_services_get_score(s, 2, 2, &entry) && !mge_services_get_score(s, 0, 0, &entry));

        TEST_ASSERT_EQ(mge_services_write_file(s, "saves/a.sav", "hello", 5), MGE_OK);
        TEST_ASSERT_EQ(mge_services_write_file(s, "empty", NULL, 0), MGE_OK);
        TEST_ASSERT_EQ(mge_services_write_file(s, "../a.sav", "hello", 5), MGE_ERROR);
        TEST_ASSERT_EQ(mge_services_file_count(s), 2);
        TEST_ASSERT(strcmp(mge_services_file_name(s, 1), "saves/a.sav") == 0);
        TEST_ASSERT(mge_services_file_name(s, 2) == NULL);
        TEST_ASSERT(memcmp(mge_services_read_file(s, "saves/a.sav", &size), "hello", 5) == 0 && size == 5);
        TEST_ASSERT(mge_services_read_file(s, "empty", &size) != NULL && size == 0);
        TEST_ASSERT(mge_services_read_file(s, "missing", &size) == NULL);
        TEST_ASSERT_EQ(mge_services_delete_file(s, "empty"), MGE_OK);
        TEST_ASSERT_EQ(mge_services_delete_file(s, "empty"), MGE_ERROR_NOT_FOUND);
        mge_services_set_presence(s, "status", "testing");
        TEST_ASSERT_EQ(mge_services_sync(s), MGE_OK);
        mge_services_destroy(s);
    }
    mge_services_destroy(s);

    s = mge_services_create(NULL);
    TEST_ASSERT_EQ(mge_services_unlock(s, "anything"), MGE_OK);
    mge_services_destroy(s);
    mge_services_destroy(NULL);
    mge_services_update(NULL, 0.1f);
    TEST_ASSERT(mge_services_event_count(NULL) == 0 && !mge_restart_through_steam(480));
    return 0;
}
