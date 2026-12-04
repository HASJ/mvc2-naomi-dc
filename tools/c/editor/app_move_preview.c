#include "app.h"
#include "move_preview.h"
#include "constants.h"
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
    /* a move that spawns shots (model.shots.n): the stage and the lanes below; for any other move all of this stays 0 */
    bool has_shots;
    int32_t end;     /* the strip's ticks: model.total, or the end of the longest shot track when later */
    int strip_h;     /* the strip canvas's height: 36 for a move without shots, with the lanes' room for one with */
    FdPlDatCharData data; /* the row table of the character: the shots' animation rows index it */
    const char *var_shots, *var_boxes; /* the Shots and Boxes switches */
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
    if (p->has_shots) frame_data_free(&p->data);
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

static void draw_lanes(App *app, int w);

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
        snprintf(x1, sizeof x1, "%.3f", (double)s->first_tick * w / p->end);
        snprintf(x2, sizeof x2, "%.3f", (double)(s->first_tick + s->duration) * w / p->end);
        TKC(tk, p->strip, "create", "rectangle", x1, "1", x2, "34",
            "-fill", (i % 2) ? "#527b9b" : "#365a76", "-outline", "#20303e");
    }
    for (size_t i = 0; i < p->model.countdowns.n; i++) {
        const MovePreviewCountdown *c = &p->model.countdowns.v[i];
        char x1[32], x2[32];
        snprintf(x1, sizeof x1, "%.3f", (double)c->first_tick * w / p->end);
        snprintf(x2, sizeof x2, "%.3f", (double)(c->last_tick + 1) * w / p->end);
        TKC(tk, p->strip, "create", "rectangle", x1, "0", x2, "5",
            "-fill", "#e6a444", "-outline", "", "-tags", "countdown");
    }
    if (p->has_shots) draw_lanes(app, w);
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

/* ---- the shots' stage and lanes: only for a move that spawns shots (p->has_shots) ---- */

/* The stage is one game screen wide: 384 dots (640 pixels, DOT_X = 5/3), drawn at SX canvas pixels per dot, its middle at
 * STAGE_MID_X and the ground at STAGE_GROUND_Y. World x 0 is the middle of the screen at the start of a round and y 0
 * the ground (the run starts the attacker 128 dots left of it, routine_run_run.c:1181). The attacker is drawn where the
 * run puts it. Nothing is scaled to fit: a shot beyond the screen's edges is drawn beyond them, on the canvas. */
enum { STAGE_W = 760, STAGE_H = 400, STAGE_MID_X = 380, STAGE_GROUND_Y = 360, STAGE_SCREEN_DOTS = 384 };
#define STAGE_SX 1.5
#define STAGE_SY (STAGE_SX * CONST_DOT_Y_SCALE / CONST_DOT_X_SCALE) /* the 4:3 aspect, as the workspace's canvas */
enum { LANE_Y0 = 42, LANE_H = 9, LANE_STEP = 12, MAX_LANES = 40 };

static bool shots_on(App *app, const AppMovePreview *p)
{
    return p->has_shots && tkc_var_get_bool(app->tk, p->var_shots);
}

static int shots_alive(const AppMovePreview *p, int64_t tick)
{
    int n = 0;
    for (size_t i = 0; i < p->model.shots.n; i++) n += app_shots_track_state(&p->model.shots.v[i], (int32_t)tick) != 0;
    return n;
}

/* The fighter after the last pass of the move at or before the tick (the world is frozen between two of the move's calls,
 * as app_shots.c holds a work); NULL before the first. */
static const MovePreviewPos *fighter_at(const AppMovePreview *p, int64_t tick)
{
    const MovePreviewPos *q = NULL;
    for (size_t k = 0; k < p->model.fighter_pos.n && p->model.fighter_pos.v[k].tick <= tick; k++)
        q = &p->model.fighter_pos.v[k];
    return q;
}

