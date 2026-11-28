/* app_keys: the key dispatcher, the panes and the state step (tools/move_editor/app.py:632-820). A stub of Task 3.4
 * until Task 3.7 writes it: each function does nothing (app_press_key gives false).
 *
 * Where it differs from app.py, and why: no key is bound yet (the menus show the keymap's accelerators). */
#include "app.h"

void app_bind_shortcuts(App *app)
{
    (void)app;
}

bool app_press_key(App *app, const char *spec, const char *widget, unsigned state)
{
    (void)app;
    (void)spec;
    (void)widget;
    (void)state;
    return false;
}

void app_cycle_pane(App *app, int delta)
{
    (void)app;
    (void)delta;
}

void app_step_state(App *app, int delta)
{
    (void)app;
    (void)delta;
}

void app_keys_free(App *app)
{
    (void)app;
}
