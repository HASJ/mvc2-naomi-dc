/* test_routine_run: RR2 core-stage tests ported from tools/move_editor/test_routine_run.py.
 * Covers GammaChargeTests, GravityFieldTests, CodeTimerFormsTests, NoneTests, EntryTests, TimingFromRunTests,
 * MainRoutineTests, ShotWriteTests (machine part), Task43dShapeTests (11 core tests), MainPathTests, Round9RunTests
 * (the 3 full core tests and the core-stage moves of the multi-move tests) and GuardedPassTests (4 full + core variant).
 * Tests requiring routine_run_float or routine_run_effects are listed in the RR2 report for FL and FX. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "code_timing.h"
#include "frame_data.h"
#include "move_catalog_src.h"
#include "routine_run.h"
#include "routine_run_priv.h"
#include "test.h"
#include "util.h"

void suite_routine_run(void);

#include "routine_run_cases.inc"

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

static FdPlDatCharData *cached_data[256];

static const FdPlDatCharData *get_data(int cid)
{
    if (!cached_data[cid]) {
        char *err = NULL;
        cached_data[cid] = util_xcalloc(1, sizeof *cached_data[cid]);
        if (frame_data_load_char_binary(test_root(), cid, NULL, cached_data[cid], &err) != FD_OK) {
            util_die("load_char_binary %02x: %s", cid, err ? err : "?");
        }
    }
    return cached_data[cid];
}

static StrMap build_consts(int cid, const McSrc *src)
{
    McDefs *defs = move_catalog_src_parse_defs(test_root(), cid);
    StrMap file_d = code_timing_parse_defines(src->stripped);
    StrMap out;
    size_t it = 0;
    const char *k;
    SmapVal v;
    smap_init(&out);
    while (smap_next(&defs->values, &it, &k, &v)) smap_set(&out, k, v);
    it = 0;
    while (smap_next(&file_d, &it, &k, &v)) smap_set(&out, k, v);
    smap_free(&file_d);
    move_catalog_src_defs_free(defs);
    return out;
}

static McSrc *load_char_src(int cid)
{
    char rel[32];
    char *path;
    McSrc *src;
    snprintf(rel, sizeof rel, "src/s_pl%02x.c", cid);
    path = util_path_join(test_root(), rel);
    src = move_catalog_src_load(path);
    free(path);
    return src;
}

static bool log_contains(const char *sub)
{
    for (size_t i = 0; i < code_timing_unknown_log.n; i++) {
        if (strstr(code_timing_unknown_log.v[i].text, sub)) return true;
    }
    return false;
}

static bool log_contains_both(const char *a, const char *b)
{
    for (size_t i = 0; i < code_timing_unknown_log.n; i++) {
        const char *t = code_timing_unknown_log.v[i].text;
        if (strstr(t, a) && strstr(t, b)) return true;
    }
    return false;
}

static bool run_synth(int cid, const char *code, const char *entry, const RrRunOpts *opts_in, RrRoutineRun *out)
{
    McSrc *src = move_catalog_src_from_text(code, NULL);
    StrMap consts = build_consts(cid, src);
    RrRunOpts opts = opts_in ? *opts_in : routine_run_opts_default();
    bool ok = false;
    RrStatus st;
    if (!opts.int_tables) opts.int_tables = &src->int_tables;
    st = routine_run_run(&src->funcs, &src->tables, &consts, get_data(cid), entry, &opts, &ok, out);
    CHECK_INT_EQ(st, RS_OK);
    smap_free(&consts);
    code_timing_reader_caches_clear();
    move_catalog_src_free(src);
    return ok;
}

static char *make_shape_src(const char *init, const char *wait, const char *extra)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb,
              "static void sp_a( PLAYER_WORK *pl_w )\n"
              "{\n"
              "\tstatic void ( *a_jmp[])( PLAYER_WORK *pl_w ) = { a_init, a_wait, } ;\n"
              "\ta_jmp[pl_w->routine_2]( pl_w ) ;\n"
              "}\n"
              "static void a_init( PLAYER_WORK *pl_w )\n"
              "{\n"
              "\tpl_w->routine_2 ++ ;\n"
              "\tpl_char_set( pl_w, Char_Special, 0 ) ;\n"
              "%s\n"
              "}\n"
              "static void a_wait( PLAYER_WORK *pl_w )\n"
              "{\n"
              "\tpl_char_move( pl_w ) ;\n"
              "%s\n"
              "\tif( !--pl_w->timer0 ) pl_stand_ret( pl_w ) ;\n"
              "}\n%s",
              init, wait, extra ? extra : "");
    return sb_take(&sb);
}

/* ---- GammaChargeTests (3) ---- */

