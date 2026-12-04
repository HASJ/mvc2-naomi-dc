/* Suite app_shots: a move's shots on the Move workspace's canvas (app_shots.c), through the widgets, on the real data of
 * Iron Man (2e), Ryu (00), Cyclops (06), M. Bison (26), Marrow (16) and Anakaris (04), the root withdrawn. Shots are
 * drawn at the scale and turn their tracks hold and against the fighter's facing on the tick. The canvas items of shots
 * carry the tag "shot" and one of "shot_sprite", "shot_box", "shot_note". Each test puts back the move, the frame and
 * the Shots switch. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "app_test.h"
#include "constants.h"
#include "test.h"

void suite_app_shots(void);

#define R(...) (TKC(tk, __VA_ARGS__), tkc_result(tk))

/* Picks the first editor move of the Move list with this category (NULL: any) whose label contains `label`, as the
 * user does. */
static const EdMove *pick(App *app, const char *category, const char *label)
{
    for (size_t i = 0; i < app->move_dd.n; i++) {
        const AppMoveDdRow *r = &app->move_dd.v[i];
        if (strcmp(r->kind, "move") || !r->em) continue;
        const EdMove *em = r->em;
        if (category && strcmp(em->category ? em->category : "", category)) continue;
        if (label && !strstr(em->label ? em->label : "", label)) continue;
        choice_model_set_current(&app->cb_move, (int)i);
        app_on_move_selected(app);
        return em;
    }
    fprintf(stderr, "app_shots: no move %s / %s\n", category ? category : "*", label ? label : "*");
    CHECK(0);
    return NULL;
}

static size_t n_tagged(App *app, const char *tag)
{
    Tkc *tk = app->tk;
    TKC(tk, app->canvas, "find", "withtag", tag);
    StrList l = tkc_result_list(tk);
    size_t n = l.n;
    strlist_free(&l);
    return n;
}

/* The canvas's items as "type coords" lines, malloc'ed. */
static char *canvas_items(App *app)
{
    Tkc *tk = app->tk;
    StrBuf sb;
    sb_init(&sb);
    TKC(tk, app->canvas, "find", "all");
    StrList l = tkc_result_list(tk);
    for (size_t i = 0; i < l.n; i++) {
        sb_printf(&sb, "%s ", R(app->canvas, "type", l.v[i]));
        sb_printf(&sb, "%s ", R(app->canvas, "coords", l.v[i]));
        sb_printf(&sb, "%s\n", R(app->canvas, "itemcget", l.v[i], "-tags"));
    }
    strlist_free(&l);
    return sb_take(&sb);
}

/* The texts of the items tagged shot_note, one per line, malloc'ed. */
static char *notes(App *app)
{
    Tkc *tk = app->tk;
    StrBuf sb;
    sb_init(&sb);
    TKC(tk, app->canvas, "find", "withtag", "shot_note");
    StrList l = tkc_result_list(tk);
    for (size_t i = 0; i < l.n; i++) sb_printf(&sb, "%s\n", R(app->canvas, "itemcget", l.v[i], "-text"));
    strlist_free(&l);
    return sb_take(&sb);
}

static void set_shots(App *app, bool on)
{
    tkc_var_set(app->tk, app->var_show_shots, on ? "1" : "0");
    app_redraw_canvas(app);
}

/* Puts the cursor on strip frame idx, as a click on the strip does, and redraws. */
static void go_frame(App *app, int64_t idx)
{
    app->current_frame_idx = idx;
    app->current_tick_in_frame = 0;
    app_sync_frame_to_ui(app);
    app_redraw_canvas(app);
}

static bool same_rects(const AppBoxRects *a, const AppBoxRects *b)
{
    if (a->n != b->n) return false;
    for (size_t i = 0; i < a->n; i++)
        if (strcmp(a->v[i].slot, b->v[i].slot) || a->v[i].x0 != b->v[i].x0 || a->v[i].y0 != b->v[i].y0 ||
            a->v[i].x1 != b->v[i].x1 || a->v[i].y1 != b->v[i].y1)
            return false;
    return true;
}

/* Puts the cursor on tick `in` of strip frame idx, as the tick buttons do, and redraws. */
static void go_tick(App *app, int64_t idx, int64_t in)
{
    app->current_frame_idx = idx;
    app->current_tick_in_frame = in;
    app_sync_frame_to_ui(app);
    app_redraw_canvas(app);
}

/* The first strip frame and tick in it whose redraw draws preview tick t; false when none does. */
static bool find_tick(App *app, int32_t t, int64_t *idx, int64_t *in)
{
    size_t n = 0;
    CGFrame **frs = app_current_frames(app, &n);
    bool found = false;
    for (size_t i = 0; i < n && !found; i++) {
        int64_t dur = app_frame_dur(app, frs[i]);
        for (int64_t k = 0; k < (dur > 0 ? dur : 1) && !found; k++) {
            go_tick(app, (int64_t)i, k);
            if (app_shots_tick(app) == t) {
                *idx = (int64_t)i;
                *in = k;
                found = true;
            }
        }
    }
    free(frs);
    return found;
}

/* The first tick of a shot track, from first on, whose part has an attack box (frame box with a non-empty atck_box). */
static int32_t first_box_tick(App *app, const MovePreview *m, int32_t from)
{
    int32_t best = -1;
    for (size_t i = 0; i < m->shots.n; i++)
        for (size_t k = 0; k < m->shots.v[i].ticks.n; k++) {
            const MovePreviewShotTick *q = &m->shots.v[i].ticks.v[k];
            if (q->tick < from || q->box_no < 0) continue;
            HitBox *hb = NULL;
            app_resolve_box_for_slot(app, app_get_frame_box(app, q->box_no), "atck_box", &hb);
            if (hb && (hb->w || hb->h) && (best < 0 || q->tick < best)) best = q->tick;
        }
    return best;
}

/* Repulsor Blast (LP): four works of shl2e_01, the first from preview tick 14 (counted from 0). The strip frame and
 * tick that show the first shot's tick draw its sprite; the first tick on which a part has an attack box draws that box, in front of the fighter
 * (Face Right on: right of the origin) for a work facing as he does; with the switch off nothing of the shots is drawn;
 * the fighter's own box rects are the same either way. The canvas items are written to test_tmp()/app_shots_repulsor.txt. */
