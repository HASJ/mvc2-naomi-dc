/* app_jobs: Measure & Update Movelist and Rebuild EXE (tools/move_editor/app.py:5091-5224, and its part of
 * 1064-1094). A stub of Task 6.0 until its stage 6 task writes it: each function does nothing (a bool gives false).
 *
 * Where it differs from app.py, and why: no job runs yet. */
#include "app.h"

void app_measure_movelist(App *app)
{
    (void)app;
}

void app_on_rebuild_exe(App *app)
{
    (void)app;
}

bool app_measure_running(const App *app)
{
    (void)app;
    return false;
}

bool app_rebuild_running(const App *app)
{
    (void)app;
    return false;
}

void app_start_measure(App *app, int char_id)
{
    (void)app;
    (void)char_id;
}

void app_jobs_free(App *app)
{
    (void)app;
}