static void test_gamma_charge(void)
{
    McSrc *src = load_char_src(0x0D);
    StrMap consts = build_consts(0x0D, src);
    const FdPlDatCharData *data = get_data(0x0D);
    for (int lvl = 0; lvl <= 1; lvl++) {
        RrRunOpts opts = routine_run_opts_default();
        RrRoutineRun res;
        bool ok = false;
        int32_t first_act = -1, last_act = -1;
        opts.has_level = true;
        opts.level = lvl;
        opts.int_tables = &src->int_tables;
        CHECK_INT_EQ(routine_run_run(&src->funcs, &src->tables, &consts, data, "charge_ground", &opts, &ok, &res), RS_OK);
        CHECK(ok);
        if (ok) {
            for (size_t i = 0; i < res.ticks.n; i++) {
                const RrRunTick *rt = &res.ticks.v[i];
                if (frame_data_frame_is_active(&data->rows.v[rt->row], data->frame_boxes.v, data->frame_boxes.n, false)) {
                    if (first_act < 0) first_act = rt->tick;
                    last_act = rt->tick;
                }
            }
            CHECK_INT_EQ(res.states.n, 2);
            CHECK_INT_EQ(res.states.v[0].tick, 1);
            CHECK_INT_EQ(res.states.v[0].group, 21);
            CHECK_INT_EQ(res.states.v[0].anim, lvl == 0 ? 0 : 1);
            CHECK_INT_EQ(res.states.v[1].tick, lvl == 0 ? 26 : 46);
            CHECK_INT_EQ(res.states.v[1].group, 21);
            CHECK_INT_EQ(res.states.v[1].anim, lvl == 0 ? 2 : 3);
            CHECK_INT_EQ(first_act, 11);
            CHECK_INT_EQ(last_act, lvl == 0 ? 25 : 45);
            CHECK_INT_EQ(res.total, lvl == 0 ? 55 : 87);
            if (lvl == 0) {
                /* test_each_tick_has_its_row_and_box */
                CHECK_INT_EQ(res.ticks.n, (size_t)res.total);
                CHECK_INT_EQ(res.box_ticks.n, (size_t)res.total);
                for (size_t i = 0; i < res.ticks.n; i++) {
                    CHECK_INT_EQ(res.ticks.v[i].tick, (int32_t)(i + 1));
                    CHECK_INT_EQ(res.box_ticks.v[i].tick, res.ticks.v[i].tick);
                    CHECK_INT_EQ(res.box_ticks.v[i].box_no, res.ticks.v[i].box_no);
                }
                CHECK_INT_EQ(res.uncounted.n, 0);
            }
            routine_run_result_free(&res);
        }
    }
    smap_free(&consts);
    code_timing_reader_caches_clear();
    move_catalog_src_free(src);
}

/* ---- CodeTimerFormsTests (2, 5 subcases) ---- */

static void test_code_timer_forms(void)
{
    for (size_t i = 0; i < N_OF(RR_TIMER_FORMS); i++) {
        StrBuf sb;
        RrRunOpts opts = routine_run_opts_default();
        RrRoutineRun res;
        bool ok;
        sb_init(&sb);
        sb_printf(&sb,
                  "static void sp_a( PLAYER_WORK *pl_w )\n"
                  "{\n"
                  "\tstatic void ( *a_jmp[])( PLAYER_WORK *pl_w ) = { a_init, a_wait, } ;\n"
                  "\ta_jmp[pl_w->routine_2]( pl_w ) ;\n"
                  "}\n"
                  "static void a_init( PLAYER_WORK *pl_w )\n"
                  "{\n"
                  "\tpl_w->routine_2 ++ ;\n"
                  "\tpl_w->timer0 = 5 ;\n"
                  "\tpl_char_set( pl_w, Char_Special, 0 ) ;\n"
                  "}\n"
                  "static void a_wait( PLAYER_WORK *pl_w )\n"
                  "{\n"
                  "\tpl_char_move( pl_w ) ;\n"
                  "\tif( %s ) pl_stand_ret( pl_w ) ;\n"
                  "}\n",
                  RR_TIMER_FORMS[i].cond);
        opts.has_level = true;
        opts.level = 0;
        ok = run_synth(0x0D, sb.s, "sp_a", &opts, &res);
        CHECK(ok);
        if (ok) {
            CHECK_INT_EQ(res.total, RR_TIMER_FORMS[i].want_total);
            routine_run_result_free(&res);
        }
        sb_free(&sb);
    }
}

/* ---- NoneTests (synthetic cases) ---- */

