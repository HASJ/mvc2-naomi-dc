/* Rearm row and routine-run tests from tools/move_editor/test_rearm.py.
 *
 * Ports the six classes not in tests/test_rearm.c:
 *   - OtherHitsTests (1 test)
 *   - RearmRowTests (MEASURED page rows for 00, 0e, 34, 10, 01; mock-patching BEFORE tests noted in report)
 *   - RunHitsTests (4 tests)
 *   - RunMotionTests (5 tests)
 *   - RunPushTests (3 tests)
 *   - RunAdvantageRowTests (MEASURED page rows for 25, 00, 24, 16; mock-patching BEFORE tests noted in report) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_data.h"
#include "calc_core.h"
#include "frame_data.h"
#include "frame_data_cmd.h"
#include "gen_build.h"
#include "gen_build_timing.h"
#include "gen_page.h"
#include "move_catalog.h"
#include "pyjson.h"
#include "rearm.h"
#include "routine_run.h"
#include "test.h"
#include "util.h"

void suite_pages_rearm(void);

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

static const GenRow *find_row(const GenCharPage *p, const char *mid)
{
    for (size_t i = 0; i < p->rows.n; i++) {
        if (!strcmp(p->rows.v[i].move_id, mid)) return &p->rows.v[i];
    }
    return NULL;
}

typedef struct {
    GenBuildOptions opts;
    GenCharPage pages[GEN_ALL_CHARS];
    bool loaded[GEN_ALL_CHARS];
} PageCache;

static const GenCharPage *get_page(PageCache *c, int cid)
{
    if (!c->loaded[cid]) {
        char *err = NULL;
        bool ok = gen_build_page(&c->opts, cid, NULL, NULL, NULL, &c->pages[cid], &err);
        if (!ok) {
            fprintf(stderr, "pages_rearm: build_page %02x failed: %s\n", (unsigned)cid, err ? err : "");
            CHECK(ok);
            free(err);
            return NULL;
        }
        free(err);
        c->loaded[cid] = true;
    }
    return &c->pages[cid];
}

static void free_cache(PageCache *c)
{
    for (int i = 0; i < GEN_ALL_CHARS; i++) {
        if (c->loaded[i]) gen_page_free(&c->pages[i]);
    }
}

/* ---- OtherHitsTests ---- */

static void test_other_hits(const FdI64Map *ref_damage)
{
    FdPlDatCharData d1;
    char *err = NULL;
    const HitData *first, *last;
    FdTiming timing;
    FdRow r0 = {48, 0, 0};
    FdAdvantage alone, both;
    const HitData *others[1];

    if (frame_data_load_char_binary(test_root(), 1, NULL, &d1, &err) != FD_OK) {
        free(err);
        CHECK(false);
        return;
    }
    first = frame_data_hit(&d1, 0x05);
    last = frame_data_hit(&d1, 0x19);
    CHECK(first != NULL && last != NULL);
    if (first && last) {
        char buf1[24], buf2[24];
        const char *t1 = frame_data_reaction_tag(first, buf1);
        const char *t2 = frame_data_reaction_tag(last, buf2);
        CHECK(t1 && !strcmp(t1, "Launch"));
        CHECK(!t2 || !t2[0]);
        memset(&timing, 0, sizeof timing);
        timing.has_startup = true;
        timing.startup = 5;
        timing.total = 48;
        timing.hit_tick = 13;
        timing.hit_row = 0;
        timing.chain_note = util_xstrdup("");
        timing.flash_cite = util_xstrdup("");
        VEC_PUSH(&timing.rows, r0);

        frame_data_compute_advantage(&timing, last, ref_damage, 13, true, 0, NULL, 0, NULL, true, &alone);
        others[0] = first;
        frame_data_compute_advantage(&timing, last, ref_damage, 13, true, 0, others, 1, NULL, true, &both);
        CHECK(strcmp(alone.on_hit, "Launch") != 0);
        CHECK_STR_EQ(both.on_hit, "Launch");
        CHECK_STR_EQ(both.on_block, alone.on_block);
        frame_data_timing_free(&timing);
    }
    frame_data_free(&d1);
}