static void test_repulsor_blast_draws_its_shot_with_the_frame(void)
{
    App *app = app_test_shared_get(0x2e);
    CHECK(app != NULL);
    if (!app) return;
    Tkc *tk = app->tk;
    CHECK(pick(app, NULL, "Repulsor Blast") != NULL);
    CHECK(app_projectiles_move_has_shots(app));
    CHECK(tkc_var_get_bool(tk, app->var_face_right));
    go_frame(app, 0);
    const FdPlDatCharData *d = NULL;
    FdPlDatCharData *tmp = NULL;
    const char *why = NULL;
    const MovePreview *m = app_shots_model(app, false, &d, &tmp, &why);
    CHECK(m != NULL);
    int32_t first = INT32_MAX, boxed = -1;
    for (size_t i = 0; m && i < m->shots.n; i++)
        if (m->shots.v[i].first_tick < first) first = m->shots.v[i].first_tick;
    if (m) boxed = first_box_tick(app, m, first);
    if (tmp) {
        frame_data_free(tmp);
        free(tmp);
    }
    CHECK_INT_EQ(m ? m->shots.n : 0, 4);
    CHECK_INT_EQ(first, 14); /* a preview tick, counted from 0 (the Projectiles tab says 15) */
    CHECK(boxed >= first);
    int64_t idx = -1, in = 0;
    CHECK(find_tick(app, first, &idx, &in));
    CHECK(n_tagged(app, "shot_sprite") >= 1);
    CHECK(find_tick(app, boxed, &idx, &in));
    CHECK(n_tagged(app, "shot_sprite") >= 1);
    CHECK(n_tagged(app, "shot_box") >= 1);
    CHECK(app_shots_drawn(app) >= 1);
    /* in front of the fighter: the attack boxes' middles right of the origin (the first works face as he does) */
    TKC(tk, app->canvas, "find", "withtag", "shot_box");
    StrList boxes = tkc_result_list(tk);
    for (size_t i = 0; i < boxes.n; i++) {
        TKC(tk, app->canvas, "coords", boxes.v[i]);
        StrList c = tkc_result_list(tk);
        CHECK(c.n == 4);
        if (c.n == 4) CHECK((atof(c.v[0]) + atof(c.v[2])) / 2.0 > app->origin_px_x);
        strlist_free(&c);
    }
    strlist_free(&boxes);
    char *with = canvas_items(app);
    AppBoxRects on = {0};
    for (size_t i = 0; i < app->box_screen_rects.n; i++) VEC_PUSH(&on, app->box_screen_rects.v[i]);
    set_shots(app, false);
    CHECK_INT_EQ(n_tagged(app, "shot"), 0);
    CHECK(same_rects(&on, &app->box_screen_rects));
    char *without = canvas_items(app);
    char path[1024];
    snprintf(path, sizeof path, "%s/app_shots_repulsor.txt", test_tmp());
    FILE *f = fopen(path, "wb");
    if (f) {
        fprintf(f, "---- Repulsor Blast, strip frame %lld tick %lld (preview tick %d), Shots on ----\n%s"
                   "---- Shots off ----\n%s",
                (long long)idx, (long long)in, boxed, with, without);
        fclose(f);
    }
    free(with);
    free(without);
    VEC_FREE(&on);
    set_shots(app, true);
    /* a click on the shot's sprite, off the fighter's boxes, selects the tree row of the state it shows: a state of the
     * shot, not of the fighter's move */
    TKC(tk, app->canvas, "find", "withtag", "shot_sprite");
    StrList spr = tkc_result_list(tk);
    CHECK(spr.n >= 1);
    if (spr.n) {
        TKC(tk, app->canvas, "bbox", spr.v[0]);
        StrList bb = tkc_result_list(tk);
        double cx = 0, cy = 0;
        if (bb.n == 4) {
            cx = (atof(bb.v[0]) + atof(bb.v[2])) / 2.0;
            cy = atof(bb.v[1]) + 2.0; /* the top of the sprite, above the fighter's boxes */
        }
        strlist_free(&bb);
        const ActionEntry *before = app->current_action;
        app_on_canvas_lpress(app, cx, cy);
        app_on_canvas_lrelease(app);
        const SgEntry *e = NULL;
        const SgItem *it = NULL;
        CHECK(move_tree_view_selected(app->move_tree, &e, &it));
        CHECK(it != NULL && !strcmp(it->kind, "anim"));
        CHECK(app->current_action != before);
        if (it) fprintf(stderr, "app_shots: a click on Repulsor Blast's shot selected %s, state %llx:%llx\n",
                        e && e->name ? e->name : "?", (long long)it->ref[0], (long long)it->ref[1]);
    }
    strlist_free(&spr);
    go_frame(app, 0);
    app_test_shared_end();
}


/* The "shot" item of entry e for the file stem, and its index in e->items; NULL when e has none. */
static const SgItem *shot_item(const SgEntry *e, const char *stem, size_t *at)
{
    for (size_t i = 0; e && i < e->items.n; i++) {
        const SgItem *it = e->items.v[i];
        if (strcmp(it->kind, "shot") || strcmp(it->key ? it->key : "", stem)) continue;
        if (at) *at = i;
        return it;
    }
    return NULL;
}

/* Selects the row of item `it` of entry e in the move tree, as a click on it does. */
static void select_row(App *app, const SgEntry *e, const SgItem *it)
{
    CHECK(move_tree_view_goto(app->move_tree, e, it));
    tkc_update(app->tk);
}

/* The x of the middle of block i of the strip (the items tagged tag, in the order they were made); -1 without it. */
static double strip_block_x(App *app, const char *tag, size_t i)
{
    Tkc *tk = app->tk;
    TKC(tk, app->timeline, "find", "withtag", tag);
    StrList l = tkc_result_list(tk);
    double x = -1.0;
    if (i < l.n) {
        TKC(tk, app->timeline, "coords", l.v[i]);
        StrList c = tkc_result_list(tk);
        if (c.n == 4) x = (atof(c.v[0]) + atof(c.v[2])) / 2.0;
        strlist_free(&c);
    }
    strlist_free(&l);
    return x;
}

