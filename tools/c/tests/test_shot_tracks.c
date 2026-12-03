/* Shot tracks (stage 1 of the projectiles view): the preview model of a move holds one track per shot it spawns, on the
 * preview's tick clock, and the fighter's position after each pass. Ryu's Shinkuu Hadouken (a hyper with a flash in the
 * middle) has shots; his first modeled normal has none. Shots that outlive the move go on in the tail; Hyper Grav,
 * which has its own tail, does not get the general one. With the fighter at its round-start x, the
 * Shinkuu Hadouken beam has a horizontal position on every tick. Cyclops's beams (Super Optic Blast, Optic Sweep,
 * Mega Optic Blast) and Morrigan's Finishing Shower each have a shot followed to its free with its animation rows, and
 * none of their shots is lost for a reason the runner now models. So do Gambit's Kinetic Card (its copy macro, and a
 * Sint8 local that wraps), Sonic Boom of character 21 (a loop on a Sint8 local) and Stand MP of character 35
 * (SHL35_04_LW over EF_WK( w )->work). Iron Man's Smart Bomb (shl33_02: a struct view over spd and acc, an inert
 * burst_set) has every one of its works followed to its free. */
#include "move_preview.h"
#include "routine_run_effects.h"
#include "editor_data.h"
#include "calc_core.h"
#include "test.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

void suite_shot_tracks(void);

typedef struct {
    CharSourceData cd;
    McCatalog *cat;
    EdMoves moves;
    FdPlDatCharData data;
} StRows;

static bool rows_open(StRows *g, int id)
{
    char *err = NULL;
    memset(g, 0, sizeof *g);
    calc_root_set(test_root());
    bool loaded = c_data_load_character(test_root(), id, &g->cd, &err);
    CHECK(loaded);
    free(err);
    err = NULL;
    if (!loaded) return false;
    char *od = move_catalog_override_dir(test_root());
    g->cat = move_catalog_build_catalog(test_root(), id, NULL, true, NULL, od, &err);
    free(od);
    CHECK(g->cat != NULL);
    free(err);
    err = NULL;
    if (!g->cat) { c_data_free(&g->cd); return false; }
    bool built = editor_data_build_editor_moves(test_root(), id, &g->cd, g->cat, NULL, NULL, &g->moves, &err);
    CHECK(built);
    free(err);
    frame_data_from_char_data(id, &g->cd, &g->data);
    return built;
}

static void rows_close(StRows *g)
{
    frame_data_free(&g->data);
    editor_data_moves_free(&g->moves);
    if (g->cat) move_catalog_catalog_free(g->cat);
    c_data_free(&g->cd);
}

static const EdMove *rows_find(const StRows *g, const char *category, const char *label_prefix)
{
    for (size_t i = 0; i < g->moves.n; i++)
        if (!strcmp(g->moves.v[i].category, category) &&
            !strncmp(g->moves.v[i].label, label_prefix, strlen(label_prefix))) return &g->moves.v[i];
    return NULL;
}

static MovePreviewStatus build_row(const StRows *g, const EdMove *m, MovePreview *p)
{
    char *reason = NULL;
    MovePreviewStatus st = move_preview_build_editor_status(test_root(), test_root(), &g->data, m, p, &reason);
    if (reason && st != MOVE_PREVIEW_MODELED) fprintf(stderr, "shot_tracks: %s %s: %s\n", m->category, m->label, reason);
    free(reason);
    return st;
}

/* (a) and (c): Shinkuu Hadouken is modeled, has shots, and every track is well formed and closed. */
static void test_shinkuu(const StRows *g)
{
    const EdMove *m = rows_find(g, "Hypers", "Shinkuu Hadouken");
    CHECK(m != NULL);
    if (!m) return;
    MovePreview p = {0};
    MovePreviewStatus status = build_row(g, m, &p);
    CHECK_INT_EQ(status, MOVE_PREVIEW_MODELED);
    CHECK(p.shots.n >= 1);
    for (size_t i = 0; i < p.shots.n; i++) {
        const MovePreviewShot *s = &p.shots.v[i];
        /* Ryu's own files: the beam (shl00_01) and its pls00_01 effect, which the plan's PLS lists also track. */
        CHECK(s->stem && (!strncmp(s->stem, "shl00_", 6) || !strncmp(s->stem, "pls00_", 6)));
        CHECK(s->ticks.n >= 1);
        if (!s->ticks.n) continue;
        CHECK(s->first_tick >= 0 && s->first_tick < p.total + p.tail);
        CHECK(s->first_tick == s->ticks.v[0].tick);
        CHECK(s->last_tick == s->ticks.v[s->ticks.n - 1].tick);
        for (size_t k = 1; k < s->ticks.n; k++) CHECK(s->ticks.v[k].tick > s->ticks.v[k - 1].tick);
        CHECK((s->end == RR_SHOT_LOST) == (s->why != NULL && s->why[0] != 0));
    }
    CHECK(p.fighter_pos.n >= 1 && p.fighter_pos.n <= (size_t)p.total);
    for (size_t k = 1; k < p.fighter_pos.n; k++) CHECK(p.fighter_pos.v[k].tick > p.fighter_pos.v[k - 1].tick);
    /* (c) the tail: no track is left open, and a track that outlives the move is in the tail. */
    for (size_t i = 0; i < p.shots.n; i++) {
        CHECK(p.shots.v[i].end != RR_SHOT_OPEN);
        CHECK(p.shots.v[i].last_tick < p.total + RRX_TAIL_LIMIT);
        if (p.shots.v[i].end == RR_SHOT_CUT) CHECK_INT_EQ(p.shots.v[i].last_tick, p.total + RRX_TAIL_LIMIT - 1);
    }
    CHECK(p.tail >= 0 && p.tail <= RRX_TAIL_LIMIT);
    move_preview_free(&p);
}