static void test_synth_none(void)
{
    for (size_t i = 0; i < N_OF(RR_SYNTH_NONE); i++) {
        RrRunOpts opts = routine_run_opts_default();
        RrRoutineRun res;
        code_timing_log_clear();
        opts.has_level = true;
        opts.level = 0;
        CHECK(!run_synth(0x0D, RR_SYNTH_NONE[i].src, RR_SYNTH_NONE[i].entry, &opts, &res));
        if (RR_SYNTH_NONE[i].want_log_sub) CHECK(log_contains(RR_SYNTH_NONE[i].want_log_sub));
    }
}

/* ---- EntryTests (2) ---- */

static void test_entry_for(void)
{
    McSrc *src = load_char_src(0x0D);
    const char *s1[] = {"charge_g_start"};
    const char *s2[] = {"charge_a_start"};
    const char *s3[] = {"no_such_routine"};
    CalcSym e1 = routine_run_entry_for(&src->funcs, s1, 1);
    CalcSym e2 = routine_run_entry_for(&src->funcs, s2, 1);
    CalcSym e3 = routine_run_entry_for(&src->funcs, s3, 1);
    CHECK(e1 != NULL);
    if (e1) CHECK_STR_EQ(e1, "charge_ground");
    CHECK(e2 != NULL);
    if (e2) CHECK_STR_EQ(e2, "charge_air");
    CHECK(e3 == NULL);
    code_timing_reader_caches_clear();
    move_catalog_src_free(src);
}

/* ---- TimingFromRunTests (5) ---- */

static RrRoutineRun make_dummy_run(int32_t total, int32_t quiet_row, const int32_t *unc, size_t nunc, const char *spawn_fn,
                                   int32_t spawn_tick, bool has_shot, int64_t shot_tick)
{
    RrRoutineRun r;
    memset(&r, 0, sizeof r);
    r.total = total;
    for (int32_t t = 1; t <= total; t++) {
        RrRunTick rt = {t, 21, 0, quiet_row, 0};
        VEC_PUSH(&r.ticks, rt);
    }
    for (size_t i = 0; i < nunc; i++) VEC_PUSH(&r.uncounted, unc[i]);
    if (spawn_fn) {
        RrSpawn sp = {spawn_tick, calc_sym(spawn_fn)};
        VEC_PUSH(&r.spawns, sp);
    }
    r.shot_box_tick.known = has_shot;
    r.shot_box_tick.v = shot_tick;
    return r;
}

static void test_timing_from_run(void)
{
    const FdPlDatCharData *data = get_data(0x0D);
    int32_t quiet = -1;
    int32_t u7[] = {7};
    RrTimingPatch p;
    for (size_t i = 0; i < data->rows.n; i++) {
        if (!frame_data_frame_is_active(&data->rows.v[i], data->frame_boxes.v, data->frame_boxes.n, false)) {
            quiet = (int32_t)i;
            break;
        }
    }
    CHECK(quiet >= 0);

    /* shot_box_tick sets startup */
    {
        RrRoutineRun r = make_dummy_run(40, quiet, u7, 1, "shl0d_00_set", 10, true, 15);
        CHECK(routine_run_timing_from_run(&r, data, true, true, 1, &p));
        CHECK_INT_EQ(p.startup, 14);
        CHECK_INT_EQ(p.total, 39);
        CHECK_INT_EQ(p.recovery, 25);
        routine_run_result_free(&r);
    }
    /* without shot_box_tick, spawn tick + eff_start - 1 */
    {
        RrRoutineRun r = make_dummy_run(40, quiet, u7, 1, "shl0d_00_set", 10, false, 0);
        CHECK(routine_run_timing_from_run(&r, data, true, true, 3, &p));
        CHECK_INT_EQ(p.startup, 11);
        CHECK_INT_EQ(p.recovery, 28);
        routine_run_result_free(&r);
    }
    /* shot move whose shot was not seen -> None */
    {
        RrRoutineRun r = make_dummy_run(40, quiet, u7, 1, NULL, 0, false, 0);
        CHECK(!routine_run_timing_from_run(&r, data, true, true, 1, &p));
        routine_run_result_free(&r);
    }
    /* non-attack base -> None */
    {
        RrRoutineRun r = make_dummy_run(40, quiet, u7, 1, NULL, 0, true, 15);
        CHECK(!routine_run_timing_from_run(&r, data, false, false, 0, &p));
        routine_run_result_free(&r);
    }
    /* busy_from_run adds freeze only for 1 uncounted tick */
    {
        int32_t u46[46];
        RrRoutineRun r1, r2, r3;
        for (int i = 0; i < 46; i++) u46[i] = 7 + i;
        r1 = make_dummy_run(60, quiet, u7, 1, NULL, 0, false, 0);
        r2 = make_dummy_run(60, quiet, u46, 46, NULL, 0, false, 0);
        r3 = make_dummy_run(60, quiet, NULL, 0, NULL, 0, false, 0);
        CHECK_INT_EQ(routine_run_busy_from_run(&r1, 45), 105);
        CHECK_INT_EQ(routine_run_busy_from_run(&r2, 45), 60);
        CHECK_INT_EQ(routine_run_busy_from_run(&r3, 45), 60);
        routine_run_result_free(&r1);
        routine_run_result_free(&r2);
        routine_run_result_free(&r3);
    }
}

