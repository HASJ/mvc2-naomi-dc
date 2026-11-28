/* app_undo: _EditorSnapshot, undo and redo, Discard Action (tools/move_editor/app.py:307-331, 2105-2282). A stub of
 * Task 3.4 until Task 3.6 writes it: each function does nothing (app_capture_snapshot gives NULL), and struct
 * EditorSnapshot is not defined yet.
 *
 * Where it differs from app.py, and why: nothing is captured or restored yet (nothing can be edited). */
#include "app.h"

EditorSnapshot *app_capture_snapshot(App *app)
{
    (void)app;
    return NULL;
}

void app_snapshot_free(EditorSnapshot *snap)
{
    (void)snap; /* app_capture_snapshot makes none */
}

void app_restore_snapshot(App *app, const EditorSnapshot *snap)
{
    (void)app;
    (void)snap;
}

void app_push_undo(App *app)
{
    (void)app;
}

void app_update_undo_buttons(App *app)
{
    (void)app;
}

void app_undo(App *app)
{
    (void)app;
}

void app_redo(App *app)
{
    (void)app;
}

void app_discard_selected_action(App *app)
{
    (void)app;
}

void app_undo_free(App *app)
{
    (void)app; /* the stacks and the baseline are app_vars_free's */
}
