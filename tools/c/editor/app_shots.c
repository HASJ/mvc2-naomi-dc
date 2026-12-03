/* app_shots: a move's shots on the Move workspace's canvas, part 5 of
 * docs/superpowers/specs/2026-12-03-move-projectiles-view-design.md.
 *
 * The move's preview (move_preview.h) holds one track per shot work: per preview tick its animation row, frame box,
 * position (each coordinate with a known flag) and facing; and the fighter's position per tick. This file keeps the
 * one cache of that preview the canvas and the Projectiles tab share (app_shots_model), maps a row to the states that
 * show it (app_shots_row_owners), and draws the works alive on a tick:
 *   - while a frame of the move's strip is selected, on the first tick of the preview span that shows that frame (the
 *     n-th time the strip plays the state takes the n-th such span);
 * Each work is drawn with its sprite and its attack boxes, read-only, at its position minus the fighter's on that
 * tick, from the game's world units to the canvas's dots: DOT_X and DOT_Y (include/player.h:53-54; src/hit.c:241-254
 * places a box at pos.x + DOT_X(box.x), negated when disp_dir is set, and pos.y - DOT_Y(box.y)). A work whose place or
 * facing is not known on the tick, or a tick without the fighter's position, is not drawn: a line of text counts it.
 *
 * The preview runs the fighter with disp_dir 1 (move_preview.c gives every editor build opts.facing 1 when the recipe
 * gives none, and routine_run_machine.c:121 sets disp_dir from it); the track holds no direction of the fighter. The
 * canvas's "Face Right (P1)" switch is that disp_dir: the picture is the run's when it is on and mirrored when off.
 * The track holds no scale or rotation of a work: a part is drawn at the size of its sprite and boxes. */
#include "app.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include "constants.h"
#include "pyfloat.h"

enum { RUN_FIGHTER_DIR = 1 }; /* the fighter's disp_dir in every editor preview (see the top) */

typedef struct {
    double x0, y0, x1, y1;
    int32_t row;
} ShotPart;

typedef struct AppShots {
    /* the preview, built once per move (model_tried), kept until the move, the character or the data change */
    MovePreview model;
    bool model_tried, model_ok;
    char *model_why;
    char *model_sig;
    int builds;
    double build_secs;
    FdPlDatCharData model_data; /* the row table the preview ran on */
    /* the parts the last redraw drew, for the click */
    VEC(ShotPart) parts;
    size_t unplaced; /* parts alive on the tick the last redraw could not place */
    int32_t tick;    /* the preview tick the last redraw drew, -1 for none */
} AppShots;

static AppShots *state(App *app)
{
    if (!app->shots) app->shots = util_xcalloc(1, sizeof *app->shots);
    return app->shots;
}

/* ---- the preview ---- */

static double wall_secs(void)
{
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
}

static void model_drop(AppShots *p)
{
    if (p->model_tried) {
        move_preview_free(&p->model);
        frame_data_free(&p->model_data);
    }
    memset(&p->model, 0, sizeof p->model);
    memset(&p->model_data, 0, sizeof p->model_data);
    p->model_tried = p->model_ok = false;
    free(p->model_why);
    p->model_why = NULL;
    free(p->model_sig);
    p->model_sig = NULL;
}

/* What the preview depends on: the character, its loaded data (a load makes a new tree), the move and the staged source
 * edits. */
static char *model_signature(const App *app)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%d|%p|%p|%p|%zu", app->char_id, (const void *)app->char_data, (const void *)app->sg_tree,
              (const void *)app->current_editor_move, app->src_stage ? app->src_stage->ops.n : (size_t)0);
    return sb_take(&sb);
}

void app_shots_model_check(App *app)
{
    if (!app->shots || !app->shots->model_sig) return;
    char *sig = model_signature(app);
    if (strcmp(sig, app->shots->model_sig)) model_drop(app->shots);
    free(sig);
}

