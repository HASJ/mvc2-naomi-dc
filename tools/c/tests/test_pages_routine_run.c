/* Generator-integrated routine_run tests from tools/move_editor/test_routine_run.py.
 *
 * Ports the classes and _row_run cases not in tests/test_routine_run.c:
 *   - GeneratorTests (all 5 tests). test_no_environment_variable_switches_the_run_off holds by construction in C,
 *     because nothing reads MVC2_NO_ROUTINE_RUN; the case still sets the variable and checks the run (total 55)
 *   - TimerOverrideTests (all 4 tests)
 *   - FacingTests (1 test)
 *   - StopGainRuleTests (all 9 tests)
 *   - Task43dShapeTests._row_run and press cases (juggernaut_punch_and_quake, chun_li_hyakuretsukyaku, presses_in_move)
 *   - Round9RunTests._row_run cases (hit_flag whiff, renda_check, animation_without_end, pl_frame_jump during freeze,
 *     start_routine_2/col_work/target_w/hyper_timer, item6 rocket/nightmare/storm/flammeile/engetsu/field)
 *
 * row_run takes the states and the recipe fields from the built page row, where the Python's _row_run takes them from
 * the catalog path. The page row holds the states and the recipe the catalog gave it, so both feed the same inputs to
 * gen_build_run_move, and the literals are the Python's. This saves a second catalog build per case. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "c_data.h"
#include "calc_core.h"
#include "code_timing.h"
#include "csrc.h"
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

void suite_pages_routine_run(void);

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

typedef struct {
    GenBuildOptions opts;
    GenCharPage pages[GEN_ALL_CHARS];
    bool page_loaded[GEN_ALL_CHARS];
    FdPlDatCharData datas[GEN_ALL_CHARS];
    bool data_loaded[GEN_ALL_CHARS];
} RunSuiteCtx;

static const GenCharPage *get_page(RunSuiteCtx *c, int cid)
{
    if (!c->page_loaded[cid]) {
        char *err = NULL;
        bool ok = gen_build_page(&c->opts, cid, NULL, NULL, NULL, &c->pages[cid], &err);
        if (!ok) {
            fprintf(stderr, "pages_routine_run: build_page %02x failed: %s\n", (unsigned)cid, err ? err : "");
            CHECK(ok);
            free(err);
            return NULL;
        }
        free(err);
        c->page_loaded[cid] = true;
    }
    return &c->pages[cid];
}

static const FdPlDatCharData *get_data(RunSuiteCtx *c, int cid)
{
    if (!c->data_loaded[cid]) {
        char *err = NULL;
        if (frame_data_load_char_binary(test_root(), cid, NULL, &c->datas[cid], &err) != FD_OK) {
            fprintf(stderr, "pages_routine_run: load_char_binary %02x failed: %s\n", (unsigned)cid, err ? err : "");
            CHECK(false);
            free(err);
            return NULL;
        }
        c->data_loaded[cid] = true;
    }
    return &c->datas[cid];
}

static const GenRow *find_row(const GenCharPage *p, const char *mid)
{
    for (size_t i = 0; i < p->rows.n; i++) {
        if (!strcmp(p->rows.v[i].move_id, mid)) return &p->rows.v[i];
    }
    return NULL;
}

static GenOptionalInt recipe_opt_int(const PyJson *rc, const char *k)
{
    const PyJson *v = rc ? pyjson_obj_get(rc, k) : NULL;
    if (!v || pyjson_type(v) != PYJSON_INT) return (GenOptionalInt){false, 0};
    return (GenOptionalInt){true, pyjson_get_int(v)};
}

static bool recipe_bool(const PyJson *rc, const char *k)
{
    const PyJson *v = rc ? pyjson_obj_get(rc, k) : NULL;
    return v && pyjson_type(v) == PYJSON_BOOL && pyjson_get_bool(v);
}

static bool row_run_ex(RunSuiteCtx *c, int cid, const char *mid, bool presses, bool override_facing, int64_t facing_val,
                       bool override_level, int64_t level_val, RrRoutineRun *out)
{
    const GenCharPage *p = get_page(c, cid);
    const FdPlDatCharData *d = get_data(c, cid);
    const GenRow *r;
    GenRunOpts ro;

    if (!p || !d) return false;
    r = find_row(p, mid);
    if (!r) {
        fprintf(stderr, "pages_routine_run: missing row %02x:%s\n", (unsigned)cid, mid);
        CHECK(false);
        return false;
    }
    ro = gen_build_run_opts_default();
    if (override_level) {
        ro.level = (GenOptionalInt){true, level_val};
    } else {
        ro.level = recipe_opt_int(r->recipe, "level");
    }
    ro.airborne = recipe_bool(r->recipe, "air");
    ro.freeze = recipe_opt_int(r->recipe, "freeze").value;
    ro.use_run = true;
    if (override_facing) {
        ro.facing = (GenOptionalInt){true, facing_val};
    } else {
        ro.facing = recipe_opt_int(r->recipe, "facing");
    }
    ro.sp_type = recipe_opt_int(r->recipe, "sp_type");
    ro.presses = presses;
    ro.act_st = recipe_opt_int(r->recipe, "act_st");
    ro.routine_2 = recipe_opt_int(r->recipe, "routine_2");
    return gen_build_routine_run_of(d, r->states.v, r->states.n, r->routines, &ro, out);
}

static bool row_run(RunSuiteCtx *c, int cid, const char *mid, bool presses, bool override_facing, int64_t facing_val,
                    RrRoutineRun *out)
{
    return row_run_ex(c, cid, mid, presses, override_facing, facing_val, false, 0, out);
}

/* ---- GeneratorTests ---- */