static size_t n_strip_tagged(App *app, const char *tag)
{
    Tkc *tk = app->tk;
    TKC(tk, app->timeline, "find", "withtag", tag);
    StrList l = tkc_result_list(tk);
    size_t n = l.n;
    strlist_free(&l);
    return n;
}

/* Shinkuu Hadouken (Ryu): its entry has one shot row for shl00_01 (and one for pls00_01, its flash), before its fx rows.
 * Selecting it gives a strip of ticks 73 to 147, counted from 1 as the Projectiles tab counts (preview ticks 72 to 146); a click on a block in the middle draws 13 parts or fewer, each placed, with their attack boxes, and the
 * fighter while the move lasts; Frame > and the first-frame button move the cursor on the ticks; a click on a part selects
 * a row of group 25. */
static void test_shinkuu_hadouken_s_shot_row_plays_its_beam(void)
{
    App *app = app_test_shared_get(0x00);
    CHECK(app != NULL);
    if (!app) return;
    Tkc *tk = app->tk;
    CHECK(pick(app, NULL, "Shinkuu Hadouken") != NULL);
    const SgEntry *e = app_current_tree_entry(app);
    CHECK(e != NULL && e->name && strstr(e->name, "Shinkuu Hadouken"));
    size_t at = 0, n_shots = 0, first_fx = SIZE_MAX;
    const SgItem *row = shot_item(e, "shl00_01", &at);
    CHECK(row != NULL);
    for (size_t i = 0; e && i < e->items.n; i++) {
        n_shots += !strcmp(e->items.v[i]->kind, "shot") && !strcmp(e->items.v[i]->key, "shl00_01");
        if (first_fx == SIZE_MAX && e->items.v[i]->effect) first_fx = i;
    }
    CHECK_INT_EQ(n_shots, 1);
    CHECK(first_fx != SIZE_MAX && at < first_fx);
    if (!row || !app->move_tree) {
        app_test_shared_end();
        return;
    }
    const char *iid = move_tree_view_find_item(app->move_tree, row);
    CHECK(iid != NULL);
    if (iid) CHECK(strncmp(R(move_tree_view_view(app->move_tree), "item", iid, "-text"), "shot  shl00_01", 14) == 0);
    select_row(app, e, row);
    CHECK(app_shots_row_active(app));
    AppShotRow r = {0};
    CHECK(app_shots_row_ticks(app, &r, NULL));
    CHECK_INT_EQ(r.first + 1, 73);
    CHECK_INT_EQ(r.last + 1, 147);
    CHECK_INT_EQ(r.cur, r.first);
    tkc_update(tk);
    app_refresh_timeline(app); /* at the strip's width now that the window has settled */
    CHECK_INT_EQ(n_strip_tagged(app, "shot_tick"), 75);
    {
        TKC(tk, app->timeline, "find", "withtag", "shot_tick_label");
        StrList l = tkc_result_list(tk);
        CHECK(l.n >= 1);
        if (l.n) CHECK_STR_EQ(R(app->timeline, "itemcget", l.v[0], "-text"), "73");
        strlist_free(&l);
    }
    CHECK_INT_EQ(app_shots_tick(app) + 1, 73);
    if (r.total > r.first) CHECK(n_tagged(app, "shot_fighter") == 1);
    CHECK_INT_EQ(app->box_screen_rects.n, 0); /* nothing on the canvas is editable */
    /* a click on the strip's block of tick 110 */
    app_on_timeline_click(app, strip_block_x(app, "shot_tick", 110 - 73));
    CHECK_INT_EQ(app_shots_tick(app) + 1, 110);
    size_t parts = n_tagged(app, "shot_sprite");
    CHECK(parts >= 1 && parts <= 13);
    CHECK(app_shots_drawn(app) >= 1 && app_shots_drawn(app) <= 13);
    CHECK(n_tagged(app, "shot_box") >= 1);
    char *nt = notes(app);
    CHECK(!strstr(nt, "position not known"));
    fprintf(stderr, "app_shots: Shinkuu Hadouken's shot row, tick 110 of %d..%d (move %d ticks; counted from 1): %zu sprites, %zu boxes, "
                    "notes:\n%s", r.first + 1, r.last + 1, r.total, parts, n_tagged(app, "shot_box"), nt);
    free(nt);
    char *items = canvas_items(app);
    char path[1024];
    snprintf(path, sizeof path, "%s/app_shots_shinkuu_row.txt", test_tmp());
    FILE *f = fopen(path, "wb");
    if (f) {
        fprintf(f, "---- Shinkuu Hadouken, shot row shl00_01, tick 110 ----\n%s", items);
        fclose(f);
    }
    free(items);
    /* the transport moves on the ticks */
    app_next_frame(app);
    CHECK_INT_EQ(app_shots_tick(app) + 1, 111);
    app_first_frame(app);
    CHECK_INT_EQ(app_shots_tick(app) + 1, 73);
    app_last_frame(app);
    CHECK_INT_EQ(app_shots_tick(app) + 1, 147);
    if (r.total <= r.last) {
        CHECK_INT_EQ(n_tagged(app, "shot_fighter"), 0); /* after the move's end the shot plays on alone */
        nt = notes(app);
        CHECK(strstr(nt, "The move ended") != NULL);
        free(nt);
    }
    /* a click on each part of the beam on tick 110 selects a state row of the move's entry (the head shows 22:04, a row
     * the walk lists; the parts the shot's code sets show group 25), and the strip is the frames' again */
    app_on_timeline_click(app, strip_block_x(app, "shot_tick", 110 - 73));
    size_t n_spr = n_tagged(app, "shot_sprite"), on_entry = 0, in_25 = 0;
    for (size_t k = 0; k < n_spr; k++) {
        select_row(app, e, row);
        app_on_timeline_click(app, strip_block_x(app, "shot_tick", 110 - 73));
        TKC(tk, app->canvas, "find", "withtag", "shot_sprite");
        StrList spr = tkc_result_list(tk);
        if (k >= spr.n) {
            strlist_free(&spr);
            break;
        }
        TKC(tk, app->canvas, "bbox", spr.v[k]);
        StrList bb = tkc_result_list(tk);
        double cx = 0, cy = 0;
        if (bb.n == 4) {
            cx = (atof(bb.v[0]) + atof(bb.v[2])) / 2.0;
            cy = (atof(bb.v[1]) + atof(bb.v[3])) / 2.0;
        }
        strlist_free(&bb);
        strlist_free(&spr);
        app_on_canvas_lpress(app, cx, cy);
        app_on_canvas_lrelease(app);
        tkc_update(tk);
        const SgEntry *se = NULL;
        const SgItem *si = NULL;
        if (!move_tree_view_selected(app->move_tree, &se, &si) || !si || strcmp(si->kind, "anim")) continue;
        on_entry += se == e;
        in_25 += si->ref[0] == 25;
        CHECK(!app_shots_row_active(app));
    }
    fprintf(stderr, "app_shots: clicks on Shinkuu Hadouken's %zu parts on tick 110: %zu on its entry's rows, %zu of group 25\n",
            n_spr, on_entry, in_25);
    CHECK(n_spr >= 1 && on_entry == n_spr);
    CHECK(in_25 >= 1);
    go_frame(app, 0);
    app_test_shared_end();
}

