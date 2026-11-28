/* app_test_game: Test in Game (tools/move_editor/app.py:5392-5557). A stub of Task 6.0 until its stage 6 task writes
 * it: each function does nothing (a bool gives false).
 *
 * Where it differs from app.py, and why: the game is not started yet. */
#include "app.h"

void app_test_in_game(App *app)
{
    (void)app;
}

bool app_test_game_running(App *app)
{
    (void)app;
    return false;
}

bool app_prepare_temp_test_patch(App *app, bool include_src_c, char **err)
{
    (void)app;
    (void)include_src_c;
    if (err) *err = NULL;
    return false;
}

bool app_restore_temp_test_patch(App *app)
{
    (void)app;
    return false;
}

void app_stop_test_for_close(App *app)
{
    (void)app;
}

void app_test_game_free(App *app)
{
    (void)app;
}
