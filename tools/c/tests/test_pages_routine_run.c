/* The cases of tools/move_editor/test_routine_run.py that run with the generator, as the suite pages_routine_run.
 *
 *   - GeneratorTests.test_no_environment_variable_switches_the_run_off: it holds by construction in C, because
 *     nothing reads MVC2_NO_ROUTINE_RUN; the case still sets the variable and checks that the run is on and runs
 *     Hulk's sp_charge:LK row of the shared page (pages_shared.h)
 *   - StopGainRuleTests (all 9 tests), on made-up routines
 *
 * row_run takes the states and the recipe fields from the shared page's row, where the Python's _row_run takes them
 * from the catalog path; the page row holds the states and the recipe the catalog gave it.
 *
 * GeneratorTests.test_refill_gives_the_page_rows_values is in the suite pages_generated. The Python cases that pin the
 * numbers of real rows (GeneratorTests' x1 and x2 cases, TimerOverrideTests, FacingTests, the _row_run cases of
 * Task43dShapeTests and Round9RunTests) are not ported: pages_generated compares every generated file with the tracked
 * one. GeneratorTests.test_the_switch_gives_the_rows_they_had_without_the_run only shows which reader a value comes
 * from, and is not ported either. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "calc_core.h"
#include "code_timing.h"
#include "csrc.h"
#include "frame_data.h"
#include "gen_build.h"
#include "gen_build_timing.h"
#include "gen_page.h"
#include "pages_shared.h"
#include "pyjson.h"
#include "routine_run.h"
#include "test.h"
#include "util.h"

void suite_pages_routine_run(void);

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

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

/* _row_run(cid, mid): the routine run of the shared page's row, with the data of the character */
static bool row_run(int cid, const char *mid, RrRoutineRun *out)
{
    const GenCharPage *p = pages_shared_page(cid);
    const GenRow *r = pages_shared_row(p, mid);
    FdPlDatCharData data;
    GenRunOpts ro;
    char *err = NULL;
    bool ok;

    if (!p) return false;
    if (!r) {
        fprintf(stderr, "pages_routine_run: missing row %02x:%s\n", (unsigned)cid, mid);
        CHECK(false);
        return false;
    }
    if (frame_data_load_char_binary(test_root(), cid, NULL, &data, &err) != FD_OK) {
        fprintf(stderr, "pages_routine_run: load_char_binary %02x failed: %s\n", (unsigned)cid, err ? err : "");
        free(err);
        CHECK(false);
        return false;
    }
    ro = gen_build_run_opts_default();
    ro.level = recipe_opt_int(r->recipe, "level");
    ro.airborne = recipe_bool(r->recipe, "air");
    ro.freeze = recipe_opt_int(r->recipe, "freeze").value;
    ro.use_run = true;
    ro.facing = recipe_opt_int(r->recipe, "facing");
    ro.sp_type = recipe_opt_int(r->recipe, "sp_type");
    ro.presses = false;
    ro.act_st = recipe_opt_int(r->recipe, "act_st");
    ro.routine_2 = recipe_opt_int(r->recipe, "routine_2");
    ok = gen_build_routine_run_of(&data, r->states.v, r->states.n, r->routines, &ro, out);
    frame_data_free(&data);
    return ok;
}

/* ---- GeneratorTests.test_no_environment_variable_switches_the_run_off ---- */

static void test_no_environment_variable_switches_the_run_off(void)
{
    RrRoutineRun run;
    bool ok;
#ifdef _WIN32
    CHECK(SetEnvironmentVariableA("MVC2_NO_ROUTINE_RUN", "1") != 0);
#endif
    CHECK(gen_build_routine_run_enabled());
    ok = row_run(0x0D, "sp_charge:LK", &run);
    CHECK(ok);
    if (ok) routine_run_result_free(&run);
#ifdef _WIN32
    SetEnvironmentVariableA("MVC2_NO_ROUTINE_RUN", NULL);
#endif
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
    k = leave_kind_src("\tb_fly( pl_w ) ;\n\tpl_char_move( pl_w ) ;\n"
                       "\tif( pl_w->pos.y <= pl_w->ground_y ) pl_w->routine_2 ++ ;",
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
        "\tpl_char_move( pl_w ) ;\n\tpl_w->pos.y += pl_w->spd.y ;\n\tif( pl_w->pos.y > pl_w->ground_y ) return ;\n"
        "\tpl_w->routine_2 ++ ;",
        0, "", &keeps);
    CHECK(k && !strcmp(k, "counter") && keeps);
    k = leave_kind_src("\tpl_char_move( pl_w ) ;\n\tpl_w->routine_2 ++ ;", 0, "", &keeps);
    CHECK(k == NULL && !keeps);

    /* test_cg_type */
    k = leave_kind_src("\tpl_char_move( pl_w ) ;\n\tif( pl_w->cg_type ) pl_w->routine_2 ++ ;", 0, "", &keeps);
    CHECK(k && !strcmp(k, "type") && keeps);
    k = leave_kind_src("\tpl_char_move( pl_w ) ;\n"
                       "\tif( pl_w->cg_type ){ pl_w->routine_2 ++ ; pl_char_set( pl_w, Char_Special, 3 ) ; }",
                       0, "", &keeps);
    CHECK(k && !strcmp(k, "type") && !keeps);

    /* test_a_hit_test_picks_a_branch */
    {
        const char *body =
            "\tpl_char_move( pl_w ) ;\n\tif( !--pl_w->timer0 ){\n"
            "\t\tif( pl_w->hit_flag & HR_GUARD ) pl_w->routine_2 = 3 ;\n"
            "\t\telse pl_w->routine_2 ++ ;\n\t}\n\tif( pl_w->hit_flag & HR_GUARD ) pl_stand_ret( pl_w ) ;";
        k = leave_kind_src(body, GEN_BUILD_HIT_ON_HIT, "", &keeps);
        CHECK(k && !strcmp(k, "counter") && keeps);
        k = leave_kind_src(body, ROUTINE_RUN_HIT_GUARDED, "", &keeps);
        CHECK(k == NULL && !keeps);
    }

    /* test_kinds_that_differ_give_none */
    k = leave_kind_src("\tif( pl_char_move( pl_w ) < 0 ) pl_stand_ret( pl_w ) ;\n"
                       "\tif( !--pl_w->timer0 ) pl_w->routine_2 ++ ;",
                       0, "", &keeps);
    CHECK(k == NULL && !keeps);

    /* test_stop_gain_rule */
    {
        const char *src =
            "static void c_a( PLAYER_WORK *pl_w )\n{\n\tpl_char_move( pl_w ) ;\n"
            "\tif( pl_w->cg_type ) pl_w->routine_2 ++ ;\n}\n"
            "static void c_b( PLAYER_WORK *pl_w )\n{\n\tif( pl_char_move( pl_w ) < 0 ) pl_stand_ret( pl_w ) ;\n}\n"
            "static void c_c( PLAYER_WORK *pl_w )\n{\n\tpl_char_move( pl_w ) ;\n"
            "\tif( !--pl_w->timer0 ) pl_stand_ret( pl_w ) ;\n}\n";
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

void suite_pages_routine_run(void)
{
    calc_root_set(test_root());
    gen_build_set_src_root(test_root());
    gen_build_set_routine_run(true);

    test_no_environment_variable_switches_the_run_off();
    test_stop_gain_rule();
    pages_shared_clear_caches();
}
