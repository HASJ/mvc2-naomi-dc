/* char_panel: the Character workspace (tools/move_editor/char_panel.py, app.py:1884-1899). A stub of Task 3.4 until
 * its stage 5 task writes it: each function does nothing.
 *
 * Where it differs from app.py, and why: the Character workspace stays the shell's empty page. */
#include "app.h"

int app_char_columns(int width)
{
    (void)width;
    return 0;
}

void app_build_character_workspace(App *app, const char *page)
{
    (void)app;
    (void)page;
}

void app_refresh_src_panels(App *app, bool rebuild)
{
    (void)app;
    (void)rebuild;
}

void app_refresh_character_panel(App *app, bool rebuild)
{
    (void)app;
    (void)rebuild;
}

void app_char_layout(App *app, bool force, int width_override)
{
    (void)app;
    (void)force;
    (void)width_override;
}

void app_char_panel_free(App *app)
{
    (void)app;
}
