/* app_dock: the player, the timelines, the frame fields and the live readout (tools/move_editor/app.py:1751-1883,
 * 2716-2853, 2927-3383). Stage 4.3 fills the UI and playback stubs; the current-frame readers are implemented.
 *
 * Where it differs from app.py, and why: app_current_frames gives an array the caller frees (Python a new list). */
#include "app.h"

#include <stdlib.h>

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
    (void)app;
}

void app_delete_current_frame(App *app)
{
    (void)app;
}

void app_refresh_timeline(App *app)
{
    (void)app;
}

void app_first_frame(App *app)
{
    (void)app;
}

void app_last_frame(App *app)
{
    (void)app;
}

void app_prev_frame(App *app)
{
    (void)app;
}

void app_next_frame(App *app)
{
    (void)app;
}

void app_toggle_play(App *app)
{
    (void)app;
}

void app_stop_play(App *app)
{
    (void)app;
}

void app_dock_free(App *app)
{
    (void)app;
}

void app_flush_live_readout(App *app)
{
    (void)app;
}

void app_refresh_live_readout(App *app)
{
    (void)app;
}

void app_set_folded_groups(App *app, const StrList *names)
{
    (void)app;
    (void)names;
}

void app_on_timeline_click(App *app, double x)
{
    (void)app;
    (void)x;
}

int64_t app_frame_dur(const App *app, const CGFrame *fr)
{
    (void)app;
    (void)fr;
    return 0;
}

int64_t *app_current_invuln_spans(App *app, size_t *n)
{
    (void)app;
    *n = 0;
    return NULL;
}

void app_advance_ticks(App *app, int64_t ticks)
{
    (void)app;
    (void)ticks;
}

void app_next_tick(App *app)
{
    (void)app;
}

void app_on_frame_fields_changed(App *app)
{
    (void)app;
}

void app_on_spawn_toggled(App *app)
{
    (void)app;
}
