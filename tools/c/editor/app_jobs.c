/* app_jobs: Measure & Update Movelist and Rebuild EXE (tools/move_editor/app.py:5091-5224, and its part of
 * 1064-1094). A stub of Task 3.4 until its stage 6 task writes it: each command sets "Not built yet: <its menu
 * label>." as the shell's Build menu does.
 *
 * Where it differs from app.py, and why: no job runs yet. */
#include "app.h"

void app_measure_movelist(App *app)
{
    app_set_status(app, "Not built yet: Measure & Update Movelist.");
}

void app_on_rebuild_exe(App *app)
{
    app_set_status(app, "Not built yet: Rebuild EXE.");
}

void app_jobs_free(App *app)
{
    (void)app;
}
