#include "app.h"
#include "move_preview.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef struct AppMovePreview {
    MovePreview model;
    const EdMove *em; /* the editor move shown; NULL for a ground throw */
    const char *win, *canvas, *strip, *status, *play;
    TkcTimer *timer;
    TkcImage *image;
    int64_t tick, rendered_row;
    bool playing;
    double started;
    int64_t start_tick;
} AppMovePreview;

static void destroyed(void *ctx)
{
    App *app = ctx;
    AppMovePreview *p = app->move_preview;
    if (!p) return;
    app->move_preview = NULL;
    tkc_after_cancel(app->tk, &p->timer);
    tkc_image_delete(app->tk, &p->image);
    move_preview_free(&p->model);
    free(p);
}

void app_close_move_preview(App *app)
{
    if (app->move_preview) tkc_destroy(app->tk, app->move_preview->win);
}

static void close_cb(void *ctx) { app_close_move_preview(ctx); }

static int strip_width(App *app, AppMovePreview *p)
{
    if (TKC_TRY(app->tk, "winfo", "width", p->strip)) {
        int n = atoi(tkc_result(app->tk));
        if (n > 1) return n;
    }
    return 760;
}

static void draw_strip(App *app)
{
    AppMovePreview *p = app->move_preview;
    if (!p) return;
    Tkc *tk = app->tk;
    int w = strip_width(app, p);
    TKC(tk, p->strip, "delete", "all");
    for (size_t i = 0; i < p->model.spans.n; i++) {
        const MovePreviewSpan *s = &p->model.spans.v[i];
        char x1[32], x2[32];
        snprintf(x1, sizeof x1, "%.3f", (double)s->first_tick * w / p->model.total);
        snprintf(x2, sizeof x2, "%.3f", (double)(s->first_tick + s->duration) * w / p->model.total);
        TKC(tk, p->strip, "create", "rectangle", x1, "1", x2, "34",
            "-fill", (i % 2) ? "#527b9b" : "#365a76", "-outline", "#20303e");
    }
    for (size_t i = 0; i < p->model.countdowns.n; i++) {
        const MovePreviewCountdown *c = &p->model.countdowns.v[i];
        char x1[32], x2[32];
        snprintf(x1, sizeof x1, "%.3f", (double)c->first_tick * w / p->model.total);
        snprintf(x2, sizeof x2, "%.3f", (double)(c->last_tick + 1) * w / p->model.total);
        TKC(tk, p->strip, "create", "rectangle", x1, "0", x2, "5",
            "-fill", "#e6a444", "-outline", "", "-tags", "countdown");
    }
}

static void append_countdown_text(StrBuf *text, const MovePreviewCountdown *c)
{
    sb_printf(text, "Held by %s: %s = %lld (%s:%d), ends %s:%d",
              c->set_func, c->field, (long long)c->value, c->file, c->set_line, c->file, c->end_line);
}

char *app_move_preview_countdown_text(const App *app, int64_t tick)
{
    const AppMovePreview *p = app->move_preview;
    if (!p) return NULL;
    /* When countdowns share a boundary tick, show the one that just started. */
    for (size_t i = p->model.countdowns.n; i > 0; i--) {
        const MovePreviewCountdown *c = &p->model.countdowns.v[i - 1];
        if (tick < c->first_tick || tick > c->last_tick) continue;
        StrBuf text;
        sb_init(&text);
        append_countdown_text(&text, c);
        return sb_take(&text);
    }
    return NULL;
}

static void update_view(App *app)
{
    AppMovePreview *p = app->move_preview;
    if (!p) return;
    const MovePreviewSpan *s = move_preview_at(&p->model, p->tick);
    if (!s) return;
    Tkc *tk = app->tk;
    char status[256], x[32];
    snprintf(status, sizeof status, "Tick %lld / %d  |  State %d:%02d  |  Sprite %lld  |  Span %dF",
             (long long)p->tick + 1, p->model.total, s->group, s->anim,
             (long long)s->frame.spr, s->duration);
    char *held = app_move_preview_countdown_text(app, p->tick);
    if (held) {
        StrBuf text;
        sb_init(&text);
        sb_printf(&text, "%s  |  %s", status, held);
        TKC(tk, p->status, "configure", "-text", text.s);
        sb_free(&text);
        free(held);
    } else {
        TKC(tk, p->status, "configure", "-text", status);
    }
    snprintf(x, sizeof x, "%.3f", (p->tick + 0.5) * strip_width(app, p) / p->model.total);
    TKC(tk, p->strip, "delete", "cursor");
    TKC(tk, p->strip, "create", "line", x, "0", x, "35", "-fill", "#ffd167",
        "-width", "3", "-tags", "cursor");
    if (p->rendered_row == s->row) return;
    p->rendered_row = s->row;
    TKC(tk, p->canvas, "delete", "all");
    tkc_image_delete(tk, &p->image);
    PlImage img = {0};
    const CGFrame *f = &s->frame;
    const int64_t *prm = NULL;
    if (app->char_data && f->zoom >= 0 && (uint64_t)f->zoom < app->char_data->spr_prm.n)
        prm = app->char_data->spr_prm.v[f->zoom].row;
    if (app->pl_archive && f->spr >= 0 &&
        app_render_sprite(app->pl_archive, f->spr, app->palette_idx, tkc_var_get_bool(tk, app->var_face_right),
                          prm, app->form_idx, &img)) {
        size_t len = 0;
        uint8_t *png = pl_dat_rgba_to_png_bytes(img.width, img.height, img.rgba, &len);
        pl_image_free(&img);
        const char *name = tkc_photo_png(tk, &p->image, png, len);
        free(png);
        if (name) TKC(tk, p->canvas, "create", "image", "380", "155", "-image", name);
    }
}

