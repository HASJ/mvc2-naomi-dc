/* Page-reading tests from tools/test_movelists.py.
 *
 * Builds all 59 character pages once and shares them across both targeted row-level
 * and roster-wide classes:
 *   - PlainNormalPickTests, HitstunInitTickTests, AirborneAdvantageMergeTests
 *   - NonAttackBusyTimeTests, InitStepBusyTimeTests
 *   - SpawnFlagValueTests, SpawnRowsTests
 *   - BusyTimerRowTests, BusyTimerCallSiteTests.test_refill_replays_the_timer_and_the_freeze
 *   - LoopsTests (test_refill_replays_the_loops, test_akumas_tatsumaki)
 *   - HitRowFromTablesOrAnimationTests, CatalogHitRowsTests.test_the_beta_assist_reads_the_light_slash
 *   - CommandGrabFreezeTests, GroundOrAirRowTests, StartRoutineRowTests, StanceHitRowTests
 *   - ShotAnimationRowTests, GuardedBlockRowTests, AssistStanceRowTests (non-duplicated cases)
 *   - GeneratorTests, TimerAndAssistTests, MergeMeasuredTests
 *   - StarterPageTests (non-duplicated cases), FullPageBatchC/D/E, FormMoveRowTests */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_data.h"
#include "dump_ct.h"
#include "calc_core.h"
#include "frame_data.h"
#include "frame_data_cmd.h"
#include "gen_build.h"
#include "gen_build_timing.h"
#include "gen_page.h"
#include "move_catalog.h"
#include "proc.h"
#include "pyjson.h"
#include "pyre.h"
#include "rearm.h"
#include "test.h"
#include "util.h"

void suite_pages_movelists(void);

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

typedef struct {
    GenBuildOptions opts;
    GenCharPage pages[GEN_ALL_CHARS];
    bool loaded[GEN_ALL_CHARS];
} MlCache;

static const GenCharPage *get_page(MlCache *c, int cid)
{
    if (!c->loaded[cid]) {
        char *err = NULL;
        bool ok = gen_build_page(&c->opts, cid, NULL, NULL, NULL, &c->pages[cid], &err);
        if (!ok) {
            fprintf(stderr, "pages_movelists: build_page %02x failed: %s\n", (unsigned)cid, err ? err : "");
            CHECK(ok);
            free(err);
            return NULL;
        }
        free(err);
        c->loaded[cid] = true;
    }
    return &c->pages[cid];
}

static const GenRow *find_row(const GenCharPage *p, const char *mid)
{
    for (size_t i = 0; i < p->rows.n; i++) {
        if (!strcmp(p->rows.v[i].move_id, mid)) return &p->rows.v[i];
    }
    return NULL;
}

static const GenAssistRow *find_assist(const GenCharPage *p, const char *slot)
{
    for (size_t i = 0; i < p->assists.n; i++) {
        if (!strcmp(p->assists.v[i].slot, slot)) return &p->assists.v[i];
    }
    return NULL;
}

static bool has_str(const StrList *l, const char *s)
{
    for (size_t i = 0; i < l->n; i++)
        if (!strcmp(l->v[i], s)) return true;
    return false;
}

static bool has_prop_sub(const StrList *l, const char *sub)
{
    for (size_t i = 0; i < l->n; i++)
        if (strstr(l->v[i], sub)) return true;
    return false;
}

static const GenRow *find_row_name(const GenCharPage *p, const char *name)
{
    for (size_t i = 0; i < p->rows.n; i++) {
        char *dn = gen_build_disp_name(&p->rows.v[i]);
        bool eq = !strcmp(dn, name);
        free(dn);
        if (eq) return &p->rows.v[i];
    }
    return NULL;
}

static bool setup_has_tok(const char *setup, const char *tok)
{
    StrList parts = util_py_split(setup, ",");
    bool found = has_str(&parts, tok);
    strlist_free(&parts);
    return found;
}

static const char *comp_str(const GenRow *r, const char *k)
{
    const PyJson *v = r && r->computed ? pyjson_obj_get(r->computed, k) : NULL;
    return (v && pyjson_type(v) == PYJSON_STRING) ? pyjson_get_str(v) : "";
}

static void check_row_field(MlCache *c, int cid, const char *mid, const char *field, const char *want, bool use_computed)
{
    const GenCharPage *p = get_page(c, cid);
    const GenRow *r;
    const char *got = "";
    if (!p) return;
    r = find_row(p, mid);
    if (!r) {
        fprintf(stderr, "pages_movelists: missing %02x:%s\n", (unsigned)cid, mid);
        CHECK(false);
        return;
    }
    if (use_computed) {
        got = comp_str(r, field);
    } else if (!strcmp(field, "st")) got = r->st;
    else if (!strcmp(field, "act")) got = r->act;
    else if (!strcmp(field, "rec")) got = r->rec;
    else if (!strcmp(field, "hit")) got = r->hit;
    else if (!strcmp(field, "blk")) got = r->blk;
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "pages_movelists: %02x:%s %s got=%s want=%s\n", (unsigned)cid, mid, field, got, want);
    }
    CHECK_STR_EQ(got, want);
}

/* ---- PlainNormalPickTests + HitstunInitTickTests + AirborneAdvantageMergeTests ---- */

static void test_normals_and_hitstun(MlCache *c)
{
    const GenCharPage *p0 = get_page(c, 0x00);
    const GenCharPage *p5 = get_page(c, 0x05);

    if (p0) {
        const GenRow *jlk = find_row(p0, "norm_jlk");
        const GenRow *jmk = find_row(p0, "norm_jmk");
        const GenRow *lp = find_row(p0, "norm_5lp");
        CHECK(jlk && jmk && lp);
        if (jlk) {
            CHECK(jlk->states.n >= 1 && jlk->states.v[0].group == 20 && jlk->states.v[0].anim == 3);
            CHECK_STR_EQ(jlk->st, "8");
            CHECK_STR_EQ(jlk->rec, "-");
            CHECK_INT_EQ((int64_t)jlk->adv_dash.n, 3);
            if (jlk->adv_dash.n == 3) {
                CHECK_STR_EQ(jlk->adv_dash.v[0], "rec");
                CHECK_STR_EQ(jlk->adv_dash.v[1], "hit");
                CHECK_STR_EQ(jlk->adv_dash.v[2], "blk");
            }
        }
        if (jmk) {
            CHECK(jmk->states.n >= 1 && jmk->states.v[0].group == 20 && jmk->states.v[0].anim == 4);
            CHECK_STR_EQ(jmk->st, "10");
        }
        if (lp) {
            CHECK(lp->states.n >= 1 && lp->states.v[0].group == 7 && lp->states.v[0].anim == 0);
            CHECK_STR_EQ(lp->st, "4");
            CHECK_INT_EQ((int64_t)lp->adv_dash.n, 0);
        }
    }

    if (p5) {
        for (size_t i = 0; i < p5->rows.n; i++) {
            const GenRow *r = &p5->rows.v[i];
            size_t nlen;
            char ch;
            int64_t want_anim;
            if (strcmp(r->sec, "NORM") != 0 || r->states.n == 0) continue;
            CHECK(r->states.v[0].group >= 7 && r->states.v[0].group <= 12);
            nlen = strlen(r->name);
            ch = nlen >= 2 ? r->name[nlen - 2] : '\0';
            want_anim = ch == 'L' ? 0 : ch == 'M' ? 1 : 2;
            CHECK_INT_EQ(r->states.v[0].anim, want_anim);
        }
    }

    /* HitstunInitTickTests */
    check_row_field(c, 0x00, "norm_5hp", "hit", "+6", false);
    check_row_field(c, 0x00, "norm_5hp", "blk", "-1", false);
    check_row_field(c, 0x01, "norm_2lp", "hit", "+4", false);
    check_row_field(c, 0x01, "norm_2lp", "blk", "+3", false);
    check_row_field(c, 0x02, "cmd_6_hp", "hit", "-6", false);
    check_row_field(c, 0x02, "cmd_6_hp", "blk", "-13", false);
}

/* ---- NonAttackBusyTimeTests + InitStepBusyTimeTests ---- */

