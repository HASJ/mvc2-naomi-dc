/* app_dock: the player, the timelines, the frame fields and the live readout (tools/move_editor/app.py:1751-1883,
 * 2716-2853, 2927-3383). A stub of Task 3.4 until its stage 4 task writes it: what a load or a refresh calls does
 * nothing; what the user reaches (the player, Duplicate and Delete Frame) sets "Not built yet: <its label>." as the
 * shell's entries do. app_current_frames and app_current_frame are the real ones.
 *
 * Where it differs from app.py, and why: app_current_frames gives an array the caller frees (Python a new list). */
#include "app.h"

#include <stdlib.h>

static void not_built(App *app, const char *label)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "Not built yet: %s.", label);
    app_set_status(app, sb.s);
    sb_free(&sb);
}

void app_build_dock(App *app, const char *parent)
{
    (void)app;
    (void)parent;
}

void app_schedule_live_readout(App *app)
{
    (void)app;
}

void app_refresh_move_timeline(App *app)
{
    (void)app;
}

CGFrame **app_current_frames(const App *app, size_t *n)
{
    *n = 0;
    if (!app->current_seq) return NULL;
    return c_data_seq_frames(app->current_seq, n);
}

CGFrame *app_current_frame(App *app)
{
    size_t n;
    CGFrame **frs = app_current_frames(app, &n);
    if (!n) {
        free(frs);
        return NULL;
    }
    if (app->current_frame_idx >= (int64_t)n) app->current_frame_idx = (int64_t)n - 1;
    if (app->current_frame_idx < 0) app->current_frame_idx = 0;
    CGFrame *fr = frs[app->current_frame_idx];
    free(frs);
    return fr;
}

void app_sync_frame_to_ui(App *app)
{
    (void)app;
}

void app_duplicate_current_frame(App *app)
{
    not_built(app, "Duplicate Frame");
}

void app_delete_current_frame(App *app)
{
    not_built(app, "Delete Frame");
}

void app_refresh_timeline(App *app)
{
    (void)app;
}

void app_first_frame(App *app)
{
    not_built(app, "First frame");
}

void app_last_frame(App *app)
{
    not_built(app, "Last frame");
}

void app_prev_frame(App *app)
{
    not_built(app, "Frame back");
}

void app_next_frame(App *app)
{
    not_built(app, "Frame forward");
}

void app_toggle_play(App *app)
{
    not_built(app, "Play / Pause");
}

void app_stop_play(App *app)
{
    (void)app;
}

void app_dock_free(App *app)
{
    (void)app;
}