/* ---- MainRoutineTests (6) + MainPathTests (4) ---- */

static void test_main_routines(void)
{
    for (size_t i = 0; i < N_OF(RR_MAIN_CASES); i++) {
        const RrMainCase *c = &RR_MAIN_CASES[i];
        StrBuf sb;
        RrRunOpts opts = routine_run_opts_default();
        RrRoutineRun res;
        bool ok;
        code_timing_log_clear();
        sb_init(&sb);
        sb_printf(&sb,
                  "static void sp_m( PLAYER_WORK *pl_w )\n"
                  "{\n"
                  "\tstatic void ( *m_jmp[])( PLAYER_WORK *pl_w ) = { m_init, m_wait, } ;\n"
                  "\tm_jmp[pl_w->routine_2]( pl_w ) ;\n"
                  "}\n"
                  "static void m_init( PLAYER_WORK *pl_w )\n"
                  "{\n"
                  "\tpl_w->routine_2 ++ ;\n"
                  "\tpl_w->sub_no = 1 ;\n"
                  "\tpl_w->timer0 = 5 ;\n"
                  "\tpl_char_set( pl_w, Char_Special, 0 ) ;\n"
                  "}\n"
                  "static void m_wait( PLAYER_WORK *pl_w )\n"
                  "{\n"
                  "\tpl_char_move( pl_w ) ;\n"
                  "\tif( !pl_w->sub_no ) pl_stand_ret( pl_w ) ;\n"
                  "\tif( !--pl_w->timer0 ) pl_stand_ret( pl_w ) ;\n"
                  "}\n"
                  "void pl0d_main( PLAYER_WORK *pl_w )\n"
                  "{\n%s\n}\n",
                  c->main_body);
        opts.has_level = true;
        opts.level = 0;
        if (c->has_main) opts.main = "pl0d_main";
        ok = run_synth(0x0D, sb.s, "sp_m", &opts, &res);
        CHECK_INT_EQ(ok ? 1 : 0, c->want_ok);
        if (ok) {
            CHECK_INT_EQ(res.total, c->want_total);
            routine_run_result_free(&res);
        }
        if (c->want_log_sub) CHECK(log_contains(c->want_log_sub));
        sb_free(&sb);
    }

    /* test_hulk_charge_lever_ck_keeps_the_charge_numbers */
    {
        McSrc *src = load_char_src(0x0D);
        StrMap consts = build_consts(0x0D, src);
        const FdPlDatCharData *data = get_data(0x0D);
        for (int lvl = 0; lvl <= 1; lvl++) {
            RrRunOpts opts = routine_run_opts_default();
            RrRoutineRun res;
            bool ok = false;
            opts.has_level = true;
            opts.level = lvl;
            opts.int_tables = &src->int_tables;
            opts.main = "pl0d_main";
            opts.has_sp_type = true;
            opts.sp_type = 0;
            CHECK_INT_EQ(routine_run_run(&src->funcs, &src->tables, &consts, data, "charge_ground", &opts, &ok, &res), RS_OK);
            CHECK(ok);
            if (ok) {
                CHECK_INT_EQ(res.total, lvl == 0 ? 55 : 87);
                routine_run_result_free(&res);
            }
        }
        {
            RrRunOpts opts = routine_run_opts_default();
            RrRoutineRun res;
            bool ok = false;
            bool saw_sw = false;
            opts.has_level = true;
            opts.level = 0;
            opts.int_tables = &src->int_tables;
            opts.main = "pl0d_main";
            CHECK_INT_EQ(routine_run_run(&src->funcs, &src->tables, &consts, data, "charge_ground", &opts, &ok, &res), RS_OK);
            CHECK(ok);
            if (ok) {
                CHECK_INT_EQ(res.total, 55);
                for (size_t i = 0; i < res.trace.n; i++)
                    if (!strcmp(res.trace.v[i].field, "pl_sw_now")) saw_sw = true;
                CHECK(saw_sw);
                routine_run_result_free(&res);
            }
        }
        smap_free(&consts);
        code_timing_reader_caches_clear();
        move_catalog_src_free(src);
    }
}