static void test_busy_times(MlCache *c)
{
    static const struct {
        int cid;
        const char *mid;
        const char *rec;
    } cases[] = {
        /* NonAttackBusyTimeTests */
        {0x04, "sp_judgement:LK", "59"},
        {0x04, "sp_judgement:HK", "91"},
        {0x05, "sp_formation_b:LP", "36"},
        {0x13, "sp_fantome:LK", "41"},
        {0x2B, "sp_birdie:LK", "52"},
        {0x04, "sp_mummy:LP", "56"},
        {0x04, "sp_mummy:HP", "56"},
        {0x03, "sp_vector:*", "32"},
        /* InitStepBusyTimeTests */
        {0x09, "sp_fist:LP", "44"},
        {0x0F, "sp_fly:*", "14"},
        {0x1C, "sp_item_sel:LK", "27"},
        {0x1D, "sp_item_sel:LK", "37"},
        {0x2C, "sp_fly:*", "24"},
        {0x2E, "sp_fly:*", "13"},
        {0x33, "sp_fly:*", "10"},
        {0x3A, "sp_plane:L", "62"},
    };
    for (size_t i = 0; i < N_OF(cases); i++) {
        check_row_field(c, cases[i].cid, cases[i].mid, "rec", cases[i].rec, false);
        check_row_field(c, cases[i].cid, cases[i].mid, "rec", cases[i].rec, true);
    }
}

/* ---- SpawnFlagValueTests + SpawnRowsTests ---- */

static void test_spawn_rows(MlCache *c)
{
    static const struct {
        int cid;
        const char *mid;
        const char *st;
    } extended[] = {
        {0x13, "sp_rafale:*", "15"},
        {0x0C, "sp_webthrow:LP", "25"},
        {0x0C, "sp_webthrow:HP", "20"},
        {0x0E, "sp_webthrow:LP", "23"},
        {0x07, "sp_barrage:LP", "8"},
        {0x07, "sp_barrage:HP", "16"},
        {0x1F, "sp_missile_j:LP", "23"},
        {0x1F, "sp_missile_j:HP", "23"},
    };
    static const struct {
        int cid;
        const char *mid;
        const char *st;
    } spawn_rows[] = {
        {0x1B, "sp_kikou:*", "22"},
        {0x21, "sp_sonic:*", "9"},
        {0x26, "sp_field:*", "45"},
        {0x20, "sp_help:*", "2"},
        {0x2C, "sp_shock:*", "24"},
        {0x2E, "sp_cannon:LP", "15"},
        {0x2E, "sp_cannon:HP", "22"},
        {0x2E, "sp_ccannon:LK", "14"},
        {0x2E, "sp_ccannon:HK", "17"},
        {0x2F, "sp_shuriken:*", "14"},
        {0x30, "sp_strike:LK", "14"},
        {0x30, "sp_strike:HK", "14"},
        {0x33, "sp_unibeam:LP", "18"},
        {0x33, "sp_unibeam:HP", "25"},
        {0x34, "sp_force:*", "10"},
        {0x3A, "sp_engo:*", "1"},
        {0x13, "sp_sublimation:*", "34"},
        {0x0B, "sp_hcharge:*", "24"},
        {0x0B, "sp_hstars:*", "12"},
        {0x0B, "sp_justice:*", "28"},
        {0x26, "sp_head:*", "21"},
        {0x2E, "sp_repulsor:LP", "7"},
        {0x2E, "sp_repulsor:HP", "11"},
    };

    for (size_t i = 0; i < N_OF(extended); i++) check_row_field(c, extended[i].cid, extended[i].mid, "st", extended[i].st, true);
    for (size_t i = 0; i < N_OF(spawn_rows); i++) check_row_field(c, spawn_rows[i].cid, spawn_rows[i].mid, "st", spawn_rows[i].st, false);

    /* SpawnRowsTests.test_every_spawn_override_cites_its_source */
    {
        PyRe *re = pyre_cached("(?:s_pl[0-9a-f]{2}|(?:shl|pls)[0-9a-f]{2}_[0-9a-f]{2})\\.c:\\d+", 0);
        int found = 0;
        char *dir = move_catalog_override_dir(test_root());
        for (int cid = 0; cid < GEN_ALL_CHARS; cid++) {
            PyJson *ov = move_catalog_load_overrides(dir, cid);
            const PyJson *moves = pyjson_obj_get(ov, "moves");
            if (moves && pyjson_type(moves) == PYJSON_OBJECT) {
                for (size_t i = 0; i < pyjson_obj_len(moves); i++) {
                    const PyJson *mo = pyjson_obj_val(moves, i);
                    const PyJson *sp = (mo && pyjson_type(mo) == PYJSON_OBJECT) ? pyjson_obj_get(mo, "spawn") : NULL;
                    if (sp && pyjson_type(sp) == PYJSON_OBJECT) {
                        const PyJson *src = pyjson_obj_get(sp, "source");
                        PyReMatch *m = (src && pyjson_type(src) == PYJSON_STRING)
                                           ? pyre_search(re, pyjson_get_str(src), 0, PYRE_END)
                                           : NULL;
                        found++;
                        CHECK(m != NULL);
                        pyre_match_free(m);
                    }
                }
            }
            pyjson_free(ov);
        }
        free(dir);
        CHECK(found > 0);
    }
}

/* ---- BusyTimerRowTests + Akuma Tatsumaki + refill synthetic ---- */

