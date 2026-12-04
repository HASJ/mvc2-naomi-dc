/* test_shot_hit: shot_hit (task SH) against the values of shot_hit.py.
 *
 * Every expected value is in sh_cases.inc and the files it includes from sh_cases/, which handoff/py/sh_cases.py writes
 * while it runs move_editor.test_shot_hit once: each distinct call of shot_family, shot_owner_stop, shot_register_lag,
 * shot_atck_no or shot_rearm that the Python tests make, with the result line and the unknown_log lines lib/dump_sh.c
 * prints for it. A case's routines come from the test's own text (csrc_parse_functions, its tables from
 * csrc_parse_tables) or from a file of the repo (move_catalog_src_load). A text argument is a file's stripped text or a
 * text of the test's own. boxed(g, a) answers what the Python test's function answered for each pair the call asked.
 * A call made while a Python test mocks a reader is not a case. After the cases, test_compute_advantage holds the seven
 * ComputeAdvantageTests with the Python's literals, and the cases that mock a reader follow with the test switches of
 * shot_hit_priv.h and code_timing_priv.h: RegisterLagSyntheticTests' two (test_a_call_that_may_register_is_none,
 * test_a_helper_the_index_cannot_read_is_none) and ShotRowTests' readers_none and reader_error as one case.
 *
 * The other ShotRowTests pin rows of real pages and are not ported: the suite pages_generated compares every generated
 * file with the tracked one. */
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "code_timing.h"
#include "csrc.h"
#include "fixtures/dump_ct.h"
#include "fixtures/dump_sh.h"
#include "frame_data.h"
#include "move_catalog_src.h"
#include "pages_shared.h"
#include "shot_hit.h"
#include "shot_hit_priv.h"
#include "test.h"
#include "util.h"

void suite_shot_hit(void);

typedef struct {
    const char *path;        /* a file under the repo root, or NULL */
    const char *const *text; /* else the text, in pieces ended by NULL */
} ShSrcCase;

typedef struct {
    const char *name; /* NULL ends a set */
    long long value;
} ShConst;

typedef struct {
    long long group, anim;
    int answer; /* 1 True, 0 False, -1 None */
} ShBox;

typedef struct {
    int f;   /* 0 shot_family, 1 shot_owner_stop, 2 shot_register_lag, 3 shot_atck_no, 4 shot_rearm */
    int src; /* an index of SH_SRCS: the funcs */
    const char *const *anchors;
    int tables; /* 1: the source's tables, 0: None */
    int consts; /* an index of SH_CONSTS, -1: None */
    int text;   /* an index of SH_SRCS, -1: "" */
    int has_target;
    long long target_group, target_anim;
    int has_level;
    long long level;
    const int *aux; /* indexes of SH_SRCS ended by -1, NULL: () */
    const ShBox *boxes;
    size_t nboxes;
    const char *const *want;
} ShCase;

#include "sh_cases.inc"

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

static char *join(const char *const *parts)
{
    StrBuf sb;
    sb_init(&sb);
    for (size_t i = 0; parts[i]; i++) sb_puts(&sb, parts[i]);
    return sb_take(&sb);
}

typedef struct {
    bool loaded;
    McSrc *file;   /* a file's source */
    char *text;    /* or the text */
    StrMap funcs;  /* and its routines */
    StrMap tables; /* and its tables */
} LoadedSrc;

static LoadedSrc *load(LoadedSrc *srcs, int i)
{
    LoadedSrc *s = &srcs[i];
    if (!s->loaded) {
        s->loaded = true;
        if (SH_SRCS[i].path) {
            char *path = util_path_join(test_root(), SH_SRCS[i].path);
            s->file = move_catalog_src_load(path);
            if (!s->file) util_die("cannot read %s", path);
            free(path);
        } else {
            s->text = join(SH_SRCS[i].text);
            s->funcs = csrc_parse_functions(s->text);
            s->tables = csrc_parse_tables(s->text, NULL);
        }
    }
    return s;
}

static const char *text_of(LoadedSrc *srcs, int i)
{
    LoadedSrc *s = load(srcs, i);
    return s->file ? s->file->stripped : s->text;
}

static int case_boxed(void *ctx, int64_t g, int64_t a)
{
    const ShCase *c = ctx;
    for (size_t i = 0; i < c->nboxes; i++)
        if (c->boxes[i].group == g && c->boxes[i].anim == a) return c->boxes[i].answer;
    CHECK(!"boxed asked a pair the Python call did not ask");
    return -1;
}