/* ---- RunHitsTests ---- */

static void test_run_hits(void)
{
    /* test_each_reset_hits_on_the_first_box_at_or_after_it */
    {
        static const int32_t act_v[] = {5, 6, 7, 8, 9, 12, 13, 14};
        RrIntVec active = {0};
        RrHitRecVec resets = {0}, hits = {0};
        for (size_t i = 0; i < N_OF(act_v); i++) VEC_PUSH(&active, act_v[i]);
        VEC_PUSH(&resets, ((RrHitRec){1, {true, 3}}));
        VEC_PUSH(&resets, ((RrHitRec){7, {true, 4}}));
        VEC_PUSH(&resets, ((RrHitRec){12, {true, 5}}));
        CHECK(rearm_run_fighter_hits(&active, &resets, (RrOptInt){true, 3}, &hits));
        CHECK_INT_EQ((int64_t)hits.n, 3);
        if (hits.n == 3) {
            CHECK_INT_EQ(hits.v[0].tick, 5);
            CHECK_INT_EQ(hits.v[0].atck_no.v, 3);
            CHECK_INT_EQ(hits.v[1].tick, 7);
            CHECK_INT_EQ(hits.v[1].atck_no.v, 4);
            CHECK_INT_EQ(hits.v[2].tick, 12);
            CHECK_INT_EQ(hits.v[2].atck_no.v, 5);
        }
        VEC_FREE(&active);
        VEC_FREE(&resets);
        VEC_FREE(&hits);
    }

    /* test_a_reset_no_box_follows_before_the_next_makes_no_hit */
    {
        static const int32_t act_v[] = {5, 6, 12};
        RrIntVec active = {0};
        RrHitRecVec resets = {0}, hits = {0};
        for (size_t i = 0; i < N_OF(act_v); i++) VEC_PUSH(&active, act_v[i]);
        VEC_PUSH(&resets, ((RrHitRec){1, {true, 3}}));
        VEC_PUSH(&resets, ((RrHitRec){10, {true, 4}}));
        VEC_PUSH(&resets, ((RrHitRec){12, {true, 5}}));
        CHECK(rearm_run_fighter_hits(&active, &resets, (RrOptInt){true, 3}, &hits));
        CHECK_INT_EQ((int64_t)hits.n, 2);
        if (hits.n == 2) {
            CHECK_INT_EQ(hits.v[0].tick, 5);
            CHECK_INT_EQ(hits.v[0].atck_no.v, 3);
            CHECK_INT_EQ(hits.v[1].tick, 12);
            CHECK_INT_EQ(hits.v[1].atck_no.v, 5);
        }
        VEC_FREE(&active);
        VEC_FREE(&resets);
        VEC_FREE(&hits);
    }

    /* test_the_first_box_before_any_reset_hits_with_the_row_s_atck */
    {
        static const int32_t act_v[] = {2, 3, 9};
        RrIntVec active = {0};
        RrHitRecVec resets = {0}, hits = {0};
        for (size_t i = 0; i < N_OF(act_v); i++) VEC_PUSH(&active, act_v[i]);
        VEC_PUSH(&resets, ((RrHitRec){8, {true, 6}}));
        CHECK(rearm_run_fighter_hits(&active, &resets, (RrOptInt){true, 3}, &hits));
        CHECK_INT_EQ((int64_t)hits.n, 2);
        if (hits.n == 2) {
            CHECK_INT_EQ(hits.v[0].tick, 2);
            CHECK_INT_EQ(hits.v[0].atck_no.v, 3);
            CHECK_INT_EQ(hits.v[1].tick, 9);
            CHECK_INT_EQ(hits.v[1].atck_no.v, 6);
        }
        VEC_FREE(&active);
        VEC_FREE(&resets);
        VEC_FREE(&hits);
    }

    /* test_no_box_is_none */
    {
        RrIntVec active = {0};
        RrHitRecVec resets = {0}, hits = {0};
        VEC_PUSH(&resets, ((RrHitRec){1, {true, 3}}));
        CHECK(!rearm_run_fighter_hits(&active, &resets, (RrOptInt){true, 3}, &hits));
        VEC_FREE(&resets);
        VEC_FREE(&hits);
    }
}

