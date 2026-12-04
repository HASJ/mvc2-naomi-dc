/* Suite app_move_preview_shots: the "Preview whole move" window of a move that spawns shots (app_move_preview.c: the
 * stage, the Boxes and Shots switches, the lanes under the strip, the status line) and of a move that spawns none (it
 * keeps what it showed before), through the widgets, on Guile (02) and Ryu (00) loaded by the shared editor on a withdrawn
 * root. The window is found by walking the Tk tree (a toplevel of the root, its canvases and switches), so the checks use
 * what the user sees; the expectations come from the move's preview model (app_move_preview_model_of), which the window
 * is drawn from. Each test closes the window it opened and puts back the move. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "app_test.h"
#include "test.h"

void suite_app_move_preview_shots(void);

#define R(...) (TKC(tk, __VA_ARGS__), tkc_result(tk))

/* Picks the first editor move of the Move list whose label contains `label`, as the user does. */
static const EdMove *pick(App *app, const char *label)
{
    for (size_t i = 0; i < app->move_dd.n; i++) {
        const AppMoveDdRow *r = &app->move_dd.v[i];
        if (strcmp(r->kind, "move") || !r->em) continue;
        const EdMove *em = r->em;
        if (!strstr(em->label ? em->label : "", label)) continue;
        choice_model_set_current(&app->cb_move, (int)i);
        app_on_move_selected(app);
        return em;
    }
    fprintf(stderr, "app_move_preview_shots: no move %s\n", label);
    CHECK(0);
    return NULL;
}

/* The widgets of the open preview window. */
typedef struct {
    char win[128], stage[160], strip[160], status[160], shots[160], boxes[160];
} Win;

static void walk(App *app, const char *w, Win *out)
{
    Tkc *tk = app->tk;
    TKC(tk, "winfo", "children", w);
    StrList ch = tkc_result_list(tk);
    for (size_t i = 0; i < ch.n; i++) {
        const char *cls = R("winfo", "class", ch.v[i]);
        if (!strcmp(cls, "Canvas")) {
            if (!out->stage[0]) snprintf(out->stage, sizeof out->stage, "%s", ch.v[i]);
            else if (!out->strip[0]) snprintf(out->strip, sizeof out->strip, "%s", ch.v[i]);
        } else if (!strcmp(cls, "TLabel") && !out->status[0] && strstr(R(ch.v[i], "cget", "-text"), "Tick ")) {
            snprintf(out->status, sizeof out->status, "%s", ch.v[i]);
        } else if (!strcmp(cls, "TCheckbutton")) {
            const char *text = R(ch.v[i], "cget", "-text");
            if (!strcmp(text, "Shots")) snprintf(out->shots, sizeof out->shots, "%s", ch.v[i]);
            if (!strcmp(text, "Boxes")) snprintf(out->boxes, sizeof out->boxes, "%s", ch.v[i]);
        }
        walk(app, ch.v[i], out);
    }
    strlist_free(&ch);
}

/* The preview window of the root; false when none is open. */
static bool find_window(App *app, Win *out)
{
    Tkc *tk = app->tk;
    memset(out, 0, sizeof *out);
    TKC(tk, "winfo", "children", ".");
    StrList ch = tkc_result_list(tk);
    for (size_t i = 0; i < ch.n && !out->win[0]; i++)
        if (!strcmp(R("winfo", "class", ch.v[i]), "Toplevel")) {
            Win w = {0};
            snprintf(w.win, sizeof w.win, "%s", ch.v[i]);
            walk(app, ch.v[i], &w);
            if (w.stage[0] && w.strip[0]) *out = w;
        }
    strlist_free(&ch);
    return out->win[0] != 0;
}

/* The status line's text, malloc'ed. */
static char *status_text(App *app, const Win *w)
{
    Tkc *tk = app->tk;
    return util_xstrdup(R(w->status, "cget", "-text"));
}

static size_t count_tag(App *app, const char *canvas, const char *tag)
{
    Tkc *tk = app->tk;
    TKC(tk, canvas, "find", "withtag", tag);
    StrList l = tkc_result_list(tk);
    size_t n = l.n;
    strlist_free(&l);
    return n;
}

