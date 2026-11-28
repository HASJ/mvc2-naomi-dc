/* app_save: Save (tools/move_editor/app.py:4465-4470, 4936-5086, the unsaved prompts of 2287 and 5562). A stub of
 * Task 3.4 until its stage 6 task writes it: app_save_all sets "Not built yet: Save (C + BIN + backup)." as the
 * shell's File > Save does.
 *
 * Where it differs from app.py, and why: nothing is saved yet. */
#include "app.h"

void app_save_all(App *app)
{
    app_set_status(app, "Not built yet: Save (C + BIN + backup).");
}

void app_save_free(App *app)
{
    (void)app;
}