const MovePreview *app_shots_model(App *app, bool build, const FdPlDatCharData **data, FdPlDatCharData **tmp,
                                   const char **why)
{
    AppShots *p = state(app);
    const EdMove *em = app->current_editor_move;
    *data = NULL;
    *tmp = NULL;
    *why = NULL;
    app_shots_model_check(app);
    const MovePreview *win = app_move_preview_model_of(app, em);
    if (win && app->char_data) {
        *tmp = util_xcalloc(1, sizeof **tmp);
        frame_data_from_char_data(app->char_id, app->char_data, *tmp);
        *data = *tmp;
        return win;
    }
    if (p->model_tried) {
        *why = p->model_why;
        if (!p->model_ok) return NULL;
        *data = &p->model_data;
        return &p->model;
    }
    if (!build || !app->char_data || !em || (!em->row && !em->assist)) return NULL;
    p->model_sig = model_signature(app);
    p->model_tried = true;
    p->builds++;
    frame_data_from_char_data(app->char_id, app->char_data, &p->model_data);
    char *reason = NULL;
    const char *source = app->src_stage && app->src_stage->ops.n ? app->src_stage->mirror : app->repo_root;
    double t0 = wall_secs();
    MovePreviewStatus st =
        move_preview_build_editor_status(app->repo_root, source, &p->model_data, em, &p->model, &reason);
    p->build_secs = wall_secs() - t0;
    p->model_ok = st == MOVE_PREVIEW_MODELED;
    if (!p->model_ok) {
        p->model_why = reason ? reason : util_xstrdup(st == MOVE_PREVIEW_MISSING_RECIPE    ? "no animation recipe"
                                                      : st == MOVE_PREVIEW_CONTEXT_REQUIRED ? "move context required"
                                                                                            : "runtime path unavailable");
        *why = p->model_why;
        return NULL;
    }
    free(reason);
    *data = &p->model_data;
    return &p->model;
}

int app_projectiles_preview_builds(const App *app) { return app->shots ? app->shots->builds : 0; }
double app_projectiles_preview_secs(const App *app) { return app->shots ? app->shots->build_secs : 0.0; }

/* ---- rows as states and steps ---- */

static bool frame_same(const CGFrame *a, const CGFrame *b)
{
    return a->spr == b->spr && a->box == b->box && a->ctr == b->ctr && a->end == b->end && a->ftype == b->ftype;
}

void app_shots_row_owners(App *app, const FdPlDatCharData *d, int32_t row, AppShotSeenVec *out)
{
    AppShotSeenVec direct = {0}, jumped = {0};
    IntVec walked = {0};
    for (size_t i = 0; i < d->start.n; i++) {
        int64_t key = d->start.ent[i].key, r = d->start.ent[i].val;
        int64_t g = (int64_t)((uint64_t)key >> 32), a = (int64_t)((uint64_t)key & 0xffffffffu);
        bool jump = false;
        walked.n = 0;
        for (size_t step = 1; r >= 0 && (uint64_t)r < d->rows.n && step <= d->rows.n; step++) {
            if (r == row) {
                AppShotSeen sn = {row, -1, g, a, (int)step, 0};
                VEC_PUSH(jump ? &jumped : &direct, sn);
                break;
            }
            VEC_PUSH(&walked, r);
            if (!(d->rows.v[r].end & 0x80)) {
                r++;
                continue;
            }
            int64_t j = -1;
            if (!frame_data_map_get(&d->loop, r, &j) || j < 0) break;
            bool back = false;
            for (size_t k = 0; k < walked.n && !back; k++) back = walked.v[k] == j;
            if (back) break;
            r = j;
            jump = true;
        }
    }
    AppShotSeenVec *pick = direct.n ? &direct : &jumped;
    for (size_t i = 0; i < pick->n; i++) {
        AppShotSeen *sn = &pick->v[i];
        size_t nf = 0;
        CGFrame **frs = app_anim_frames(app, sn->group, sn->anim, &nf);
        bool same = (size_t)sn->step <= nf && frame_same(frs[sn->step - 1], &d->rows.v[row]);
        free(frs);
        if (same) VEC_PUSH(out, *sn);
    }
    VEC_FREE(&direct);
    VEC_FREE(&jumped);
    VEC_FREE(&walked);
}

/* The 1-based step of `row` in the frames of the state (group, anim) of d, walked as app_shots_row_owners walks one
 * state; 0 when the state does not reach it. */
