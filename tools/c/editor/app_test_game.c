/* app_test_game: Test in Game (tools/move_editor/app.py:5392-5557). A stub of Task 3.4 until its stage 6 task writes
 * it: app_test_in_game sets "Not built yet: Test in Game." as the shell's button and menu entry do.
 *
 * Where it differs from app.py, and why: the game is not started yet. */
#include "app.h"

void app_test_in_game(App *app)
{
    app_set_status(app, "Not built yet: Test in Game.");
}

void app_test_game_free(App *app)
{
    (void)app;
}