/* ---- hook points for the dummy and the contacts (stage 2 of docs/superpowers/specs/2026-12-03-move-projectiles-view-design.md)
 * Nothing is drawn or said here yet: the library's contact detection is not in this tree. When it lands:
 *   - stage_dummy_draw: draw a standing Ryu at distance D (the default from the game's source) from the attacker's start,
 *     on the ground, hidden with the Shots switch; D is dragged horizontally (bind the canvas's mouse events in
 *     app_open_move_preview where HOOK(dummy) stands), the preview is rebuilt on release with D as an input; a "Reset
 *     distance" button goes in the bar beside the switches (HOOK(reset distance));
 *   - stage_contacts_draw: fill the two boxes (the shot's attack box, the dummy's body box) that met on `tick`, in the
 *     editor's box colours; it runs after app_shots_draw_stage so the fills lie over the outlines;
 *   - lane_contacts_draw: a mark on lane i at each contact tick of that shot (the lane's x of a tick is
 *     tick * w / p->end, as draw_lanes computes it);
 *   - status_contacts_text: the contact text for `tick` (which shot met the dummy with which box), appended to the status
 *     line after "Shots alive". */
static void stage_dummy_draw(App *app, AppMovePreview *p, double ox, double oy, double sx, double sy)
{
    (void)app, (void)p, (void)ox, (void)oy, (void)sx, (void)sy;
}

static void stage_contacts_draw(App *app, AppMovePreview *p, int64_t tick, double ox, double oy, double sx, double sy)
{
    (void)app, (void)p, (void)tick, (void)ox, (void)oy, (void)sx, (void)sy;
}

static void lane_contacts_draw(App *app, AppMovePreview *p, size_t lane, int w, double y0, double y1)
{
    (void)app, (void)p, (void)lane, (void)w, (void)y0, (void)y1;
}

/* NULL (nothing to say) or text the caller frees. */
static char *status_contacts_text(App *app, const AppMovePreview *p, int64_t tick)
{
    (void)app, (void)p, (void)tick;
    return NULL;
}

/* One diagonal of the hatching of an unknown stretch, from (x, y1) up to (x + h, y0), cut to [xa, xb]. */
static void hatch_line(App *app, AppMovePreview *p, double x, double xa, double xb, double y0, double y1)
{
    double h = y1 - y0, xs = x, xe = x + h;
    if (xe <= xa || xs >= xb) return;
    double ys = y1, ye = y0;
    if (xs < xa) { ys = y1 - (xa - xs); xs = xa; }
    if (xe > xb) { ye = y1 - (xb - x); xe = xb; }
    char a[32], b[32], c[32], d[32];
    snprintf(a, sizeof a, "%.2f", xs), snprintf(b, sizeof b, "%.2f", ys);
    snprintf(c, sizeof c, "%.2f", xe), snprintf(d, sizeof d, "%.2f", ye);
    TKC(app->tk, p->strip, "create", "line", a, b, c, d, "-fill", "#d8d8d8", "-tags", "lane_hatch");
}

/* One thin lane per shot track under the strip, from its spawn tick to its last, hatched over the ticks whose position the
 * run does not know; the end of the lane is labelled with how the track ended. A line marks where the move ends. */
