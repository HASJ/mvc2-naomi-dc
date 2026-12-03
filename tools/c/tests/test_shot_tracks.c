/* Shot tracks (stage 1 of the projectiles view): the preview model of a move holds one track per shot it spawns, on the
 * preview's tick clock, and the fighter's position after each pass. Ryu's Shinkuu Hadouken (a hyper with a flash in the
 * middle) has shots; his first modeled normal has none. Shots that outlive the move go on in the tail; Hyper Grav,
 * which has its own tail, does not get the general one. With the fighter at its round-start x, the
 * Shinkuu Hadouken beam has a horizontal position on every tick. Cyclops's beams (Super Optic Blast, Optic Sweep,
 * Mega Optic Blast) and Morrigan's Finishing Shower each have a shot followed to its free with its animation rows, and
 * none of their shots is lost for a reason the runner now models. So do Gambit's Kinetic Card (its copy macro, and a
 * Sint8 local that wraps), Sonic Boom of character 21 (a loop on a Sint8 local) and Stand MP of character 35
 * (SHL35_04_LW over EF_WK( w )->work). Iron Man's Smart Bomb (shl33_02: a struct view over spd and acc, an inert
 * burst_set) has every one of its works followed to its free. M. Bison's Psycho Explosion has one shl26_00 track whose
 * ticks hold the scale 1.25 the file sets (src/shl26_00.c:549-550), its turn 0 and turn centre, with the fighter at
 * disp_dir 1 on every tick. */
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

/* A move's tracks of the files stem_prefix names: at least one reaches want_end with an animation row on every tick,
 * and none is lost for any of the reasons in gone (substrings, NULL-terminated), which the run now models. */
static void test_followed_end(const StRows *g, const char *category, const char *label, const char *stem_prefix,
                              RrShotEnd want_end, const char *const *gone)
{
    const EdMove *m = rows_find(g, category, label);
    CHECK(m != NULL);
    if (!m) return;
    MovePreview p = {0};
    CHECK_INT_EQ(build_row(g, m, &p), MOVE_PREVIEW_MODELED);
    bool reached = false;
    for (size_t i = 0; i < p.shots.n; i++) {
        const MovePreviewShot *s = &p.shots.v[i];
        if (!s->stem || strncmp(s->stem, stem_prefix, strlen(stem_prefix))) continue;
        for (const char *const *r = gone; *r; r++)
            if (s->why && strstr(s->why, *r)) {
                fprintf(stderr, "shot_tracks: %s %s: %s lost: %s\n", category, label, s->stem, s->why);
                CHECK(false);
            }
        if (s->end != want_end || !s->ticks.n) continue;
        bool rows = true;
        for (size_t k = 0; k < s->ticks.n; k++) rows = rows && s->ticks.v[k].row >= 0;
        reached = reached || rows;
    }
    if (!reached) fprintf(stderr, "shot_tracks: %s %s: no %s track reached end %d with its rows\n",
                          category, label, stem_prefix, (int)want_end);
    CHECK(reached);
    move_preview_free(&p);
}

static void test_followed(const StRows *g, const char *category, const char *label, const char *stem_prefix,
                          const char *const *gone)
{
    test_followed_end(g, category, label, stem_prefix, RR_SHOT_FREED, gone);
}

/* Cyclops's beams (shl06_01, whose set2 routine is in pls06_01.c, and shl06_02) and Morrigan's Finishing Shower
 * (shl03_01): the losses the runner models now do not come back. */