static void pause_preview(App *app)
{
    AppMovePreview *p = app->move_preview;
    if (!p) return;
    p->playing = false;
    tkc_after_cancel(app->tk, &p->timer);
    TKC(app->tk, p->play, "configure", "-text", "Play");
}

void app_move_preview_seek(App *app, int64_t tick)
{
    AppMovePreview *p = app->move_preview;
    if (!p) return;
    pause_preview(app);
    p->tick = tick < 0 ? 0 : tick >= p->model.total ? p->model.total - 1 : tick;
    update_view(app);
}

int64_t app_move_preview_total(const App *app) { return app->move_preview ? app->move_preview->model.total : 0; }
int64_t app_move_preview_tick(const App *app) { return app->move_preview ? app->move_preview->tick : -1; }

static void advance(void *ctx)
{
    App *app = ctx;
    AppMovePreview *p = app->move_preview;
    if (!p || !p->playing) return;
    double elapsed = (app_clock() - p->started) * 60.0;
    if (elapsed < 0) elapsed = 0;
    if (elapsed >= p->model.total - p->start_tick) {
        app_move_preview_seek(app, p->model.total - 1);
        return;
    }
    p->tick = p->start_tick + (int64_t)elapsed;
    update_view(app);
    tkc_after(app->tk, &p->timer, 16, advance, app);
}

static void toggle(void *ctx)
{
    App *app = ctx;
    AppMovePreview *p = app->move_preview;
    if (!p) return;
    if (p->playing) { pause_preview(app); return; }
    if (p->tick == p->model.total - 1) p->tick = 0;
    p->start_tick = p->tick;
    p->started = app_clock();
    p->playing = true;
    TKC(app->tk, p->play, "configure", "-text", "Pause");
    advance(app);
}

static void first(void *ctx) { app_move_preview_seek(ctx, 0); }
static void last(void *ctx) { app_move_preview_seek(ctx, app_move_preview_total(ctx) - 1); }
static void prev(void *ctx) { app_move_preview_seek(ctx, app_move_preview_tick(ctx) - 1); }
static void next(void *ctx) { app_move_preview_seek(ctx, app_move_preview_tick(ctx) + 1); }
static bool seek_cb(void *ctx, const TkcEvent *e)
{
    App *app = ctx;
    AppMovePreview *p = app->move_preview;
    if (p) app_move_preview_seek(app, (int64_t)e->x * p->model.total / strip_width(app, p));
    return true;
}
static bool resize_cb(void *ctx, const TkcEvent *e)
{
    (void)e;
    draw_strip(ctx);
    update_view(ctx);
    return false;
}

static const char *button(App *app, const char *bar, const char *label, TkcFn fn)
{
    Tkc *tk = app->tk;
    const char *b = tkc_path(tk, bar, "button");
    TKC(tk, "ttk::button", b, "-text", label, "-command", tkc_command(tk, b, fn, app));
    TKC(tk, "pack", b, "-side", "left", "-padx", "3");
    return b;
}

void app_move_preview_summary(App *app, const GenRow *live_row)
{
    if (!app->btn_preview_move || !app->preview_duration_label) return;
    bool ground_throw = app->preview_throw_button != 0;
    bool enabled = app->char_data && (ground_throw || (app->current_editor_move &&
        (app->current_editor_move->row || app->current_editor_move->assist)));
    char label[128] = "";
    if (enabled) {
        if (ground_throw)
            snprintf(label, sizeof label, "Ground throw preview (attacker only)");
        else if (app->current_editor_move->assist)
            snprintf(label, sizeof label, "Assist attack preview (entry/exit excluded)");
        else if (app->src_stage && app->src_stage->ops.n)
            snprintf(label, sizeof label, "Preview uses staged timers");
        else if (live_row && live_row->run_busy.present)
            snprintf(label, sizeof label, "Runtime busy: %lldF (modeled)", (long long)live_row->run_busy.value);
        else snprintf(label, sizeof label, "Runtime holds and loops");
    }
    TKC_TRY(app->tk, app->btn_preview_move, "configure", "-state", enabled ? "normal" : "disabled");
    TKC_TRY(app->tk, app->preview_duration_label, "configure", "-text", label);
}

