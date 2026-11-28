/* app_canvas: the sprite and hitbox canvas (tools/move_editor/app.py:1324-1385, 3388-3769; key_actions.py:359-387).
 * A stub of Task 3.4 until its stage 4 task writes it: what a load or a refresh calls does nothing; what the user
 * reaches (a layer, the zoom keys) sets "Not built yet: <its menu label>." as the shell's entries do.
 * app_get_frame_box is the real one.
 *
 * Where it differs from app.py, and why: app_get_frame_box gives a zero FrameBox of this file that the next call
 * clears where Python makes a new one (the caller does not own it). */
#include "app.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static void not_built(App *app, const char *label)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "Not built yet: %s.", label);
    app_set_status(app, sb.s);
    sb_free(&sb);
}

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
    if (n < 1 || n > 8) return;
    not_built(app, APP_BOX_SLOT_ORDER[n - 1]);
}

/* k.isdigit() then toggle_layer(int(k)); a keysym of more than two digits is out of range anyway */
void app_key_layer(App *app)
{
    const char *k = app->key_ctx_keysym ? app->key_ctx_keysym : "";
    if (!*k || strlen(k) > 2) return;
    for (const char *p = k; *p; p++)
        if (!isdigit((unsigned char)*p)) return;
    app_toggle_layer(app, atoi(k));
}

void app_key_zoom_in(App *app)
{
    not_built(app, "Zoom In");
}

void app_key_zoom_out(App *app)
{
    not_built(app, "Zoom Out");
}

void app_canvas_free(App *app)
{
    (void)app;
}