static void test_busy_timer_rows_and_loops(MlCache *c)
{
    static const struct {
        int cid;
        const char *mid;
        const char *rec;
    } exact[] = {
        {0x26, "sp_warp:L", "73"},
        {0x25, "sp_teleport:L", "92"},
        {0x01, "sp_iron:*", "88"},
        {0x04, "sp_cobras:*", "224"},
        {0x22, "sp_dark:*", "81"},
        {0x31, "sp_power:*", "81"},
        {0x29, "sp_powerup:*", "50"},
        {0x1F, "sp_tellme:*", "30"},
        {0x22, "sp_hadou@dark:LP", "53"},
    };
    static const struct {
        int cid;
        const char *mid;
        int64_t rec;
    } near1[] = {
        {0x29, "sp_quake:LP", 46},
        {0x36, "sp_reality:*", 176},
    };
    static const struct {
        int cid;
        const char *mid;
    } freeze_hypers[] = {
        {0x01, "sp_iron:*"},
        {0x04, "sp_cobras:*"},
        {0x22, "sp_dark:*"},
        {0x31, "sp_power:*"},
    };
    int64_t sf = 0;
    char *err = NULL;

    for (size_t i = 0; i < N_OF(exact); i++) check_row_field(c, exact[i].cid, exact[i].mid, "rec", exact[i].rec, true);

    for (size_t i = 0; i < N_OF(near1); i++) {
        const GenCharPage *p = get_page(c, near1[i].cid);
        const GenRow *r = p ? find_row(p, near1[i].mid) : NULL;
        int64_t got = 0;
        CHECK(r != NULL && util_py_int(comp_str(r, "rec"), 10, &got));
        if (r) {
            int64_t diff = got - near1[i].rec;
            if (diff < 0) diff = -diff;
            CHECK(diff <= 1);
        }
    }

    CHECK(gen_build_super_freeze_ticks(test_root(), &sf, &err));
    free(err);
    for (size_t i = 0; i < N_OF(freeze_hypers); i++) {
        const GenCharPage *p = get_page(c, freeze_hypers[i].cid);
        const GenRow *r = p ? find_row(p, freeze_hypers[i].mid) : NULL;
        const PyJson *fv = (r && r->recipe) ? pyjson_obj_get(r->recipe, "freeze") : NULL;
        CHECK(r != NULL && r->non_attack);
        CHECK(fv && pyjson_type(fv) == PYJSON_INT && pyjson_get_int(fv) == sf);
    }
    {
        const GenCharPage *p2f = get_page(c, 0x2F);
        CHECK(p2f && !find_row(p2f, "sp_bushin:*"));
    }

    /* LoopsTests.test_akumas_tatsumaki_matches_the_measured_active_and_recovery */
    {
        static const struct {
            const char *mid, *st, *act;
            int64_t rec;
        } tatsu[2] = {
            {"sp_tatsumaki:LK", "3", "18(6)", 20},
            {"sp_tatsumaki:HK", "3", "36(10)", 20},
        };
        const GenCharPage *p1e = get_page(c, 0x1E);
        if (p1e) {
            for (size_t i = 0; i < 2; i++) {
                const GenRow *r = find_row(p1e, tatsu[i].mid);
                int64_t got = 0;
                CHECK(r != NULL);
                if (!r) continue;
                CHECK_STR_EQ(r->st, tatsu[i].st);
                CHECK_STR_EQ(r->act, tatsu[i].act);
                CHECK(util_py_int(r->rec, 10, &got));
                CHECK((got >= tatsu[i].rec ? got - tatsu[i].rec : tatsu[i].rec - got) <= 1);
            }
        }
    }

    /* BusyTimerCallSiteTests.test_refill_replays_the_timer_and_the_freeze + LoopsTests.test_refill_replays_the_loops */
    {
        FdPlDatCharData d;
        CGFrame f21_1[] = {{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, false},
                           {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, false},
                           {0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, false},
                           {0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, false}};
        CGFrame f21_2[] = {{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, false},
                           {0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, false},
                           {0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, false}};
        CGFrame f21_3[] = {{0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, false}};
        CGFrame f22_1[] = {{0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, false}};
        CGFrame f22_2[] = {{0, 0, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, false}};
        FrameBox b0 = {0}, b1 = {0};
        HitData h0 = {0};
        FdI64Map empty_ref = {0};
        BounceVec empty_b = {0};
        GenBuildOptions synth_opts = {test_root(), NULL, &empty_ref, &empty_b};

        memset(&d, 0, sizeof d);
        d.source = "binary";
        b1.atck_box = 1;
        VEC_PUSH(&d.frame_boxes, b0);
        VEC_PUSH(&d.frame_boxes, b1);
        h0.damage = 10;
        h0.comment = util_xstrdup("");
        VEC_PUSH(&d.hit_data, h0);
        {
            const struct {
                int64_t g, a;
                const CGFrame *fr;
                size_t n;
            } anims[] = {
                {21, 1, f21_1, N_OF(f21_1)}, {21, 2, f21_2, N_OF(f21_2)}, {21, 3, f21_3, N_OF(f21_3)},
                {22, 1, f22_1, N_OF(f22_1)}, {22, 2, f22_2, N_OF(f22_2)},
            };
            for (size_t i = 0; i < N_OF(anims); i++) {
                FdAnim an = {anims[i].g, anims[i].a, {0}};
                for (size_t j = 0; j < anims[i].n; j++) VEC_PUSH(&an.frames, anims[i].fr[j]);
                frame_data_map_set(&d.anims.index, frame_data_ga_key(an.group, an.anim), (int64_t)d.anims.v.n);
                VEC_PUSH(&d.anims.v, an);
            }
        }

        /* refill timer + freeze */
        {
            const char *rc_s =
                "{\"kind\":\"spec\",\"air\":false,\"extra\":[],\"busy_timer\":{\"ticks\":5,\"source\":\"s_pl00.c:1\"},\"freeze\":45}";
            const char *bt_s = "{\"ticks\":5,\"source\":\"s_pl00.c:1\"}";
            const GenState st[2] = {{22, 1, false}, {22, 2, false}};
            GenRow row = gen_row_new("SPEC", "Test", "236P"), again = {0};
            GenFillOpts fo = gen_build_fill_opts_default();
            PyJson *bt = pyjson_loads(bt_s, strlen(bt_s), NULL);
            fo.busy_timer = bt;
            fo.freeze = 45;
            err = NULL;
            CHECK(gen_build_fill_timing(&row, &d, st, 2, (GenOptionalInt){false, 0}, false, &empty_ref, NULL, 0, &fo, &err));
            free(err);
            pyjson_free(row.recipe);
            row.recipe = pyjson_loads(rc_s, strlen(rc_s), NULL);
            err = NULL;
            CHECK(gen_build_refill(&synth_opts, &d, &row, &again, &err));
            free(err);
            CHECK(again.non_attack);
            CHECK_STR_EQ(again.rec, "67");
            CHECK_STR_EQ(again.rec, row.rec);
            gen_row_free(&again);
            gen_row_free(&row);

            /* second half of test_refill_replays_the_timer_and_the_freeze: non_attack_ov */
            {
                const char *rc2_s =
                    "{\"kind\":\"spec\",\"air\":false,\"extra\":[],\"busy_timer\":{\"ticks\":5,\"source\":\"s_pl00.c:1\"},"
                    "\"freeze\":45,\"non_attack_ov\":true}";
                const GenState st1[1] = {{21, 1, false}};
                GenRow one = gen_row_new("SPEC", "Test", "236P"), again2 = {0};
                GenFillOpts fo2 = gen_build_fill_opts_default();
                fo2.busy_timer = bt;
                fo2.freeze = 45;
                err = NULL;
                CHECK(gen_build_fill_timing(&one, &d, st1, 1, (GenOptionalInt){true, 0}, false, &empty_ref, NULL, 0, &fo2, &err));
                free(err);
                pyjson_free(one.recipe);
                one.recipe = pyjson_loads(rc2_s, strlen(rc2_s), NULL);
                err = NULL;
                CHECK(gen_build_refill(&synth_opts, &d, &one, &again2, &err));
                free(err);
                CHECK(again2.non_attack);
                CHECK_STR_EQ(again2.rec, "60");
                gen_row_free(&again2);
                gen_row_free(&one);
            }
            pyjson_free(bt);
        }

        /* refill loops */
        {
            const char *lp_s = "{\"state\":\"21:2\",\"count\":2,\"enter\":9,\"then\":\"21:3\",\"source\":\"s_pl1e.c:1421\"}";
            const char *rc_s =
                "{\"kind\":\"spec\",\"air\":false,\"extra\":[],"
                "\"loops\":{\"state\":\"21:2\",\"count\":2,\"enter\":9,\"then\":\"21:3\",\"source\":\"s_pl1e.c:1421\"}}";
            const GenState st[3] = {{21, 1, false}, {21, 2, false}, {21, 3, false}};
            GenRow row = gen_row_new("SPEC", "Test", "214K"), again = {0};
            GenFillOpts fo = gen_build_fill_opts_default();
            PyJson *lp = pyjson_loads(lp_s, strlen(lp_s), NULL);
            PyJson *v1, *v2;
            fo.loops = lp;
            err = NULL;
            CHECK(gen_build_fill_timing(&row, &d, st, 3, (GenOptionalInt){true, 0}, false, &empty_ref, NULL, 0, &fo, &err));
            free(err);
            pyjson_free(row.recipe);
            row.recipe = pyjson_loads(rc_s, strlen(rc_s), NULL);
            err = NULL;
            CHECK(gen_build_refill(&synth_opts, &d, &row, &again, &err));
            free(err);
            v1 = gen_build_row_values(&row);
            v2 = gen_build_row_values(&again);
            CHECK(pyjson_equal(v1, v2));
            pyjson_free(v1);
            pyjson_free(v2);
            gen_row_free(&again);
            gen_row_free(&row);
            pyjson_free(lp);
        }

        frame_data_free(&d);
    }
}

/* ---- HitRowFromTablesOrAnimationTests ---- */

static void test_hit_row_from_tables_or_animation(MlCache *c)
{
    static const struct {
        int cid;
        const char *mid;
        int64_t atck;
    } moves[] = {
        {0x23, "sp_danku:LK", 57},  {0x23, "sp_danku:HK", 62},
        {0x23, "sp_jdanku:LK", 57}, {0x23, "sp_jdanku:HK", 86},
        {0x36, "sp_titan:LP", 48},  {0x36, "sp_titan:HP", 49},
        {0x1C, "sp_upper:LP", 52},  {0x1C, "sp_upper:HP", 56},
    };
    static const int cids[3] = {0x23, 0x36, 0x1C};
    GenCharPage bare_pages[3] = {0};
    char *dir = move_catalog_override_dir(test_root());

    for (size_t ci = 0; ci < 3; ci++) {
        PyJson *ov = move_catalog_load_overrides(dir, cids[ci]);
        PyJson *mv_map = pyjson_obj_get(ov, "moves");
        char *err = NULL;
        if (mv_map && pyjson_type(mv_map) == PYJSON_OBJECT) {
            for (size_t i = 0; i < pyjson_obj_len(mv_map); i++) {
                PyJson *mv = pyjson_obj_val(mv_map, i);
                PyJson *meas = (mv && pyjson_type(mv) == PYJSON_OBJECT) ? pyjson_obj_get(mv, "measure") : NULL;
                if (meas && pyjson_type(meas) == PYJSON_OBJECT) {
                    for (size_t j = 0; j < pyjson_obj_len(meas); j++) {
                        PyJson *m = pyjson_obj_val(meas, j);
                        if (m && pyjson_type(m) == PYJSON_OBJECT) pyjson_obj_del(m, "attack");
                    }
                }
            }
        }
        CHECK(gen_build_page(&c->opts, cids[ci], NULL, NULL, ov, &bare_pages[ci], &err));
        free(err);
        pyjson_free(ov);
    }
    free(dir);

    for (size_t i = 0; i < N_OF(moves); i++) {
        size_t ci = moves[i].cid == 0x23 ? 0 : moves[i].cid == 0x36 ? 1 : 2;
        const GenCharPage *with_flag = get_page(c, moves[i].cid);
        const GenRow *a = find_row(&bare_pages[ci], moves[i].mid);
        const GenRow *b = with_flag ? find_row(with_flag, moves[i].mid) : NULL;
        CHECK(a != NULL && b != NULL);
        if (!a || !b) continue;
        CHECK(!a->non_attack);
        CHECK_STR_EQ(a->src, "C");
        CHECK(a->atck_no.present && a->atck_no.value == moves[i].atck);
        CHECK(strcmp(a->st, "-") != 0);
        CHECK_STR_EQ(a->guard, "auto");
        CHECK(strstr(a->setup, "non_attack") == NULL);
        CHECK_STR_EQ(a->st, b->st);
        CHECK_STR_EQ(a->act, b->act);
        CHECK_STR_EQ(a->rec, b->rec);
        CHECK_STR_EQ(a->hit, b->hit);
        CHECK_STR_EQ(a->blk, b->blk);
        CHECK_INT_EQ(a->atck_no.value, b->atck_no.value);
    }

    for (size_t ci = 0; ci < 3; ci++) gen_page_free(&bare_pages[ci]);
}

