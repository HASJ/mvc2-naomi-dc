/* app_assists: the Assists & Timers workspace (tools/move_editor/app.py:1900-1919, 4471-4763). A stub of Task 3.4
 * until its stage 5 task writes it: each function does nothing.
 *
 * Where it differs from app.py, and why: the Assists & Timers workspace stays the shell's empty page. */
#include "app.h"

void app_build_assist_workspace(App *app, const char *page)
{
    (void)app;
    (void)page;
}

void app_assists_free(App *app)
{
    (void)app; /* nothing in src_after or assist_widgets yet; app_vars_free frees the maps */
}