/* ---- Task43dShapeTests + Round9RunTests synthetic shapes ---- */

static void test_shapes_and_round9_synth(void)
{
    RrRunOpts base_opts = routine_run_opts_default();
    base_opts.has_level = true;
    base_opts.level = 0;

    /* HI_BYTE / LO_BYTE */
    {
        char *code = make_shape_src("\tpl_w->cg_rival = 0x03FF ;\n\tpl_w->timer0 = HI_BYTE( pl_w->cg_rival ) * 4 + "
                                    "LO_BYTE( pl_w->cg_rival ) ;",
                                    "", NULL);
        RrRoutineRun res;
        CHECK(run_synth(0x0D, code, "sp_a", &base_opts, &res));
        CHECK_INT_EQ(res.total, 11);
        routine_run_result_free(&res);
        free(code);
    }
    /* HI_BYTE of unknown (hit_flag is 8-bit -> refused) */
    {
        char *code = make_shape_src("\tpl_w->timer0 = 5 ;", "\tif( HI_BYTE( pl_w->hit_flag ) ) pl_stand_ret( pl_w ) ;", NULL);
        RrRoutineRun res;
        CHECK(!run_synth(0x0D, code, "sp_a", &base_opts, &res));
        free(code);
    }
    /* cg_rival row load on char 0x1B */
    {
        const FdPlDatCharData *d1b = get_data(0x1B);
        StrMap empty;
        RrMachine *m;
        RrWork *w;
        int32_t idx = -1;
        CalcVal v;
        smap_init(&empty);
        m = rr_machine_new(&empty, &empty, &empty, d1b, &base_opts, routine_run_hooks());
        for (size_t i = 0; i < d1b->rows.n; i++) {
            if (d1b->rows.v[i].rival & 0x8000) {
                idx = (int32_t)i;
                break;
            }
        }
        CHECK(idx >= 0);
        w = routine_run_work_new(m->arena, calc_sym("work"), NULL);
        CHECK_INT_EQ(rr_load_row(m, w, idx), RS_OK);
        v = routine_run_work_get(w, calc_sym("cg_rival"));
        CHECK_INT_EQ(v.kind, CV_INT);
        CHECK_INT_EQ(v.u.i, (d1b->rows.v[idx].rival & 0xFFFF) - 0x10000);
        rr_machine_free(m);
        smap_free(&empty);
    }
    /* vs_sys_w->atck_cnt write/read */
    {
        char *c1 = make_shape_src("\tpl_w->timer0 = 5 ;\n\tvs_sys_w->atck_cnt[pl_w->pl_no] ++ ;", "", NULL);
        char *c2 = make_shape_src("\tpl_w->timer0 = 5 ;\n\tvs_sys_w->atck_cnt[pl_w->pl_no] ++ ;",
                                  "\tif( vs_sys_w->atck_cnt[0] ) pl_stand_ret( pl_w ) ;", NULL);
        RrRoutineRun res;
        CHECK(run_synth(0x0D, c1, "sp_a", &base_opts, &res));
        CHECK_INT_EQ(res.total, 5);
        routine_run_result_free(&res);
        CHECK(!run_synth(0x0D, c2, "sp_a", &base_opts, &res));
        free(c1);
        free(c2);
    }
    /* scr_work write/read */
    {
        char *c1 = make_shape_src("\tpl_w->timer0 = 5 ;\n\tscr_work.quake_level = 1 ;\n\tscr_work.quake_flag = 1 ;", "", NULL);
        char *c2 = make_shape_src("\tpl_w->timer0 = 5 ;\n\tscr_work.quake_level = 1 ;\n\tscr_work.quake_flag = 1 ;",
                                  "\tif( scr_work.quake_flag ) pl_stand_ret( pl_w ) ;", NULL);
        RrRoutineRun res;
        CHECK(run_synth(0x0D, c1, "sp_a", &base_opts, &res));
        CHECK_INT_EQ(res.total, 5);
        routine_run_result_free(&res);
        CHECK(!run_synth(0x0D, c2, "sp_a", &base_opts, &res));
        free(c1);
        free(c2);
    }
    /* file_defs macro expansion */
    {
        char *code = make_shape_src("\tpl_w->timer0 = T5 ;", "", NULL);
        StrMap fdefs;
        RrRunOpts opts = base_opts;
        RrRoutineRun res;
        smap_init(&fdefs);
        smap_set(&fdefs, "T5", smap_val_p("( 2 + 3 )"));
        opts.file_defs = &fdefs;
        CHECK(run_synth(0x0D, code, "sp_a", &opts, &res));
        CHECK_INT_EQ(res.total, 5);
        routine_run_result_free(&res);
        CHECK(!run_synth(0x0D, code, "sp_a", &base_opts, &res));
        smap_free(&fdefs);
        free(code);
    }
    /* button read with presses=true */
    {
        char *code = make_shape_src("\tpl_w->timer0 = 5 ;", "\tif( pl_w->pl_sw_now & KEY_KICK ) pl_w->timer0 = 9 ;", NULL);
        RrRunOpts opts = base_opts;
        RrRoutineRun res;
        CHECK(run_synth(0x0D, code, "sp_a", &opts, &res));
        CHECK_INT_EQ(res.total, 5);
        routine_run_result_free(&res);
        code_timing_log_clear();
        opts.presses = true;
        CHECK(!run_synth(0x0D, code, "sp_a", &opts, &res));
        CHECK(log_contains("presses buttons"));
        free(code);
    }
    /* act_st tested by main routine */
    {
        const char *main_s = "void pl0d_main( PLAYER_WORK *pl_w )\n{\n\tif( pl_w->act_st != N_SPECIAL ) pl_w->timer0 = 1 ;\n}\n";
        char *code = make_shape_src("\tpl_w->timer0 = 5 ;", "", main_s);
        RrRunOpts opts = base_opts;
        RrRoutineRun res;
        opts.main = "pl0d_main";
        opts.has_act_st = true;
        opts.act_st = 21;
        CHECK(run_synth(0x0D, code, "sp_a", &opts, &res));
        CHECK_INT_EQ(res.total, 5);
        routine_run_result_free(&res);
        opts.act_st = 29;
        CHECK(run_synth(0x0D, code, "sp_a", &opts, &res));
        CHECK_INT_EQ(res.total, 1);
        routine_run_result_free(&res);
        opts.has_act_st = false;
        CHECK(!run_synth(0x0D, code, "sp_a", &opts, &res));
        free(code);
    }
    /* hit_stop set by main routine */
    {
        const char *main_s = "void pl0d_main( PLAYER_WORK *pl_w )\n{\n\tif( pl_w->routine_2 ) pl_w->hit_stop = 3 ;\n}\n";
        char *code = make_shape_src("\tpl_w->timer0 = 5 ;", "", main_s);
        RrRunOpts opts = base_opts;
        RrRoutineRun res;
        code_timing_log_clear();
        opts.main = "pl0d_main";
        CHECK(!run_synth(0x0D, code, "sp_a", &opts, &res));
        CHECK(log_contains("hit stop"));
        free(code);
    }
    /* Round9RunTests: press edge vs held button vs sw_renda_ck */
    {
        const char *init = "\tpl_w->timer0 = 5 ;";
        const char *edge = "\tif( pl_w->pl_sw_now & KEY_PUNCH ) pl_w->timer0 = 9 ;";
        const char *held4 = "\tif( pl_w->timer0 == 4 && ( pl_w->pl_sw_new & KEY_PUNCH ) ) pl_w->timer0 = 9 ;";
        const char *held3 = "\tif( pl_w->timer0 == 3 && ( pl_w->pl_sw_new & KEY_PUNCH ) ) pl_w->timer0 = 9 ;";
        const char *renda = "\tif( sw_renda_ck( pl_w ) ) pl_w->timer0 = 9 ;";
        char *c_edge1 = make_shape_src("\tpl_w->timer0 = 5 ;\n\tif( pl_w->pl_sw_now & KEY_PUNCH ) pl_w->timer0 = 9 ;", "", NULL);
        char *c_edge2 = make_shape_src(init, edge, NULL);
        char *c_held4 = make_shape_src(init, held4, NULL);
        char *c_held3 = make_shape_src(init, held3, NULL);
        char *c_renda1 = make_shape_src("\tpl_w->timer0 = 5 ;\n\tif( sw_renda_ck( pl_w ) ) pl_w->timer0 = 9 ;", "", NULL);
        char *c_renda2 = make_shape_src(init, renda, NULL);
        RrRoutineRun res;
        CHECK(!run_synth(0x0D, c_edge1, "sp_a", &base_opts, &res));
        CHECK(run_synth(0x0D, c_edge2, "sp_a", &base_opts, &res));
        CHECK_INT_EQ(res.total, 5);
        routine_run_result_free(&res);
        CHECK(!run_synth(0x0D, c_held4, "sp_a", &base_opts, &res));
        CHECK(run_synth(0x0D, c_held3, "sp_a", &base_opts, &res));
        CHECK_INT_EQ(res.total, 5);
        routine_run_result_free(&res);
        CHECK(!run_synth(0x0D, c_renda1, "sp_a", &base_opts, &res));
        CHECK(run_synth(0x0D, c_renda2, "sp_a", &base_opts, &res));
        CHECK_INT_EQ(res.total, 5);
        routine_run_result_free(&res);
        free(c_edge1);
        free(c_edge2);
        free(c_held4);
        free(c_held3);
        free(c_renda1);
        free(c_renda2);
    }
    /* Round9RunTests: sp_ok_ck with custom special cancel row */
    {
        const char *wait = "\tif( sp_ok_ck( pl_w ) ) pl_w->timer0 = 9 ;";
        char *c1 = make_shape_src("\tpl_w->timer0 = 5 ;", wait, NULL);
        char *c2 = make_shape_src("\tpl_w->timer0 = 5 ;\n\tpl_w->cancel_timer = 16 ;", wait, NULL);
        RrRunOpts opts = base_opts;
        int64_t ov[] = {0x0D};
        RrRoutineRun res;
        opts.has_act_st = true;
        opts.act_st = 21;
        CHECK(run_synth(0x0D, c1, "sp_a", &opts, &res));
        CHECK_INT_EQ(res.total, 5);
        routine_run_result_free(&res);
        routine_run_set_custom_sp_types_override(ov, 1, true);
        CHECK(run_synth(0x0D, c1, "sp_a", &opts, &res));
        CHECK_INT_EQ(res.total, 5);
        routine_run_result_free(&res);
        CHECK(!run_synth(0x0D, c2, "sp_a", &opts, &res));
        routine_run_set_custom_sp_types_override(NULL, 0, false);
        CHECK(run_synth(0x0D, c2, "sp_a", &opts, &res));
        CHECK_INT_EQ(res.total, 5);
        routine_run_result_free(&res);
        free(c1);
        free(c2);
    }
}

