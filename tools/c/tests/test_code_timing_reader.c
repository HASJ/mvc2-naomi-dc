/* test_code_timing_reader: the reader half of code_timing (CT1) against the values of code_timing.py.
 *
 * Every expected value is in ct_reader_cases.inc, which handoff/py/ct_reader_cases.py writes from the Python: the direct
 * reader cases of test_code_timing.py (NumberTests, CastTests, UnknownCastShortCircuitTests, the _strip_ptr_cast asserts
 * of AliasFormsTests) and hand-made inputs for the branches the sweep of src/<name>.c leaves cold. The routine, text and
 * file cases compare whole dumps printed by lib/dump_ct.c, the printer the sweep compares. */
#include <stdlib.h>
#include <string.h>

#include "code_timing.h"
#include "code_timing_priv.h"
#include "csrc.h"
#include "fixtures/dump_ct.h"
#include "test.h"
#include "util.h"

void suite_code_timing_reader(void);

typedef struct {
    const char *text;
    int look; /* 0: every name is None; 1: x 7, a 6, b 3 */
    int known;
    long long value;
} CtEvalCase;

typedef struct {
    const char *tok;
    int ok; /* 0: ValueError */
    long long value;
} CtNumberCase;

typedef struct {
    const char *text;
    int ok; /* 0: Unsupported, want is its text */
    const char *want;
} CtStripCase;

typedef struct {
    const char *s, *want;
} CtReprCase;

typedef struct {
    const char *cls, *msg, *want;
} CtInternalCase;

typedef struct {
    const char *defsrc, *text;
    const char *const *want;
} CtTextCase;

typedef struct {
    const char *name, *head, *text;
    const char *const *want;
    int again;          /* 1: a second _tree is the same tree; -1: the same refusal again */
    const char *again_err;
} CtFuncCase;

typedef struct {
    const char *name, *raw;
    const char *const *want;
} CtFileCase;

#include "ct_reader_cases.inc"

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

static bool look_xab(void *ctx, const char *name, int64_t *out)
{
    (void)ctx;
    if (!strcmp(name, "x")) *out = 7;
    else if (!strcmp(name, "a")) *out = 6;
    else if (!strcmp(name, "b")) *out = 3;
    else return false;
    return true;
}

static bool look_none(void *ctx, const char *name, int64_t *out)
{
    (void)ctx;
    (void)name;
    (void)out;
    return false;
}

static void test_evaluate(void)
{
    for (size_t i = 0; i < N_OF(CT_EVAL_CASES); i++) {
        const CtEvalCase *c = &CT_EVAL_CASES[i];
        int64_t v = 0;
        bool known = code_timing_evaluate(c->text, c->look ? look_xab : look_none, NULL, &v);
        CHECK_INT_EQ(known, c->known);
        if (known && c->known) CHECK_INT_EQ(v, c->value);
    }
}

static void test_number(void)
{
    for (size_t i = 0; i < N_OF(CT_NUMBER_CASES); i++) {
        const CtNumberCase *c = &CT_NUMBER_CASES[i];
        int64_t v = 0;
        bool ok = code_timing_number(c->tok, &v);
        CHECK_INT_EQ(ok, c->ok);
        if (ok && c->ok) CHECK_INT_EQ(v, c->value);
    }
}

static void test_strip_ptr_cast(void)
{
    for (size_t i = 0; i < N_OF(CT_STRIP_CASES); i++) {
        const CtStripCase *c = &CT_STRIP_CASES[i];
        char *s = NULL;
        CtStatus st = ct_strip_ptr_cast(c->text, &s);
        CHECK_INT_EQ(st == CT_OK, c->ok);
        if (st == CT_OK) {
            if (c->ok) CHECK_STR_EQ(s, c->want);
            free(s);
        } else {
            CHECK_STR_EQ(code_timing_err.text, c->want);
            code_timing_err_clear();
        }
    }
}

static void test_repr(void)
{
    for (size_t i = 0; i < N_OF(CT_REPR_CASES); i++) {
        char *r = code_timing_py_repr_str(CT_REPR_CASES[i].s);
        CHECK_STR_EQ(r, CT_REPR_CASES[i].want);
        free(r);
    }
    for (size_t i = 0; i < N_OF(CT_INTERNAL_CASES); i++) {
        const CtInternalCase *c = &CT_INTERNAL_CASES[i];
        CHECK_INT_EQ(ct_internal(c->cls, c->msg), CT_INTERNAL);
        CHECK_STR_EQ(code_timing_err.cls, c->cls);
        CHECK_STR_EQ(code_timing_err.repr, c->want);
        code_timing_err_clear();
    }
}

static void test_texts(void)
{
    for (size_t i = 0; i < N_OF(CT_TEXT_CASES); i++) {
        const CtTextCase *c = &CT_TEXT_CASES[i];
        StrMap defs = code_timing_parse_defines(c->defsrc);
        char *want = join_lines(c->want);
        StrBuf sb;
        sb_init(&sb);
        dump_ct_text(&sb, c->text, &defs);
        CHECK_STR_EQ(sb.s ? sb.s : "", want);
        sb_free(&sb);
        free(want);
        smap_free(&defs);
    }
}

static void test_funcs(void)
{
    for (size_t i = 0; i < N_OF(CT_FUNC_CASES); i++) {
        const CtFuncCase *c = &CT_FUNC_CASES[i];
        CFunc *fn = csrc_func_new(c->name, c->text);
        StrMap defs;
        char *want = join_lines(c->want);
        StrBuf sb;
        const CtNode *t1 = NULL, *t2 = NULL;
        CtStatus s1, s2;
        free(fn->head);
        fn->head = util_xstrdup(c->head);
        smap_init(&defs);
        sb_init(&sb);
        dump_ct_func(&sb, fn, &defs);
        CHECK_STR_EQ(sb.s ? sb.s : "", want);
        s1 = code_timing_tree(fn, &t1);
        code_timing_err_clear();
        s2 = code_timing_tree(fn, &t2);
        if (c->again == 1) {
            CHECK_INT_EQ(s1, CT_OK);
            CHECK_INT_EQ(s2, CT_OK);
            CHECK(t1 != NULL && t1 == t2);
        } else {
            CHECK_INT_EQ(c->again, -1);
            CHECK_INT_EQ(s1, CT_UNSUPPORTED);
            CHECK_INT_EQ(s2, CT_UNSUPPORTED);
            CHECK_STR_EQ(code_timing_err.text, c->again_err);
        }
        code_timing_err_clear();
        code_timing_reader_caches_clear();
        sb_free(&sb);
        free(want);
        smap_free(&defs);
        csrc_func_free(fn);
    }
}

static void test_files(void)
{
    for (size_t i = 0; i < N_OF(CT_FILE_CASES); i++) {
        const CtFileCase *c = &CT_FILE_CASES[i];
        char *want = join_lines(c->want);
        StrBuf sb;
        sb_init(&sb);
        dump_ct_reader_file(&sb, c->name, c->raw);
        CHECK_STR_EQ(sb.s ? sb.s : "", want);
        sb_free(&sb);
        free(want);
    }
}

void suite_code_timing_reader(void)
{
    test_evaluate();
    test_number();
    test_strip_ptr_cast();
    test_repr();
    test_texts();
    test_funcs();
    test_files();
}
