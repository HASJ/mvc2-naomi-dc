/* test_code_timing: the answers half of code_timing (CT2) against the values of code_timing.py.
 *
 * Every expected value is in ct_cases.inc, which handoff/py/ct_cases.py writes while it runs move_editor.test_code_timing
 * once: each distinct call of init_step, handover_by_end, bumps_on_end, effect_init_step or spawn_flag that the Python
 * tests make, with the result line and the unknown_log lines lib/dump_ct.c prints for it (the printer the sweep and the
 * replay compare). A case's routines come from the test's own text (csrc_parse_functions) or from a file of the repo
 * (move_catalog_src_load). After the replay come the cases that read the reader's helpers of code_timing_priv.h
 * (_RepoIndex, _repo_touches, _work_entries) and the sweep of EveryInitTests, with the Python's literals. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "code_timing.h"
#include "code_timing_priv.h"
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


/* ---- the cases of test_code_timing.py that read the reader's helpers (code_timing_priv.h) ----
 * OpaqueCallTests.test_a_macro_with_a_return_is_unknown and
 * test_a_routine_that_passes_the_fighter_on_to_pl_char_set_is_found, RepoIndexAliasTests.
 * test_the_real_routines_that_alias_the_fighter_touch, EffectEntryTests.test_a_cast_work_func_is_found
 * and test_the_effects_of_a_pls_file_are_read (their _work_entries asserts; their effect_init_step calls are in
 * ct_cases.inc), and EveryInitTests.test_no_routine_raises. */

/* _fn(name, *lines): a routine with one statement per line */
static char *fn_text(const char *name, const char *const *lines)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "static void %s( PLAYER_WORK *pl_w )\n{\n", name);
    for (size_t i = 0; lines[i]; i++) sb_printf(&sb, "\t%s\n", lines[i]);
    sb_puts(&sb, "}\n");
    return sb_take(&sb);
}

static void test_repo_index(void)
{
    CtReach r;
    CtRepoIndex *idx;

    /* test_a_macro_with_a_return_is_unknown */
    CHECK(!ct_repo_touches("RETURN_IF_OTHER_MACRO_THAT_DOES_NOT_EXIST", &r));
    idx = ct_repo_index_empty();
    ct_repo_index_macros(idx, "#define LEAVE_IF(x) if( x ) return\n#define PLAIN(x) ( x + 1 )\n");
    CHECK(ct_repo_index_touches(idx, "LEAVE_IF", &r) && r.neg);
    CHECK(ct_repo_index_touches(idx, "PLAIN", &r) && !r.neg);
    ct_repo_index_free(idx);

    /* test_a_routine_that_passes_the_fighter_on_to_pl_char_set_is_found: touches("SET_IT") == frozenset({0}) */
    idx = ct_repo_index_empty();
    ct_repo_index_macros(idx, "#define SET_IT(w, n) pl_char_set( w, Char_Special, n )\n");
    CHECK(ct_repo_index_touches(idx, "SET_IT", &r) && !r.neg && r.bits == 1);
    ct_repo_index_free(idx);

    /* test_the_real_routines_that_alias_the_fighter_touch: the source is in the repo, so no case is skipped */
    static const char *const real[] = {"sp_catch_hit_set", "change_counter_tag", "shl0e_01_catch",
                                       "shl34_00_trail_move"};
    for (size_t i = 0; i < N_OF(real); i++) {
        bool found = ct_repo_touches(real[i], &r);
        CHECK(found);
        if (found) CHECK(r.neg || r.bits);
    }
}

/* entry -> setters of two _work_entries results are the same */
static bool same_work_entries(const StrMap *a, const StrMap *b)
{
    size_t it = 0;
    const char *key;
    SmapVal va, vb;
    if (smap_len(a) != smap_len(b)) return false;
    while (smap_next(a, &it, &key, &va)) {
        const StrList *la = va.p, *lb;
        if (!smap_get(b, key, &vb)) return false;
        lb = vb.p;
        if (la->n != lb->n) return false;
        for (size_t i = 0; i < la->n; i++)
            if (strcmp(la->v[i], lb->v[i])) return false;
    }
    return true;
}