/* ---- Real-character runs under core hooks ---- */

static void test_real_runs(void)
{
    for (size_t i = 0; i < N_OF(RR_REAL_RUNS); i++) {
        const RrRealRunCase *c = &RR_REAL_RUNS[i];
        McSrc *src = load_char_src(c->char_id);
        StrMap consts = build_consts(c->char_id, src);
        StrMap fdefs = routine_run_file_defines(src->stripped);
        const FdPlDatCharData *data = get_data(c->char_id);
        RrRunOpts opts = routine_run_opts_default();
        RrRoutineRun res;
        bool ok = false;
        code_timing_log_clear();
        opts.has_level = c->has_level != 0;
        opts.level = c->level;
        opts.int_tables = &src->int_tables;
        opts.airborne = c->airborne;
        opts.has_freeze = c->has_freeze != 0;
        opts.freeze = c->freeze;
        opts.has_facing = c->has_facing != 0;
        opts.facing = c->facing;
        opts.main = c->main_fn;
        opts.has_sp_type = c->has_sp_type != 0;
        opts.sp_type = c->sp_type;
        opts.presses = c->presses != 0;
        opts.has_act_st = c->has_act_st != 0;
        opts.act_st = c->act_st;
        opts.file_defs = &fdefs;
        opts.has_routine_2 = c->has_r2 != 0;
        opts.routine_2 = c->r2;

        CHECK_INT_EQ(routine_run_run(&src->funcs, &src->tables, &consts, data, c->entry, &opts, &ok, &res), RS_OK);
        CHECK_INT_EQ(ok ? 1 : 0, c->want_ok);
        if (ok) {
            CHECK_INT_EQ(res.total, c->want_total);
            if (c->check_timing) {
                RrTimingPatch p;
                CHECK(routine_run_timing_from_run(&res, data, true, false, 0, &p));
                CHECK_INT_EQ(p.startup, c->want_st);
                CHECK_INT_EQ(p.active, c->want_act);
                CHECK_INT_EQ(p.active_hits, c->want_hits);
                CHECK_INT_EQ(p.recovery, c->want_rec);
            }
            routine_run_result_free(&res);
        }
        if (c->want_log_sub) {
            if (!strcmp(c->want_log_sub, "grav_end")) CHECK(log_contains_both("grav_end", "||"));
            else CHECK(log_contains(c->want_log_sub));
        }
        if (c->forbid_log_sub) CHECK(!log_contains(c->forbid_log_sub));

        routine_run_defines_free(&fdefs);
        smap_free(&consts);
        code_timing_reader_caches_clear();
        move_catalog_src_free(src);
    }
}