/* A shot the run loses keeps its row, and the canvas says how long the run followed each lost work and why. The run no
 * longer loses Cyclops's Optic Blast (LP) (it follows every work of shl06_01 to "freed", as `shot_coverage 06` lists), so
 * the lost path is tested on a constructed track: the cached preview this row reads is changed to say the run lost every
 * work of shl06_01 on its last tick, with a reason of the form the runner writes. What the test proves is the row's
 * wording, its one line per lost work (four at most) and the count of the rest, whatever the runner follows. */
static void test_a_lost_shot_keeps_its_row_and_says_why(void)
{
    App *app = app_test_shared_get(0x06);
    CHECK(app != NULL);
    if (!app) return;
    CHECK(pick(app, "Specials", "Optic Blast (LP)") != NULL);
    const SgEntry *e = app_current_tree_entry(app);
    const SgItem *row = shot_item(e, "shl06_01", NULL);
    CHECK(row != NULL);
    if (!row || !app->move_tree) {
        app_test_shared_end();
        return;
    }
    select_row(app, e, row);
    CHECK(app_shots_row_active(app));
    char *before = notes(app); /* as the runner leaves it: for information only, nothing of this shot is lost today */
    fprintf(stderr, "app_shots: Optic Blast (LP)'s shot row before the forced loss says:\n%s", before);
    free(before);
    const FdPlDatCharData *d = NULL;
    FdPlDatCharData *tmp = NULL;
    const char *why = NULL;
    MovePreview *m = (MovePreview *)app_shots_model(app, false, &d, &tmp, &why); /* the cache's own copy, no window open */
    CHECK(m != NULL);
    size_t works = 0;
    for (size_t i = 0; m && i < m->shots.n; i++) {
        MovePreviewShot *t = &m->shots.v[i];
        if (!t->stem || strcmp(t->stem, "shl06_01")) continue;
        t->end = RR_SHOT_LOST;
        t->why = "shl06_01_set: the run holds no value for `ew->some_field` (s_pl06.c:1)";
        works++;
    }
    CHECK(works >= 1);
    app_redraw_canvas(app);
    char *nt = notes(app);
    CHECK(strstr(nt, "The run lost a work of this shot after following it") != NULL);
    CHECK(strstr(nt, "shl06_01_set: the run holds no value for `ew->some_field` (s_pl06.c:1)") != NULL);
    /* one line per lost work up to four, then the count of the rest */
    size_t lines = 0;
    for (const char *at = nt; (at = strstr(at, "The run lost a work of this shot")) != NULL; at++) lines++;
    CHECK_INT_EQ(lines, works < 4 ? works : 4);
    char more[48];
    snprintf(more, sizeof more, "... and %zu more lost works", works - 4);
    CHECK(works <= 4 ? strstr(nt, "more lost works") == NULL : strstr(nt, more) != NULL);
    fprintf(stderr, "app_shots: Optic Blast (LP)'s shot row, %zu works forced lost, says:\n%s", works, nt);
    free(nt);
    go_frame(app, 0);
    app_test_shared_end();
}
/* A move without shots: the canvas is the same with the switch on and off, and no preview is built. */
static void test_a_move_without_shots_draws_what_it_did(void)
{
    App *app = app_test_shared_get(0x00);
    CHECK(app != NULL);
    if (!app) return;
    CHECK(pick(app, "Normals", NULL) != NULL);
    CHECK(!app_projectiles_move_has_shots(app));
    int builds = app_projectiles_preview_builds(app);
    set_shots(app, false);
    char *off = canvas_items(app);
    set_shots(app, true);
    char *on = canvas_items(app);
    CHECK_STR_EQ(on, off);
    CHECK_INT_EQ(n_tagged(app, "shot"), 0);
    CHECK_INT_EQ(app_projectiles_preview_builds(app), builds);
    free(off);
    free(on);
    app_test_shared_end();
}

/* ---- scale, turn and facing as the game draws them (src/disp.c:540-562, src/sprite.c:590-678, src/hit.c:236-258) ---- */

/* The canvas's dot scales, as app_canvas.c's aspect_scales reads the zoom and 4:3 switches. */
static void canvas_scales(App *app, double *sx, double *sy)
{
    int64_t z = 0;
    if (!tkc_var_get_int(app->tk, app->var_zoom, &z) || !z) z = 3;
    if (z < 1) z = 1;
    *sx = (double)z;
    *sy = tkc_var_get_bool(app->tk, app->var_aspect_43) ? (double)z * (CONST_DOT_Y_SCALE / CONST_DOT_X_SCALE) : (double)z;
}

/* The fighter's last place at or before preview tick t; NULL before the first. */
static const MovePreviewPos *fighter_on(const MovePreview *m, int32_t t)
{
    const MovePreviewPos *q = NULL;
    for (size_t k = 0; k < m->fighter_pos.n && m->fighter_pos.v[k].tick <= t; k++) q = &m->fighter_pos.v[k];
    return q;
}