static void test_work_entries(void)
{
    static const char MAIN_A[] =
        "static void a_main( PLAYER_WORK *ew )\n{\n\tif( ew->timer0 ){\n\t\tpl_char_set( ew, Char_Special, 5 ) ;\n"
        "\t\treturn ;\n\t}\n"
        "\tpl_char_set( ew, Char_Special, 5 ) ;\n\tpl_char_move( ew ) ;\n}\n\n";
    static const char *const set_plain[] = {"ew = work_get( 0, W_SHL_ST, LIST_TOP ) ;", "ew->work_func = a_main ;",
                                            NULL};
    static const char *const set_cast[] = {"ew = work_get( 0, W_SHL_ST, LIST_TOP ) ;",
                                           "ew->work_func = ( void * )a_main ;", NULL};
    char *path = util_path_join(test_root(), "src/shl38_01.c");
    McSrc *src = move_catalog_src_load(path);
    StrMap got, plain_e, cast_e;
    SmapVal v;
    free(path);

    /* test_a_cast_work_func_is_found: src/shl38_01.c:53 `ew->work_func = ( void * )shl38_01_main ;` */
    CHECK(src != NULL);
    if (src) {
        CHECK(ct_work_entries(&src->funcs, &got) == CT_OK);
        CHECK_INT_EQ(smap_len(&got), 1);
        CHECK(smap_get(&got, "shl38_01_main", &v));
        if (smap_get(&got, "shl38_01_main", &v)) {
            const StrList *setters = v.p;
            CHECK_INT_EQ(setters->n, 1);
            if (setters->n == 1) CHECK_STR_EQ(setters->v[0], "Shl38_01_set");
        }
        ct_work_entries_free(&got);
    }
    {
        char *a = fn_text("a_set", set_plain), *b = fn_text("a_set", set_cast);
        char *ta = util_xmalloc(strlen(MAIN_A) + strlen(a) + 1), *tb = util_xmalloc(strlen(MAIN_A) + strlen(b) + 1);
        StrMap fa, fb;
        strcpy(ta, MAIN_A);
        strcat(ta, a);
        strcpy(tb, MAIN_A);
        strcat(tb, b);
        fa = csrc_parse_functions(ta);
        fb = csrc_parse_functions(tb);
        CHECK(ct_work_entries(&fa, &plain_e) == CT_OK);
        CHECK(ct_work_entries(&fb, &cast_e) == CT_OK);
        CHECK(same_work_entries(&plain_e, &cast_e));
        CHECK(smap_len(&plain_e) > 0);
        ct_work_entries_free(&plain_e);
        ct_work_entries_free(&cast_e);
        code_timing_reader_caches_clear();
        csrc_funcs_free(&fa);
        csrc_funcs_free(&fb);
        free(a);
        free(b);
        free(ta);
        free(tb);
    }

    /* test_the_effects_of_a_pls_file_are_read: _work_entries answers or refuses (Unsupported) on every src/pls*.c, and
     * at least one file places an entry */
    {
        char *dir = util_path_join(test_root(), "src");
        StrList names = util_list_dir(dir, "pls*.c");
        size_t placed = 0;
        CHECK(names.n > 0);
        for (size_t i = 0; i < names.n; i++) {
            char *p = util_path_join(dir, names.v[i]);
            McSrc *s = move_catalog_src_load(p);
            free(p);
            if (!s) continue;
            CtStatus st = ct_work_entries(&s->funcs, &got);
            CHECK(st == CT_OK || st == CT_UNSUPPORTED);
            if (st == CT_OK && smap_len(&got)) placed++;
            ct_work_entries_free(&got);
            code_timing_reader_caches_clear();
            move_catalog_src_free(s);
        }
        CHECK(placed > 0);
        strlist_free(&names);
        free(dir);
    }
    code_timing_reader_caches_clear();
    if (src) move_catalog_src_free(src);
}

/* EveryInitTests.test_no_routine_raises: init_step, spawn_flag, bumps_on_end and handover_by_end over every *_init of
 * src/s_pl*.c; no answer raises and unknown_log holds no internal error */
static void test_every_init(void)
{
    char *dir = util_path_join(test_root(), "src");
    StrList names = util_list_dir(dir, "s_pl*.c");
    StrMap empty;
    CtAnim stand = {21, 0};
    size_t total = 0, internal = 0;
    smap_init(&empty);
    code_timing_log_clear();
    for (size_t i = 0; i < names.n; i++) {
        char *p = util_path_join(dir, names.v[i]);
        McSrc *s = move_catalog_src_load(p);
        size_t it = 0;
        const char *name;
        SmapVal fv;
        free(p);
        if (!s) continue;
        while (smap_next(&s->funcs, &it, &name, &fv)) {
            size_t n = strlen(name);
            CtSpawnFlag *flag = NULL;
            if (n < 5 || strcmp(name + n - 5, "_init")) continue;
            total++;
            code_timing_init_step_free(code_timing_init_step(&s->funcs, name, NULL, &s->tables, &empty));
            CHECK(code_timing_spawn_flag(&s->funcs, name, &s->tables, &empty, &flag) == CT_OK);
            code_timing_spawn_flag_free(flag);
            (void)code_timing_bumps_on_end(&s->funcs, name);
            (void)code_timing_handover_by_end(&s->funcs, name, &stand, &s->tables, &empty);
        }
        code_timing_reader_caches_clear();
        move_catalog_src_free(s);
    }
    CHECK(total > 0);
    for (size_t i = 0; i < code_timing_unknown_log.n; i++)
        if (!strncmp(code_timing_unknown_log.v[i].text, "internal", 8)) {
            fprintf(stderr, "code_timing: %s: %s\n", code_timing_unknown_log.v[i].name,
                    code_timing_unknown_log.v[i].text);
            internal++;
        }
    CHECK_INT_EQ(internal, 0);
    code_timing_log_clear();
    smap_free(&empty);
    strlist_free(&names);
    free(dir);
}

void suite_code_timing(void)
{
    test_answers();
    calc_root_set(test_root());
    test_repo_index();
    test_work_entries();
    test_every_init();
}