/* The items of a canvas, in order, as "type coords tags" lines, malloc'ed. fill and outline too, for the comparison. */
static char *dump_canvas(App *app, const char *canvas)
{
    Tkc *tk = app->tk;
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "canvas %s x ", R(canvas, "cget", "-width")); /* R's result is valid until the next command */
    sb_printf(&sb, "%s\n", R(canvas, "cget", "-height"));
    TKC(tk, canvas, "find", "all");
    StrList l = tkc_result_list(tk);
    for (size_t i = 0; i < l.n; i++) {
        const char *type = R(canvas, "type", l.v[i]);
        sb_printf(&sb, "%s ", type);
        sb_printf(&sb, "%s ", R(canvas, "coords", l.v[i]));
        sb_printf(&sb, "tags=%s", R(canvas, "itemcget", l.v[i], "-tags"));
        if (!strcmp(type, "rectangle") || !strcmp(type, "line"))
            sb_printf(&sb, " fill=%s", R(canvas, "itemcget", l.v[i], "-fill"));
        if (!strcmp(type, "rectangle")) sb_printf(&sb, " outline=%s", R(canvas, "itemcget", l.v[i], "-outline"));
        sb_putc(&sb, '\n');
    }
    strlist_free(&l);
    return sb_take(&sb);
}

static double strip_w(App *app, const Win *w)
{
    Tkc *tk = app->tk;
    int n = atoi(R("winfo", "width", w->strip));
    return n > 1 ? n : 760;
}

/* The first and last x of item i of the items tagged `tag`, in the order they were made; false when there is none. */
static bool item_x(App *app, const char *canvas, const char *tag, size_t i, double *x0, double *x1)
{
    Tkc *tk = app->tk;
    TKC(tk, canvas, "find", "withtag", tag);
    StrList l = tkc_result_list(tk);
    bool ok = false;
    if (i < l.n) {
        TKC(tk, canvas, "coords", l.v[i]);
        StrList c = tkc_result_list(tk);
        if (c.n >= 4) {
            *x0 = atof(c.v[0]);
            *x1 = atof(c.v[2]);
            ok = true;
        }
        strlist_free(&c);
    }
    strlist_free(&l);
    return ok;
}

/* The text of the label of lane i, malloc'ed ("" when none). */
static char *lane_label(App *app, const Win *w, size_t i)
{
    Tkc *tk = app->tk;
    char tag[32];
    snprintf(tag, sizeof tag, "lane%zu", i);
    TKC(tk, w->strip, "find", "withtag", tag);
    StrList l = tkc_result_list(tk);
    char *text = util_xstrdup("");
    for (size_t k = 0; k < l.n; k++) {
        if (strcmp(R(w->strip, "type", l.v[k]), "text")) continue;
        free(text);
        text = util_xstrdup(R(w->strip, "itemcget", l.v[k], "-text"));
    }
    strlist_free(&l);
    return text;
}

static int32_t model_end(const MovePreview *m)
{
    int32_t end = m->total;
    for (size_t i = 0; i < m->shots.n; i++)
        if (m->shots.v[i].last_tick + 1 > end) end = m->shots.v[i].last_tick + 1;
    return end;
}

/* How many tracks the model has alive on a tick, counted from the spans alone. */
static int model_alive(const MovePreview *m, int32_t t)
{
    int n = 0;
    for (size_t i = 0; i < m->shots.n; i++) n += t >= m->shots.v[i].first_tick && t <= m->shots.v[i].last_tick;
    return n;
}

static bool open_preview(App *app, Win *w)
{
    Tkc *tk = app->tk;
    TKC(tk, app->btn_preview_move, "invoke");
    CHECK(app_move_preview_total(app) > 0);
    CHECK(find_window(app, w));
    return app_move_preview_total(app) > 0 && w->win[0];
}