/* The entry of track s for preview tick t (the last at or before it); NULL when s is not alive on t. */
static const MovePreviewShotTick *shot_on(const MovePreviewShot *s, int32_t t)
{
    if (t < s->first_tick || t > s->last_tick) return NULL;
    const MovePreviewShotTick *q = NULL;
    for (size_t k = 0; k < s->ticks.n && s->ticks.v[k].tick <= t; k++) q = &s->ticks.v[k];
    return q;
}

/* The attack box (slot atck_box) of q's frame box; NULL when it has none. */
static HitBox *atck_of(App *app, const MovePreviewShotTick *q)
{
    if (q->box_no < 0) return NULL;
    HitBox *hb = NULL;
    app_resolve_box_for_slot(app, app_get_frame_box(app, q->box_no), "atck_box", &hb);
    return hb && (hb->w || hb->h) ? hb : NULL;
}

/* Where the test expects q's attack box on the canvas: the part's origin from the fighter's place ref (facing fdir) as
 * the run holds them, its box x and w times scale.x, y and h times scale.y (hit.c:236-258), x mirrored with the part. */
static void expect_atck(App *app, const MovePreviewPos *ref, int fdir, const MovePreviewShotTick *q, const HitBox *hb,
                        double kx, double ky, double out[4])
{
    double sx, sy;
    canvas_scales(app, &sx, &sy);
    bool face_right = tkc_var_get_bool(app->tk, app->var_face_right);
    bool same = face_right == (fdir == 1);
    double px = app->origin_px_x + (double)(q->x - ref->x) / CONST_DOT_X_SCALE * (same ? 1.0 : -1.0) * sx;
    double py = app->origin_px_y - (double)(q->y - ref->y) / CONST_DOT_Y_SCALE * sy;
    bool mirror = q->dir == fdir ? face_right : !face_right;
    double nx = (double)(mirror ? -hb->x : hb->x) * kx, w = fabs((double)hb->w * kx);
    double ny = (double)hb->y * ky, h = fabs((double)hb->h * ky);
    out[0] = px + (nx - w) * sx, out[1] = py + (ny - h) * sy, out[2] = px + (nx + w) * sx, out[3] = py + (ny + h) * sy;
}

/* Whether a shot_box item has the rectangle r (to 0.01). */
static bool has_box(App *app, const double r[4])
{
    Tkc *tk = app->tk;
    TKC(tk, app->canvas, "find", "withtag", "shot_box");
    StrList l = tkc_result_list(tk);
    bool found = false;
    for (size_t i = 0; i < l.n && !found; i++) {
        TKC(tk, app->canvas, "coords", l.v[i]);
        StrList c = tkc_result_list(tk);
        found = c.n == 4 && fabs(atof(c.v[0]) - r[0]) < 0.01 && fabs(atof(c.v[1]) - r[1]) < 0.01 &&
                fabs(atof(c.v[2]) - r[2]) < 0.01 && fabs(atof(c.v[3]) - r[3]) < 0.01;
        strlist_free(&c);
    }
    strlist_free(&l);
    return found;
}

/* The shot_sprite items' images: width and height, up to cap. */
static size_t shot_image_sizes(App *app, int (*wh)[2], size_t cap)
{
    Tkc *tk = app->tk;
    TKC(tk, app->canvas, "find", "withtag", "shot_sprite");
    StrList l = tkc_result_list(tk);
    size_t n = 0;
    for (size_t i = 0; i < l.n && n < cap; i++, n++) {
        char *img = util_xstrdup(R(app->canvas, "itemcget", l.v[i], "-image"));
        wh[n][0] = atoi(R("image", "width", img));
        wh[n][1] = atoi(R("image", "height", img));
        free(img);
    }
    strlist_free(&l);
    return n;
}

/* The plain picture of frame row `row` (no flip, no SPR_PRM): its width and height in dots; false when it has none. */
static bool plain_size(App *app, const FdPlDatCharData *d, int32_t row, double *w, double *h)
{
    PlImage img = {0};
    if (!app_render_sprite(app->pl_archive, d->rows.v[row].spr, app->palette_idx, false, NULL, app->form_idx, &img))
        return false;
    *w = (double)img.width;
    *h = (double)img.height;
    pl_image_free(&img);
    return true;
}

/* The model of the current move, its row table released by the caller with drop_model. */
static const MovePreview *model_of(App *app, const FdPlDatCharData **d, FdPlDatCharData **tmp)
{
    const char *why = NULL;
    const MovePreview *m = app_shots_model(app, true, d, tmp, &why);
    if (!m) fprintf(stderr, "app_shots: no model: %s\n", why ? why : "-");
    return m;
}

static void drop_model(FdPlDatCharData *tmp)
{
    if (!tmp) return;
    frame_data_free(tmp);
    free(tmp);
}

/* M. Bison's Psycho Explosion (26): its shl26_00 work holds scale 1.25 (src/shl26_00.c:549-550) on every tick. On a
 * tick of its shot row with an attack box, the part's image is 1.25 times the plain picture (times the frame's SPR_PRM
 * size and the canvas's zoom), its attack box is 1.25 times as wide and tall and 1.25 times as far from its origin, no
 * note says a part was drawn at scale 1, and a second redraw of the tick makes no new image. */
