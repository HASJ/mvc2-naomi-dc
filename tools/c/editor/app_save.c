/* app_save: Save (tools/move_editor/app.py:4465-4470, 4936-5086, the unsaved prompts of 2287 and 5562). A stub of
 * Task 6.0 until its stage 6 task writes it: app_save_all saves nothing and gives false.
 *
 * Where it differs from app.py, and why: nothing is saved yet; app_reload_character is the shell's Reload of stages 3
 * and 4 (load_char(char_id, prompt_dirty=True), app.py:967) and app_on_close the shell's close (it saves the state,
 * stops playback and destroys the root, without the questions of app.py:5562-5600) until Task 6.2 writes them. */
#include "app.h"

bool app_save_all(App *app)
{
    (void)app;
    return false;
}

void app_reload_character(App *app)
{
    app_load_char(app, app->char_id, true);
}

void app_on_close(App *app)
{
    app_save_state(app);
    app_stop_play(app);
    tkc_destroy(app->tk, ".");
}

void app_save_free(App *app)
{
    (void)app;
}
