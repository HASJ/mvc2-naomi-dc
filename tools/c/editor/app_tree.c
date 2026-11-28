/* app_tree: the Move workspace's panes, sashes and tree foot, and the move tree (tools/move_editor/app.py:1236-1323
 * without _on_hit_row_spin, 2024-2104, _apply_saved_sashes of 5687). A stub of Task 3.4 until Task 3.7 writes it:
 * each function does nothing (a bool gives false), and app_tree_free cancels sash_after and frees sg_tree.
 *
 * Where it differs from app.py, and why: the Move workspace stays the shell's empty page. */
#include "app.h"

void app_build_move_workspace(App *app, const char *page)
{
    (void)app;
    (void)page;
}

void app_populate_move_tree(App *app)
{
    (void)app;
}

void app_sync_tree_highlight(App *app)
{
    (void)app;
}

bool app_apply_saved_sashes(App *app)
{
    (void)app;
    return false;
}

void app_read_sashes(App *app, PyJson *sashes_obj)
{
    (void)app;
    (void)sashes_obj;
}

/* No Tk call but the cancel (nothing once tkc_free has run); no move_tree_view call: app_free runs with no event to
 * come */
void app_tree_free(App *app)
{
    tkc_after_cancel(app->tk, &app->sash_after);
    state_groups_tree_free(app->sg_tree);
    app->sg_tree = NULL;
}