static int state_row_step(const FdPlDatCharData *d, int64_t group, int64_t anim, int32_t row)
{
    int64_t key = (int64_t)(((uint64_t)group << 32) | ((uint64_t)anim & 0xffffffffu)), r = -1;
    if (!frame_data_map_get(&d->start, key, &r)) return 0;
    IntVec walked = {0};
    int found = 0;
    for (size_t step = 1; r >= 0 && (uint64_t)r < d->rows.n && step <= d->rows.n && !found; step++) {
        if (r == row) {
            found = (int)step;
            break;
        }
        VEC_PUSH(&walked, r);
        if (!(d->rows.v[r].end & 0x80)) {
            r++;
            continue;
        }
        int64_t j = -1;
        if (!frame_data_map_get(&d->loop, r, &j) || j < 0) break;
        bool back = false;
        for (size_t k = 0; k < walked.n && !back; k++) back = walked.v[k] == j;
        if (back) break;
        r = j;
    }
    VEC_FREE(&walked);
    return found;
}

/* The preview tick of strip frame idx: the first tick of the nth span that shows its state on its step, plus the ticks
 * the player has stepped into the frame (current_tick_in_frame), kept inside the span; -1 when the run shows it fewer
 * times. */
static int32_t strip_frame_tick(App *app, const MovePreview *m, const FdPlDatCharData *d, int64_t idx, int64_t in)
{
    int64_t group = 0, anim = 0;
    int step = 0, nth = 0;
    if (!app_strip_frame_step(app, idx, &group, &anim, &step, &nth)) return -1;
    for (size_t i = 0; i < m->spans.n; i++) {
        const MovePreviewSpan *sp = &m->spans.v[i];
        if (sp->group != group || sp->anim != anim || state_row_step(d, group, anim, sp->row) != step) continue;
        if (nth-- > 0) continue;
        if (in > sp->duration - 1) in = sp->duration - 1;
        return sp->first_tick + (int32_t)(in > 0 ? in : 0);
    }
    return -1;
}

/* ---- drawing ---- */

static void put_rect(App *app, double x0, double y0, double x1, double y1, const char *color, const char *dash)
{
    char *a = pyfloat_repr(x0), *b = pyfloat_repr(y0), *c = pyfloat_repr(x1), *e = pyfloat_repr(y1);
    TKC(app->tk, app->canvas, "create", "rectangle", a, b, c, e, "-outline", color, "-width", "2", "-dash", dash,
        "-tags", "shot shot_box");
    free(a);
    free(b);
    free(c);
    free(e);
}

static void put_note(App *app, int line, const char *text)
{
    char y[32];
    snprintf(y, sizeof y, "%d", 6 + 16 * line);
    TKC(app->tk, app->canvas, "create", "text", "6", y, "-text", text, "-anchor", "nw", "-fill",
        theme_c(app->theme, "warn"), "-font", "Consolas 9 normal", "-tags", "shot shot_note");
}

/* The last entry of a track at or before tick t (a work keeps its place while the world is frozen between two of the
 * move's calls); NULL when the work is not alive on t. */
static const MovePreviewShotTick *track_at(const MovePreviewShot *s, int32_t t)
{
    if (t < s->first_tick || t > s->last_tick) return NULL;
    const MovePreviewShotTick *q = NULL;
    for (size_t k = 0; k < s->ticks.n && s->ticks.v[k].tick <= t; k++) q = &s->ticks.v[k];
    return q;
}

static const MovePreviewPos *fighter_at(const MovePreview *m, int32_t t)
{
    const MovePreviewPos *q = NULL;
    for (size_t k = 0; k < m->fighter_pos.n && m->fighter_pos.v[k].tick <= t; k++) q = &m->fighter_pos.v[k];
    return q;
}