/* ---- GuardedPassTests (4 full + direct hit_flag clear variant; HIT_RESET macro test is FX's) ---- */

static void test_guarded_pass(void)
{
    RrRunOpts base_opts = routine_run_opts_default();
    base_opts.has_level = true;
    base_opts.level = 0;

    CHECK_INT_EQ(ROUTINE_RUN_HIT_GUARDED, -127);

    /* guard test cuts timer */
    {
        char *code = make_shape_src("\tpl_w->timer0 = 20 ;", "\tif( pl_w->hit_flag & HR_GUARD ) pl_w->timer0 = 1 ;", NULL);
        RrRunOpts opts = base_opts;
        RrRoutineRun whiff, g5, g9;
        bool has_read_gt5 = false;
        CHECK(run_synth(0x0D, code, "sp_a", &opts, &whiff));
        CHECK_INT_EQ(whiff.total, 20);
        for (size_t i = 0; i < whiff.hit_reads.n; i++)
            if (whiff.hit_reads.v[i] > 5) has_read_gt5 = true;
        CHECK(has_read_gt5);
        routine_run_result_free(&whiff);

        opts.has_guard = true;
        opts.guard_tick = 5;
        opts.guard_stop = 3;
        CHECK(run_synth(0x0D, code, "sp_a", &opts, &g5));
        CHECK_INT_EQ(g5.total, 5);
        routine_run_result_free(&g5);

        opts.guard_tick = 9;
        CHECK(run_synth(0x0D, code, "sp_a", &opts, &g9));
        CHECK_INT_EQ(g9.total, 9);
        routine_run_result_free(&g9);
        free(code);
    }
    /* HR_HIT bit alone */
    {
        char *code = make_shape_src("\tpl_w->timer0 = 20 ;", "\tif( pl_w->hit_flag & HR_HIT ) pl_w->timer0 = 1 ;", NULL);
        RrRunOpts opts = base_opts;
        RrRoutineRun res;
        opts.has_guard = true;
        opts.guard_tick = 5;
        opts.guard_stop = 3;
        CHECK(run_synth(0x0D, code, "sp_a", &opts, &res));
        CHECK_INT_EQ(res.total, 5);
        routine_run_result_free(&res);
        free(code);
    }
    /* without hit_flag test */
    {
        char *code = make_shape_src("\tpl_w->timer0 = 20 ;", "", NULL);
        RrRunOpts opts = base_opts;
        RrRoutineRun whiff, g5;
        CHECK(run_synth(0x0D, code, "sp_a", &opts, &whiff));
        CHECK_INT_EQ(whiff.hit_reads.n, 0);
        opts.has_guard = true;
        opts.guard_tick = 5;
        opts.guard_stop = 3;
        CHECK(run_synth(0x0D, code, "sp_a", &opts, &g5));
        CHECK_INT_EQ(g5.total, whiff.total);
        routine_run_result_free(&whiff);
        routine_run_result_free(&g5);
        free(code);
    }
    /* direct clear of hit_flag after guard poisons hit_flag (HIT_RESET macro re-arm belongs to FX) */
    {
        char *code = make_shape_src("\tpl_w->timer0 = 20 ;",
                                    "\tif( pl_w->hit_flag ){ pl_w->hit_flag = 0 ; }\n"
                                    "\tif( pl_w->timer0 == 10 && pl_w->hit_flag ) pl_w->timer0 = 1 ;",
                                    NULL);
        RrRunOpts opts = base_opts;
        RrRoutineRun whiff, g5;
        CHECK(run_synth(0x0D, code, "sp_a", &opts, &whiff));
        CHECK_INT_EQ(whiff.total, 20);
        routine_run_result_free(&whiff);
        opts.has_guard = true;
        opts.guard_tick = 5;
        opts.guard_stop = 3;
        CHECK(!run_synth(0x0D, code, "sp_a", &opts, &g5));
        free(code);
    }
    /* rr_c_hit_reset smoke check (never installed in core, Part 8) */
    {
        CalcVal out = calc_int(7);
        CHECK_INT_EQ(rr_c_hit_reset(NULL, NULL, NULL, NULL, 0, &out), RS_OK);
        CHECK_INT_EQ(out.kind, CV_NONE);
    }
}

void suite_routine_run(void)
{
    RrHooks core_hooks;
    calc_root_set(test_root());
    routine_run_hooks_init(&core_hooks, RR_STAGE_CORE);
    routine_run_set_hooks(&core_hooks);

    test_gamma_charge();
    test_code_timer_forms();
    test_synth_none();
    test_entry_for();
    test_timing_from_run();
    test_main_routines();
    test_shapes_and_round9_synth();
    test_real_runs();
    test_guarded_pass();

    routine_run_set_hooks(NULL);
    routine_run_hooks_free(&core_hooks);
    for (int i = 0; i < 256; i++) {
        if (cached_data[i]) {
            frame_data_free(cached_data[i]);
            free(cached_data[i]);
            cached_data[i] = NULL;
        }
    }
}
