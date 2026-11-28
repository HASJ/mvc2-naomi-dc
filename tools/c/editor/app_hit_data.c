/* app_hit_data: the HitData fields (tools/move_editor/app.py:3968-4250). Stage 4.4 fills the editor stubs.
 *
 * Where it differs from app.py, and why: there are no HitData fields yet. */
#include "app.h"

void app_sync_whiff_special_ui(App *app)
{
    (void)app;
}

void app_sync_hit_data_to_ui(App *app)
{
    (void)app;
}

void app_hit_data_free(App *app)
{
    (void)app;
}

HitData *app_current_hit_data(App *app)
{
    int64_t index = app->current_atck_no;
    if (!app->char_data || index < 0 || (uint64_t)index >= app->char_data->hit_data.n) return NULL;
    return &app->char_data->hit_data.v[index];
}

void app_on_hit_data_changed(App *app)
{
    (void)app;
}

void app_on_vector_slider(App *app)
{
    (void)app;
}

void app_apply_kd_preset(App *app)
{
    (void)app;
}

void app_on_bounce_changed(App *app)
{
    (void)app;
}