static void test_psycho_explosion_draws_its_shot_at_its_scale(void)
{
    App *app = app_test_shared_get(0x26);
    CHECK(app != NULL);
    if (!app) return;
    CHECK(pick(app, "Hypers", "Psycho Explosion") != NULL);
    const SgEntry *e = app_current_tree_entry(app);
    const SgItem *row = shot_item(e, "shl26_00", NULL);
    CHECK(row != NULL);
    if (!row || !app->move_tree) {
        app_test_shared_end();
        return;
    }
    select_row(app, e, row);
    CHECK(app_shots_row_active(app));
    AppShotRow r = {0};
    CHECK(app_shots_row_ticks(app, &r, NULL));
    const FdPlDatCharData *d = NULL;
    FdPlDatCharData *tmp = NULL;
    const MovePreview *m = model_of(app, &d, &tmp);
    CHECK(m != NULL);
    const MovePreviewShotTick *q = NULL;
    size_t tracks = 0;
    for (size_t i = 0; m && i < m->shots.n; i++) {
        const MovePreviewShot *s = &m->shots.v[i];
        if (!s->stem || strcmp(s->stem, "shl26_00")) continue;
        tracks++;
        for (size_t k = 0; k < s->ticks.n && !q; k++) {
            const MovePreviewShotTick *c = &s->ticks.v[k];
            if (c->row >= 0 && c->x_known && c->y_known && c->dir >= 0 && c->scale_x_known && c->scale_y_known &&
                c->scale_x == 1.25f && c->scale_y == 1.25f && c->rot_known && !(c->rot & 0xffff) && atck_of(app, c))
                q = c;
        }
    }
    CHECK_INT_EQ(tracks, 1);
    CHECK(q != NULL);
    if (!m || !q) {
        drop_model(tmp);
        go_frame(app, 0);
        app_test_shared_end();
        return;
    }
    CHECK(app_shots_row_move(app, SHOT_ROW_SET, q->tick));
    CHECK_INT_EQ(app_shots_tick(app), q->tick);
    const MovePreviewPos *ref = fighter_on(m, r.first);
    CHECK(ref != NULL && ref->x_known && ref->y_known && ref->dir >= 0);
    double sx, sy;
    canvas_scales(app, &sx, &sy);
    /* the image: 1.25 times the plain picture */
    int wh[8][2];
    size_t n = shot_image_sizes(app, wh, 8);
    CHECK_INT_EQ(n, 1);
    double pw = 0, ph = 0;
    CHECK(plain_size(app, d, q->row, &pw, &ph));
    int64_t prm[6];
    double zx = 1.0, zy = 1.0;
    if (app_canvas_frame_prm(app, &d->rows.v[q->row], prm)) zx = (double)prm[0] / 1000.0, zy = (double)prm[1] / 1000.0;
    double ew = pw * 1.25 * zx * sx, eh = ph * 1.25 * zy * sy;
    if (n) {
        CHECK(fabs(wh[0][0] - ew) <= 2.0 && fabs(wh[0][1] - eh) <= 2.0); /* whole pixels: floor and ceil of the edges */
        CHECK(fabs(wh[0][0] - pw * zx * sx) > 1.0); /* not the size it had at scale 1 */
    }
    /* the attack box: scaled by 1.25 about the part's origin, and not where scale 1 put it */
    HitBox *hb = atck_of(app, q);
    double at[4] = {0}, at1[4] = {0};
    if (ref && hb) {
        expect_atck(app, ref, ref->dir, q, hb, 1.25, 1.25, at);
        expect_atck(app, ref, ref->dir, q, hb, 1.0, 1.0, at1);
        CHECK(has_box(app, at));
        CHECK(!has_box(app, at1));
    }
    char *nt = notes(app);
    CHECK(!strstr(nt, "drawn at scale 1"));
    fprintf(stderr,
            "app_shots: Psycho Explosion shl26_00 tick %d (row %d): image %dx%d, plain %.0fx%.0f, expected %.2fx%.2f; "
            "atck box %.2f %.2f %.2f %.2f (scale 1: %.2f %.2f %.2f %.2f); notes:\n%s",
            q->tick, q->row, n ? wh[0][0] : -1, n ? wh[0][1] : -1, pw, ph, ew, eh, at[0], at[1], at[2], at[3], at1[0],
            at1[1], at1[2], at1[3], nt);
    free(nt);
    /* a second redraw of the same tick reuses the image */
    size_t built = app_canvas_xform_builds();
    app_redraw_canvas(app);
    CHECK_INT_EQ(app_canvas_xform_builds(), built);
    CHECK_INT_EQ(n_tagged(app, "shot_sprite"), 1);
    drop_model(tmp);
    go_frame(app, 0);
    app_test_shared_end();
}

/* Marrow's Bone-merang (HP) (16): its bone flies turned by rot[2] 0xee00 (src/shl16_00.c:108; the survey of 2026-12-03
 * found turned ticks only in moves of characters 11, 14, 16, 1f and 3a). On the strip frame that shows the tick of the
 * first part whose turn (rot[2] plus its frame's SPR_PRM angle) is not 0 and whose turn centre is known, an image has
 * the size of the part's plain picture turned by that angle (the bounding box of the picture turned in the screen's
 * pixels: DOT_X and DOT_Y differ), which the unturned picture does not have. */