/* ---- RunMotionTests ---- */

static void test_run_motion(void)
{
    RrMovedVec m = {0};

    VEC_PUSH(&m, ((RrMoved){12, calc_sym("speed")}));
    CHECK(rearm_run_moves(&m, 10, 20));
    m.n = 0;

    VEC_PUSH(&m, ((RrMoved){10, calc_sym("speed")}));
    CHECK(!rearm_run_moves(&m, 10, 20));
    m.n = 0;

    VEC_PUSH(&m, ((RrMoved){12, calc_sym("speed0")}));
    VEC_PUSH(&m, ((RrMoved){13, calc_sym("const")}));
    CHECK(!rearm_run_moves(&m, 10, 20));
    m.n = 0;

    VEC_PUSH(&m, ((RrMoved){21, calc_sym("set")}));
    CHECK(!rearm_run_moves(&m, 10, 20));
    m.n = 0;

    VEC_PUSH(&m, ((RrMoved){0, calc_sym("main")}));
    CHECK(rearm_run_moves(&m, 10, 20));
    VEC_FREE(&m);
}

/* ---- RunPushTests ---- */

static void test_run_push(void)
{
    RrHitRecVec hits = {0}, resets = {0};
    RrOptIntVec attrs = {0};

    /* test_back_pos_after_each_reset */
    VEC_PUSH(&hits, ((RrHitRec){29, {true, 1}}));
    VEC_PUSH(&hits, ((RrHitRec){40, {true, 2}}));
    VEC_PUSH(&resets, ((RrHitRec){1, {true, 1}}));
    VEC_PUSH(&resets, ((RrHitRec){40, {true, 2}}));
    VEC_PUSH(&resets, ((RrHitRec){127, {true, 0x83}}));
    VEC_PUSH(&attrs, ((RrOptInt){true, 0x10}));
    VEC_PUSH(&attrs, ((RrOptInt){true, 0x10}));
    VEC_PUSH(&attrs, ((RrOptInt){true, 0}));
    CHECK(rearm_run_pushes_by_place(&hits, &resets, &attrs));
    hits.n = resets.n = attrs.n = 0;

    /* test_cleared_attr_declines */
    VEC_PUSH(&hits, ((RrHitRec){16, {true, 0x31}}));
    VEC_PUSH(&hits, ((RrHitRec){20, {true, 0x32}}));
    VEC_PUSH(&resets, ((RrHitRec){1, {true, 0x31}}));
    VEC_PUSH(&resets, ((RrHitRec){20, {true, 0x32}}));
    VEC_PUSH(&resets, ((RrHitRec){28, {true, 0x33}}));
    VEC_PUSH(&attrs, ((RrOptInt){true, 0}));
    VEC_PUSH(&attrs, ((RrOptInt){true, 0}));
    VEC_PUSH(&attrs, ((RrOptInt){true, 0}));
    CHECK(!rearm_run_pushes_by_place(&hits, &resets, &attrs));
    hits.n = resets.n = attrs.n = 0;

    /* test_unknown_or_missing_declines */
    VEC_PUSH(&hits, ((RrHitRec){16, {true, 1}}));
    VEC_PUSH(&resets, ((RrHitRec){1, {true, 1}}));
    VEC_PUSH(&attrs, ((RrOptInt){false, 0}));
    CHECK(!rearm_run_pushes_by_place(&hits, &resets, &attrs));
    attrs.n = 0;
    CHECK(!rearm_run_pushes_by_place(&hits, &resets, &attrs));
    hits.v[0].tick = 0;
    VEC_PUSH(&attrs, ((RrOptInt){true, 0x10}));
    CHECK(!rearm_run_pushes_by_place(&hits, &resets, &attrs));

    VEC_FREE(&hits);
    VEC_FREE(&resets);
    VEC_FREE(&attrs);
}