void app_open_move_preview(App *app)
{
    bool ground_throw = app->preview_throw_button != 0;
    if (!app->char_data || (!ground_throw && (!app->current_editor_move ||
        (!app->current_editor_move->row && !app->current_editor_move->assist)))) return;
    app_close_move_preview(app);
    app_stop_play(app);
    const GenRow *row = ground_throw ? NULL : app->current_editor_move->row;
    FdPlDatCharData data = {0};
    frame_data_from_char_data(app->char_id, app->char_data, &data);
    MovePreview model = {0};
    char *reason = NULL;
    const char *source = app->src_stage && app->src_stage->ops.n ? app->src_stage->mirror : app->repo_root;
    MovePreviewStatus result = ground_throw ?
        move_preview_build_ground_throw(app->repo_root, source, &data, app->preview_throw_no,
                                       app->preview_throw_button, &model, &reason) :
        move_preview_build_editor_status(app->repo_root, source, &data, app->current_editor_move, &model, &reason);
    frame_data_free(&data);
    if (result != MOVE_PREVIEW_MODELED) {
        app_set_status(app, reason ? reason : "Whole-move preview unavailable for this path.");
        TKC_TRY(app->tk, app->preview_duration_label, "configure", "-text",
                result == MOVE_PREVIEW_MISSING_RECIPE ? "No animation recipe" :
                result == MOVE_PREVIEW_CONTEXT_REQUIRED ? "Move context required" : "Runtime path unavailable");
        free(reason);
        return;
    }
    free(reason);
    AppMovePreview *p = util_xcalloc(1, sizeof *p);
    p->model = model;
    p->em = ground_throw ? NULL : app->current_editor_move;
    p->rendered_row = -1;
    Tkc *tk = app->tk;
    p->win = tkc_widget(tk, "toplevel", ".", "move_preview", (const char *)NULL);
    app->move_preview = p;
    tkc_on_destroy(tk, p->win, destroyed, app);
    if (TKC_TRY(tk, "wm", "state", ".") && !strcmp(tkc_result(tk), "withdrawn"))
        TKC(tk, "wm", "withdraw", p->win);
    TKC(tk, "wm", "title", p->win, ground_throw ?
        (app->preview_throw_button == 1 ? "Ground Throw (HP)" : "Ground Throw (HK)") :
        row && row->name ? row->name : app->current_editor_move->label);
    TKC(tk, "wm", "transient", p->win, ".");
    TKC(tk, "wm", "protocol", p->win, "WM_DELETE_WINDOW", tkc_command(tk, p->win, close_cb, app));
    const char *body = TKW(tk, "ttk::frame", p->win, "frame", "-padding", "8");
    TKC(tk, "pack", body, "-fill", "both", "-expand", "1");
    char note[384];
    snprintf(note, sizeof note, "%dF modeled playback | normal-speed whiff, %s%s%s%s%s%s | read-only sprite preview",
             model.total, model.wall_action == 1 ? "up held" :
             model.immediate_release ? "release after command tick" : model.forward ? "forward held" : "released input",
             model.peak_jump ? ", neutral jump, command on its top frame" :
             model.high_jump ? ", first eligible high neutral-jump tick" :
             model.neutral_jump ? ", first airborne tick of neutral jump" :
             model.directional_jump == 1 ? ", first airborne tick of forward jump" :
             model.directional_jump == 2 ? ", first airborne tick of back jump" : "",
             model.entry_range == 1 ? ", within entry range" : model.entry_range == 2 ? ", beyond entry range" : "",
             model.wall_punch ? ", fresh wall cling: LP through return to cling" :
             model.wall_action == 1 ? ", LP wall approach, UP held until cling expires" :
             model.wall_action == 5 ? ", wall dash: BACK then FORWARD, fixed horizontal camera" :
             model.wall_action ? ", LP wall approach: first eligible contact, then follow-up" : "",
             model.fresh_entry && !model.corner_whiff ? ", fresh-round nonflight entry" : "",
             model.strike_lk ? ", human LK strike" : "");
    if (model.separate_flash)
        snprintf(note, sizeof note, "%dF playback + %lldF unstepped flash | read-only modeled path",
                 model.total, (long long)model.separate_flash);
    if (model.assist_attack) {
        snprintf(note, sizeof note, "%dF modeled assist attack | normal-speed whiff%s | entrance and exit excluded",
                 model.total, model.fresh_entry ? ", fresh-round entry" : "");
        if (model.separate_flash) {
            size_t used = strlen(note);
            snprintf(note + used, sizeof note - used, " | +%lldF unstepped flash", (long long)model.separate_flash);
        }
    }
    if (model.combo_guarded)
        snprintf(note, sizeof note, "%dF modeled combo | guarded prerequisite attacks, final whiff | attacker-only playback",
                 model.total);
    if (model.air_throw_button)
        snprintf(note, sizeof note, "%dF modeled air throw (%s) | paired jumps with Ryu, forward throw, no escape | attacker-only playback",
                 model.total, model.air_throw_button == 1 ? "HP" : "HK");
    if (model.crouch_throw)
        snprintf(note, sizeof note, "%dF modeled crouch throw (HK) | close standing Ryu, down-forward, no escape | attacker-only playback",
                 model.total);
    else if (ground_throw)
        snprintf(note, sizeof note, "%dF modeled forward throw | close standing Ryu, no escape | attacker-only playback",
                 model.total);
    if (model.sakura_form) {
        size_t used = strlen(note);
        snprintf(note + used, sizeof note - used, " | %s entry", model.sakura_form == 2 ? "Dark Sakura" : "Sakura");
    }
    if (model.zangief_mecha) {
        size_t used = strlen(note);
        snprintf(note + used, sizeof note - used, " | Mecha Zangief after Iron Body");
    }
    if (model.grav.present) {
        /* Hyper Grav: say which strength the preview shows (the special is the HK version, atck_level 1, which
         * reaches the opponent at round-opening separation; the assist is always level 1) and how it ended. */
        size_t used = strlen(note);
        snprintf(note + used, sizeof note - used, " | Hyper Grav %s strength, %s",
                 model.grav.level ? "HK (level 1)" : "LK (level 0)",
                 model.grav.capture_tick >= 0 ? "magnet catches Ryu" : "magnets miss Ryu");
    }
    if (model.maximum.present) {
        size_t used = strlen(note);
        snprintf(note + used, sizeof note - used, " | dashes connect on a standing Ryu at round-opening distance");
    }
    if (model.corner_whiff) {
        size_t used = strlen(note);
        snprintf(note + used, sizeof note - used, "%s",model.lunch_hover ?
                 " | stage-end whiff against neutral hovering Magneto" :
                 " | stage-end whiff, stationary rival X at outer wall");
    }
    TKC(tk, "pack", TKW(tk, "ttk::label", body, "label", "-text", note), "-anchor", "w");
    p->canvas = TKW(tk, "canvas", body, "canvas", "-width", "760", "-height", "310",
                    "-background", "#202630", "-highlightthickness", "0");
    TKC(tk, "pack", p->canvas);
    p->strip = TKW(tk, "canvas", body, "canvas", "-width", "760", "-height", "36",
                   "-background", "#202630", "-highlightthickness", "0");
    TKC(tk, "pack", p->strip, "-fill", "x", "-pady", "5");
    p->status = TKW(tk, "ttk::label", body, "label", "-text", "");
    TKC(tk, "pack", p->status, "-anchor", "w");
    if (model.countdowns.n) {
        StrBuf text;
        sb_init(&text);
        for (size_t i = 0; i < model.countdowns.n; i++) {
            if (i) sb_putc(&text, '\n');
            append_countdown_text(&text, &model.countdowns.v[i]);
        }
        const char *label = TKW(tk, "ttk::label", body, "countdowns", "-text", text.s, "-justify", "left");
        TKC(tk, "pack", label, "-anchor", "w");
        sb_free(&text);
    }
    const char *bar = tkc_widget(tk, "ttk::frame", body, "frame", (const char *)NULL);
    TKC(tk, "pack", bar, "-pady", "5");
    button(app, bar, "|<", first);
    button(app, bar, "< Tick", prev);
    p->play = button(app, bar, "Play", toggle);
    button(app, bar, "Tick >", next);
    button(app, bar, ">|", last);
    button(app, bar, "Close", close_cb);
    tkc_bind(tk, p->strip, "<Button-1>", false, seek_cb, app);
    tkc_bind(tk, p->strip, "<Configure>", false, resize_cb, app);
    draw_strip(app);
    update_view(app);
    app_refresh_projectiles(app, true); /* the Projectiles tab shows the spawn ticks of this preview */
    TKC(tk, "grab", "set", p->win);
    snprintf(note, sizeof note, "Whole move: %dF modeled", model.total);
    TKC_TRY(tk, app->preview_duration_label, "configure", "-text", note);
}

const MovePreview *app_move_preview_model_of(const App *app, const EdMove *em)
{
    const AppMovePreview *p = app->move_preview;
    return p && em && p->em == em ? &p->model : NULL;
}