/* ---- CatalogHitRows + CommandGrabFreeze + GroundOrAir + Round 3/9e/AssistStance ---- */

static void test_targeted_page_regressions(MlCache *c)
{
    /* CatalogHitRowsTests.test_the_beta_assist_reads_the_light_slash */
    {
        const GenCharPage *p28 = get_page(c, 0x28);
        const GenAssistRow *beta = NULL;
        if (p28) {
            for (size_t i = 0; i < p28->assists.n; i++) {
                if (strstr(p28->assists.v[i].name, "Cajun Slash")) {
                    beta = &p28->assists.v[i];
                    break;
                }
            }
        }
        CHECK(beta != NULL && has_str(&beta->props, "Dmg:18"));
    }

    /* CommandGrabFreezeTests.test_sakuras_and_rogues_grabs_keep_the_sum_of_their_animations */
    {
        const struct {
            int cid;
            const char *rec;
        } grabs[2] = {{0x22, "104"}, {0x0A, "79"}};
        for (size_t i = 0; i < 2; i++) {
            const GenCharPage *p = get_page(c, grabs[i].cid);
            const GenRow *r = p ? find_row(p, "sp_shungoku:*") : NULL;
            const PyJson *fv = (r && r->recipe) ? pyjson_obj_get(r->recipe, "freeze") : NULL;
            CHECK(r != NULL);
            if (!r) continue;
            CHECK(fv && pyjson_type(fv) == PYJSON_INT && pyjson_get_int(fv) == 0);
            CHECK_STR_EQ(comp_str(r, "rec"), grabs[i].rec);
        }
    }

    /* GroundOrAirRowTests */
    check_row_field(c, 0x0C, "sp_webball:LP", "st", "14", true);
    check_row_field(c, 0x0C, "sp_webball:LP", "rec", "31", true);
    check_row_field(c, 0x0C, "sp_webball:LP", "blk", "-14", true);
    check_row_field(c, 0x0C, "sp_webball:HP", "st", "29", true);
    check_row_field(c, 0x0C, "sp_webball:HP", "rec", "37", true);
    check_row_field(c, 0x0C, "sp_webball:HP", "blk", "-20", true);

    /* StartRoutineRowTests */
    check_row_field(c, 0x03, "sp_soul:LP", "st", "16", true);
    check_row_field(c, 0x03, "sp_soul:LP", "rec", "35", true);
    check_row_field(c, 0x03, "sp_soul:HP", "st", "16", true);
    check_row_field(c, 0x03, "sp_soul:HP", "rec", "35", true);
    check_row_field(c, 0x0F, "sp_plasma:LP", "st", "20", true);
    check_row_field(c, 0x0F, "sp_plasma:LP", "rec", "43", true);
    check_row_field(c, 0x0F, "sp_plasma:HP", "st", "20", true);
    check_row_field(c, 0x0F, "sp_plasma:HP", "rec", "43", true);
    check_row_field(c, 0x1C, "sp_buster:*", "st", "9", true);
    check_row_field(c, 0x1C, "sp_buster:*", "rec", "37", true);

    /* StanceHitRowTests */
    {
        const struct {
            int cid;
            const char *mid;
            int64_t atck;
        } st_hits[] = {
            {0x0C, "sp_webball:LP", 54}, {0x0C, "sp_webball:HP", 55},
            {0x22, "sp_jhadou:LP", 78},  {0x22, "sp_jhadou:HP", 80},
            {0x06, "sp_blast:LP", 0x31}, {0x06, "sp_blast:HP", 0x32},
        };
        for (size_t i = 0; i < N_OF(st_hits); i++) {
            const GenCharPage *p = get_page(c, st_hits[i].cid);
            const GenRow *r = p ? find_row(p, st_hits[i].mid) : NULL;
            CHECK(r && r->atck_no.present && r->atck_no.value == st_hits[i].atck);
        }
    }

    /* ShotAnimationRowTests */
    check_row_field(c, 0x22, "sp_hadou:LP", "st", "9", true);
    check_row_field(c, 0x22, "sp_hadou:LP", "rec", "53", true);
    check_row_field(c, 0x22, "sp_hadou:HP", "st", "9", true);
    check_row_field(c, 0x22, "sp_hadou:HP", "rec", "69", true);
    check_row_field(c, 0x22, "sp_jhadou:LP", "st", "12", true);
    check_row_field(c, 0x22, "sp_jhadou:LP", "rec", "38", true);
    check_row_field(c, 0x22, "sp_jhadou:HP", "st", "16", true);
    check_row_field(c, 0x22, "sp_jhadou:HP", "rec", "48", true);

    /* GuardedBlockRowTests */
    check_row_field(c, 0x2B, "sp_berserk:LP", "blk", "-15", true);
    check_row_field(c, 0x2B, "sp_berserk:HP", "blk", "-15", true);
    check_row_field(c, 0x2B, "sp_clawx:*", "blk", "-28", true);

    /* AssistStanceRowTests (remaining non-duplicated cases) */
    {
        const int zero_cids[2] = {0x00, 0x30};
        for (size_t ci = 0; ci < 2; ci++) {
            const GenCharPage *p = get_page(c, zero_cids[ci]);
            if (!p) continue;
            for (size_t i = 0; i < p->assists.n; i++) CHECK(!has_str(&p->assists.v[i].props, "Dmg:0"));
        }
        {
            const GenCharPage *p17 = get_page(c, 0x17);
            const GenCharPage *p07 = get_page(c, 0x07);
            const GenAssistRow *a17 = p17 ? find_assist(p17, "alpha") : NULL;
            const GenAssistRow *g07 = p07 ? find_assist(p07, "gamma") : NULL;
            CHECK(a17 && a17->air.present && !a17->air.value);
            CHECK(g07 && !g07->air.present);
        }
    }
}

/* ---- GeneratorTests + TimerAndAssistTests ---- */

static char *parent_dir_of(const char *path)
{
    const char *s1 = strrchr(path, '/');
    const char *s2 = strrchr(path, '\\');
    const char *sep = (s1 && (!s2 || s1 > s2)) ? s1 : s2;
    return sep ? util_xstrndup(path, (size_t)(sep - path)) : util_xstrdup(".");
}