/* ---- RearmRowTests + RunAdvantageRowTests ---- */

typedef struct {
    int cid;
    const char *mid;
    const char *hit;
    const char *blk;
} RowAdvCase;

static void check_adv_cases(PageCache *pc, const RowAdvCase *cases, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        const GenCharPage *p = get_page(pc, cases[i].cid);
        const GenRow *r;
        const PyJson *jh, *jb;
        if (!p) continue;
        r = find_row(p, cases[i].mid);
        CHECK(r != NULL);
        if (!r || !r->computed) continue;
        jh = pyjson_obj_get(r->computed, "hit");
        jb = pyjson_obj_get(r->computed, "blk");
        CHECK(jh && pyjson_type(jh) == PYJSON_STRING);
        CHECK(jb && pyjson_type(jb) == PYJSON_STRING);
        if (jh && jb) {
            CHECK_STR_EQ(pyjson_get_str(jh), cases[i].hit);
            CHECK_STR_EQ(pyjson_get_str(jb), cases[i].blk);
        }
    }
}

static void test_rearm_and_run_advantage_rows(PageCache *pc)
{
    static const RowAdvCase rearm_rows[] = {
        {0x00, "norm_5mk", "-5", "-10"},
        {0x00, "cmd_6_hp", "+1", "-6"},
        {0x0e, "norm_5hk", "-8", "-15"},
        {0x34, "norm_2mk", "-10", "-11"},
        {0x34, "norm_2hk", "KD", "-19"},
        {0x10, "norm_5mp", "+2", "-3"},
        {0x01, "norm_5hk", "Launch", "-18"},
    };
    static const RowAdvCase run_rows[] = {
        {0x25, "sp_frei:LP", "KD", "-40"},
        {0x25, "sp_frei:HP", "KD", "-35"},
        {0x00, "sp_shinkuu_tatsu:*", "KD", "-4"},
        {0x24, "sp_smasher:*", "KD", "-69"},
        {0x16, "sp_spine:*", "Launch", "-36"},
    };
    check_adv_cases(pc, rearm_rows, N_OF(rearm_rows));
    check_adv_cases(pc, run_rows, N_OF(run_rows));
}

void suite_pages_rearm(void)
{
    FdPlDatCharData ryu;
    FdI64Map ref_damage = {0};
    BounceVec bounce = {0};
    char *err = NULL;
    PageCache pc;

    calc_root_set(test_root());
    gen_build_set_src_root(test_root());
    gen_build_set_routine_run(true);

    if (frame_data_load_char_binary(test_root(), 0, NULL, &ryu, &err) != FD_OK) {
        free(err);
        CHECK(false);
        return;
    }
    frame_data_damage_durations(&ryu, &ref_damage);
    frame_data_free(&ryu);
    c_data_parse_bounce_rules(test_root(), &bounce);

    memset(&pc, 0, sizeof pc);
    pc.opts.root = test_root();
    pc.opts.disc = NULL;
    pc.opts.ref_damage = &ref_damage;
    pc.opts.bounce = &bounce;

    test_other_hits(&ref_damage);
    test_run_hits();
    test_run_motion();
    test_run_push();
    test_rearm_and_run_advantage_rows(&pc);

    free_cache(&pc);
    gen_build_timing_clear_caches();
    move_catalog_src_cache_clear();
    frame_data_cmd_caches_clear();
    frame_data_clear_source_caches();
    rearm_src_cache_clear();
    for (size_t i = 0; i < bounce.n; i++) free(bounce.v[i].comment);
    VEC_FREE(&bounce);
    frame_data_map_free(&ref_damage);
}