/* (e) the anchored shots run: Shinkuu Hadouken's shots are placed from a fighter at its round-start x, the fighter's
 * first position is that x (pl_data_tbl.c:150-152), and a projectile followed to its end has x on every tick. */
static void test_anchor(const StRows *g)
{
    const EdMove *m = rows_find(g, "Hypers", "Shinkuu Hadouken");
    CHECK(m != NULL);
    if (!m) return;
    MovePreview p = {0};
    CHECK_INT_EQ(build_row(g, m, &p), MOVE_PREVIEW_MODELED);
    if (p.shots_anchor != MOVE_PREVIEW_SHOTS_ANCHORED)
        fprintf(stderr, "shot_tracks: Shinkuu Hadouken anchor %d: %s\n", p.shots_anchor,
                p.shots_anchor_why ? p.shots_anchor_why : "-");
    CHECK_INT_EQ(p.shots_anchor, MOVE_PREVIEW_SHOTS_ANCHORED);
    CHECK(p.fighter_pos.n >= 1);
    if (p.fighter_pos.n) {
        CHECK(p.fighter_pos.v[0].x_known);
        CHECK(fabsf(fabsf(p.fighter_pos.v[0].x) - 128.0f * 1.6666666f) <= 0.01f);
    }
    bool whole = false;
    for (size_t i = 0; i < p.shots.n && !whole; i++) {
        const MovePreviewShot *s = &p.shots.v[i];
        if (!s->stem || strncmp(s->stem, "shl00_", 6) || s->end == RR_SHOT_LOST || !s->ticks.n) continue;
        bool all = true;
        for (size_t k = 0; k < s->ticks.n; k++) all = all && s->ticks.v[k].x_known;
        whole = all;
    }
    CHECK(whole);
    move_preview_free(&p);
}

/* (d) Magneto's Hyper Grav has its own tail, so the general one must not run: no track carries its mark. */
static void test_grav(const StRows *g)
{
    const EdMove *m = rows_find(g, "Specials", "Hyper Grav");
    CHECK(m != NULL);
    if (!m) return;
    MovePreview q = {0};
    CHECK_INT_EQ(build_row(g, m, &q), MOVE_PREVIEW_MODELED);
    CHECK_INT_EQ(q.grav.present, 1);
    for (size_t i = 0; i < q.shots.n; i++) CHECK(q.shots.v[i].end != RR_SHOT_CUT);
    move_preview_free(&q);
}

/* (b) the first modeled move of category "Normals": no shot at all. */
static void test_normal(const StRows *g)
{
    bool found = false;
    for (size_t i = 0; i < g->moves.n && !found; i++) {
        const EdMove *m = &g->moves.v[i];
        if (strcmp(m->category, "Normals")) continue;
        MovePreview q = {0};
        char *reason = NULL;
        MovePreviewStatus st = move_preview_build_editor_status(test_root(), test_root(), &g->data, m, &q, &reason);
        free(reason);
        if (st == MOVE_PREVIEW_MODELED) {
            found = true;
            CHECK_INT_EQ(q.shots.n, 0);
            CHECK_INT_EQ(q.tail, 0);
        }
        move_preview_free(&q);
    }
    CHECK(found);
}

/* A move's tracks of the files stem_prefix names: at least one is followed to its free with an animation row on every
 * tick, and none is lost for any of the reasons in gone (substrings, NULL-terminated), which the run now models. */
static void test_followed(const StRows *g, const char *category, const char *label, const char *stem_prefix,
                          const char *const *gone)
{
    const EdMove *m = rows_find(g, category, label);
    CHECK(m != NULL);
    if (!m) return;
    MovePreview p = {0};
    CHECK_INT_EQ(build_row(g, m, &p), MOVE_PREVIEW_MODELED);
    bool freed = false;
    for (size_t i = 0; i < p.shots.n; i++) {
        const MovePreviewShot *s = &p.shots.v[i];
        if (!s->stem || strncmp(s->stem, stem_prefix, strlen(stem_prefix))) continue;
        for (const char *const *r = gone; *r; r++)
            if (s->why && strstr(s->why, *r)) {
                fprintf(stderr, "shot_tracks: %s %s: %s lost: %s\n", category, label, s->stem, s->why);
                CHECK(false);
            }
        if (s->end != RR_SHOT_FREED || !s->ticks.n) continue;
        bool rows = true;
        for (size_t k = 0; k < s->ticks.n; k++) rows = rows && s->ticks.v[k].row >= 0;
        freed = freed || rows;
    }
    if (!freed) fprintf(stderr, "shot_tracks: %s %s: no %s track freed with its rows\n", category, label, stem_prefix);
    CHECK(freed);
    move_preview_free(&p);
}