static void draw_lanes(App *app, int w)
{
    AppMovePreview *p = app->move_preview;
    Tkc *tk = app->tk;
    char x1[32], x2[32], y1[32], y2[32];
    double mx = (double)p->model.total * w / p->end;
    snprintf(x1, sizeof x1, "%.3f", mx);
    snprintf(y2, sizeof y2, "%d", p->strip_h);
    TKC(tk, p->strip, "create", "line", x1, "0", x1, y2, "-fill", "#ff6b6b", "-width", "2", "-dash", "4 2",
        "-tags", "move_end");
    if (!shots_on(app, p)) return;
    size_t lanes = p->model.shots.n < MAX_LANES ? p->model.shots.n : MAX_LANES;
    for (size_t i = 0; i < lanes; i++) {
        const MovePreviewShot *s = &p->model.shots.v[i];
        double ya = LANE_Y0 + (double)i * LANE_STEP, yb = ya + LANE_H;
        double xa = (double)s->first_tick * w / p->end, xb = (double)(s->last_tick + 1) * w / p->end;
        char tags[48];
        snprintf(tags, sizeof tags, "lane lane%zu", i);
        snprintf(x1, sizeof x1, "%.3f", xa), snprintf(x2, sizeof x2, "%.3f", xb);
        snprintf(y1, sizeof y1, "%.2f", ya), snprintf(y2, sizeof y2, "%.2f", yb);
        TKC(tk, p->strip, "create", "rectangle", x1, y1, x2, y2, "-fill", "#6aa96a", "-outline", "#20303e", "-tags", tags);
        /* the unknown stretches, as runs of ticks */
        int32_t t = s->first_tick;
        while (t <= s->last_tick) {
            if (app_shots_track_state(s, t) != 1) { t++; continue; }
            int32_t t0 = t;
            while (t <= s->last_tick && app_shots_track_state(s, t) == 1) t++;
            double ua = (double)t0 * w / p->end, ub = (double)t * w / p->end;
            char ux1[32], ux2[32];
            snprintf(ux1, sizeof ux1, "%.3f", ua), snprintf(ux2, sizeof ux2, "%.3f", ub);
            snprintf(tags, sizeof tags, "lane_unknown lane%zu", i);
            TKC(tk, p->strip, "create", "rectangle", ux1, y1, ux2, y2, "-fill", "#3a3f4a", "-outline", "", "-tags", tags);
            for (double hx = ua - LANE_H; hx < ub; hx += 4.0) hatch_line(app, p, hx, ua, ub, ya, yb);
        }
        char end[160], label[200];
        app_shots_end_label(s, end, sizeof end);
        snprintf(label, sizeof label, "%s: %s", s->stem ? s->stem : "shot", end);
        double room = 6.0 * (double)strlen(label);
        const char *anchor = "w";
        double lx = xb + 4.0;
        if (lx + room > w) {
            anchor = "e";
            lx = xa - 4.0 > room ? xa - 4.0 : w - 2.0; /* before the lane, or over its end when neither side has room */
        }
        char lxs[32], lys[32];
        snprintf(lxs, sizeof lxs, "%.2f", lx), snprintf(lys, sizeof lys, "%.2f", (ya + yb) / 2.0);
        snprintf(tags, sizeof tags, "lane_label lane%zu", i);
        TKC(tk, p->strip, "create", "text", lxs, lys, "-text", label, "-anchor", anchor, "-fill", "#e8e8e8",
            "-font", "Consolas 8 normal", "-tags", tags);
        lane_contacts_draw(app, p, i, w, ya, yb);
    }
    if (p->model.shots.n > lanes) {
        char more[64];
        snprintf(more, sizeof more, "%zu more tracks not drawn", p->model.shots.n - lanes);
        snprintf(y1, sizeof y1, "%d", p->strip_h - 6);
        TKC(tk, p->strip, "create", "text", "4", y1, "-text", more, "-anchor", "w", "-fill", "#e8e8e8", "-font",
            "Consolas 8 normal", "-tags", "lane_more");
    }
}

/* The stage on tick p->tick: the ground and the screen's edges, the attacker, the shots (the drawing app_shots.c holds,
 * written once for this and the Move workspace's canvas), then the hooks. */