static void test_generator(RunSuiteCtx *c)
{
    const GenCharPage *p0d = get_page(c, 0x0D);
    const GenCharPage *p2c = get_page(c, 0x2C);
    GenCharPage off0d = {0};
    char *err = NULL;

    /* test_x1_gamma_charge_takes_the_runs_numbers */
    if (p0d) {
        const GenRow *lk = find_row(p0d, "sp_charge:LK");
        const GenRow *hk = find_row(p0d, "sp_charge:HK");
        CHECK(lk && hk);
        if (lk) {
            CHECK_STR_EQ(lk->st, "11");
            CHECK_STR_EQ(lk->act, "15");
            CHECK_STR_EQ(lk->rec, "30");
        }
        if (hk) {
            CHECK_STR_EQ(hk->st, "11");
            CHECK_STR_EQ(hk->act, "35");
            CHECK_STR_EQ(hk->rec, "42");
        }
    }

    /* test_x2_gravity_field_busy_time */
    if (p2c) {
        const GenRow *lk = find_row(p2c, "sp_field:LK");
        const GenRow *hk = find_row(p2c, "sp_field:HK");
        CHECK(lk && hk);
        if (lk) CHECK_STR_EQ(lk->rec, "61");
        if (hk) CHECK_STR_EQ(hk->rec, "57");
    }

    /* test_the_switch_gives_the_rows_they_had_without_the_run */
    gen_build_set_routine_run(false);
    if (gen_build_page(&c->opts, 0x0D, NULL, NULL, NULL, &off0d, &err)) {
        const GenRow *lk = find_row(&off0d, "sp_charge:LK");
        CHECK(lk != NULL);
        if (lk) {
            CHECK_STR_EQ(lk->st, "11");
            CHECK_STR_EQ(lk->act, "8");
            CHECK_STR_EQ(lk->rec, "-");
        }
        gen_page_free(&off0d);
    } else {
        CHECK(false);
    }
    free(err);
    gen_build_set_routine_run(true);

    /* test_no_environment_variable_switches_the_run_off */
    {
        RrRoutineRun run;
        bool ok;
#ifdef _WIN32
        CHECK(SetEnvironmentVariableA("MVC2_NO_ROUTINE_RUN", "1") != 0);
#endif
        CHECK(gen_build_routine_run_enabled());
        ok = row_run(c, 0x0D, "sp_charge:LK", false, false, 0, &run);
        CHECK(ok);
        if (ok) {
            CHECK_INT_EQ(run.total, 55);
            routine_run_result_free(&run);
        }
#ifdef _WIN32
        SetEnvironmentVariableA("MVC2_NO_ROUTINE_RUN", NULL);
#endif
    }

    /* test_refill_gives_the_page_rows_values */
    {
        const int cids[2] = {0x0D, 0x2C};
        for (size_t ci = 0; ci < 2; ci++) {
            const GenCharPage *p = get_page(c, cids[ci]);
            const FdPlDatCharData *d = get_data(c, cids[ci]);
            if (!p || !d) continue;
            for (size_t i = 0; i < p->rows.n; i++) {
                const GenRow *row = &p->rows.v[i];
                const PyJson *kind = row->recipe ? pyjson_obj_get(row->recipe, "kind") : NULL;
                GenRow again = {0};
                if (!kind || pyjson_type(kind) != PYJSON_STRING) continue;
                if (strcmp(pyjson_get_str(kind), "spec") != 0 && strcmp(pyjson_get_str(kind), "hyper") != 0) continue;
                err = NULL;
                CHECK(gen_build_refill(&c->opts, d, row, &again, &err));
                free(err);
                CHECK_STR_EQ(again.st, row->st);
                CHECK_STR_EQ(again.act, row->act);
                CHECK_STR_EQ(again.rec, row->rec);
                CHECK_STR_EQ(again.hit, row->hit);
                CHECK_STR_EQ(again.blk, row->blk);
                gen_row_free(&again);
            }
        }
    }
}