static void test_generator_and_assists(const GenBuildOptions *opts, const GenPages *pages)
{
    const GenCharPage *p0 = &pages->v[0x00];
    char *ml0 = gen_render_ml(p0);
    char *out_dir = util_path_join(test_tmp(), "pages_ml_all");
    GenOutputs outs = gen_outputs_under(out_dir);

    /* test_all_characters_written */
    gen_outputs_write_all(pages, &outs, false);
    {
        StrList mls = util_list_dir(outs.ml_dir, "char_*.ml");
        StrList txts = util_list_dir(outs.docs_dir, "char_*.txt");
        char *idx = util_path_join(outs.docs_dir, "INDEX.md");
        CHECK_INT_EQ((int64_t)mls.n, 59);
        CHECK_INT_EQ((int64_t)txts.n, 59);
        CHECK(util_file_exists(idx));
        free(idx);
        strlist_free(&mls);
        strlist_free(&txts);
    }

    /* test_ml_structure: magic, CHAR line, 11 fields on every MOVE, Stand LP */
    {
        StrList lines = util_py_split(ml0, "\n");
        bool found_lp = false;
        CHECK(lines.n >= 2);
        if (lines.n >= 2) {
            CHECK_STR_EQ(lines.v[0], GEN_ML_MAGIC);
            CHECK(util_startswith(lines.v[1], "CHAR\t00\tRyu\t"));
        }
        for (size_t i = 0; i < lines.n; i++) {
            if (!util_startswith(lines.v[i], "MOVE\t")) continue;
            StrList f = util_py_split(lines.v[i], "\t");
            CHECK_INT_EQ((int64_t)f.n, 11);
            if (f.n == 11 && !strcmp(f.v[2], "Stand LP")) {
                found_lp = true;
                CHECK_STR_EQ(f.v[1], "NORM");
                CHECK_STR_EQ(f.v[3], "5LP");
                CHECK_STR_EQ(f.v[4], "4");
                CHECK_STR_EQ(f.v[5], "3");
                CHECK_STR_EQ(f.v[6], "8");
                CHECK_STR_EQ(f.v[7], "+4");
                CHECK_STR_EQ(f.v[8], "+3");
                CHECK_STR_EQ(f.v[9], "C");
            }
            strlist_free(&f);
        }
        CHECK(found_lp);
        strlist_free(&lines);
    }

    /* test_assists_present_for_ryu */
    CHECK_INT_EQ((int64_t)p0->assists.n, 3);
    if (p0->assists.n == 3) {
        CHECK_STR_EQ(p0->assists.v[0].slot, "alpha");
        CHECK_STR_EQ(p0->assists.v[1].slot, "beta");
        CHECK_STR_EQ(p0->assists.v[2].slot, "gamma");
        CHECK_STR_EQ(p0->assists.v[0].name, "Shoryuken (H)");
        CHECK_STR_EQ(p0->assists.v[0].kind, "Anti-air");
        CHECK_STR_EQ(p0->assists.v[1].kind, "Projectile");
        CHECK_STR_EQ(p0->assists.v[2].kind, "Expansion");
        CHECK_STR_EQ(p0->assists.v[0].thc, "Shinkuu Hadouken");
        CHECK_STR_EQ(p0->assists.v[1].thc, "Shinkuu Hadouken");
        CHECK(has_prop_sub(&p0->assists.v[0].props, "Pos:-48"));
        CHECK(has_prop_sub(&p0->assists.v[1].props, "Pos:+80"));
    }

    /* test_jobs_manifest: JOB_MAGIC, 59 CHAR lines, 6 fields on every JOB, Ryu jobs */
    {
        GenCharIds jids = gen_outputs_char_files(outs.jobs, ".txt");
        int n_chars = 0;
        bool found_5lp = false, found_2lk = false, found_jlp = false;
        CHECK_INT_EQ((int64_t)jids.n, 59);
        for (size_t ji = 0; ji < jids.n; ji++) {
            char *jp = gen_outputs_char_file(outs.jobs, jids.v[ji], ".txt");
            char *jt = util_read_text(jp);
            free(jp);
            CHECK(jt != NULL);
            if (!jt) continue;
            StrList lines = util_py_split(jt, "\n");
            CHECK(lines.n > 0 && !strcmp(lines.v[0], GEN_JOB_MAGIC));
            for (size_t i = 0; i < lines.n; i++) {
                if (util_startswith(lines.v[i], "CHAR\t")) {
                    n_chars++;
                } else if (util_startswith(lines.v[i], "JOB\t")) {
                    StrList f = util_py_split(lines.v[i], "\t");
                    CHECK_INT_EQ((int64_t)f.n, 6);
                    if (jids.v[ji] == 0x00 && f.n == 6) {
                        if (!strcmp(f.v[1], "norm_5lp")) {
                            found_5lp = true;
                            CHECK_STR_EQ(f.v[2], "NORM");
                            CHECK_STR_EQ(f.v[3], "5LP");
                            CHECK_STR_EQ(f.v[4], "auto");
                            CHECK_STR_EQ(f.v[5], "close");
                        } else if (!strcmp(f.v[1], "norm_2lk")) {
                            found_2lk = true;
                            CHECK_STR_EQ(f.v[4], "crouch");
                        } else if (!strcmp(f.v[1], "norm_jlp")) {
                            found_jlp = true;
                            CHECK(strstr(f.v[5], "air:12") != NULL);
                        }
                    }
                    strlist_free(&f);
                }
            }
            strlist_free(&lines);
            free(jt);
        }
        CHECK_INT_EQ(n_chars, 59);
        CHECK(found_5lp && found_2lk && found_jlp);
        VEC_FREE(&jids);
    }
    gen_outputs_free(&outs);
    free(out_dir);
    free(ml0);

    {
        PyRe *pos_re = pyre_cached("Pos:[+-]\\d+", 0);
        int playable_assists = 0;
        for (size_t ci = 0; ci < pages->n; ci++) {
            const GenCharPage *p = &pages->v[ci];
            StrMap seen;
            int n_norms = 0;
            smap_init(&seen);
            for (size_t i = 0; i < p->rows.n; i++) {
                const GenRow *r = &p->rows.v[i];
                CHECK(!smap_get(&seen, r->move_id, NULL));
                smap_set(&seen, r->move_id, smap_val_i(1));
                if (!strcmp(r->sec, "NORM")) {
                    n_norms++;
                    CHECK(!has_prop_sub(&r->props, "Invuln"));
                }
            }
            smap_free(&seen);
            CHECK(n_norms >= 18);

            if (p->char_id != 0x19 && p->char_id != 0x1A) {
                playable_assists++;
                CHECK_INT_EQ((int64_t)p->assists.n, 3);
                if (p->assists.n == 3) {
                    CHECK_STR_EQ(p->assists.v[0].slot, "alpha");
                    CHECK_STR_EQ(p->assists.v[1].slot, "beta");
                    CHECK_STR_EQ(p->assists.v[2].slot, "gamma");
                    for (size_t ai = 0; ai < 3; ai++) {
                        const GenAssistRow *a = &p->assists.v[ai];
                        bool has_pos = false;
                        CHECK(a->name[0] != '\0' && strcmp(a->name, "-") != 0);
                        CHECK(a->kind[0] != '\0' && strcmp(a->kind, "-") != 0);
                        CHECK(a->thc[0] != '\0' && strcmp(a->thc, "-") != 0);
                        for (size_t pi = 0; pi < a->props.n; pi++) {
                            PyReMatch *m = pyre_search(pos_re, a->props.v[pi], 0, PYRE_END);
                            if (m) {
                                has_pos = true;
                                pyre_match_free(m);
                                break;
                            }
                        }
                        CHECK(has_pos);
                    }
                }
            }
        }
        CHECK_INT_EQ(playable_assists, 57);
    }

    {
        static const struct {
            int cid;
            const char *name;
            const char *dur;
        } durs[] = {
            {0x05, "Ouroboros", "Dur:240F"},
            {0x07, "Berserker Charge", "Dur:480F"},
            {0x12, "Plasma Field", "Dur:600F"},
            {0x32, "Super Armor", "Dur:600F"},
        };
        for (size_t i = 0; i < N_OF(durs); i++) {
            const GenRow *r = find_row_name(&pages->v[durs[i].cid], durs[i].name);
            CHECK(r != NULL && has_str(&r->props, durs[i].dur));
        }
        CHECK(pages->v[0x13].assists.n == 3 && has_str(&pages->v[0x13].assists.v[2].props, "Dur:300F"));
        CHECK(pages->v[0x15].assists.n == 3 && has_str(&pages->v[0x15].assists.v[0].props, "Dur:360F"));
        {
            PyRe *dur_range_re = pyre_cached("Dur:\\d+-\\d+F", 0);
            bool has_range = false;
            if (pages->v[0x0A].assists.n == 3) {
                const StrList *ps = &pages->v[0x0A].assists.v[2].props;
                for (size_t pi = 0; pi < ps->n; pi++) {
                    PyReMatch *m = pyre_search(dur_range_re, ps->v[pi], 0, PYRE_END);
                    if (m) {
                        has_range = true;
                        pyre_match_free(m);
                        break;
                    }
                }
            }
            CHECK(has_range);
        }
        CHECK(pages->v[0x2F].assists.n == 3 && strstr(pages->v[0x2F].assists.v[2].thc, "Homuraken") != NULL);
        CHECK(pages->v[0x0A].assists.n == 3 && pages->v[0x0A].assists.v[0].thc[0] != '\0');
        {
            const GenCharPage *p25 = &pages->v[0x25];
            int n_tele = 0;
            for (size_t i = 0; i < p25->rows.n; i++) {
                if (strstr(p25->rows.v[i].name, "Teleport")) {
                    n_tele++;
                    CHECK_STR_EQ(p25->rows.v[i].input, "623/421+PP/KK");
                }
            }
            CHECK(n_tele > 0);
        }
    }

    {
        const char *ext_s =
            "{\"full_page\":true,\"traits\":[\"Test trait\"],"
            "\"assists\":{\"alpha\":{\"name\":\"Custom Alpha\",\"type\":\"Anti-air\"}},"
            "\"command_normals\":[{\"key\":\"cmd_test\",\"name\":\"Test Overhead\",\"command\":\"6+HP\","
            "\"state\":\"7:2\",\"atck_no\":\"0x02\",\"properties\":[\"Overhead\"],"
            "\"measure\":{\"input\":\"6+HP\",\"distance\":\"close\"}}],"
            "\"normals_extra\":{\"2HK\":{\"properties\":[\"Sweep\"]}}}";
        PyJson *ext = pyjson_loads(ext_s, strlen(ext_s), NULL);
        GenCharPage p = {0};
        char *err = NULL;
        CHECK(gen_build_page(opts, 0x00, NULL, NULL, ext, &p, &err));
        free(err);
        {
            char *ml = gen_render_ml(&p);
            char *jobs = gen_render_jobs(&p);
            CHECK(strstr(ml, "CHAR\t00\tRyu\tfull") != NULL);
            CHECK(strstr(ml, "TRAIT\tTest trait") != NULL);
            CHECK(strstr(ml, "ASSIST\talpha\tCustom Alpha\tAnti-air") != NULL);
            CHECK(strstr(ml, "MOVE\tCMD\tTest Overhead\t6+HP") != NULL);
            {
                PyReMatch *sm = pyre_search(pyre_cached("MOVE\\tNORM\\tCrouch HK\\t2HK\\t[^\\n]*Low,Sweep", 0), ml, 0, PYRE_END);
                CHECK(sm != NULL);
                pyre_match_free(sm);
            }
            CHECK(strstr(jobs, "JOB\tcmd_test\tCMD\t6+HP\tstand\tclose") != NULL);
            free(ml);
            free(jobs);
        }
        gen_page_free(&p);
        pyjson_free(ext);
    }

    {
        char *dir = move_catalog_override_dir(opts->root);
        PyJson *ov = move_catalog_load_overrides(dir, 0x05);
        PyJson *mv = pyjson_obj_get(ov, "moves");
        PyJson *our = mv ? pyjson_obj_get(mv, "sp_ouroboros") : NULL;
        GenCharPage p = {0};
        char *err = NULL;
        free(dir);
        if (!our) {
            our = pyjson_new_object();
            if (mv) pyjson_obj_set(mv, "sp_ouroboros", our);
        }
        pyjson_obj_set(our, "duration", pyjson_new_int(123));
        CHECK(gen_build_page(opts, 0x05, NULL, NULL, ov, &p, &err));
        free(err);
        {
            const GenRow *our_row = find_row_name(&p, "Ouroboros");
            CHECK(our_row && has_str(&our_row->props, "Dur:123F"));
            CHECK(our_row && !has_str(&our_row->props, "Dur:240F"));
        }
        gen_page_free(&p);
        pyjson_free(ov);
    }
}