static void test_cyclops(const StRows *g)
{
    static const char *const beam[] = {"beam_st", "a dereference the run does not read", "SHL06_01_LW",
                                       "argument the run does not hold: row", "scr_in_x_ck", "get_2d_pos", NULL};
    test_followed(g, "Hypers", "Super Optic Blast", "shl06_01", beam);
    test_followed(g, "Specials", "Optic Sweep", "shl06_01", beam);
    /* shl06_02: head and pieces all follow through scr_in_x_ck to their free. */
    static const char *const mega[] = {"a dereference the run does not read", "SHL06_01_LW",
                                       "argument the run does not hold: row", "scr_in_x_ck", "too many statements", NULL};
    test_followed(g, "Hypers", "Mega Optic Blast", "shl06_02", mega);
    /* Optic Blast: the row carries sp_type 0 (com_catch's 0x000d no longer makes it ambiguous, src/s_pl06.c:61,200-209),
     * so shl06_01_pos_set (src/shl06_01.c:477) places the head; the first trail work reads its cleared alt_flag
     * (src/hit_work.c:92, src/shl06_01.c:398); the ground and cut marks of pls06_01 read the beam's own area through
     * PLS06_01_TRAIL (src/pls06_01.c:11-18,421,441). Every work of the beam is followed to its free. */
    static const char *const blast[] = {"pl_sp_type", "alt_flag", "PLS06_01_TRAIL", "pos_a", "pos_b",
                                        "a field of a pointer the run does not hold", NULL};
    /* Optic Sweep's ground mark reads pos_a, the beam's Float ground_x and ground_y (src/shl06_01.c:27-28,361-362); the
     * mark is hidden (no row) until the beam reaches the ground (src/pls06_01.c:418-423). */
    static const char *const labels[] = {"Optic Blast (LP)", "Optic Blast (HP)", "Optic Sweep"};
    for (size_t k = 0; k < 3; k++) {
        test_followed(g, "Specials", labels[k], "shl06_01", blast);
        const EdMove *mv = rows_find(g, "Specials", labels[k]);
        if (!mv) continue;
        MovePreview p = {0};
        CHECK_INT_EQ(build_row(g, mv, &p), MOVE_PREVIEW_MODELED);
        size_t n = 0, freed = 0, marks = 0;
        for (size_t i = 0; i < p.shots.n; i++) {
            const MovePreviewShot *s = &p.shots.v[i];
            if (!s->stem || (strncmp(s->stem, "shl06_01", 8) && strncmp(s->stem, "pls06_01", 8))) continue;
            n++;
            if (!strncmp(s->stem, "pls06_01", 8)) marks++;
            if (s->end == RR_SHOT_FREED) freed++;
            else fprintf(stderr, "shot_tracks: %s: a work of %s ends %d: %s\n", labels[k], s->stem, (int)s->end,
                         s->why ? s->why : "-");
        }
        CHECK(n >= 4);
        CHECK(marks >= 1);
        CHECK_INT_EQ((long long)freed, (long long)n);
        move_preview_free(&p);
    }
}

static void test_morrigan(const StRows *g)
{
    static const char *const shower[] = {"BODY_SIZE_SET", "ef_char_set", "scr_in_x_ck", NULL};
    test_followed(g, "Hypers", "Finishing Shower", "shl03_01", shower);
}

/* Step 3: ordinary fight camera and screen checks (scr_in_x_ck, scr_in_ck, scr_in_y_ck). */
static void test_iron_man(const StRows *g)
{
    static const char *const screen[] = {"scr_in_x_ck", "scr_in_ck", "scr_in_y_ck", NULL};
    test_followed(g, "Specials", "Unibeam (LP)", "shl33_00", screen);
    test_followed(g, "Hypers", "Proton Cannon", "shl33_04", screen);
}

static void test_war_machine(const StRows *g)
{
    static const char *const screen[] = {"scr_in_x_ck", "scr_in_ck", "scr_in_y_ck", NULL};
    test_followed_end(g, "Specials", "Shoulder Cannon (LP)", "shl2e_05", RR_SHOT_LEFT_SCREEN, screen);
    test_followed(g, "Hypers", "Proton Cannon", "shl2e_06", screen);
}