static void test_cases(void)
{
    LoadedSrc *srcs = calloc(N_OF(SH_SRCS), sizeof *srcs);
    StrMap consts[N_OF(SH_CONSTS)];
    StrBuf sb;
    calc_root_set(test_root());
    for (size_t i = 0; i < N_OF(SH_CONSTS); i++) {
        smap_init(&consts[i]);
        for (const ShConst *c = SH_CONSTS[i]; c->name; c++) {
            SmapVal v;
            v.i = c->value;
            smap_set(&consts[i], c->name, v);
        }
    }
    sb_init(&sb);
    for (size_t i = 0; i < N_OF(SH_CASES); i++) {
        const ShCase *c = &SH_CASES[i];
        LoadedSrc *s = load(srcs, c->src);
        const StrMap *funcs = s->file ? &s->file->funcs : &s->funcs;
        const StrMap *tables = NULL, *cm = c->consts >= 0 ? &consts[c->consts] : NULL;
        const char *text = c->text >= 0 ? text_of(srcs, c->text) : NULL;
        CtAnim target = {c->target_group, c->target_anim};
        int64_t level = c->level, v = 0;
        StrList anchors = {0}, aux = {0};
        char *want = join(c->want);
        bool found;
        if (c->tables) tables = s->file ? &s->file->tables : &s->tables;
        for (size_t k = 0; c->anchors[k]; k++) strlist_push(&anchors, c->anchors[k]);
        for (size_t k = 0; c->aux && c->aux[k] >= 0; k++) strlist_push(&aux, text_of(srcs, c->aux[k]));
        code_timing_log_clear();
        sb_clear(&sb);
        if (c->f == 0) {
            StrList fam;
            found = shot_hit_family(funcs, &anchors, tables, &fam);
            dump_sh_family(&sb, found, &fam);
            strlist_free(&fam);
        } else if (c->f == 1) {
            dump_sh_tri(&sb, shot_hit_owner_stop(funcs, &anchors, tables));
        } else if (c->f == 2) {
            found = shot_hit_register_lag(funcs, &anchors, case_boxed, (void *)c, tables, cm, text, &v);
            dump_sh_int(&sb, found, v);
        } else if (c->f == 3) {
            found = shot_hit_atck_no(funcs, &anchors, c->has_target ? &target : NULL, c->has_level ? &level : NULL, tables, cm,
                                     text, &v);
            dump_sh_int(&sb, found, v);
        } else {
            ShotRearm r;
            CtStatus st = shot_hit_rearm(funcs, &anchors, tables, c->aux ? &aux : NULL, &found, &r);
            dump_sh_rearm(&sb, st, found, &r);
        }
        dump_ct_log(&sb, 0);
        CHECK_STR_EQ(sb.s, want);
        free(want);
        strlist_free(&anchors);
        strlist_free(&aux);
    }
    code_timing_log_clear();
    code_timing_reader_caches_clear();
    for (size_t i = 0; i < N_OF(SH_SRCS); i++) {
        if (srcs[i].file) {
            move_catalog_src_free(srcs[i].file);
        } else if (srcs[i].loaded) {
            csrc_funcs_free(&srcs[i].funcs);
            csrc_tables_free(&srcs[i].tables);
            free(srcs[i].text);
        }
    }
    for (size_t i = 0; i < N_OF(SH_CONSTS); i++) smap_free(&consts[i]);
    free(srcs);
    sb_free(&sb);
}

/* ---- ComputeAdvantageTests: compute_advantage with a ShotHit ----
 * The hit stop and the lag come off the owner's ticks left.
 * The Python passes a shot_hit.ShotHit; the C's compute_advantage takes the same fields as an FdShotHit. */

static FdShotHit fd_shot(const ShotHit *s)
{
    return (FdShotHit){s->owner_stop, s->has_lag, s->lag, s->has_rearm_hits, s->rearm_hits, s->has_rearm_period,
                       s->rearm_period, s->rearm_pre_dec};
}

/* ShotHit(owner_stop, lag): owner_stop 1 True, 0 False, -1 None; lag -1 is None */
static ShotHit shot_of(int owner_stop, int64_t lag)
{
    ShotHit s = SHOT_HIT_NO_SHOT;
    s.owner_stop = owner_stop;
    s.has_lag = lag >= 0;
    s.lag = lag >= 0 ? lag : 0;
    return s;
}

static FdAdvantage advantage(const FdTiming *t, const HitData *hit, const FdI64Map *ref, const ShotHit *shot)
{
    FdAdvantage a;
    FdShotHit f;
    memset(&a, 0, sizeof a);
    if (shot) f = fd_shot(shot);
    frame_data_compute_advantage(t, hit, ref, 0, false, 0, NULL, 0, shot ? &f : NULL, true, &a);
    return a;
}

/* int(a.on_block) - int(base.on_block) */
static long long block_delta(const FdAdvantage *a, const FdAdvantage *base)
{
    return atoll(a->on_block) - atoll(base->on_block);
}