/* ---- StarterPageTests + FullPageBatchC/D/E + FormMoveRowTests ---- */

static void test_starter_and_batch_pages(const GenPages *pages)
{
    CHECK(has_str(&pages->v[0x38].assists.v[1].props, "Invuln:1-9F"));
    CHECK(has_str(&pages->v[0x08].assists.v[0].props, "Invuln:1-3F"));
    {
        static const struct {
            int cid;
            const char *name;
            const char *prop;
        } invulns[] = {
            {0x00, "Shoryuken (LP)", "Invuln:1-13F"},
            {0x00, "Shoryuken (HP)", "Invuln:1-14F"},
            {0x06, "Gene Splice (LP)", "Invuln:1-7F"},
            {0x06, "Gene Splice (HP)", "Invuln:1-7F"},
            {0x38, "Captain Corridor (LP)", "Invuln:1-7F"},
            {0x38, "Captain Corridor (HP)", "Invuln:1-9F"},
            {0x05, "Warp (Teleport) (LP)", "Invuln:18-32F"},
            {0x05, "Warp (Teleport) (HP)", "Invuln:18-32F"},
            {0x05, "Warp (Teleport) (LK)", "Invuln:18-32F"},
            {0x05, "Warp (Teleport) (HK)", "Invuln:18-32F"},
            {0x1E, "Ashura Senkuu F (PP)", "Invuln:1-56F"},
            {0x26, "Warp (L)", "Invuln:6-34F"},
            {0x0A, "Power Drain (LK)", "Armor"},
            {0x0A, "Goodnight Sugah", "Armor"},
        };
        for (size_t i = 0; i < N_OF(invulns); i++) {
            const GenRow *r = find_row_name(&pages->v[invulns[i].cid], invulns[i].name);
            CHECK(r != NULL && has_str(&r->props, invulns[i].prop));
        }
        {
            const GenRow *r = find_row_name(&pages->v[0x25], "Yoga Teleport (L)");
            CHECK(r != NULL && has_prop_sub(&r->props, "Invuln:"));
        }
        CHECK(has_str(&pages->v[0x0A].assists.v[2].props, "Armor"));
    }

    {
        static const int batch_c[16] = {0x01, 0x02, 0x03, 0x04, 0x07, 0x08, 0x09, 0x0B,
                                        0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13};
        static const int batch_d[12] = {0x14, 0x15, 0x16, 0x1B, 0x1C, 0x1D, 0x1F, 0x20, 0x22, 0x23, 0x24, 0x25};
        static const int batch_e[16] = {0x29, 0x2A, 0x2B, 0x2D, 0x2E, 0x2F, 0x30, 0x31,
                                        0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x39, 0x3A};
        int n_full = 0;
        for (size_t ci = 0; ci < pages->n; ci++) {
            const GenCharPage *p = &pages->v[ci];
            bool is_abyss = p->char_id == 0x18 || p->char_id == 0x19 || p->char_id == 0x1A;
            if (p->full) {
                n_full++;
                CHECK(!is_abyss);
                CHECK(p->traits.n >= 2 && p->traits.n <= 6);
                CHECK(p->assists.n > 0);
            } else {
                CHECK(is_abyss);
            }
            for (size_t i = 0; i < p->rows.n; i++) {
                const GenRow *r = &p->rows.v[i];
                if (!strcmp(r->sec, "CMD")) {
                    char *dn = gen_build_disp_name(r);
                    CHECK(gen_page_text_width(dn) <= 22);
                    free(dn);
                }
            }
        }
        CHECK_INT_EQ(n_full, 56);
        for (size_t i = 0; i < N_OF(batch_c); i++) {
            const GenCharPage *p = &pages->v[batch_c[i]];
            CHECK(p->full && p->traits.n >= 4 && p->traits.n <= 5 && p->assists.n > 0);
        }
        for (size_t i = 0; i < N_OF(batch_d); i++) {
            const GenCharPage *p = &pages->v[batch_d[i]];
            CHECK(p->full && p->traits.n >= 4 && p->traits.n <= 5 && p->assists.n > 0);
        }
        for (size_t i = 0; i < N_OF(batch_e); i++) {
            const GenCharPage *p = &pages->v[batch_e[i]];
            CHECK(p->full && p->traits.n >= 4 && p->traits.n <= 5 && p->assists.n > 0);
            for (size_t ti = 0; ti < p->traits.n; ti++) CHECK(gen_page_text_width(p->traits.v[ti]) <= 170);
        }
    }

    {
        static const struct {
            int cid;
            const char *name;
            const char *inp;
        } cmd_names[] = {
            {0x00, "Collarbone Breaker", "6+HP"},
            {0x1E, "Zugai Hasatsu", "6+HP"},
            {0x1E, "Hop Kick", "6+HK"},
            {0x1E, "Jigoku Guruma", "63214+HK"},
            {0x05, "Slide", "3+HK"},
            {0x21, "Forward HK (slide)", "6+HK"},
            {0x21, "Back Heavy Kick (hop)", "4+HK"},
            {0x27, "Inazuma Kick", "6+HK"},
        };
        for (size_t i = 0; i < N_OF(cmd_names); i++) {
            const GenRow *r = find_row_name(&pages->v[cmd_names[i].cid], cmd_names[i].name);
            CHECK(r != NULL && !strcmp(r->input, cmd_names[i].inp));
        }
        {
            const GenRow *r1 = find_row_name(&pages->v[0x25], "Yoga Float");
            const GenRow *r2 = find_row_name(&pages->v[0x26], "Flight");
            const GenRow *r3 = find_row_name(&pages->v[0x2C], "Flight");
            CHECK(r1 && !strcmp(r1->st, "-") && !strcmp(r1->act, "-"));
            CHECK(r2 && !strcmp(r2->st, "-") && !strcmp(r2->act, "-"));
            CHECK(r3 && !strcmp(r3->st, "-") && !strcmp(r3->act, "-"));
        }
        {
            const GenRow *r;
            r = find_row(&pages->v[0x26], "sp_warp:L");
            CHECK(r && util_endswith(r->setup, "non_attack"));
            r = find_row(&pages->v[0x26], "sp_warp:H");
            CHECK(r && util_endswith(r->setup, "non_attack"));
            r = find_row(&pages->v[0x26], "sp_fly:*");
            CHECK(r && util_endswith(r->setup, "non_attack"));
            r = find_row(&pages->v[0x26], "sp_skull:*");
            CHECK(r && strstr(r->measure_input, "[2]8+LP,w:12,LP") != NULL);
            r = find_row(&pages->v[0x28], "sp_escape:*");
            CHECK(r && strstr(r->measure_input, "[2]8+LP,w:30,[LP]") != NULL);
            r = find_row_name(&pages->v[0x1E], "Jigoku Guruma");
            CHECK(r && r->props.n == 1 && !strcmp(r->props.v[0], "Throw"));
        }
        {
            static const char *const rogue_skips[3] = {"sp_leap:LK", "sp_screw:*", "sp_shungoku:*"};
            for (size_t i = 0; i < 3; i++) {
                const GenRow *r = find_row(&pages->v[0x0A], rogue_skips[i]);
                CHECK(r && !strcmp(r->setup, "skip"));
            }
        }
        {
            const GenCharPage *p0a = &pages->v[0x0A];
            int n_rep = 0;
            for (size_t i = 0; i < p0a->rows.n; i++) {
                const GenRow *rr = &p0a->rows.v[i];
                if (util_startswith(rr->move_id, "sp_repeat:")) {
                    n_rep++;
                    CHECK(!setup_has_tok(rr->setup, "non_attack") && !strcmp(rr->guard, "auto"));
                }
            }
            CHECK(n_rep > 0);
        }
    }

    {
        const GenRow *r;
        r = find_row(&pages->v[0x23], "sp_zenten:*");
        CHECK(r && !strcmp(r->measure_input, "236+Start"));
        r = find_row(&pages->v[0x23], "sp_kouten:*");
        CHECK(r && !strcmp(r->measure_input, "214+Start"));
        r = find_row(&pages->v[0x23], "sp_densetsu:*");
        CHECK(r && !strcmp(r->measure_input, "236236+Start"));

        r = find_row(&pages->v[0x03], "cmd_6_hk");
        CHECK(r && strcmp(r->setup, "skip") != 0);
        r = find_row(&pages->v[0x03], "sp_silhouette:*");
        CHECK(r && strcmp(r->setup, "skip") != 0);
        r = find_row(&pages->v[0x04], "sp_cobras:*");
        CHECK(r && util_endswith(r->setup, "non_attack"));
        r = find_row(&pages->v[0x11], "sp_return:*");
        CHECK(r && util_endswith(r->setup, "non_attack"));
        r = find_row(&pages->v[0x13], "sp_fantome:LK");
        CHECK(r && util_endswith(r->setup, "non_attack"));
        r = find_row(&pages->v[0x01], "sp_blizzard:*");
        CHECK(r && strstr(r->setup, "pre:421+LK|wait_act") != NULL);

        {
            static const struct {
                int cid;
                const char *mid;
            } batch_d_non_atk[] = {
                {0x14, "sp_wall:*"},     {0x14, "sp_hofuku:LK"},  {0x15, "sp_daichi_catch:LK"},
                {0x1C, "sp_beat:*"},     {0x1D, "sp_item:LP"},    {0x1D, "sp_beat:*"},
                {0x20, "sp_hellcat:*"},  {0x22, "sp_shungoku:*"}, {0x23, "sp_otoko:*"},
                {0x24, "sp_revenge:LP"},
            };
            static const struct {
                int cid;
                const char *mid;
            } batch_e_non_atk[] = {
                {0x29, "sp_powerup:*"},  {0x2B, "sp_birdie:LK"},
                {0x2D, "sp_devital:*"},  {0x2E, "cmd_hp_lk"},     {0x31, "sp_tele:*"},
                {0x31, "sp_grapple:*"},  {0x31, "sp_power:*"},    {0x33, "cmd_hp_lk"},
                {0x3A, "sp_plane:L"},
            };
            for (size_t i = 0; i < N_OF(batch_d_non_atk); i++) {
                const GenRow *nr = find_row(&pages->v[batch_d_non_atk[i].cid], batch_d_non_atk[i].mid);
                CHECK(nr && setup_has_tok(nr->setup, "non_attack"));
            }
            for (size_t i = 0; i < N_OF(batch_e_non_atk); i++) {
                const GenRow *nr = find_row(&pages->v[batch_e_non_atk[i].cid], batch_e_non_atk[i].mid);
                CHECK(nr && util_endswith(nr->setup, "non_attack"));
            }
            r = find_row(&pages->v[0x22], "sp_shungoku:*");
            CHECK(r && util_endswith(r->setup, "close,gauge:3,non_attack,form:dark"));
        }

        {
            static const struct {
                int cid;
                const char *mid;
            } measurable[] = {
                {0x1B, "cmd_6_hp"},        {0x22, "sp_shinkuu:*"},   {0x24, "sp_spike:LK"},
                {0x24, "sp_killerbee:*"},  {0x25, "sp_inferno:*"},   {0x1D, "sp_buster:*"},
                {0x2A, "sp_lstorm:*"},     {0x2A, "sp_hail:*"},      {0x2A, "cmd_hp_lk"},
                {0x30, "sp_coil:LP"},      {0x30, "sp_coil:HP"},     {0x30, "sp_jcoil:LK"},
                {0x30, "sp_jcoil:HK"},     {0x30, "sp_strike:LK"},   {0x30, "sp_strike:HK"},
                {0x30, "sp_destroyer:*"},  {0x31, "sp_tobashi:*"},   {0x34, "sp_rocket:LP"},
                {0x34, "sp_hforce:*"},     {0x35, "sp_inferno:*"},   {0x35, "sp_armageddon:*"},
                {0x39, "sp_berserker:LP"}, {0x39, "cmd_hp_lk"},      {0x3A, "sp_fire:LP"},
            };
            for (size_t i = 0; i < N_OF(measurable); i++) {
                const GenRow *mr = find_row(&pages->v[measurable[i].cid], measurable[i].mid);
                CHECK(mr && strcmp(mr->setup, "skip") != 0);
            }
        }

        {
            static const struct {
                int cid;
                const char *mid;
            } dead[] = {
                {0x1B, "sp_shichisei:*"}, {0x1F, "sp02:*"},       {0x29, "pl_stand_ret:*"},
                {0x2F, "sp_bushin:*"},    {0x31, "sp_hmetamor:*"}, {0x39, "sp_fatal:*"},
                {0x39, "sp_charge:*"},
            };
            for (size_t i = 0; i < N_OF(dead); i++) CHECK(!find_row(&pages->v[dead[i].cid], dead[i].mid));
            {
                const GenCharPage *p39 = &pages->v[0x39];
                for (size_t i = 0; i < p39->rows.n; i++) {
                    CHECK(strstr(p39->rows.v[i].name, "Fatal Claw (not used)") == NULL);
                    CHECK(strstr(p39->rows.v[i].name, "Berserker Charge (not used)") == NULL);
                }
            }
        }

        {
            static const struct {
                int cid;
                const char *prefix;
                const char *prop;
            } props[] = {
                {0x24, "Cannon Revenge", "Counter"},
                {0x20, "Hell Cat", "Throw"},
                {0x2D, "Devitalization", "Throw"},
                {0x30, "Carbonadium Coil", "Throw"},
                {0x31, "Six-hand Grapple", "Throw"},
            };
            for (size_t i = 0; i < N_OF(props); i++) {
                const GenCharPage *p = &pages->v[props[i].cid];
                int n_hit = 0;
                for (size_t ri = 0; ri < p->rows.n; ri++) {
                    if (util_startswith(p->rows.v[ri].name, props[i].prefix)) {
                        n_hit++;
                        CHECK(has_str(&p->rows.v[ri].props, props[i].prop));
                    }
                }
                CHECK(n_hit > 0);
            }
        }

        {
            r = find_row(&pages->v[0x14], "giant_lp:*");
            CHECK(r && strstr(r->setup, "pre:214+PP|150") != NULL && strstr(r->setup, "no_idle") != NULL);
            r = find_row(&pages->v[0x14], "giant_hp:*");
            CHECK(r && util_endswith(r->setup, "no_idle,form:giant"));
            r = find_row(&pages->v[0x14], "giant_rush:*");
            CHECK(r && !strcmp(r->setup, "skip"));
            r = find_row(&pages->v[0x17], "sp_crackdown:LK");
            CHECK(r && strstr(r->setup, "point_blank") != NULL);
            r = find_row(&pages->v[0x17], "sp_crackdown:HK");
            CHECK(r && strstr(r->setup, "point_blank") != NULL);
        }
    }
}

