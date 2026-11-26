/* test_code_timing: the answers half of code_timing (CT2) against the values of code_timing.py.
 *
 * Every expected value is in ct_cases.inc, which handoff/py/ct_cases.py writes while it runs move_editor.test_code_timing
 * once: each distinct call of init_step, handover_by_end, bumps_on_end, effect_init_step or spawn_flag that the Python
 * tests make, with the result line and the unknown_log lines lib/dump_ct.c prints for it (the printer the sweep and the
 * replay compare). A case's routines come from the test's own text (csrc_parse_functions) or from a file of the repo
 * (move_catalog_src_load). */
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "code_timing.h"
#include "csrc.h"
#include "dump_ct.h"
#include "move_catalog_src.h"
#include "test.h"
#include "util.h"

void suite_code_timing(void);

typedef struct {
    const char *path;              /* a file under the repo root, or NULL */
    const char *const *text;       /* else the routines' text, in pieces ended by NULL */
} CtSrcCase;

typedef struct {
    const char *name; /* NULL ends a set */
    long long value;
} CtConst;

typedef struct {
    int f; /* 0 init_step, 1 handover_by_end, 2 bumps_on_end, 3 effect_init_step, 4 spawn_flag */
    int src;
    const char *name;
    int has_state;
    long long group, anim;
    int tables; /* 1: the source's tables, 0: None */
    int consts; /* an index of CT_CONSTS, -1: None */
    const char *const *want;
} CtAnswerCase;

#include "ct_cases.inc"

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

static char *join(const char *const *parts)
{
    StrBuf sb;
    sb_init(&sb);
    for (size_t i = 0; parts[i]; i++) sb_puts(&sb, parts[i]);
    return sb_take(&sb);
}

typedef struct {
    McSrc *file;    /* a file's source */
    StrMap funcs;   /* or the text's routines */
    bool loaded;
} LoadedSrc;

static void test_answers(void)
{
    LoadedSrc *srcs = calloc(N_OF(CT_SRCS), sizeof *srcs);
    StrMap consts[N_OF(CT_CONSTS)];
    StrBuf sb;
    calc_root_set(test_root());
    for (size_t i = 0; i < N_OF(CT_CONSTS); i++) {
        smap_init(&consts[i]);
        for (const CtConst *c = CT_CONSTS[i]; c->name; c++) {
            SmapVal v;
            v.i = c->value;
            smap_set(&consts[i], c->name, v);
        }
    }
    sb_init(&sb);
    for (size_t i = 0; i < N_OF(CT_ANSWER_CASES); i++) {
        const CtAnswerCase *c = &CT_ANSWER_CASES[i];
        LoadedSrc *s = &srcs[c->src];
        const StrMap *funcs, *tables = NULL, *cm = c->consts >= 0 ? &consts[c->consts] : NULL;
        CtAnim st = {c->group, c->anim};
        const CtAnim *sp = c->has_state ? &st : NULL;
        char *want = join(c->want);
        if (!s->loaded) {
            s->loaded = true;
            if (CT_SRCS[c->src].path) {
                char *path = util_path_join(test_root(), CT_SRCS[c->src].path);
                s->file = move_catalog_src_load(path);
                if (!s->file) util_die("cannot read %s", path);
                free(path);
            } else {
                char *text = join(CT_SRCS[c->src].text);
                s->funcs = csrc_parse_functions(text);
                free(text);
            }
        }
        funcs = s->file ? &s->file->funcs : &s->funcs;
        if (c->tables) tables = &s->file->tables;
        code_timing_log_clear();
        sb_clear(&sb);
        if (c->f == 0 || c->f == 3) {
            CtInitStep *is = c->f == 0 ? code_timing_init_step(funcs, c->name, sp, tables, cm)
                                       : code_timing_effect_init_step(funcs, sp, tables, cm);
            dump_ct_init_step(&sb, is);
            code_timing_init_step_free(is);
        } else if (c->f == 1) {
            dump_ct_handover(&sb, code_timing_handover_by_end(funcs, c->name, sp, tables, cm));
        } else if (c->f == 2) {
            dump_ct_bumps(&sb, code_timing_bumps_on_end(funcs, c->name));
        } else {
            CtSpawnFlag *f;
            CtStatus r = code_timing_spawn_flag(funcs, c->name, tables, cm, &f);
            dump_ct_spawn(&sb, r, f);
            code_timing_spawn_flag_free(f);
        }
        dump_ct_log(&sb, 0);
        CHECK_STR_EQ(sb.s, want);
        free(want);
    }
    code_timing_log_clear();
    code_timing_reader_caches_clear();
    for (size_t i = 0; i < N_OF(CT_SRCS); i++) {
        if (srcs[i].file) move_catalog_src_free(srcs[i].file);
        else if (srcs[i].loaded) csrc_funcs_free(&srcs[i].funcs);
    }
    for (size_t i = 0; i < N_OF(CT_CONSTS); i++) smap_free(&consts[i]);
    free(srcs);
    sb_free(&sb);
}

void suite_code_timing(void)
{
    test_answers();
}