/* A move that spawns shots (Guile's Sonic Boom, Ryu's Shinkuu Hadouken): the window has the stage and the lanes. */
static void check_shot_window(App *app, const char *label)
{
    Tkc *tk = app->tk;
    CHECK(pick(app, label) != NULL);
    const EdMove *em = app->current_editor_move;
    Win w;
    if (!open_preview(app, &w)) return;
    const MovePreview *m = app_move_preview_model_of(app, em);
    CHECK(m != NULL);
    if (!m) {
        app_close_move_preview(app);
        return;
    }
    CHECK(m->shots.n >= 1);
    int32_t end = model_end(m);
    double sw = strip_w(app, &w);
    fprintf(stderr, "app_move_preview_shots: %s: total %d, end %d, %zu shot tracks, anchor %d\n", label, m->total, end,
            m->shots.n, m->shots_anchor);
    for (size_t i = 0; i < m->shots.n; i++) {
        const MovePreviewShot *s = &m->shots.v[i];
        fprintf(stderr, "  track %zu: %s ticks %d..%d end %d why %s\n", i, s->stem, s->first_tick, s->last_tick, (int)s->end,
                s->why ? s->why : "-");
    }
    /* the stage: the ground, the screen's two edges, the attacker */
    CHECK_INT_EQ(app->move_preview != NULL, 1);
    app_move_preview_seek(app, 0);
    CHECK_INT_EQ(count_tag(app, w.stage, "stage_ground"), 1);
    CHECK_INT_EQ(count_tag(app, w.stage, "stage_edge"), 2);
    CHECK_INT_EQ(count_tag(app, w.stage, "stage_fighter"), 1);
    /* the lanes: one per track (up to the 40 drawn), from the spawn tick to the last, labelled with how it ended */
    size_t lanes = m->shots.n < 40 ? m->shots.n : 40;
    CHECK_INT_EQ(count_tag(app, w.strip, "lane"), lanes);
    CHECK_INT_EQ(count_tag(app, w.strip, "lane_label"), lanes);
    for (size_t i = 0; i < lanes; i++) {
        const MovePreviewShot *s = &m->shots.v[i];
        double x0 = 0, x1 = 0;
        CHECK(item_x(app, w.strip, "lane", i, &x0, &x1));
        CHECK(fabs(x0 - (double)s->first_tick * sw / end) < 0.01);
        CHECK(fabs(x1 - (double)(s->last_tick + 1) * sw / end) < 0.01);
        char *label_text = lane_label(app, &w, i);
        const char *want = s->end == RR_SHOT_FREED ? "freed" : s->end == RR_SHOT_LEFT_SCREEN ? "left screen" :
                           s->end == RR_SHOT_LOST ? "lost: " : s->end == RR_SHOT_CUT ? "cut" : "run ended";
        const char *colon = strstr(label_text, ": ");
        CHECK(colon != NULL && !strncmp(colon + 2, want, strlen(want)));
        CHECK(!strncmp(label_text, s->stem, strlen(s->stem)));
        fprintf(stderr, "  lane %zu label: %s\n", i, label_text);
        free(label_text);
    }
    /* the line where the move itself ends */
    double mx0 = 0, mx1 = 0;
    CHECK(item_x(app, w.strip, "move_end", 0, &mx0, &mx1));
    CHECK(fabs(mx0 - (double)m->total * sw / end) < 0.01);
    /* the strip runs to the last tick of the longest track */
    CHECK_INT_EQ(app_move_preview_total(app), m->total);
    app_move_preview_seek(app, 9999);
    CHECK_INT_EQ(app_move_preview_tick(app), end - 1);
    /* the status line says how many shots are alive on each tick, counted from the tracks */
    for (int32_t t = 0; t < end; t += (end > 60 ? end / 30 : 1)) {
        app_move_preview_seek(app, t);
        char *st = status_text(app, &w);
        char want[48];
        snprintf(want, sizeof want, "Shots alive: %d", model_alive(m, t));
        CHECK(strstr(st, want) != NULL);
        char tick[48];
        snprintf(tick, sizeof tick, "Tick %d / %d", t + 1, end);
        CHECK(strstr(st, tick) != NULL);
        CHECK(t < m->total || strstr(st, "Move ended") != NULL);
        free(st);
    }
    /* on a tick where the model places a shot, its sprite or boxes are on the stage; the Boxes switch adds the boxes */
    int32_t placed = -1;
    for (int32_t t = 0; t < end && placed < 0; t++)
        for (size_t i = 0; i < m->shots.n; i++) {
            const MovePreviewShot *s = &m->shots.v[i];
            if (t < s->first_tick || t > s->last_tick) continue;
            const MovePreviewShotTick *q = NULL;
            for (size_t k = 0; k < s->ticks.n && s->ticks.v[k].tick <= t; k++) q = &s->ticks.v[k];
            if (q && q->x_known && q->y_known && q->dir >= 0 && q->row >= 0) {
                placed = t;
                break;
            }
        }
    fprintf(stderr, "  first tick with a placed shot: %d\n", placed);
    if (placed >= 0) {
        app_move_preview_seek(app, placed);
        size_t spr = count_tag(app, w.stage, "shot_sprite"), names = count_tag(app, w.stage, "shot_name");
        CHECK(spr + names >= 1);
        size_t boxes_off = count_tag(app, w.stage, "shot_box");
        CHECK(w.boxes[0] != 0);
        if (w.boxes[0]) TKC(tk, w.boxes, "invoke");
        size_t boxes_on = count_tag(app, w.stage, "shot_box");
        fprintf(stderr, "  tick %d: %zu sprites, %zu names, boxes off %zu on %zu\n", placed, spr, names, boxes_off, boxes_on);
        CHECK(boxes_on >= boxes_off);
        if (w.boxes[0]) TKC(tk, w.boxes, "invoke");
        CHECK_INT_EQ(count_tag(app, w.stage, "shot_box"), boxes_off);
        /* the Shots switch off hides the shots and the lanes (the attacker and the move's end stay), on brings them back */
        CHECK(w.shots[0] != 0);
        if (w.shots[0]) TKC(tk, w.shots, "invoke");
        CHECK_INT_EQ(count_tag(app, w.stage, "shot"), 0);
        CHECK_INT_EQ(count_tag(app, w.stage, "stage_fighter"), 1);
        CHECK_INT_EQ(count_tag(app, w.strip, "lane"), 0);
        CHECK_INT_EQ(count_tag(app, w.strip, "lane_label"), 0);
        CHECK_INT_EQ(count_tag(app, w.strip, "move_end"), 1);
        char *st = status_text(app, &w);
        CHECK(strstr(st, "Shots alive") == NULL);
        free(st);
        if (w.shots[0]) TKC(tk, w.shots, "invoke");
        CHECK_INT_EQ(count_tag(app, w.strip, "lane"), lanes);
        CHECK_INT_EQ(count_tag(app, w.stage, "shot_sprite"), spr);
    }
    app_close_move_preview(app);
    CHECK_INT_EQ(app_move_preview_total(app), 0);
}