/* One work on the canvas: its sprite and attack boxes with its origin at (px, py). */
static bool draw_part(App *app, const FdPlDatCharData *d, const MovePreviewShotTick *q, bool mirror, double px,
                      double py, double sx, double sy)
{
    AppShots *p = state(app);
    const CGFrame *fr = &d->rows.v[q->row];
    double bb[4];
    if (!app_canvas_sprite_at(app, fr, mirror, sx, sy, px, py, "shot shot_sprite", bb)) return false;
    ShotPart part = {bb[0], bb[1], bb[2], bb[3], q->row};
    static const char *const slots[2] = {"atck_box", "atck_box2"};
    FrameBox *fb = app_get_frame_box(app, q->box_no);
    for (int i = 0; i < 2; i++) {
        if (!tkc_var_get_bool(app->tk, app->var_show_layer[i])) continue; /* the atk and atk2 layer switches */
        HitBox *hb = NULL;
        app_resolve_box_for_slot(app, fb, slots[i], &hb);
        if (!hb || (hb->w == 0 && hb->h == 0)) continue;
        bool throw2 = i == 1 && (fb->atck_box2 & 0x8000);
        int64_t nx = mirror ? -hb->x : hb->x;
        double x0 = px + (double)(nx - hb->w) * sx, y0 = py + (double)(hb->y - hb->h) * sy;
        double x1 = px + (double)(nx + hb->w) * sx, y1 = py + (double)(hb->y + hb->h) * sy;
        put_rect(app, x0, y0, x1, y1, throw2 ? "#e040fb" : APP_BOX_COLORS[i].color, throw2 ? "7 3" : "");
        if (part.x0 > part.x1) {
            part.x0 = x0, part.y0 = y0, part.x1 = x1, part.y1 = y1;
        } else {
            part.x0 = fmin(part.x0, x0), part.y0 = fmin(part.y0, y0);
            part.x1 = fmax(part.x1, x1), part.y1 = fmax(part.y1, y1);
        }
    }
    if (part.x0 <= part.x1) VEC_PUSH(&p->parts, part);
    return true;
}

/* The works alive on tick t, against the fighter's place on tick `ref` drawn at (ox, oy). notes counts the lines of
 * text already on the canvas. */
static bool draw_tick(App *app, const MovePreview *m, const FdPlDatCharData *d, int32_t t, const MovePreviewPos *ref,
                      double ox, double oy, double sx, double sy, bool face_right, int *notes)
{
    AppShots *p = state(app);
    size_t alive = 0, no_place = 0, no_row = 0;
    bool same = face_right == (RUN_FIGHTER_DIR == 1);
    for (size_t i = 0; i < m->shots.n; i++) {
        const MovePreviewShotTick *q = track_at(&m->shots.v[i], t);
        if (!q) continue;
        alive++;
        if (q->row < 0 || (uint64_t)q->row >= d->rows.n) {
            no_row++;
            continue;
        }
        if (!ref || !ref->x_known || !ref->y_known || !q->x_known || !q->y_known || q->dir < 0) {
            no_place++;
            continue;
        }
        double dx = (double)(q->x - ref->x) / CONST_DOT_X_SCALE * (same ? 1.0 : -1.0);
        double dy = -(double)(q->y - ref->y) / CONST_DOT_Y_SCALE;
        bool mirror = (q->dir == RUN_FIGHTER_DIR) == same ? face_right : !face_right;
        if (!draw_part(app, d, q, mirror, ox + dx * sx, oy + dy * sy, sx, sy)) return false;
    }
    p->unplaced = no_place;
    char line[160];
    if (no_place) {
        snprintf(line, sizeof line, "%zu shot part%s alive, position not known%s", no_place, no_place == 1 ? "" : "s",
                 ref && ref->x_known && ref->y_known ? "" : " (the fighter's position on this tick is not known)");
        put_note(app, (*notes)++, line);
    }
    if (no_row) {
        snprintf(line, sizeof line, "%zu shot part%s alive with no animation set", no_row, no_row == 1 ? "" : "s");
        put_note(app, (*notes)++, line);
    }
    (void)alive;
    return true;
}