static bool same_advantage(const FdAdvantage *a, const FdAdvantage *b)
{
    return a->has_blockstun == b->has_blockstun && (!a->has_blockstun || a->blockstun == b->blockstun) &&
           a->has_hitstun == b->has_hitstun && (!a->has_hitstun || a->hitstun == b->hitstun) &&
           !strcmp(a->on_block, b->on_block) && !strcmp(a->on_hit, b->on_hit) && a->has_reaction == b->has_reaction &&
           (!a->has_reaction || !strcmp(a->reaction, b->reaction));
}

/* TimingResult(startup=7, total=48, hit_tick=7, last_active_end=end, run_count=1, projectile=projectile) */
static void timing_of(FdTiming *t, int64_t last_active_end, bool projectile)
{
    frame_data_timing_init(t);
    t->has_startup = true;
    t->startup = 7;
    t->total = 48;
    t->hit_tick = 7;
    t->last_active_end = last_active_end;
    t->run_count = 1;
    t->projectile = projectile;
}

static void test_compute_advantage(void)
{
    HitData hit;
    FdI64Map ref = {0};
    FdTiming timing, own;
    FdAdvantage base, a;
    ShotHit s;
    char buf[24];

    memset(&hit, 0, sizeof hit);
    hit.hit_stop = 6;
    frame_data_map_set(&ref, 2, 24); /* REF = {2: 24} */
    timing_of(&timing, 7, true);
    base = advantage(&timing, &hit, &ref, NULL);

    /* test_no_shot_is_todays_answer */
    CHECK(base.has_blockstun);
    CHECK_STR_EQ(base.on_block, frame_data_format_signed(base.blockstun - 42, buf));

    /* test_the_owner_is_not_in_the_hit_stop: ShotHit(False, None) */
    s = shot_of(0, -1);
    a = advantage(&timing, &hit, &ref, &s);
    CHECK_INT_EQ(block_delta(&a, &base), 6);

    /* test_the_lag_is_one_tick: ShotHit(None, 1) */
    s = shot_of(-1, 1);
    a = advantage(&timing, &hit, &ref, &s);
    CHECK_INT_EQ(block_delta(&a, &base), 1);

    /* test_both_add: ShotHit(False, 1) */
    s = shot_of(0, 1);
    a = advantage(&timing, &hit, &ref, &s);
    CHECK_INT_EQ(block_delta(&a, &base), 7);

    /* test_a_frozen_owner_and_no_lag_change_nothing: ShotHit(True, 0), ShotHit(None, None), NO_SHOT */
    s = shot_of(1, 0);
    a = advantage(&timing, &hit, &ref, &s);
    CHECK(same_advantage(&a, &base));
    s = shot_of(-1, -1);
    a = advantage(&timing, &hit, &ref, &s);
    CHECK(same_advantage(&a, &base));
    a = advantage(&timing, &hit, &ref, &SHOT_HIT_NO_SHOT);
    CHECK(same_advantage(&a, &base));

    /* test_a_fighters_own_hit_ignores_the_shot: last_active_end=9, not a projectile, ShotHit(False, 1) */
    timing_of(&own, 9, false);
    {
        FdAdvantage own_base = advantage(&own, &hit, &ref, NULL);
        s = shot_of(0, 1);
        a = advantage(&own, &hit, &ref, &s);
        CHECK(same_advantage(&a, &own_base));
    }

    /* test_rearm_subtracts_extra_hit_cadence: ShotHit(None, None, 8, 0, False) and ShotHit(None, None, 6, 8, True) */
    s = SHOT_HIT_NO_SHOT;
    s.has_rearm_hits = true;
    s.rearm_hits = 8;
    s.has_rearm_period = true;
    s.rearm_period = 0;
    s.rearm_pre_dec = false;
    a = advantage(&timing, &hit, &ref, &s);
    CHECK_INT_EQ(block_delta(&a, &base), 7 * 7);
    s.rearm_hits = 6;
    s.rearm_period = 8;
    s.rearm_pre_dec = true;
    a = advantage(&timing, &hit, &ref, &s);
    CHECK_INT_EQ(block_delta(&a, &base), 5 * 8);

    frame_data_timing_free(&own);
    frame_data_timing_free(&timing);
    frame_data_map_free(&ref);
}

/* ---- RegisterLagSyntheticTests: the two cases that mock a reader ---- */

#define SH_SET \
    "void *s_set( PLAYER_WORK *pl_w )\n{\n\tPLAYER_WORK *ew ;\n" \
    "\tew = work_get( 0, CHAIN_SHL, LIST_TOP ) ;\n\tew->jmp_addr = s_main ;\n\tew->master_w = pl_w ;\n\treturn ew ;\n}\n\n"