/* ---- TimerOverrideTests ---- */

static void test_timer_overrides(RunSuiteCtx *c)
{
    const GenCharPage *strider = get_page(c, 0x05);
    const GenCharPage *cable = get_page(c, 0x34);
    GenCharPage cable_off = {0};
    char *err = NULL;

    gen_build_set_routine_run(false);
    CHECK(gen_build_page(&c->opts, 0x34, NULL, NULL, NULL, &cable_off, &err));
    free(err);
    gen_build_set_routine_run(true);

    /* test_wall_dash_lists_its_timer + test_wall_dash_refill_replays_the_timer */
    if (strider) {
        const GenRow *wd = NULL;
        for (size_t i = 0; i < strider->rows.n; i++) {
            if (strstr(strider->rows.v[i].move_id, "wall_dash")) {
                wd = &strider->rows.v[i];
                break;
            }
        }
        CHECK(wd != NULL);
        if (wd) {
            const PyJson *bt = wd->recipe ? pyjson_obj_get(wd->recipe, "busy_timer") : NULL;
            const PyJson *ticks = bt ? pyjson_obj_get(bt, "ticks") : NULL;
            const FdPlDatCharData *d05 = get_data(c, 0x05);
            GenRow again = {0};
            CHECK_STR_EQ(wd->rec, "65");
            CHECK(ticks && pyjson_type(ticks) == PYJSON_INT && pyjson_get_int(ticks) == 33);
            if (d05) {
                err = NULL;
                CHECK(gen_build_refill(&c->opts, d05, wd, &again, &err));
                free(err);
                CHECK_STR_EQ(again.rec, "65");
                gen_row_free(&again);
            }
        }
    }

    /* test_sp_force_takes_the_corrected_timer_without_the_run + test_the_run_leaves_the_sp_force_rows_where_the_timer_puts_them */
    if (cable) {
        size_t n_on = 0, n_off = 0;
        for (size_t i = 0; i < cable_off.rows.n; i++) {
            const GenRow *r = &cable_off.rows.v[i];
            if (!util_startswith(r->move_id, "sp_force:")) continue;
            n_off++;
            CHECK_STR_EQ(r->rec, "70");
            CHECK(!r->run_busy.present);
        }
        CHECK(n_off > 0);
        for (size_t i = 0; i < cable->rows.n; i++) {
            const GenRow *r = &cable->rows.v[i];
            const GenRow *ro;
            RrRoutineRun run;
            if (!util_startswith(r->move_id, "sp_force:")) continue;
            n_on++;
            ro = find_row(&cable_off, r->move_id);
            CHECK(ro != NULL);
            if (ro) CHECK_STR_EQ(r->rec, ro->rec);
            CHECK(r->run_busy.present);
            if (row_run(c, 0x34, r->move_id, false, false, 0, &run)) {
                size_t shl_cnt = 0;
                CHECK_INT_EQ(run.total, 80);
                for (size_t si = 0; si < run.spawns.n; si++) {
                    if (util_startswith(run.spawns.v[si].func, "shl")) {
                        shl_cnt++;
                        CHECK_INT_EQ(run.spawns.v[si].tick, 10);
                    }
                }
                CHECK_INT_EQ((int64_t)shl_cnt, 1);
                routine_run_result_free(&run);
            } else {
                CHECK(false);
            }
        }
        CHECK_INT_EQ((int64_t)n_on, (int64_t)n_off);
    }

    gen_page_free(&cable_off);
}

