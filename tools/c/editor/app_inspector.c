/* app_inspector: the inspector notebook (tools/move_editor/app.py:1454-1750; key_actions.py:59-74).
 * Stage 4.4 fills these stubs.
 *
 * Where it differs from app.py, and why: there is no inspector yet. */
#include "app.h"

void app_build_inspector(App *app, const char *parent)
{
    (void)app;
    (void)parent;
}

void app_key_inspector(App *app, int delta)
{
    (void)app;
    (void)delta;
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