#define SH_MAIN \
    "static void s_main( PLAYER_WORK *ew )\n{\n" \
    "\tstatic void ( *s_jmp[] )( PLAYER_WORK *ew ) = {\n\t\ts_init, s_move, s_hit,\n\t} ;\n\n" \
    "\ts_jmp[ew->routine_0]( ew ) ;\n}\n\n"
#define SH_ATCK "\tew->atck_flag = HIT_ON | HIT_SHOT ;\n"
#define SH_SETANIM "\tpl_char_set( ew, 21, 11 ) ;\n"
#define SH_MOVE_REG "\tpl_char_move( ew ) ;\n\thit_work_set( ew ) ;\n"
#define SH_HELPER "\tsome_helper( ew ) ;\n"

/* _src(init, move): the shot's routines with these lines in s_init and s_move */
static char *synthetic_src(const char *init, const char *move)
{
    StrBuf sb;
    sb_init(&sb);
    sb_puts(&sb, SH_SET SH_MAIN "static void s_init( PLAYER_WORK *ew )\n{\n\tew->routine_0 ++ ;\n");
    sb_puts(&sb, init);
    sb_puts(&sb, "}\n\nstatic void s_move( PLAYER_WORK *ew )\n{\n");
    sb_puts(&sb, move);
    sb_puts(&sb, "}\n\nstatic void s_hit( PLAYER_WORK *ew )\n{\n\tpl_char_set( ew, 21, 13 ) ;\n}\n");
    return sb_take(&sb);
}

static int boxed_true(void *ctx, int64_t g, int64_t a)
{
    (void)ctx, (void)g, (void)a;
    return 1;
}

/* _lag(src): shot_register_lag from s_hit, with boxed always True and consts {}; false for None */
static bool synthetic_lag(const char *init, const char *move, int64_t *out)
{
    char *src = synthetic_src(init, move);
    StrMap funcs = csrc_parse_functions(src), tables = csrc_parse_tables(src, NULL), consts;
    StrList anchors = {0};
    bool found;
    smap_init(&consts);
    strlist_push(&anchors, "s_hit");
    code_timing_log_clear();
    found = shot_hit_register_lag(&funcs, &anchors, boxed_true, NULL, &tables, &consts, src, out);
    code_timing_log_clear();
    code_timing_reader_caches_clear();
    strlist_free(&anchors);
    smap_free(&consts);
    csrc_tables_free(&tables);
    csrc_funcs_free(&funcs);
    free(src);
    return found;
}

static void test_register_lag_with_a_mocked_reader(void)
{
    int64_t lag = -1;
    calc_root_set(test_root());

    /* test_a_call_that_may_register_is_none: runs_hit_work_set mocked to True */
    sh_test_set_runs_hit_work_set(1);
    CHECK(!synthetic_lag(SH_ATCK SH_SETANIM SH_HELPER, "", &lag));
    sh_test_set_runs_hit_work_set(-1);

    /* test_a_helper_the_index_cannot_read_is_none: the Python empties the repository index, so runs_hit_work_set gives
     * None, which the caller reads as True. The C always builds the index and has no None: the case sets the answer
     * True. The Python's mock of _repo_touches (frozenset(): the helper touches no parameter) is not reproduced: the
     * helper is in no file, and comes before the shot is armed. */
    sh_test_set_runs_hit_work_set(1);
    CHECK(!synthetic_lag(SH_HELPER SH_ATCK SH_SETANIM, SH_MOVE_REG, &lag));
    sh_test_set_runs_hit_work_set(-1);
    /* the control: with the index read, the same routines give a lag of 1 */
    lag = -1;
    CHECK(synthetic_lag(SH_HELPER SH_ATCK SH_SETANIM, SH_MOVE_REG, &lag));
    CHECK_INT_EQ(lag, 1);
}

/* ---- ShotRowTests.test_readers_none_keep_todays_numbers and test_reader_error_keeps_todays_numbers ----
 * One case on one move (Ken's sp_hadou:LP, BEFORE's -16/-23; with the readers it computes -11/-18). Each class is
 * checked on a fresh build of page 27: shot_owner_stop and shot_register_lag giving None, then _work_entries raising
 * Unsupported("edited data"). */

static void test_shot_row_readers_none_or_error(void)
{
    sh_test_set_readers_none(true);
    pages_shared_check_fresh_row(0x27, "sp_hadou:LP", "-16", "-23");
    sh_test_set_readers_none(false);

    ct_test_set_work_entries_unsupported(true);
    pages_shared_check_fresh_row(0x27, "sp_hadou:LP", "-16", "-23");
    ct_test_set_work_entries_unsupported(false);
    code_timing_log_clear();
}

void suite_shot_hit(void)
{
    test_cases();
    test_compute_advantage();
    test_register_lag_with_a_mocked_reader();
    test_shot_row_readers_none_or_error();
}
