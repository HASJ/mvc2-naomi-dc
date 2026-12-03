/* The cases of tools/test_movelists.py that run the page code on made-up input, as the suite pages_movelists.
 *
 *   - BusyTimerCallSiteTests.test_refill_replays_the_timer_and_the_freeze and LoopsTests.test_refill_replays_the_loops,
 *     on made-up animations
 *   - MergeMeasuredTests, made-up measurements merged into a copy of Ryu's shared page (pages_shared.h)
 *
 * The Python cases that pin rows of real pages (PlainNormalPickTests, HitstunInitTickTests,
 * AirborneAdvantageMergeTests, NonAttackBusyTimeTests, InitStepBusyTimeTests, SpawnFlagValueTests, SpawnRowsTests'
 * rows, BusyTimerRowTests, LoopsTests.test_akumas_tatsumaki_matches_the_measured_active_and_recovery,
 * HitRowFromTablesOrAnimationTests, CatalogHitRowsTests, CommandGrabFreezeTests, GroundOrAirRowTests,
 * GuardedBlockRowTests, StarterPageTests, FullPageBatchC/D/E, FormMoveRowTests' rows) and those that check the
 * structure of the written files (GeneratorTests, TimerAndAssistTests) are not ported: the suite pages_generated
 * compares every generated file with the tracked one. SpawnRowsTests.test_every_spawn_override_cites_its_source is
 * there too. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame_data.h"
#include "gen_build.h"
#include "gen_build_timing.h"
#include "gen_page.h"
#include "pages_shared.h"
#include "pyjson.h"
#include "test.h"
#include "util.h"

void suite_pages_movelists(void);

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

#define find_row pages_shared_row

/* ---- BusyTimerCallSiteTests + LoopsTests: refill on made-up animations ---- */

static void test_refill(void)
{
    char *err = NULL;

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
                "{\"kind\":\"spec\",\"air\":false,\"extra\":[],"
                "\"busy_timer\":{\"ticks\":5,\"source\":\"s_pl00.c:1\"},\"freeze\":45}";
            const char *bt_s = "{\"ticks\":5,\"source\":\"s_pl00.c:1\"}";
            const GenState st[2] = {{22, 1, false}, {22, 2, false}};
            GenRow row = gen_row_new("SPEC", "Test", "236P"), again = {0};
            GenFillOpts fo = gen_build_fill_opts_default();
            PyJson *bt = pyjson_loads(bt_s, strlen(bt_s), NULL);
            fo.busy_timer = bt;
            fo.freeze = 45;
            err = NULL;
            CHECK(gen_build_fill_timing(&row, &d, st, 2, (GenOptionalInt){false, 0}, false, &empty_ref, NULL, 0, &fo,
                                        &err));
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
                    "{\"kind\":\"spec\",\"air\":false,\"extra\":[],"
                    "\"busy_timer\":{\"ticks\":5,\"source\":\"s_pl00.c:1\"},"
                    "\"freeze\":45,\"non_attack_ov\":true}";
                const GenState st1[1] = {{21, 1, false}};
                GenRow one = gen_row_new("SPEC", "Test", "236P"), again2 = {0};
                GenFillOpts fo2 = gen_build_fill_opts_default();
                fo2.busy_timer = bt;
                fo2.freeze = 45;
                err = NULL;
                CHECK(gen_build_fill_timing(&one, &d, st1, 1, (GenOptionalInt){true, 0}, false, &empty_ref, NULL, 0,
                                            &fo2, &err));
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
            const char *lp_s =
                "{\"state\":\"21:2\",\"count\":2,\"enter\":9,\"then\":\"21:3\",\"source\":\"s_pl1e.c:1421\"}";
            const char *rc_s =
                "{\"kind\":\"spec\",\"air\":false,\"extra\":[],"
                "\"loops\":{\"state\":\"21:2\",\"count\":2,\"enter\":9,\"then\":\"21:3\","
                "\"source\":\"s_pl1e.c:1421\"}}";
            const GenState st[3] = {{21, 1, false}, {21, 2, false}, {21, 3, false}};
            GenRow row = gen_row_new("SPEC", "Test", "214K"), again = {0};
            GenFillOpts fo = gen_build_fill_opts_default();
            PyJson *lp = pyjson_loads(lp_s, strlen(lp_s), NULL);
            PyJson *v1, *v2;
            fo.loops = lp;
            err = NULL;
            CHECK(gen_build_fill_timing(&row, &d, st, 3, (GenOptionalInt){true, 0}, false, &empty_ref, NULL, 0, &fo,
                                        &err));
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

/* ---- MergeMeasuredTests, on a copy of Ryu's shared page (the merge changes the page) ---- */

/* a measured result of Ryu: move_id, status, st, act, act_hits, rec, hit, blk, note */
static void push_measured(GenMeasurements *ms, const char *mid, const char *status, const char *st, const char *act,
                          const char *act_hits, const char *rec, const char *hit, const char *blk, const char *note)
{
    GenMeasured m = {0x00, util_xstrdup(mid), util_xstrdup(status), util_xstrdup(st), util_xstrdup(act),
                     util_xstrdup(act_hits), util_xstrdup(rec), util_xstrdup(hit), util_xstrdup(blk),
                     util_xstrdup(note)};
    VEC_PUSH(ms, m);
}

static void test_merge_measured(GenCharPage *ryu_page)
{
    GenPages plist = {ryu_page, 1, 1};
    GenMeasurements ms = {0};
    PyJson *mm;

    push_measured(&ms, "norm_5lp", "OK", "4", "3", "3", "8", "+4", "+3", "");
    push_measured(&ms, "norm_5mp", "OK", "7", "6", "6", "16", "-3", "-8", "");
    push_measured(&ms, "norm_5hp", "NO_HIT", "", "", "", "", "", "", "dummy out of range");
    push_measured(&ms, "norm_jlk", "OK", "99", "3", "3", "0", "+3", "+1", "");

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

    /* write the merged page and the mismatch files, and read char_00.md and INDEX.md */
    {
        char *out_dir = util_path_join(test_tmp(), "pages_ml_merge");
        GenOutputs outs = gen_outputs_under(out_dir);
        char *mm_dir = util_path_join(outs.docs_dir, "mismatches");
        GenCharIds c00 = {0};
        char *md_path, *idx_path, *md, *idx;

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
    GenCharPage ryu;
    calc_root_set(test_root());
    test_refill();
    if (pages_shared_copy(0x00, &ryu)) {
        test_merge_measured(&ryu);
        gen_page_free(&ryu);
    }
}