/* ---- FacingTests ---- */

static void test_facing(RunSuiteCtx *c)
{
    static const struct {
        const char *mid;
        int32_t second;
        int32_t total;
    } cases[2] = {
        {"sp_sign:LK", 31, 111},
        {"sp_sign:HK", 33, 161},
    };
    const GenCharPage *p23 = get_page(c, 0x23);
    if (!p23) return;
    for (size_t i = 0; i < N_OF(cases); i++) {
        const GenRow *row = find_row(p23, cases[i].mid);
        RrRoutineRun r0, r1;
        CHECK(row != NULL);
        if (!row) continue;
        {
            GenOptionalInt f = recipe_opt_int(row->recipe, "facing");
            CHECK(f.present && f.value == 1);
        }
        CHECK(row_run(c, 0x23, cases[i].mid, false, true, 0, &r0));
        CHECK(row_run(c, 0x23, cases[i].mid, false, true, 1, &r1));
        CHECK(r1.states.n >= 2);
        if (r1.states.n >= 2) {
            CHECK_INT_EQ(r1.states.v[1].group, 21);
            CHECK_INT_EQ(r1.states.v[1].anim, cases[i].second);
        }
        CHECK_INT_EQ(r1.total, cases[i].total);
        CHECK_INT_EQ(r0.total, r1.total);
        CHECK_INT_EQ((int64_t)r0.box_ticks.n, (int64_t)r1.box_ticks.n);
        for (size_t j = 0; j < r0.box_ticks.n && j < r1.box_ticks.n; j++) {
            CHECK_INT_EQ(r0.box_ticks.v[j].tick, r1.box_ticks.v[j].tick);
            CHECK_INT_EQ(r0.box_ticks.v[j].box_no, r1.box_ticks.v[j].box_no);
        }
        routine_run_result_free(&r0);
        routine_run_result_free(&r1);
    }
}

/* ---- StopGainRuleTests (all 9 tests) ---- */

static const char *leave_kind_src(const char *body, int64_t hit_flag, const char *extra, bool *keeps)
{
    StrBuf sb;
    StrMap funcs;
    const char *k;
    sb_init(&sb);
    sb_printf(&sb, "static void b_move( PLAYER_WORK *pl_w )\n{\n%s\n}\n%s", body, extra ? extra : "");
    funcs = csrc_parse_functions(sb.s);
    sb_free(&sb);
    k = gen_build_leave_kind(&funcs, "b_move", hit_flag, keeps);
    code_timing_reader_caches_clear();
    csrc_funcs_free(&funcs);
    return k;
}