bool app_shots_draw(App *app, double ox, double oy, double sx, double sy, bool face_right)
{
    AppShots *p = state(app);
    p->parts.n = 0;
    p->unplaced = 0;
    p->tick = -1;
    if (!app->canvas || !app->char_data || !tkc_var_get_bool(app->tk, app->var_show_shots)) return true;
    if (!app_projectiles_move_has_shots(app)) return true;
    const FdPlDatCharData *d = NULL;
    FdPlDatCharData *tmp = NULL;
    const char *why = NULL;
    const MovePreview *m = app_shots_model(app, true, &d, &tmp, &why);
    int notes = 0;
    bool ok = true;
    if (!m) {
        char line[512];
        snprintf(line, sizeof line, "Shots: not drawn, the move is not modeled (%s)", why ? why : "no preview");
        put_note(app, notes++, line);
    } else {
        int32_t t = strip_frame_tick(app, m, d, app->current_frame_idx, app->current_tick_in_frame);
        p->tick = t;
        if (t < 0) put_note(app, notes++, "Shots: the run does not show this frame");
        else ok = draw_tick(app, m, d, t, fighter_at(m, t), ox, oy, sx, sy, face_right, &notes);
    }
    if (tmp) {
        frame_data_free(tmp);
        free(tmp);
    }
    return ok;
}

size_t app_shots_drawn(const App *app)
{
    return app->shots ? app->shots->parts.n : 0;
}

/* ---- the click ---- */

/* The first "anim" row of the entry e, else of the whole tree, with this state; NULL when there is none. */
static const SgItem *state_row(const App *app, const SgEntry *e, int64_t group, int64_t anim, const SgEntry **entry)
{
    for (size_t k = 0; e && k < e->items.n; k++) {
        const SgItem *it = e->items.v[k];
        if (strcmp(it->kind, "anim") || it->ref[0] != group || it->ref[1] != anim) continue;
        *entry = e;
        return it;
    }
    const SgTree *t = app->sg_tree;
    for (size_t f = 0; t && f < t->folders.n; f++) {
        const SgFolder *fo = t->folders.v[f];
        for (size_t i = 0; i < fo->entries.n; i++) {
            const SgEntry *x = fo->entries.v[i];
            for (size_t k = 0; k < x->items.n; k++) {
                const SgItem *it = x->items.v[k];
                if (strcmp(it->kind, "anim") || it->ref[0] != group || it->ref[1] != anim) continue;
                *entry = x;
                return it;
            }
        }
    }
    return NULL;
}

bool app_shots_click(App *app, double x, double y)
{
    AppShots *p = app->shots;
    if (!p || !app->move_tree) return false;
    int32_t row = -1;
    for (size_t i = p->parts.n; i-- > 0 && row < 0;) {
        const ShotPart *s = &p->parts.v[i];
        if (s->x0 <= x && x <= s->x1 && s->y0 <= y && y <= s->y1) row = s->row;
    }
    if (row < 0) return false;
    const FdPlDatCharData *d = NULL;
    FdPlDatCharData *tmp = NULL;
    const char *why = NULL;
    if (!app_shots_model(app, false, &d, &tmp, &why) || !d) return false;
    AppShotSeenVec own = {0};
    app_shots_row_owners(app, d, row, &own);
    if (tmp) {
        frame_data_free(tmp);
        free(tmp);
    }
    const SgEntry *cur = app_current_tree_entry(app), *e = NULL;
    const SgItem *it = NULL;
    for (size_t i = 0; i < own.n && !it; i++) it = state_row(app, cur, own.v[i].group, own.v[i].anim, &e);
    VEC_FREE(&own);
    if (!it) {
        app_set_status(app, "Shot part: the move tree has no row of the state it shows.");
        return true;
    }
    move_tree_view_goto(app->move_tree, e, it);
    return true;
}

void app_shots_free(App *app)
{
    AppShots *p = app->shots;
    if (!p) return;
    model_drop(p);
    VEC_FREE(&p->parts);
    free(p);
    app->shots = NULL;
}

void app_shots_forget_parts(App *app)
{
    if (!app->shots) return;
    app->shots->parts.n = 0;
    app->shots->unplaced = 0;
    app->shots->tick = -1;
}

bool app_shots_follow_ticks(App *app)
{
    return app->canvas && app->char_data && tkc_var_get_bool(app->tk, app->var_show_shots) &&
           app_projectiles_move_has_shots(app);
}

int32_t app_shots_tick(const App *app)
{
    return app->shots ? app->shots->tick : -1;
}
