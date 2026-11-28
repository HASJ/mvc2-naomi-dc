/* app_inspector: the inspector notebook (tools/move_editor/app.py:1454-1750; key_actions.py:59-74). A stub of
 * Task 3.4 until its stage 4 task writes it: app_build_inspector does nothing; the tab keys set "Not built yet:
 * <their menu label>." as the shell's entries do.
 *
 * Where it differs from app.py, and why: there is no inspector yet. */
#include "app.h"

static void not_built(App *app, const char *label)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "Not built yet: %s.", label);
    app_set_status(app, sb.s);
    sb_free(&sb);
}

void app_build_inspector(App *app, const char *parent)
{
    (void)app;
    (void)parent;
}

void app_key_inspector(App *app, int delta)
{
    not_built(app, delta < 0 ? "Previous tab" : "Next tab");
}

void app_key_inspector_next(App *app)
{
    app_key_inspector(app, 1);
}

void app_key_inspector_prev(App *app)
{
    app_key_inspector(app, -1);
}

void app_inspector_free(App *app)
{
    (void)app;
}