static void test_stop_gain_rule(void)
{
    bool keeps = false;
    const char *k;

    /* test_end */
    k = leave_kind_src("\tif( pl_char_move( pl_w ) < 0 ) pl_stand_ret( pl_w ) ;", 0, "", &keeps);
    CHECK(k && !strcmp(k, "end") && keeps);

    /* test_a_counter_the_routine_counts */
    k = leave_kind_src("\tpl_char_move( pl_w ) ;\n\tif( !--pl_w->timer0 ) pl_w->routine_2 ++ ;", 0, "", &keeps);
    CHECK(k && !strcmp(k, "counter") && keeps);

    /* test_a_position_a_called_routine_moves */
    k = leave_kind_src("\tb_fly( pl_w ) ;\n\tpl_char_move( pl_w ) ;\n\tif( pl_w->pos.y <= pl_w->ground_y ) pl_w->routine_2 ++ ;",
                       0, "static void b_fly( PLAYER_WORK *pw )\n{\n\tpw->pos.y += pw->spd.y ;\n}\n", &keeps);
    CHECK(k && !strcmp(k, "counter") && keeps);

    /* test_a_leave_in_a_called_routine_is_read_in_place */
    k = leave_kind_src("\tpl_char_move( pl_w ) ;\n\tb_land( pl_w ) ;", 0,
                       "static void b_land( PLAYER_WORK *pw )\n{\n\tpw->pos.y += pw->spd.y ;\n"
                       "\tif( pw->pos.y <= pw->ground_y ) pw->routine_2 ++ ;\n}\n",
                       &keeps);
    CHECK(k && !strcmp(k, "counter") && keeps);

    /* test_an_early_return_guards_what_follows */
    k = leave_kind_src(
        "\tpl_char_move( pl_w ) ;\n\tpl_w->pos.y += pl_w->spd.y ;\n\tif( pl_w->pos.y > pl_w->ground_y ) return ;\n\tpl_w->routine_2 ++ ;",
        0, "", &keeps);
    CHECK(k && !strcmp(k, "counter") && keeps);
    k = leave_kind_src("\tpl_char_move( pl_w ) ;\n\tpl_w->routine_2 ++ ;", 0, "", &keeps);
    CHECK(k == NULL && !keeps);

    /* test_cg_type */
    k = leave_kind_src("\tpl_char_move( pl_w ) ;\n\tif( pl_w->cg_type ) pl_w->routine_2 ++ ;", 0, "", &keeps);
    CHECK(k && !strcmp(k, "type") && keeps);
    k = leave_kind_src("\tpl_char_move( pl_w ) ;\n\tif( pl_w->cg_type ){ pl_w->routine_2 ++ ; pl_char_set( pl_w, Char_Special, 3 ) ; }",
                       0, "", &keeps);
    CHECK(k && !strcmp(k, "type") && !keeps);

    /* test_a_hit_test_picks_a_branch */
    {
        const char *body =
            "\tpl_char_move( pl_w ) ;\n\tif( !--pl_w->timer0 ){\n\t\tif( pl_w->hit_flag & HR_GUARD ) pl_w->routine_2 = 3 ;\n"
            "\t\telse pl_w->routine_2 ++ ;\n\t}\n\tif( pl_w->hit_flag & HR_GUARD ) pl_stand_ret( pl_w ) ;";
        k = leave_kind_src(body, GEN_BUILD_HIT_ON_HIT, "", &keeps);
        CHECK(k && !strcmp(k, "counter") && keeps);
        k = leave_kind_src(body, ROUTINE_RUN_HIT_GUARDED, "", &keeps);
        CHECK(k == NULL && !keeps);
    }

    /* test_kinds_that_differ_give_none */
    k = leave_kind_src("\tif( pl_char_move( pl_w ) < 0 ) pl_stand_ret( pl_w ) ;\n\tif( !--pl_w->timer0 ) pl_w->routine_2 ++ ;",
                       0, "", &keeps);
    CHECK(k == NULL && !keeps);

    /* test_stop_gain_rule */
    {
        const char *src =
            "static void c_a( PLAYER_WORK *pl_w )\n{\n\tpl_char_move( pl_w ) ;\n\tif( pl_w->cg_type ) pl_w->routine_2 ++ ;\n}\n"
            "static void c_b( PLAYER_WORK *pl_w )\n{\n\tif( pl_char_move( pl_w ) < 0 ) pl_stand_ret( pl_w ) ;\n}\n"
            "static void c_c( PLAYER_WORK *pl_w )\n{\n\tpl_char_move( pl_w ) ;\n\tif( !--pl_w->timer0 ) pl_stand_ret( pl_w ) ;\n}\n";
        StrMap funcs = csrc_parse_functions(src);
        RrRoutineRun run = {0};
        FdRow rows[4] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
        FdRow jump_rows[4] = {{0, 0x81, 0}, {0, 0x81, 0}, {0, 0x81, 0}, {0, 0x81, 0}};

        VEC_PUSH(&run.steppers, ((RrStepper){5, calc_sym("c_a")}));
        VEC_PUSH(&run.steppers, ((RrStepper){6, calc_sym("c_a")}));
        VEC_PUSH(&run.steppers, ((RrStepper){7, calc_sym("c_b")}));
        CHECK_INT_EQ(gen_build_stop_gain_rule(&funcs, &run, 4, 0, rows, 4, 0), 1);
        CHECK_INT_EQ(gen_build_stop_gain_rule(&funcs, &run, 4, 0, jump_rows, 4, 0), -1);

        run.steppers.n = 0;
        VEC_PUSH(&run.steppers, ((RrStepper){5, calc_sym("c_c")}));
        CHECK_INT_EQ(gen_build_stop_gain_rule(&funcs, &run, 4, 0, rows, 4, 0), 0);

        run.steppers.v[0].tick = 6;
        CHECK_INT_EQ(gen_build_stop_gain_rule(&funcs, &run, 4, 0, rows, 4, 0), -1);

        routine_run_result_free(&run);
        code_timing_reader_caches_clear();
        csrc_funcs_free(&funcs);
    }
}

