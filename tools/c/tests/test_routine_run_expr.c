/* test_routine_run_expr: the model and the expression reader of routine_run (RR1) against the values of routine_run.py.
 *
 * Every expected value is in routine_run_expr_cases.inc, which handoff/py/rr_expr_cases.py writes from the Python: the
 * expression texts of the made-up routines of test_routine_run.py (printed by lib/dump_rr.c, the printer of the expr
 * sweep), and the asserts of test_routine_run.py that call RR1's functions alone (file_defines, foreign_lw_writes,
 * shot_master_writes, main_routine_writes). The tests of test_routine_run.py that run the machine belong to RR2. */
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "code_timing.h"
#include "fixtures/dump_rr.h"
#include "move_catalog_src.h"
#include "routine_run.h"
#include "test.h"
#include "util.h"

void suite_routine_run_expr(void);

typedef struct {
    const char *text;
    const char *const *want; /* the lines of dump_rr_text, NULL-terminated */
} RrExprCase;

typedef struct {
    int char_id;
    const char *name;
    int in; /* name in foreign_lw_writes(char_id); RR_MAIN: in main_routine_writes of s_pl<id>.c, "pl<id>_main" */
} RrForeignCase;

typedef struct {
    const char *stem;
    int has_type;
    int type;
    const char *field;
    const char *site; /* NULL: the case asks whether field is a key at all */
    int in;
} RrShotCase;

#include "routine_run_expr_cases.inc"

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

static char *join_lines(const char *const *lines)
{
    StrBuf sb;
    sb_init(&sb);
    for (size_t i = 0; lines[i]; i++) {
        sb_puts(&sb, lines[i]);
        sb_putc(&sb, '\n');
    }
    return sb_take(&sb);
}

static void test_texts(void)
{
    for (size_t i = 0; i < N_OF(RR_EXPR_CASES); i++) {
        const RrExprCase *c = &RR_EXPR_CASES[i];
        char *want = join_lines(c->want);
        StrBuf sb;
        sb_init(&sb);
        dump_rr_text(&sb, c->text);
        CHECK_STR_EQ(sb.s ? sb.s : "", want);
        /* the second parse comes from the cache and is the same tree */
        {
            const RrExpr *t1 = NULL, *t2 = NULL;
            RrStatus s1 = routine_run_parse_expr(c->text, &t1), s2 = routine_run_parse_expr(c->text, &t2);
            CHECK_INT_EQ(s1, s2);
            CHECK(t1 == t2);
            routine_run_err_clear();
        }
        sb_free(&sb);
        free(want);
    }
}

static void test_defines(void)
{
    StrMap d = routine_run_file_defines(RR_DEFINES_TEXT);
    size_t it = 0, i = 0;
    const char *k;
    SmapVal v;
    while (smap_next(&d, &it, &k, &v)) {
        CHECK(RR_DEFINES_WANT[i] != NULL);
        if (!RR_DEFINES_WANT[i]) break;
        CHECK_STR_EQ(k, RR_DEFINES_WANT[i]);
        CHECK_STR_EQ((const char *)v.p, RR_DEFINES_WANT[i + 1]);
        i += 2;
    }
    CHECK(RR_DEFINES_WANT[i] == NULL);
    routine_run_defines_free(&d);
}

static void test_foreign(void)
{
    for (size_t i = 0; i < N_OF(RR_FOREIGN); i++) {
        const RrForeignCase *c = &RR_FOREIGN[i];
        CHECK_INT_EQ(calc_set_has(routine_run_foreign_lw_writes(c->char_id), calc_sym(c->name)) ? 1 : 0, c->in);
    }
}

static void test_shot(void)
{
    for (size_t i = 0; i < N_OF(RR_SHOT); i++) {
        const RrShotCase *c = &RR_SHOT[i];
        StrMap *w = routine_run_shot_master_writes(c->stem, c->has_type != 0, c->type);
        SmapVal v;
        int in = 0;
        if (smap_get(w, c->field, &v)) {
            const StrList *sites = v.p;
            if (!c->site) in = 1;
            for (size_t j = 0; c->site && j < sites->n; j++)
                if (!strcmp(sites->v[j], c->site)) in = 1;
        }
        CHECK_INT_EQ(in, c->in);
        routine_run_shot_writes_free(w);
    }
}

static void test_main(void)
{
    char *dir = util_path_join(test_root(), "src"), *path = util_path_join(dir, "s_pl0d.c");
    McSrc *src = move_catalog_src_load(path);
    CHECK(src != NULL);
    if (src) {
        CalcSet *s = routine_run_main_routine_writes(&src->funcs, "pl0d_main");
        for (size_t i = 0; i < N_OF(RR_MAIN); i++)
            CHECK_INT_EQ(calc_set_has(s, calc_sym(RR_MAIN[i].name)) ? 1 : 0, RR_MAIN[i].in);
        calc_set_free(s);
        code_timing_reader_caches_clear(); /* before the CFuncs go */
        move_catalog_src_free(src);
    }
    free(path);
    free(dir);
}

void suite_routine_run_expr(void)
{
    calc_root_set(test_root());
    test_texts();
    test_defines();
    test_foreign();
    test_shot();
    test_main();
}