/* Cyclops's beams (shl06_01, whose set2 routine is in pls06_01.c, and shl06_02) and Morrigan's Finishing Shower
 * (shl03_01): the losses the runner models now do not come back. */
static void test_cyclops(const StRows *g)
{
    static const char *const beam[] = {"beam_st", "a dereference the run does not read", "SHL06_01_LW",
                                       "argument the run does not hold: row", NULL};
    test_followed(g, "Hypers", "Super Optic Blast", "shl06_01", beam);
    test_followed(g, "Specials", "Optic Sweep", "shl06_01", beam);
    /* shl06_02: the head freed with its rows needs the fighter's beam_st (shl06_02.c:167); a piece may still stop at
     * char_set:343 when the work it copies beam_st from (a lost neighbour's link) is not held. */
    static const char *const mega[] = {"a dereference the run does not read", "SHL06_01_LW",
                                       "argument the run does not hold: row", NULL};
    test_followed(g, "Hypers", "Mega Optic Blast", "shl06_02", mega);
}

static void test_morrigan(const StRows *g)
{
    static const char *const shower[] = {"BODY_SIZE_SET", "ef_char_set", NULL};
    test_followed(g, "Hypers", "Finishing Shower", "shl03_01", shower);
}

/* Step 2: a file's copy macros, the Sint8 locals of effect code and the EF_WK( w )->work accessor. */
static void test_gambit(const StRows *g)
{
    static const char *const card[] = {"_COPY", "too many statements", NULL};
    test_followed(g, "Specials", "Kinetic Card (LP)", "shl28_00", card);
}

static void test_sonic(const StRows *g)
{
    static const char *const boom[] = {"a loop that does not end", NULL};
    test_followed(g, "Specials", "Sonic Boom", "shl21_00", boom);
}

static void test_ef_wk_lw(const StRows *g)
{
    static const char *const lw[] = {"SHL35_04_LW", NULL};
    test_followed(g, "Normals", "Stand MP", "shl35_04", lw);
}

/* Iron Man's Smart Bomb (shl33_02): both bombs and their trail images are followed to their free. The trail keeps its
 * last four places as Sint16 x[4] and y[4] over the work's spd and acc (a struct view), and burst_set is inert. */
static void test_smart_bomb(const StRows *g)
{
    static const char *const gone[] = {"burst_set", "SHL33_02_TRAIL", "an assignment target the run does not read",
                                       "a field view of a float", "a float that is not a finite number", NULL};
    test_followed(g, "Command Normals", "Smart Bomb", "shl33_02", gone);
    const EdMove *m = rows_find(g, "Command Normals", "Smart Bomb");
    if (!m) return;
    MovePreview p = {0};
    CHECK_INT_EQ(build_row(g, m, &p), MOVE_PREVIEW_MODELED);
    size_t n = 0, freed = 0;
    for (size_t i = 0; i < p.shots.n; i++) {
        const MovePreviewShot *s = &p.shots.v[i];
        if (!s->stem || strncmp(s->stem, "shl33_02", 8)) continue;
        n++;
        if (s->end == RR_SHOT_FREED) freed++;
        else fprintf(stderr, "shot_tracks: Smart Bomb: a work of %s ends %d: %s\n", s->stem, (int)s->end, s->why ? s->why : "-");
    }
    CHECK(n >= 4);
    CHECK_INT_EQ((long long)freed, (long long)n);
    move_preview_free(&p);
}

void suite_shot_tracks(void)
{
    StRows gambit;
    if (rows_open(&gambit, 0x28)) test_gambit(&gambit);
    rows_close(&gambit);
    StRows sonic;
    if (rows_open(&sonic, 0x21)) test_sonic(&sonic);
    rows_close(&sonic);
    StRows c35;
    if (rows_open(&c35, 0x35)) test_ef_wk_lw(&c35);
    rows_close(&c35);
    StRows ironman;
    if (rows_open(&ironman, 0x33)) test_smart_bomb(&ironman);
    rows_close(&ironman);
    StRows cyclops;
    if (rows_open(&cyclops, 0x06)) test_cyclops(&cyclops);
    rows_close(&cyclops);
    StRows morrigan;
    if (rows_open(&morrigan, 0x03)) test_morrigan(&morrigan);
    rows_close(&morrigan);
    StRows ryu;
    if (rows_open(&ryu, 0x00)) {
        test_shinkuu(&ryu);
        test_anchor(&ryu);
        test_normal(&ryu);
    }
    rows_close(&ryu);
    StRows magneto;
    if (rows_open(&magneto, 0x2c)) test_grav(&magneto);
    rows_close(&magneto);
}