static void test_sabretooth(const StRows *g)
{
    static const char *const screen[] = {"scr_in_x_ck", "scr_in_ck", "scr_in_y_ck", NULL};
    test_followed(g, "Hypers", "Hyper Birdie", "shl2b_01", screen);
    /* pls2b_00 is spawned into W_PLS by shl2b_01 (W_SHL), so its first W_PLS tick is the tick after spawn
     * (src/all_move.c:29-31, src/pls2b_00.c:24,90,101). Verify it reaches RR_SHOT_FREED with no screen-check loss. */
    const EdMove *m = rows_find(g, "Hypers", "Hyper Birdie");
    CHECK(m != NULL);
    if (!m) return;
    MovePreview p = {0};
    CHECK_INT_EQ(build_row(g, m, &p), MOVE_PREVIEW_MODELED);
    bool freed = false;
    for (size_t i = 0; i < p.shots.n; i++) {
        const MovePreviewShot *s = &p.shots.v[i];
        if (!s->stem || strncmp(s->stem, "pls2b_00", 8)) continue;
        for (const char *const *r = screen; *r; r++)
            CHECK(!(s->why && strstr(s->why, *r)));
        if (s->end != RR_SHOT_FREED || s->ticks.n < 2) continue;
        bool rows = true;
        for (size_t k = 1; k < s->ticks.n; k++) rows = rows && s->ticks.v[k].row >= 0;
        freed = freed || rows;
    }
    CHECK(freed);
    move_preview_free(&p);
}

/* Step 4: general effect struct/float tables, dir_spd_move, CHAR_NO local union aliasing, and no phantom
 * join_unknown spawns. */
static void test_silver_samurai(const StRows *g)
{
    static const char *const shape[] = {"SHL2F_02_SHAPE", NULL};
    test_followed(g, "Hypers", "Raimeiken", "shl2f_02", shape);
}

static void test_iceman(const StRows *g)
{
    static const char *const ice[] = {"shl09_01_spd", "pls09_01_ofs_tbl", NULL};
    /* shl09_01_part_set inserts child pieces at LIST_TOP of W_SHL (src/shl09_01.c:48) ahead of the walking
     * spawner, so their shl09_01_init sets the animation row on the tick after spawn (ticks 1..N-1). */
    const EdMove *m = rows_find(g, "Hypers", "Arctic Attack");
    CHECK(m != NULL);
    if (m) {
        MovePreview p = {0};
        CHECK_INT_EQ(build_row(g, m, &p), MOVE_PREVIEW_MODELED);
        bool freed = false;
        for (size_t i = 0; i < p.shots.n; i++) {
            const MovePreviewShot *s = &p.shots.v[i];
            if (!s->stem || strncmp(s->stem, "shl09_01", 8)) continue;
            for (const char *const *r = ice; *r; r++)
                CHECK(!(s->why && strstr(s->why, *r)));
            if (s->end != RR_SHOT_FREED || s->ticks.n < 2) continue;
            bool rows = true;
            for (size_t k = 1; k < s->ticks.n; k++) rows = rows && s->ticks.v[k].row >= 0;
            freed = freed || rows;
        }
        CHECK(freed);
        move_preview_free(&p);
    }
    /* Stand LK must not leak speculative pl09_main pls09_01 works. */
    m = rows_find(g, "Normals", "Stand LK");
    CHECK(m != NULL);
    if (!m) return;
    MovePreview p = {0};
    CHECK_INT_EQ(build_row(g, m, &p), MOVE_PREVIEW_MODELED);
    CHECK_INT_EQ(p.shots.n, 0);
    move_preview_free(&p);
}

static void test_doom(const StRows *g)
{
    static const char *const photon[] = {"dir_spd_move", NULL};
    static const char *const shield[] = {"char_no.b.grp", NULL};
    test_followed(g, "Hypers", "Photon Array", "shl0f_02", photon);
    test_followed(g, "Specials", "Molecular Shield", "shl0f_05", shield);
}

static void test_megaman(const StRows *g)
{
    static const char *const buster[] = {"PLS1C_00_DATA", "PL1C_SHOT_DATA", "ef_char_set", NULL};
    test_followed(g, "Specials", "Mega Buster (charged)", "pls1c_00", buster);
    test_followed(g, "Specials", "Mega Buster (charged)", "shl1c_01", buster);
}

