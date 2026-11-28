/* app_canvas: the sprite and hitbox canvas (tools/move_editor/app.py:1324-1385, 3388-3769; key_actions.py:359-387).
 * Stage 4.2 fills the drawing and interaction stubs.
 *
 * Where it differs from app.py, and why: app_get_frame_box gives a zero FrameBox of this file that the next call
 * clears where Python makes a new one (the caller does not own it).
 * app_set_slot_raw ignores unknown slots, which Python would set as extra FrameBox attributes. */
#include "app.h"

#include <string.h>

#include "constants.h"

void app_build_centre(App *app, const char *parent)
{
    (void)app;
    (void)parent;
}

void app_redraw_canvas(App *app)
{
    (void)app;
}

void app_center_canvas(App *app)
{
    (void)app;
}

FrameBox *app_get_frame_box(App *app, int64_t fb_idx)
{
    static FrameBox zero_box;
    if (!app->char_data || fb_idx < 0 || (uint64_t)fb_idx >= app->char_data->frame_boxes.n) {
        memset(&zero_box, 0, sizeof zero_box);
        return &zero_box;
    }
    return &app->char_data->frame_boxes.v[fb_idx];
}

void app_clear_sprite_cache(App *app)
{
    (void)app; /* the stub caches nothing */
}

void app_toggle_layer(App *app, int n)
{
    (void)app;
    (void)n;
}

void app_key_layer(App *app)
{
    (void)app;
}

void app_key_zoom_in(App *app)
{
    (void)app;
}

void app_key_zoom_out(App *app)
{
    (void)app;
}

void app_canvas_free(App *app)
{
    (void)app;
}

static const size_t frame_slot_offsets[] = {
    offsetof(FrameBox, atck_box), offsetof(FrameBox, atck_box2), offsetof(FrameBox, body_box0),
    offsetof(FrameBox, body_box1), offsetof(FrameBox, body_box2), offsetof(FrameBox, body_box3),
    offsetof(FrameBox, catch_box),
};

/* The FrameBox-backed entries appear first in APP_BOX_SLOT_ORDER, followed by push_box. */
static size_t frame_slot_index(const char *slot)
{
    const size_t n = sizeof frame_slot_offsets / sizeof frame_slot_offsets[0];
    size_t i = 0;
    while (i < n && strcmp(slot, APP_BOX_SLOT_ORDER[i])) i++;
    return i;
}

int64_t app_get_slot_raw(const App *app, const FrameBox *fb, const char *slot)
{
    if (!strcmp(slot, "push_box")) return (int64_t)CONST_PUSH_BOX_BASE + app->selected_push_stance;
    size_t i = frame_slot_index(slot);
    if (i == sizeof frame_slot_offsets / sizeof frame_slot_offsets[0]) return 0;
    return *(const int64_t *)((const char *)fb + frame_slot_offsets[i]);
}

void app_set_slot_raw(App *app, FrameBox *fb, const char *slot, int64_t value)
{
    (void)app;
    size_t i = frame_slot_index(slot);
    if (i == sizeof frame_slot_offsets / sizeof frame_slot_offsets[0]) return;
    *(int64_t *)((char *)fb + frame_slot_offsets[i]) = value & 0xFFFF;
}

int64_t app_resolve_box_for_slot(App *app, const FrameBox *fb, const char *slot, HitBox **hb)
{
    *hb = NULL;
    if (!app->char_data) return 0;
    int64_t raw = app_get_slot_raw(app, fb, slot);
    int64_t hb_idx = !strcmp(slot, "push_box") ? raw : raw & CONST_BOX_MASK;
    if (hb_idx > 0 && (uint64_t)hb_idx < app->char_data->hit_boxes.n)
        *hb = &app->char_data->hit_boxes.v[hb_idx];
    return hb_idx;
}

void app_ensure_unshared_for_drag(App *app)
{
    (void)app;
}

void app_on_canvas_hover(App *app, double x, double y)
{
    (void)app;
    (void)x;
    (void)y;
}

void app_on_canvas_lpress(App *app, double x, double y)
{
    (void)app;
    (void)x;
    (void)y;
}

void app_on_canvas_ldrag(App *app, double x, double y)
{
    (void)app;
    (void)x;
    (void)y;
}

void app_on_canvas_lrelease(App *app)
{
    (void)app;
}

void app_on_canvas_pan_start(App *app, double x, double y)
{
    (void)app;
    (void)x;
    (void)y;
}

void app_on_canvas_pan_move(App *app, double x, double y)
{
    (void)app;
    (void)x;
    (void)y;
}
