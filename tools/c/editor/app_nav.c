/* app_nav: loading a character and the navigation (tools/move_editor/app.py:2287-2922, with _unsaved_areas and
 * _refresh_statusbar of 1095-1126, _on_hit_row_spin of 1308-1323 and _overrides_dirty of 4768-4770). A stub of
 * Task 3.4 until Task 3.5 writes it: each function does nothing (a bool gives false, a list is empty), but
 * app_refresh_statusbar, the shell's placeholder moved here unchanged, and app_nav_free, which frees acts_meta.
 *
 * Where it differs from app.py, and why:
 * - app_refresh_statusbar shows the character and "No unsaved changes" only: nothing can be edited yet;
 * - app_load_char loads nothing (app_new shows character 00 without its data, as the shell did). */
#include "app.h"

#include <stdlib.h>

bool app_load_char(App *app, int char_id, bool prompt_dirty)
{
    (void)app;
    (void)char_id;
    (void)prompt_dirty;
    return false;
}

void app_set_form(App *app, int form_idx)
{
    (void)app;
    (void)form_idx;
}

void app_refresh_action_list(App *app, bool keep_current)
{
    (void)app;
    (void)keep_current;
}

bool app_jump_to_state(App *app, int64_t group, int64_t anim_idx, bool sync_hit)
{
    (void)app;
    (void)group;
    (void)anim_idx;
    (void)sync_hit;
    return false;
}

void app_refresh_move_dropdown(App *app)
{
    (void)app;
}

void app_refresh_version_dropdown(App *app)
{
    (void)app;
}

void app_pick_editor_move(App *app, const EdMove *em)
{
    (void)app;
    (void)em;
}

void app_select_catalog_move(App *app, const McMove *mv)
{
    (void)app;
    (void)mv;
}

void app_set_version(App *app, const char *vkey)
{
    (void)app;
    (void)vkey;
}

void app_sync_hit_from_action(App *app, const ActionEntry *act)
{
    (void)app;
    (void)act;
}

void app_select_action(App *app, const ActionEntry *act, bool sync_hit)
{
    (void)app;
    (void)act;
    (void)sync_hit;
}

void app_refresh_atck_dropdown(App *app)
{
    (void)app;
}

void app_select_atck_no(App *app, int64_t atck_no, bool from_sync)
{
    (void)app;
    (void)atck_no;
    (void)from_sync;
}

void app_add_hit_data_entry(App *app)
{
    (void)app;
}

/* _refresh_statusbar: the character field and the unsaved count (the shell has nothing to save) */
void app_refresh_statusbar(App *app)
{
    if (!app->var_sb_char) return;
    char *label = app_char_label(app->char_id);
    tkc_var_set(app->tk, app->var_sb_char, label);
    free(label);
    tkc_var_set(app->tk, app->var_sb_dirty, "No unsaved changes");
}

StrList app_unsaved_areas(const App *app)
{
    (void)app;
    return (StrList){0};
}

bool app_overrides_dirty(const App *app)
{
    (void)app;
    return false;
}

void app_on_char_selected(App *app)
{
    (void)app;
}

void app_on_palette_selected(App *app)
{
    (void)app;
}

void app_on_form_selected(App *app)
{
    (void)app;
}

void app_on_hit_row_spin(App *app)
{
    (void)app;
}

void app_nav_free(App *app)
{
    move_catalog_actions_free(&app->acts_meta);
}
