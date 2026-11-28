/* app_boxes: the hitbox editor and its slot controls (tools/move_editor/app.py:1386-1453, 3774-3963;
 * key_actions.py:244-357). Stage 4.2 fills these stubs.
 *
 * Where it differs from app.py, and why: nothing is edited yet. */
#include "app.h"

void app_key_box_next(App *app)
{
    (void)app;
}

void app_key_box_prev(App *app)
{
    (void)app;
}

void app_key_box_move(App *app)
{
    (void)app;
}

void app_key_box_resize(App *app)
{
    (void)app;
}

void app_key_box_delete(App *app)
{
    (void)app;
}

void app_key_box_add(App *app)
{
    (void)app;
}

void app_boxes_free(App *app)
{
    (void)app;
}

void app_build_hitbox_editor(App *app, const char *parent)
{
    (void)app;
    (void)parent;
}

void app_sync_hitbox_fields_to_ui(App *app)
{
    (void)app;
}

size_t app_frame_slots(App *app, const char *out[8])
{
    (void)app;
    (void)out;
    return 0;
}

void app_add_box_to_slot(App *app)
{
    (void)app;
}

void app_on_hb_flags_changed(App *app)
{
    (void)app;
}

void app_on_hb_lift_changed(App *app)
{
    (void)app;
}

bool app_nudge_box(App *app, int dx, int dy, int dw, int dh, const char *what)
{
    (void)app;
    (void)dx;
    (void)dy;
    (void)dw;
    (void)dh;
    (void)what;
    return false;
}