/* ---- MergeMeasuredTests (mutates ryu page in place; runs last) ---- */

static void test_merge_measured(GenCharPage *ryu_page)
{
    GenPages plist = {ryu_page, 1, 1};
    GenMeasurements ms = {0};
    PyJson *mm;

    VEC_PUSH(&ms, ((GenMeasured){0x00, util_xstrdup("norm_5lp"), util_xstrdup("OK"), util_xstrdup("4"), util_xstrdup("3"),
                                 util_xstrdup("3"), util_xstrdup("8"), util_xstrdup("+4"), util_xstrdup("+3"),
                                 util_xstrdup("")}));
    VEC_PUSH(&ms, ((GenMeasured){0x00, util_xstrdup("norm_5mp"), util_xstrdup("OK"), util_xstrdup("7"), util_xstrdup("6"),
                                 util_xstrdup("6"), util_xstrdup("16"), util_xstrdup("-3"), util_xstrdup("-8"),
                                 util_xstrdup("")}));
    VEC_PUSH(&ms, ((GenMeasured){0x00, util_xstrdup("norm_5hp"), util_xstrdup("NO_HIT"), util_xstrdup(""), util_xstrdup(""),
                                 util_xstrdup(""), util_xstrdup(""), util_xstrdup(""), util_xstrdup(""),
                                 util_xstrdup("dummy out of range")}));
    VEC_PUSH(&ms, ((GenMeasured){0x00, util_xstrdup("norm_jlk"), util_xstrdup("OK"), util_xstrdup("99"), util_xstrdup("3"),
                                 util_xstrdup("3"), util_xstrdup("0"), util_xstrdup("+3"), util_xstrdup("+1"),
                                 util_xstrdup("")}));

    mm = gen_merge_measured(&plist, &ms);
    CHECK(mm && pyjson_type(mm) == PYJSON_ARRAY);
    {
        const GenRow *lp = find_row(ryu_page, "norm_5lp");
        const GenRow *mp = find_row(ryu_page, "norm_5mp");
        const GenRow *hp = find_row(ryu_page, "norm_5hp");
        const GenRow *lk = find_row(ryu_page, "norm_5lk");
        CHECK(lp && !strcmp(lp->src, "M"));
        CHECK(mp && !strcmp(mp->src, "M") && !strcmp(mp->st, "7"));
        CHECK(hp && !strcmp(hp->src, "C"));
        CHECK(lk && !strcmp(lk->src, "C"));
    }
    if (mm) {
        bool has_5lp = false, has_5mp = false, has_5hp = false, has_jlk = false;
        for (size_t i = 0; i < pyjson_arr_len(mm); i++) {
            const PyJson *e = pyjson_arr_get(mm, i);
            const char *mid = pyjson_get_str(pyjson_obj_get(e, "move_id"));
            const PyJson *kind = pyjson_obj_get(e, "kind");
            const PyJson *air = pyjson_obj_get(e, "air");
            CHECK(kind && pyjson_type(kind) == PYJSON_STRING);
            CHECK(air && pyjson_type(air) == PYJSON_BOOL);
            if (!strcmp(mid, "norm_5lp")) has_5lp = true;
            if (!strcmp(mid, "norm_5mp")) {
                const PyJson *d = pyjson_obj_get(e, "deltas");
                const PyJson *st = d ? pyjson_obj_get(d, "st") : NULL;
                has_5mp = true;
                CHECK(st && pyjson_type(st) == PYJSON_INT && pyjson_get_int(st) == 1);
                CHECK(!pyjson_get_bool(air));
            }
            if (!strcmp(mid, "norm_5hp")) {
                has_5hp = true;
                CHECK_STR_EQ(pyjson_get_str(pyjson_obj_get(e, "status")), "NO_HIT");
            }
            if (!strcmp(mid, "norm_jlk")) {
                has_jlk = true;
                CHECK(pyjson_get_bool(air));
            }
        }
        CHECK(!has_5lp && has_5mp && has_5hp && has_jlk);
    }

    /* write merged page + mismatch files and verify char_00.md, INDEX.md and --check */
    {
        char *out_dir = util_path_join(test_tmp(), "pages_ml_merge");
        GenOutputs outs = gen_outputs_under(out_dir);
        char *mm_dir = util_path_join(outs.docs_dir, "mismatches");
        GenCharIds c00 = {0};
        char *md_path, *idx_path, *md, *idx;
        char *bdir, *exe;

        VEC_PUSH(&c00, 0x00);
        gen_outputs_write_all(&plist, &outs, true);
        gen_outputs_write_mismatches(mm_dir, mm, &c00);

        md_path = util_path_join(mm_dir, "char_00.md");
        idx_path = util_path_join(mm_dir, "INDEX.md");
        md = util_read_text(md_path);
        idx = util_read_text(idx_path);
        CHECK(md && strstr(md, "Stand MP") != NULL);
        CHECK(idx && strstr(idx, "(char_00.md)") != NULL);
        free(md);
        free(idx);
        free(md_path);
        free(idx_path);

        bdir = parent_dir_of(test_tmp());
        exe = util_path_join(bdir, "gen_movelists.exe");
        if (util_file_exists(exe)) {
            const char *argv[6] = {exe, "--chars", "00", "--out-root", out_dir, "--check"};
            ProcResult pr = {0};
            bool ok = proc_run(argv, 6, NULL, &pr, NULL, NULL);
            CHECK(ok && pr.code == 0);
            proc_result_free(&pr);
        } else {
            CHECK(false);
        }
        free(exe);
        free(bdir);
        VEC_FREE(&c00);
        free(mm_dir);
        gen_outputs_free(&outs);
        free(out_dir);
    }

    pyjson_free(mm);
    gen_merge_measurements_free(&ms);
}