static void draw_stage(App *app, const MovePreviewSpan *s)
{
    AppMovePreview *p = app->move_preview;
    Tkc *tk = app->tk;
    char a[32], b[32], c[32], d[32];
    TKC(tk, p->canvas, "delete", "all");
    tkc_image_delete(tk, &p->image);
    double half = STAGE_SCREEN_DOTS / 2.0 * STAGE_SX;
    snprintf(a, sizeof a, "%.1f", STAGE_MID_X - half), snprintf(b, sizeof b, "%.1f", STAGE_MID_X + half);
    snprintf(c, sizeof c, "%d", STAGE_GROUND_Y);
    snprintf(d, sizeof d, "%d", STAGE_W);
    TKC(tk, p->canvas, "create", "line", "0", c, d, c, "-fill", "#8a9099", "-width", "2", "-tags", "stage stage_ground");
    TKC(tk, p->canvas, "create", "line", a, "0", a, c, "-fill", "#4a5260", "-dash", "6 4", "-tags", "stage stage_edge");
    TKC(tk, p->canvas, "create", "line", b, "0", b, c, "-fill", "#4a5260", "-dash", "6 4", "-tags", "stage stage_edge");
    double ox = STAGE_MID_X, oy = STAGE_GROUND_Y;
    /* the attacker, drawn at its place on the tick; at its start place when the run does not know it */
    const MovePreviewPos *at = fighter_at(p, p->tick);
    bool known = at && at->x_known && at->y_known;
    double wx = known ? (double)at->x : -128.0 * CONST_DOT_X_SCALE, wy = known ? (double)at->y : 0.0;
    int dir = at && at->dir >= 0 ? at->dir : 1;
    double bb[4];
    if (!app_shots_sprite_at(app, p->canvas, &s->frame, dir == 1, STAGE_SX, STAGE_SY,
                             ox + wx / CONST_DOT_X_SCALE * STAGE_SX, oy - wy / CONST_DOT_Y_SCALE * STAGE_SY,
                             "stage stage_fighter", bb))
        return;
    if (!known) {
        char y[32];
        snprintf(y, sizeof y, "%d", STAGE_H - 6);
        TKC(tk, p->canvas, "create", "text", "6", y, "-text",
            "Attacker: position not known on this tick, drawn at its start", "-anchor", "sw", "-fill", "#e6a444",
            "-font", "Consolas 9 normal", "-tags", "stage stage_note");
    }
    if (!shots_on(app, p)) return;
    stage_dummy_draw(app, p, ox, oy, STAGE_SX, STAGE_SY);
    bool boxes = tkc_var_get_bool(tk, p->var_boxes);
    if (!app_shots_draw_stage(app, p->canvas, ox, oy, STAGE_SX, STAGE_SY, boxes, &p->model, &p->data, (int32_t)p->tick))
        return;
    stage_contacts_draw(app, p, p->tick, ox, oy, STAGE_SX, STAGE_SY);
}

static void update_view(App *app)
{
    AppMovePreview *p = app->move_preview;
    if (!p) return;
    const MovePreviewSpan *s = move_preview_at(&p->model, p->tick);
    /* after the move's end the shots play on: the attacker keeps its last frame */
    bool after = !s && p->has_shots && p->tick >= p->model.total;
    if (after) s = move_preview_at(&p->model, (int64_t)p->model.total - 1);
    if (!s) return;
    Tkc *tk = app->tk;
    char status[256], x[32], y[32];
    if (after)
        snprintf(status, sizeof status, "Tick %lld / %d  |  Move ended at tick %d, shots play on",
                 (long long)p->tick + 1, p->end, p->model.total);
    else
        snprintf(status, sizeof status, "Tick %lld / %d  |  State %d:%02d  |  Sprite %lld  |  Span %dF",
                 (long long)p->tick + 1, p->end, s->group, s->anim, (long long)s->frame.spr, s->duration);
    StrBuf text;
    sb_init(&text);
    sb_puts(&text, status);
    char *held = after ? NULL : app_move_preview_countdown_text(app, p->tick);
    if (held) sb_printf(&text, "  |  %s", held);
    free(held);
    if (shots_on(app, p)) {
        sb_printf(&text, "  |  Shots alive: %d", shots_alive(p, p->tick));
        char *contacts = status_contacts_text(app, p, p->tick);
        if (contacts) sb_printf(&text, "  |  %s", contacts);
        free(contacts);
    }
    TKC(tk, p->status, "configure", "-text", text.s);
    sb_free(&text);
    snprintf(x, sizeof x, "%.3f", (p->tick + 0.5) * strip_width(app, p) / p->end);
    snprintf(y, sizeof y, "%d", p->strip_h - 1);
    TKC(tk, p->strip, "delete", "cursor");
    TKC(tk, p->strip, "create", "line", x, "0", x, y, "-fill", "#ffd167",
        "-width", "3", "-tags", "cursor");
    if (p->has_shots) { /* the shots move on every tick: the stage is drawn again */
        draw_stage(app, s);
        return;
    }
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
    p->tick = tick < 0 ? 0 : tick >= p->end ? p->end - 1 : tick;
    update_view(app);
}

int64_t app_move_preview_total(const App *app) { return app->move_preview ? app->move_preview->model.total : 0; }
/* The ticks of the strip: the move's length, or the end of its longest shot track when later. */
int64_t app_move_preview_ticks(const App *app) { return app->move_preview ? app->move_preview->end : 0; }
int64_t app_move_preview_tick(const App *app) { return app->move_preview ? app->move_preview->tick : -1; }