static void test_guile_sonic_boom_has_the_stage_and_its_lanes(void)
{
    App *app = app_test_shared_get(0x02);
    CHECK(app != NULL);
    if (!app) return;
    check_shot_window(app, "Sonic Boom");
    app_test_shared_end();
}

static void test_ryu_shinkuu_hadouken_has_the_stage_and_its_lanes(void)
{
    App *app = app_test_shared_get(0x00);
    CHECK(app != NULL);
    if (!app) return;
    check_shot_window(app, "Shinkuu Hadouken");
    app_test_shared_end();
}

/* A move that spawns no shot keeps the window it had: the stage canvas 760 x 310 with the one fighter image, the strip 760
 * x 36 with one block per span and one band per countdown and nothing under it, the status line as before. The items of
 * both canvases at ticks 0, the middle and the last, and the status lines, are written to
 * test_tmp()/app_move_preview_shots_plain.txt: the same test on the tree before this stage wrote the same file
 * (compared by hand, see the report). */
static void test_a_move_without_shots_keeps_its_window(void)
{
    App *app = app_test_shared_get(0x02);
    CHECK(app != NULL);
    if (!app) return;
    Tkc *tk = app->tk;
    CHECK(pick(app, "Forward Heavy Punch") != NULL);
    const EdMove *em = app->current_editor_move;
    Win w;
    if (!open_preview(app, &w)) {
        app_test_shared_end();
        return;
    }
    const MovePreview *m = app_move_preview_model_of(app, em);
    CHECK(m != NULL);
    if (m) {
        CHECK(m->shots.n == 0);
        CHECK(w.shots[0] == 0 && w.boxes[0] == 0); /* no switches */
        CHECK_STR_EQ(R(w.stage, "cget", "-height"), "310");
        CHECK_STR_EQ(R(w.strip, "cget", "-height"), "36");
        CHECK_INT_EQ(count_tag(app, w.strip, "lane"), 0);
        CHECK_INT_EQ(count_tag(app, w.strip, "move_end"), 0);
        CHECK_INT_EQ(count_tag(app, w.stage, "stage"), 0);
        CHECK_INT_EQ(model_end(m), m->total);
        StrBuf out;
        sb_init(&out);
        int64_t ticks[3] = {0, m->total / 2, m->total - 1};
        for (int k = 0; k < 3; k++) {
            app_move_preview_seek(app, ticks[k]);
            char *st = status_text(app, &w);
            CHECK(strstr(st, "Shots alive") == NULL);
            char *a = dump_canvas(app, w.stage), *b = dump_canvas(app, w.strip);
            sb_printf(&out, "---- tick %lld of %d ----\nstatus: %s\n-- stage --\n%s-- strip --\n%s", (long long)ticks[k],
                      m->total, st, a, b);
            free(st);
            free(a);
            free(b);
        }
        char path[1024];
        snprintf(path, sizeof path, "%s/app_move_preview_shots_plain.txt", test_tmp());
        FILE *f = fopen(path, "wb");
        if (f) {
            fputs(out.s, f);
            fclose(f);
        }
        sb_free(&out);
        CHECK_INT_EQ(count_tag(app, w.strip, "cursor"), 1);
    }
    app_close_move_preview(app);
    app_test_shared_end();
}