/* ---- _row_run cases from Task43dShapeTests and Round9RunTests ---- */

static void test_row_run_moves(RunSuiteCtx *c)
{
    /* Task43dShapeTests.test_presses_in_move */
    CHECK(!gen_build_presses_in_move("236,LP"));
    CHECK(!gen_build_presses_in_move(""));
    CHECK(gen_build_presses_in_move("LK,LK,LK,LK"));
    CHECK(gen_build_presses_in_move("236,HP,w:20,HP"));
    CHECK(gen_build_presses_in_move("[HP]"));

    /* Task43dShapeTests.test_juggernaut_punch_and_quake_read_lw */
    {
        RrRoutineRun r1, r2;
        CHECK(row_run(c, 0x29, "sp_punch:HP", false, false, 0, &r1));
        CHECK_INT_EQ(r1.total, 23 + 9 + 62 - 1);
        routine_run_result_free(&r1);
        CHECK(row_run(c, 0x29, "sp_quake:HP", false, false, 0, &r2));
        CHECK_INT_EQ(r2.total, 18 + 6 + 56 - 1);
        routine_run_result_free(&r2);
    }

    /* Task43dShapeTests.test_chun_li_hyakuretsukyaku_mashed_gives_none */
    {
        RrRoutineRun r;
        CHECK(!row_run(c, 0x1B, "sp_hyakuretsu:LK", true, false, 0, &r));
    }

    /* Round9RunTests.test_hit_flag_reads_zero_on_whiff_for_both_versions */
    {
        RrRoutineRun lp, hp;
        CHECK(row_run(c, 0x00, "sp_shouryu:LP", false, false, 0, &lp));
        CHECK(row_run(c, 0x00, "sp_shouryu:HP", false, false, 0, &hp));
        CHECK_INT_EQ(lp.total, 55);
        CHECK_INT_EQ(hp.total, 85);
        routine_run_result_free(&lp);
        routine_run_result_free(&hp);
    }

    /* Round9RunTests.test_renda_check_reads_zero_when_nothing_pressed_and_none_when_mashed */
    {
        RrRoutineRun r1, r2, r3;
        CHECK(row_run(c, 0x24, "sp_shaft:*", false, false, 0, &r1));
        routine_run_result_free(&r1);
        CHECK(row_run(c, 0x27, "sp_shinryuu:*", false, false, 0, &r2));
        routine_run_result_free(&r2);
        CHECK(!row_run(c, 0x24, "sp_shaft:*", true, false, 0, &r3));
    }

    /* Round9RunTests.test_animation_without_end_runs_into_following_rows */
    {
        RrRoutineRun lk, hk;
        CHECK(row_run(c, 0x20, "sp_delta:LK", false, false, 0, &lk));
        CHECK(row_run(c, 0x20, "sp_delta:HK", false, false, 0, &hk));
        CHECK_INT_EQ(lk.total, 74);
        CHECK_INT_EQ(hk.total, 80);
        routine_run_result_free(&lk);
        routine_run_result_free(&hk);
    }

    /* Round9RunTests.test_pl_frame_jump_during_freeze_matches_cyclone_and_rasetsu */
    {
        RrRoutineRun cyc, ras;
        RrTimingPatch p;
        CHECK(row_run(c, 0x37, "sp_cyclone:*", false, false, 0, &cyc));
        CHECK(routine_run_timing_from_run(&cyc, get_data(c, 0x37), true, false, 0, &p));
        CHECK_INT_EQ(p.startup, 26);
        CHECK_INT_EQ(p.active, 49);
        CHECK_INT_EQ(p.recovery, 28);
        routine_run_result_free(&cyc);

        CHECK(row_run(c, 0x12, "sp_rasetsu:*", false, false, 0, &ras));
        CHECK(routine_run_timing_from_run(&ras, get_data(c, 0x12), true, false, 0, &p));
        CHECK_INT_EQ(p.startup, 28);
        routine_run_result_free(&ras);
    }

    /* Round9RunTests.test_start_routine_2_col_work_target_w_and_hyper_timer */
    {
        RrRoutineRun jd, blk, leap, cf;
        RrTimingPatch p;
        size_t log0;
        bool has_1839 = false;

        {
            char *ovr_dir = move_catalog_override_dir(test_root());
            char *cerr = NULL;
            McCatalog *cat30 = move_catalog_build_catalog(test_root(), 0x30, NULL, true, NULL, ovr_dir, &cerr);
            const McMove *m30 = NULL;
            int64_t air_r2 = -1;
            free(ovr_dir);
            free(cerr);
            CHECK(cat30 != NULL);
            if (cat30) {
                m30 = move_catalog_catalog_move_by_key(cat30, "sp_jdestroyer");
                CHECK(m30 != NULL);
                CHECK(m30 && move_catalog_optmap_get(&m30->start_routine_2, "air", &air_r2) && air_r2 == 9);
                move_catalog_catalog_free(cat30);
            }
        }

        CHECK(row_run(c, 0x30, "sp_jdestroyer:*", false, false, 0, &jd));
        CHECK(routine_run_timing_from_run(&jd, get_data(c, 0x30), true, false, 0, &p));
        CHECK_INT_EQ(p.startup, 23);
        CHECK_INT_EQ(p.active, 16);
        CHECK_INT_EQ(p.recovery, 12);
        routine_run_result_free(&jd);

        CHECK(row_run(c, 0x12, "sp_black:*", false, false, 0, &blk));
        routine_run_result_free(&blk);

        CHECK(row_run(c, 0x08, "sp_leap:*", false, false, 0, &leap));
        routine_run_result_free(&leap);

        log0 = code_timing_unknown_log.n;
        if (row_run(c, 0x02, "sp_crossfire:*", false, false, 0, &cf)) routine_run_result_free(&cf);
        for (size_t i = log0; i < code_timing_unknown_log.n; i++) {
            if (strstr(code_timing_unknown_log.v[i].text, "1839")) has_1839 = true;
        }
        CHECK(!has_1839);
    }

    /* Round9RunTests.test_item6_rocket_nightmare_storm_flammeile_engetsu */
    {
        static const struct {
            int cid;
            const char *mid;
            int64_t st, act, hits, rec;
        } cases[] = {
            {0x11, "sp_rocket:*", 9, 4, -1, 261},
            {0x26, "sp_nightmare:*", 31, 65, 61, 22},
            {0x38, "sp_storm:*", 37, 10, -1, 39},
            {0x13, "sp_flammeile:*", 7, 30, -1, 21},
            {0x12, "sp_engetsu:*", 16, 5, 3, 113},
        };
        for (size_t i = 0; i < N_OF(cases); i++) {
            RrRoutineRun r;
            RrTimingPatch p;
            CHECK(row_run(c, cases[i].cid, cases[i].mid, false, false, 0, &r));
            CHECK(routine_run_timing_from_run(&r, get_data(c, cases[i].cid), true, false, 0, &p));
            CHECK_INT_EQ(p.startup, cases[i].st);
            CHECK_INT_EQ(p.active, cases[i].act);
            if (cases[i].hits >= 0) CHECK_INT_EQ(p.active_hits, cases[i].hits);
            CHECK_INT_EQ(p.recovery, cases[i].rec);
            routine_run_result_free(&r);
        }
        {
            RrRoutineRun lp26, hp26;
            CHECK(row_run_ex(c, 0x26, "sp_field:*", false, false, 0, true, 0, &lp26));
            CHECK(row_run_ex(c, 0x26, "sp_field:*", false, false, 0, true, 1, &hp26));
            CHECK(lp26.shot_box_tick.known && lp26.shot_box_tick.v == 45);
            CHECK(!hp26.shot_box_tick.known);
            CHECK(hp26.shot_box_pending);
            routine_run_result_free(&lp26);
            routine_run_result_free(&hp26);
        }
    }
}

void suite_pages_routine_run(void)
{
    FdPlDatCharData ryu;
    FdI64Map ref_damage = {0};
    BounceVec bounce = {0};
    char *err = NULL;
    RunSuiteCtx ctx;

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

    memset(&ctx, 0, sizeof ctx);
    ctx.opts.root = test_root();
    ctx.opts.disc = NULL;
    ctx.opts.ref_damage = &ref_damage;
    ctx.opts.bounce = &bounce;

    test_generator(&ctx);
    test_timer_overrides(&ctx);
    test_facing(&ctx);
    test_stop_gain_rule();
    test_row_run_moves(&ctx);

    for (int i = 0; i < GEN_ALL_CHARS; i++) {
        if (ctx.page_loaded[i]) gen_page_free(&ctx.pages[i]);
        if (ctx.data_loaded[i]) frame_data_free(&ctx.datas[i]);
    }
    gen_build_timing_clear_caches();
    move_catalog_src_cache_clear();
    frame_data_cmd_caches_clear();
    frame_data_clear_source_caches();
    rearm_src_cache_clear();
    for (size_t i = 0; i < bounce.n; i++) free(bounce.v[i].comment);
    VEC_FREE(&bounce);
    frame_data_map_free(&ref_damage);
}