static void test_bone_merang_draws_its_turned_shot(void)
{
    App *app = app_test_shared_get(0x16);
    CHECK(app != NULL);
    if (!app) return;
    CHECK(pick(app, "Specials", "Bone-merang (HP)") != NULL);
    const FdPlDatCharData *d = NULL;
    FdPlDatCharData *tmp = NULL;
    const MovePreview *m = model_of(app, &d, &tmp);
    CHECK(m != NULL);
    const MovePreviewShotTick *q = NULL;
    const char *stem = NULL;
    uint32_t turn = 0;
    for (size_t i = 0; m && i < m->shots.n && !q; i++) {
        const MovePreviewShot *s = &m->shots.v[i];
        for (size_t k = 0; s->stem && k < s->ticks.n && !q; k++) {
            const MovePreviewShotTick *c = &s->ticks.v[k];
            if (c->row < 0 || !c->x_known || !c->y_known || c->dir < 0 || !c->scale_x_known || !c->scale_y_known ||
                !c->rot_known || !c->rot_ofs_known || c->scale_x == 0.0f || c->scale_y == 0.0f)
                continue;
            int64_t prm[6];
            bool own = app_canvas_frame_prm(app, &d->rows.v[c->row], prm);
            uint32_t a = ((uint32_t)c->rot + (own ? (uint32_t)prm[2] : 0u)) & 0xffffu;
            if (a) q = c, turn = a, stem = s->stem;
        }
    }
    CHECK(q != NULL);
    if (!m || !q) {
        drop_model(tmp);
        go_frame(app, 0);
        app_test_shared_end();
        return;
    }
    /* the move tree's Bone-merang entry holds LP and HP: a click on its shl16_00 row picks LP, whose bone is not
     * turned (src/shl16_00.c:91-110). The strip of HP shows the tick. */
    int64_t idx = -1, in = 0;
    CHECK(find_tick(app, q->tick, &idx, &in));
    CHECK_INT_EQ(app_shots_tick(app), q->tick);
    double sx, sy;
    canvas_scales(app, &sx, &sy);
    double pw = 0, ph = 0;
    CHECK(plain_size(app, d, q->row, &pw, &ph));
    int64_t prm[6];
    double a = q->scale_x, b = q->scale_y;
    if (app_canvas_frame_prm(app, &d->rows.v[q->row], prm)) a *= (double)prm[0] / 1000.0, b *= (double)prm[1] / 1000.0;
    double th = (double)turn * (6.283185307179586 / 65536.0), c = fabs(cos(th)), s = fabs(sin(th));
    double rx = CONST_DOT_Y_SCALE / CONST_DOT_X_SCALE;
    double ew = sx * (c * fabs(a) * pw + s * rx * fabs(b) * ph), eh = sy * (s / rx * fabs(a) * pw + c * fabs(b) * ph);
    int wh[16][2];
    size_t n = shot_image_sizes(app, wh, 16), hit = 0;
    for (size_t i = 0; i < n; i++) hit += fabs(wh[i][0] - ew) <= 2.0 && fabs(wh[i][1] - eh) <= 2.0;
    CHECK(hit >= 1);
    CHECK(fabs(ew - fabs(a) * pw * sx) > 2.0 || fabs(eh - fabs(b) * ph * sy) > 2.0); /* the turn changes the size */
    char *nt = notes(app);
    CHECK(!strstr(nt, "no turn known") || strstr(nt, ", 0 with no turn known"));
    fprintf(stderr, "app_shots: Bone-merang (HP) %s tick %d (row %d) turn 0x%04x scale %g,%g: %zu images, %zu of %.2fx%.2f "
                    "(plain %.0fx%.0f); notes:\n%s",
            stem, q->tick, q->row, (unsigned)turn, q->scale_x, q->scale_y, n, hit, ew, eh, pw, ph, nt);
    free(nt);
    drop_model(tmp);
    /* the entry holds LP and HP and a pick of it opens LP: a click on its shot row keeps HP picked, and the row plays
     * HP's turned bone (src/shl16_00.c:91-110 turns only HP's) */
    char *vk = util_xstrdup(app->current_version_key ? app->current_version_key : "");
    char st[32];
    snprintf(st, sizeof st, "%s", stem);
    int32_t qt = q->tick;
    const SgEntry *e = app_current_tree_entry(app);
    const SgItem *row = shot_item(e, st, NULL);
    CHECK(e != NULL && row != NULL);
    if (e && row && app->move_tree) {
        select_row(app, e, row);
        CHECK(app_shots_row_active(app));
        CHECK_STR_EQ(app->current_version_key ? app->current_version_key : "", vk);
        d = NULL, tmp = NULL;
        m = model_of(app, &d, &tmp);
        const MovePreviewShotTick *t2 = NULL;
        for (size_t i = 0; m && i < m->shots.n && !t2; i++)
            if (m->shots.v[i].stem && !strcmp(m->shots.v[i].stem, st)) t2 = shot_on(&m->shots.v[i], qt);
        CHECK(t2 != NULL && t2->rot_known && (t2->rot & 0xffff) != 0);
        drop_model(tmp);
    }
    free(vk);
    go_frame(app, 0);
    app_test_shared_end();
}
/* Where the test expects the fighter's sprite of the shot row on tick t: against his place ref on the row's first tick
 * (facing rdir), at his place `at` on t, mirrored against the first tick's picture when his disp_dir there (adir) is not
 * rdir; the sprite as app_canvas.c's sprite_entry renders it (the frame's SPR_PRM record applied). Its top left. */
static bool expect_fighter(App *app, const MovePreviewPos *ref, int rdir, const MovePreviewPos *at, int adir,
                           const CGFrame *fr, double out[2])
{
    double sx, sy;
    canvas_scales(app, &sx, &sy);
    bool face_right = tkc_var_get_bool(app->tk, app->var_face_right);
    bool same = face_right == (rdir == 1), flip = adir == rdir ? face_right : !face_right;
    const int64_t *prm = fr->zoom >= 0 && (uint64_t)fr->zoom < app->char_data->spr_prm.n
                             ? app->char_data->spr_prm.v[fr->zoom].row
                             : NULL;
    PlImage img = {0};
    if (!app_render_sprite(app->pl_archive, fr->spr, app->palette_idx, flip, prm, app->form_idx, &img)) return false;
    double px = app->origin_px_x + (double)(at->x - ref->x) / CONST_DOT_X_SCALE * (same ? 1.0 : -1.0) * sx;
    double py = app->origin_px_y - (double)(at->y - ref->y) / CONST_DOT_Y_SCALE * sy;
    out[0] = px - img.origin_x * sx;
    out[1] = py - img.origin_y * sy;
    pl_image_free(&img);
    return true;
}

/* Anakaris's Pharaoh Illusion (04): the run turns the fighter (disp_dir 0) for most of the move. Its two shl04_05 works
 * are mirror twins about him, so the boxes alone do not tell a facing apart: on a strip frame whose tick has him at
 * disp_dir 0, each part's attack box is where his facing on that tick puts it. On the shl04_05 shot row the picture is
 * placed against him on the shot's first tick, facing as he does then (disp_dir 0): on a later tick of the move on
 * which he stands elsewhere or faces otherwise, his sprite is where that facing puts it and not where disp_dir 1 would,
 * and no note says his facing is not known. */
