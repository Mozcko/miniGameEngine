/* Crash reports (#539) */
#include "test_c.h"

#include <stdio.h>
#include <string.h>

int test_c_crash_reports(void) {
    char text[4096];
    char directory[512];
    const char* path = mge_user_data_path("miniGameEngine", "c_tests");
    FILE* file;
    size_t size;

    TEST_ASSERT(path != NULL);
    snprintf(directory, sizeof(directory), "%s/crashes", path);
    TEST_ASSERT(mge_user_data_path(NULL, NULL) == NULL);
    TEST_ASSERT(mge_crash_reports_install(NULL, "Test", 2, false) == MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT(mge_crash_reports_write("not installed") == NULL);

    TEST_ASSERT(mge_crash_reports_install(directory, "C test", 2, false) == MGE_OK);
    mge_crash_reports_note("level", "7");
    mge_log_info("Test", "the last message");
    path = mge_crash_reports_write("nothing serious");
    TEST_ASSERT(path != NULL);
    file = fopen(path, "rb");
    TEST_ASSERT(file != NULL);
    size = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[size] = '\0';
    TEST_ASSERT(strstr(text, "Crash report of C test") != NULL);
    TEST_ASSERT(strstr(text, "Reason: nothing serious") != NULL);
    TEST_ASSERT(strstr(text, "level: 7") != NULL);
    TEST_ASSERT(strstr(text, "Stack:") != NULL);
    path = mge_crash_reports_newest(directory);
    TEST_ASSERT(path != NULL);
    remove(path);
    mge_crash_reports_note("level", NULL);
    mge_crash_reports_remove();
    TEST_ASSERT(mge_crash_reports_write("removed") == NULL);
    TEST_ASSERT(mge_crash_reports_newest("no such folder") == NULL);
    return 0;
}
