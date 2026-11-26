/* test_shot_hit: shot_hit (task SH) against the values of shot_hit.py.
 *
 * Every expected value is in sh_cases.inc and the files it includes from sh_cases/, which handoff/py/sh_cases.py writes
 * while it runs move_editor.test_shot_hit once: each distinct call of shot_family, shot_owner_stop, shot_register_lag,
 * shot_atck_no or shot_rearm that the Python tests make, with the result line and the unknown_log lines lib/dump_sh.c
 * prints for it. A case's routines come from the test's own text (csrc_parse_functions, its tables from
 * csrc_parse_tables) or from a file of the repo (move_catalog_src_load). A text argument is a file's stripped text or a
 * text of the test's own. boxed(g, a) answers what the Python test's function answered for each pair the call asked.
 * A call made while a Python test mocks a reader is not a case: the C has no such seam. After the cases,
 * test_compute_advantage holds the seven ComputeAdvantageTests with the Python's literals. */
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "code_timing.h"
#include "csrc.h"
#include "dump_ct.h"
#include "dump_sh.h"
#include "frame_data.h"
#include "move_catalog_src.h"
#include "shot_hit.h"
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

void suite_shot_hit(void)
{
    test_cases();
    test_compute_advantage();
}