static void test_pharaoh_illusion_places_its_shots_by_the_fighter_s_facing(void)
{
    App *app = app_test_shared_get(0x04);
    CHECK(app != NULL);
    if (!app) return;
    CHECK(pick(app, "Hypers", "Pharaoh Illusion") != NULL);
    CHECK(tkc_var_get_bool(app->tk, app->var_face_right));
    const FdPlDatCharData *d = NULL;
    FdPlDatCharData *tmp = NULL;
    const MovePreview *m = model_of(app, &d, &tmp);
    CHECK(m != NULL);
    /* the strip: the first tick with the fighter at disp_dir 0 and a placed shl04_05 part with an attack box */
    int32_t t = -1;
    for (int32_t k = 0; m && k < m->total && t < 0; k++) {
        const MovePreviewPos *f = fighter_on(m, k);
        if (!f || f->dir != 0 || !f->x_known || !f->y_known) continue;
        for (size_t i = 0; i < m->shots.n && t < 0; i++) {
            const MovePreviewShot *s = &m->shots.v[i];
            const MovePreviewShotTick *q = s->stem && !strcmp(s->stem, "shl04_05") ? shot_on(s, k) : NULL;
            if (q && q->row >= 0 && q->x_known && q->y_known && q->dir >= 0 && q->scale_x_known && q->scale_y_known &&
                q->scale_x != 0.0f && q->scale_y != 0.0f && q->rot_known && atck_of(app, q))
                t = k;
        }
    }
    CHECK(t >= 0);
    int64_t idx = -1, in = 0;
    bool shown = t >= 0 && find_tick(app, t, &idx, &in);
    CHECK(shown);
    size_t checked = 0;
    for (size_t i = 0; shown && i < m->shots.n; i++) {
        const MovePreviewShot *s = &m->shots.v[i];
        const MovePreviewShotTick *q = s->stem && !strcmp(s->stem, "shl04_05") ? shot_on(s, t) : NULL;
        HitBox *hb = q ? atck_of(app, q) : NULL;
        if (!hb || q->row < 0 || !q->x_known || !q->y_known || q->dir < 0 || !q->scale_x_known || !q->scale_y_known ||
            q->scale_x == 0.0f || q->scale_y == 0.0f || !q->rot_known)
            continue;
        double now[4];
        expect_atck(app, fighter_on(m, t), 0, q, hb, q->scale_x, q->scale_y, now);
        CHECK(has_box(app, now));
        checked++;
    }
    CHECK(checked >= 1);
    char *nt = notes(app);
    CHECK(!strstr(nt, "facing on this tick is not known"));
    free(nt);
    /* the shot row: the fighter's sprite on a tick he has moved or turned since the shot's first tick */
    const SgEntry *e = app_current_tree_entry(app);
    const SgItem *row = shot_item(e, "shl04_05", NULL);
    CHECK(row != NULL);
    if (row && app->move_tree && m) {
        /* a click on a row may build the model anew: fetch it again */
        drop_model(tmp);
        tmp = NULL;
        const EdMove *em = app->current_editor_move;
        select_row(app, e, row);
        CHECK(app->current_editor_move == em); /* the entry holds this move alone */
        CHECK(app_shots_row_active(app));
        AppShotRow r = {0};
        CHECK(app_shots_row_ticks(app, &r, NULL));
        m = model_of(app, &d, &tmp);
        CHECK(m != NULL);
        const MovePreviewPos *ref = m ? fighter_on(m, r.first) : NULL;
        CHECK(ref != NULL && ref->x_known && ref->y_known);
        if (ref) CHECK_INT_EQ(ref->dir, 0);
        int32_t u = -1;
        for (int32_t k = r.first; ref && k < m->total && k <= r.last && u < 0; k++) {
            const MovePreviewPos *at = fighter_on(m, k);
            const MovePreviewSpan *sk = move_preview_at(m, k);
            if (at && at->x_known && at->y_known && at->dir >= 0 && sk && sk->frame.spr >= 0 &&
                (at->x != ref->x || at->dir != ref->dir))
                u = k;
        }
        CHECK(u >= 0);
        if (u >= 0) {
            CHECK(app_shots_row_move(app, SHOT_ROW_SET, u));
            const MovePreviewPos *at = fighter_on(m, u);
            const MovePreviewSpan *sp = move_preview_at(m, u);
            double now[2] = {0}, old[2] = {0};
            CHECK(expect_fighter(app, ref, ref->dir, at, at->dir, &sp->frame, now));
            CHECK(expect_fighter(app, ref, 1, at, 1, &sp->frame, old));
            TKC(app->tk, app->canvas, "find", "withtag", "shot_fighter");
            StrList l = tkc_result_list(app->tk);
            CHECK_INT_EQ(l.n, 1);
            double cx = 0, cy = 0;
            if (l.n) {
                TKC(app->tk, app->canvas, "coords", l.v[0]);
                StrList c = tkc_result_list(app->tk);
                if (c.n == 2) cx = atof(c.v[0]), cy = atof(c.v[1]);
                strlist_free(&c);
            }
            strlist_free(&l);
            CHECK(fabs(cx - now[0]) < 0.01 && fabs(cy - now[1]) < 0.01);
            CHECK(fabs(cx - old[0]) > 0.5);
            nt = notes(app);
            CHECK(!strstr(nt, "facing") || !strstr(nt, "not known"));
            fprintf(stderr, "app_shots: Pharaoh Illusion shot row from tick %d (fighter x %.1f dir %d): tick %d fighter x "
                            "%.1f dir %d drawn at %.2f,%.2f, expected %.2f,%.2f (as disp_dir 1: %.2f,%.2f); notes:\n%s",
                    r.first, ref->x, ref->dir, u, at->x, at->dir, cx, cy, now[0], now[1], old[0], old[1], nt);
            free(nt);
        }
    }
    drop_model(tmp);
    go_frame(app, 0);
    app_test_shared_end();
}

void suite_app_shots(void)
{
    test_psycho_explosion_draws_its_shot_at_its_scale();
    test_bone_merang_draws_its_turned_shot();
    test_pharaoh_illusion_places_its_shots_by_the_fighter_s_facing();
    test_a_move_without_shots_draws_what_it_did();
    test_repulsor_blast_draws_its_shot_with_the_frame();
    test_shinkuu_hadouken_s_shot_row_plays_its_beam();
    test_a_lost_shot_keeps_its_row_and_says_why();
    app_test_shared_close();
}
