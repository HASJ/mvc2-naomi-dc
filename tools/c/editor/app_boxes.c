/* app_boxes: the hitbox editor and its slot controls (tools/move_editor/app.py:1386-1453, 3774-3963;
 * key_actions.py:244-357). A stub of Task 3.4 until its stage 4 task writes it: each key sets "Not built yet: <its
 * menu label>." as the shell's Box menu entries do; a keysym that is none of the four arrows does nothing (Python's
 * ARROW_DELTA.get gives None).
 *
 * Where it differs from app.py, and why: nothing is edited yet. */
#include "app.h"

#include <string.h>

static void not_built(App *app, const char *label)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "Not built yet: %s.", label);
    app_set_status(app, sb.s);
    sb_free(&sb);
}

/* The label of the shell's Move Box or Resize Box entry for the arrow of key_ctx_keysym; NULL for none */
static const char *arrow_label(const App *app, bool resize)
{
    static const char *const dirs[4][3] = {
        {"Left", "Move left", "Narrow"},
        {"Right", "Move right", "Widen"},
        {"Up", "Move up", "Shorten"},
        {"Down", "Move down", "Heighten"},
    };
    const char *k = app->key_ctx_keysym ? app->key_ctx_keysym : "";
    for (int i = 0; i < 4; i++)
        if (!strcmp(k, dirs[i][0])) return dirs[i][resize ? 2 : 1];
    return NULL;
}

void app_key_box_next(App *app)
{
    not_built(app, "Next Box");
}

void app_key_box_prev(App *app)
{
    not_built(app, "Previous Box");
}

void app_key_box_move(App *app)
{
    const char *label = arrow_label(app, false);
    if (label) not_built(app, label);
}

void app_key_box_resize(App *app)
{
    const char *label = arrow_label(app, true);
    if (label) not_built(app, label);
}

void app_key_box_delete(App *app)
{
    not_built(app, "Remove Box");
}

void app_key_box_add(App *app)
{
    not_built(app, "Add Box");
}

void app_boxes_free(App *app)
{
    (void)app;
}