void suite_pages_movelists(void)
{
    FdPlDatCharData ryu;
    FdI64Map ref_damage = {0};
    BounceVec bounce = {0};
    char *err = NULL;
    MlCache cache;
    bool all_built = true;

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

    memset(&cache, 0, sizeof cache);
    cache.opts.root = test_root();
    cache.opts.disc = NULL;
    cache.opts.ref_damage = &ref_damage;
    cache.opts.bounce = &bounce;

    for (int cid = 0; cid < GEN_ALL_CHARS; cid++) {
        if (!get_page(&cache, cid)) {
            all_built = false;
            break;
        }
        gen_build_timing_clear_caches();
        move_catalog_src_cache_clear();
        frame_data_cmd_caches_clear();
        rearm_src_cache_clear();
    code_timing_reader_caches_clear();
        code_timing_reader_caches_clear();
    }

    if (all_built) {
        GenPages pages = {cache.pages, GEN_ALL_CHARS, GEN_ALL_CHARS};
        test_normals_and_hitstun(&cache);
        test_busy_times(&cache);
        test_spawn_rows(&cache);
        test_busy_timer_rows_and_loops(&cache);
        test_hit_row_from_tables_or_animation(&cache);
        test_targeted_page_regressions(&cache);
        test_generator_and_assists(&cache.opts, &pages);
        test_starter_and_batch_pages(&pages);
        test_merge_measured(&cache.pages[0]);
    }

    for (int i = 0; i < GEN_ALL_CHARS; i++) {
        if (cache.loaded[i]) gen_page_free(&cache.pages[i]);
    }
    gen_build_timing_clear_caches();
    move_catalog_src_cache_clear();
    frame_data_cmd_caches_clear();
    frame_data_clear_source_caches();
    rearm_src_cache_clear();
    code_timing_reader_caches_clear();
    for (size_t i = 0; i < bounce.n; i++) free(bounce.v[i].comment);
    VEC_FREE(&bounce);
    frame_data_map_free(&ref_damage);
}