static void advance(void *ctx)
{
    App *app = ctx;
    AppMovePreview *p = app->move_preview;
    if (!p || !p->playing) return;
    double elapsed = (app_clock() - p->started) * 60.0;
    if (elapsed < 0) elapsed = 0;
    if (elapsed >= p->end - p->start_tick) {
        app_move_preview_seek(app, p->end - 1);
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
    if (p->tick == p->end - 1) p->tick = 0;
    p->start_tick = p->tick;
    p->started = app_clock();
    p->playing = true;
    TKC(app->tk, p->play, "configure", "-text", "Pause");
    advance(app);
}

static void first(void *ctx) { app_move_preview_seek(ctx, 0); }
static void last(void *ctx) { app_move_preview_seek(ctx, app_move_preview_ticks(ctx) - 1); }
static void prev(void *ctx) { app_move_preview_seek(ctx, app_move_preview_tick(ctx) - 1); }
static void next(void *ctx) { app_move_preview_seek(ctx, app_move_preview_tick(ctx) + 1); }
static bool seek_cb(void *ctx, const TkcEvent *e)
{
    App *app = ctx;
    AppMovePreview *p = app->move_preview;
    if (p) app_move_preview_seek(app, (int64_t)e->x * p->end / strip_width(app, p));
    return true;
}
/* The Shots or Boxes switch: the strip's lanes and the stage are drawn again, the cursor stays. */
static void switch_cb(void *ctx)
{
    App *app = ctx;
    if (!app->move_preview) return;
    draw_strip(app);
    update_view(app);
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
    /* the rows stay with a move that spawns shots: the stage draws their sprites from them */
    bool keep_data = result == MOVE_PREVIEW_MODELED && model.shots.n > 0;
    if (!keep_data) frame_data_free(&data);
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
    p->end = model.total;
    p->strip_h = 36;
    p->has_shots = keep_data;
    if (p->has_shots) {
        p->data = data;
        for (size_t i = 0; i < model.shots.n; i++)
            if (model.shots.v[i].last_tick + 1 > p->end) p->end = model.shots.v[i].last_tick + 1;
        size_t lanes = model.shots.n < MAX_LANES ? model.shots.n : MAX_LANES;
        p->strip_h = LANE_Y0 + (int)lanes * LANE_STEP + (model.shots.n > lanes ? 14 : 4);
        p->var_shots = "::mv::pv_shots";
        p->var_boxes = "::mv::pv_boxes";
        tkc_var_set(app->tk, p->var_shots, "1"); /* the Shots switch is on when the window opens */
        tkc_var_set(app->tk, p->var_boxes, "0");
    }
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
    char strip_h[16];
    snprintf(strip_h, sizeof strip_h, "%d", p->strip_h);
    p->canvas = TKW(tk, "canvas", body, "canvas", "-width", "760", "-height", p->has_shots ? "400" : "310",
                    "-background", "#202630", "-highlightthickness", "0");
    TKC(tk, "pack", p->canvas);
    p->strip = TKW(tk, "canvas", body, "canvas", "-width", "760", "-height", strip_h,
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
    if (p->has_shots) {
        const char *cb = tkc_path(tk, bar, "checkbutton");
        TKC(tk, "ttk::checkbutton", cb, "-text", "Shots", "-variable", p->var_shots, "-command",
            tkc_command(tk, cb, switch_cb, app));
        TKC(tk, "pack", cb, "-side", "left", "-padx", "10 3");
        cb = tkc_path(tk, bar, "checkbutton");
        TKC(tk, "ttk::checkbutton", cb, "-text", "Boxes", "-variable", p->var_boxes, "-command",
            tkc_command(tk, cb, switch_cb, app));
        TKC(tk, "pack", cb, "-side", "left", "-padx", "3");
        /* HOOK(reset distance): the dummy's "Reset distance" button goes here; HOOK(dummy): the mouse bindings that drag the
         * dummy go on p->canvas beside the strip's below (see the hook points above update_view). */
    }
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
