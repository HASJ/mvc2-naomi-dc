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

void app_refresh_assist_panel(App *app)
{
    (void)app;
}

void app_assist_changed(App *app, const char *slot, const char *field, bool has_entry, int64_t entry)
{
    (void)app;
    (void)slot;
    (void)field;
    (void)has_entry;
    (void)entry;
}

void app_timer_changed(App *app, const char *macro)
{
    (void)app;
    (void)macro;
}

bool app_stage_op(App *app, const SrcOp *op)
{
    (void)app;
    (void)op;
    return false;
}

void app_jump_to_assist_move(App *app, const char *slot)
{
    (void)app;
    (void)slot;
}

void app_jump_to_macro(App *app, const char *macro, bool has_level, int64_t level)
{
    (void)app;
    (void)macro;
    (void)has_level;
    (void)level;
}

void app_assists_free(App *app)
{
    (void)app; /* nothing in src_after or assist_widgets yet; app_vars_free frees the maps */
}
