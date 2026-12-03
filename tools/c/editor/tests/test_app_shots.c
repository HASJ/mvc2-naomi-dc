/* Suite app_shots: a move's shots on the Move workspace's canvas (app_shots.c), through the widgets, on the real data of
 * Iron Man (2e), Ryu (00) and Cyclops (06), the root withdrawn. The canvas items of shots carry the tag "shot" and one
 * of "shot_sprite", "shot_box", "shot_note". Each test puts back the move, the frame and the Shots switch. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "app_test.h"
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

/* Optic Blast (LP) (Cyclops): the run loses both works of shl06_01 after one tick. The row is there all the same, and
 * the canvas says how long the run followed each and why. */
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
    char *nt = notes(app);
    CHECK(strstr(nt, "The run lost a work of this shot after following it") != NULL);
    CHECK(strstr(nt, "shl06_01_") != NULL); /* the track's why names the routine and the line */
    fprintf(stderr, "app_shots: Optic Blast (LP)'s shot row says:\n%s", nt);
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

void suite_app_shots(void)
{
    test_a_move_without_shots_draws_what_it_did();
    test_repulsor_blast_draws_its_shot_with_the_frame();
    test_shinkuu_hadouken_s_shot_row_plays_its_beam();
    test_a_lost_shot_keeps_its_row_and_says_why();
    app_test_shared_close();
}