/* Cyclops's Optic Blast (LP): the run loses both works of shl06_01 and does not know where they stand. The window never
 * draws them at a guessed place: the stage has no sprite of them, a note names them with "position not known", their lanes
 * are hatched over the ticks without a position and end with "lost: <reason>". */
static void test_a_shot_whose_position_is_not_known_is_never_drawn_at_a_guess(void)
{
    App *app = app_test_shared_get(0x06);
    CHECK(app != NULL);
    if (!app) return;
    CHECK(pick(app, "Optic Blast (LP)") != NULL);
    const EdMove *em = app->current_editor_move;
    Win w;
    if (!open_preview(app, &w)) {
        app_test_shared_end();
        return;
    }
    const MovePreview *m = app_move_preview_model_of(app, em);
    CHECK(m != NULL && m->shots.n >= 1);
    if (m && m->shots.n >= 1) {
        double sw = strip_w(app, &w);
        int32_t end = model_end(m);
        size_t unknown_ticks = 0, lost = 0, checked = 0;
        for (size_t i = 0; i < m->shots.n && i < 40; i++) {
            const MovePreviewShot *s = &m->shots.v[i];
            lost += s->end == RR_SHOT_LOST;
            char *label_text = lane_label(app, &w, i);
            if (s->end == RR_SHOT_LOST) CHECK(strstr(label_text, ": lost: ") != NULL);
            free(label_text);
            for (int32_t t = s->first_tick; t <= s->last_tick; t++) {
                const MovePreviewShotTick *q = NULL;
                for (size_t k = 0; k < s->ticks.n && s->ticks.v[k].tick <= t; k++) q = &s->ticks.v[k];
                if (!q || (q->x_known && q->y_known && q->dir >= 0)) continue;
                unknown_ticks++;
                /* a hatched stretch of this lane covers the tick */
                char tag[32];
                snprintf(tag, sizeof tag, "lane%zu", i);
                Tkc *tk = app->tk;
                TKC(tk, w.strip, "find", "withtag", "lane_unknown");
                StrList l = tkc_result_list(tk);
                bool covered = false;
                double x = ((double)t + 0.5) * sw / end;
                for (size_t k = 0; k < l.n && !covered; k++) {
                    TKC(tk, w.strip, "gettags", l.v[k]);
                    StrList tg = tkc_result_list(tk);
                    bool mine = false;
                    for (size_t j = 0; j < tg.n; j++) mine |= !strcmp(tg.v[j], tag);
                    strlist_free(&tg);
                    if (!mine) continue;
                    TKC(tk, w.strip, "coords", l.v[k]);
                    StrList c = tkc_result_list(tk);
                    covered = c.n >= 4 && atof(c.v[0]) <= x && x <= atof(c.v[2]);
                    strlist_free(&c);
                }
                strlist_free(&l);
                CHECK(covered);
                /* on that tick the stage draws nothing of this track at a place, and says so */
                if (checked++ < 3) {
                    app_move_preview_seek(app, t);
                    char *items = dump_canvas(app, w.stage);
                    CHECK(strstr(items, "shot_note") != NULL);
                    free(items);
                    TKC(tk, w.stage, "find", "withtag", "shot_note");
                    StrList notes = tkc_result_list(tk);
                    bool says = false;
                    for (size_t j = 0; j < notes.n; j++) {
                        const char *text = R(w.stage, "itemcget", notes.v[j], "-text");
                        says |= strstr(text, "position not known") != NULL && s->stem && strstr(text, s->stem) != NULL;
                    }
                    strlist_free(&notes);
                    CHECK(says);
                }
            }
        }
        fprintf(stderr, "app_move_preview_shots: Optic Blast (LP): %zu tracks, %zu lost, %zu ticks without a known position\n",
                m->shots.n, lost, unknown_ticks);
        CHECK(unknown_ticks >= 1);
        CHECK(count_tag(app, w.strip, "lane_hatch") >= 1);
    }
    app_close_move_preview(app);
    app_test_shared_end();
}

void suite_app_move_preview_shots(void)
{
    test_a_shot_whose_position_is_not_known_is_never_drawn_at_a_guess();
    test_a_move_without_shots_keeps_its_window();
    test_guile_sonic_boom_has_the_stage_and_its_lanes();
    test_ryu_shinkuu_hadouken_has_the_stage_and_its_lanes();
    app_test_shared_close();
}