static void test_jin(const StRows *g)
{
    static const char *const dyn[] = {"shl37_00_spark_tbl", NULL};
    test_followed(g, "Specials", "Saotome Dynamite (LP)", "shl37_00", dyn);
}

static void test_psylocke(const StRows *g)
{
    static const char *const kocho[] = {"a float member of a pointer", "dir_spd_move", NULL};
    test_followed(g, "Hypers", "Kocho-Gakure", "shl08_01", kocho);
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

/* M. Bison's Psycho Explosion (26): shl26_00.c:549-550 sets the work's scale.x and scale.y to 1.25f, and its track
 * carries that on every tick, with rot[2] 0 (it is never written: work_get2 zeroed it, hit_work.c:93) and the turn
 * centre known; the fighter's disp_dir, 1 for the preview, is on every one of his ticks. */
static void test_psycho_explosion_scale(const StRows *g)
{
    const EdMove *m = rows_find(g, "Hypers", "Psycho Explosion");
    CHECK(m != NULL);
    if (!m) return;
    MovePreview p = {0};
    CHECK_INT_EQ(build_row(g, m, &p), MOVE_PREVIEW_MODELED);
    size_t tracks = 0, ticks = 0, at_125 = 0;
    for (size_t i = 0; i < p.shots.n; i++) {
        const MovePreviewShot *s = &p.shots.v[i];
        if (!s->stem || strcmp(s->stem, "shl26_00")) continue;
        tracks++;
        for (size_t k = 0; k < s->ticks.n; k++) {
            const MovePreviewShotTick *q = &s->ticks.v[k];
            ticks++;
            at_125 += q->scale_x_known && q->scale_y_known && q->scale_x == 1.25f && q->scale_y == 1.25f &&
                      q->rot_known && q->rot == 0 && q->rot_ofs_known;
        }
    }
    fprintf(stderr, "shot_tracks: Psycho Explosion: %zu shl26_00 tracks, %zu ticks, %zu at scale 1.25\n", tracks, ticks,
            at_125);
    CHECK_INT_EQ(tracks, 1);
    CHECK(ticks >= 1);
    CHECK_INT_EQ(at_125, ticks);
    CHECK(p.fighter_pos.n >= 1);
    for (size_t k = 0; k < p.fighter_pos.n; k++) CHECK_INT_EQ(p.fighter_pos.v[k].dir, 1);
    move_preview_free(&p);
}

void suite_shot_tracks(void)
{
    StRows bison;
    if (rows_open(&bison, 0x26)) test_psycho_explosion_scale(&bison);
    rows_close(&bison);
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
    StRows iron_man;
    if (rows_open(&iron_man, 0x33)) test_iron_man(&iron_man);
    rows_close(&iron_man);
    StRows war_machine;
    if (rows_open(&war_machine, 0x2e)) test_war_machine(&war_machine);
    rows_close(&war_machine);
    StRows sabretooth;
    if (rows_open(&sabretooth, 0x2b)) test_sabretooth(&sabretooth);
    rows_close(&sabretooth);
    StRows samurai;
    if (rows_open(&samurai, 0x2f)) test_silver_samurai(&samurai);
    rows_close(&samurai);
    StRows iceman;
    if (rows_open(&iceman, 0x09)) test_iceman(&iceman);
    rows_close(&iceman);
    StRows doom;
    if (rows_open(&doom, 0x0f)) test_doom(&doom);
    rows_close(&doom);
    StRows megaman;
    if (rows_open(&megaman, 0x1c)) test_megaman(&megaman);
    rows_close(&megaman);
    StRows jin;
    if (rows_open(&jin, 0x37)) test_jin(&jin);
    rows_close(&jin);
    StRows psylocke;
    if (rows_open(&psylocke, 0x08)) test_psylocke(&psylocke);
    rows_close(&psylocke);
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
