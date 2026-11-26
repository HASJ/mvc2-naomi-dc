/* AutoMergeTests of tools/test_movelists.py (4 cases), as the suite pages_movelists4.
 *
 * Each case names its Python method; the literals are the Python tests'. The Python calls gm.main(argv); the C runs
 * tools/c/build/gen_movelists (the program next to the test runner) with the same arguments and reads the .ml it wrote.
 * Each case gets a fresh out-root under test_tmp() (the Python's setUp makes a new temporary folder for each), holding
 * tools/movelist_measured/char_00.txt; every run is a --chars 00 run. CommandRowTests, which reads a full generation,
 * is in pages_movelists3, on the out-root that suite writes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gen_page.h"
#include "netplay_test.h"
#include "proc.h"
#include "test.h"
#include "util.h"

void suite_pages_movelists4(void);

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

/* the folder of the test runner: test_tmp() is <build>/test_tmp */
static char *program_path(const char *name)
{
    char *dir = util_xstrdup(test_tmp());
    size_t n = strlen(dir);
    while (n && (dir[n - 1] == '/' || dir[n - 1] == '\\')) dir[--n] = '\0';
    while (n && dir[n - 1] != '/' && dir[n - 1] != '\\') dir[--n] = '\0';
    char *path = util_path_join(dir, name);
    free(dir);
    return path;
}

/* gm.main(args): the exit code of gen_movelists with these arguments; -1 when it could not start. */
static int run_gen_movelists(const char *const *args, size_t n)
{
    char *exe = program_path("gen_movelists.exe");
    const char *argv[8];
    size_t argc = 0;
    argv[argc++] = exe;
    for (size_t i = 0; i < n && argc < N_OF(argv); i++) argv[argc++] = args[i];
    ProcResult res;
    char *err = NULL;
    int code = -1;
    if (proc_run(argv, argc, NULL, &res, &err, NULL)) {
        code = res.code;
        if (code) fprintf(stderr, "pages_movelists4: gen_movelists exit %d: %s%s\n", code, res.out ? res.out : "",
                          res.err ? res.err : "");
        proc_result_free(&res);
    } else {
        fprintf(stderr, "pages_movelists4: cannot run %s: %s\n", exe, err ? err : "");
        free(err);
    }
    free(exe);
    return code;
}

/* a new empty folder under test_tmp() (a run before this one may have left it) */
static char *fresh_dir(const char *name)
{
    char *dir = util_path_join(test_tmp(), name);
    np_rmtree(dir);
    CHECK(!util_file_exists(dir));
    CHECK(util_mkdirs(dir));
    return dir;
}

/* ---- AutoMergeTests: gen_movelists merges <out_root>/tools/movelist_measured/ on its own ---- */

typedef struct {
    char *out;
    char *measured;
} AutoMerge;

static AutoMerge auto_setup(const char *name)
{
    AutoMerge a;
    a.out = fresh_dir(name);
    char *folder = util_path_join(a.out, "tools/movelist_measured");
    CHECK(util_mkdirs(folder));
    a.measured = util_path_join(folder, "char_00.txt");
    free(folder);
    return a;
}

static void auto_free(AutoMerge *a)
{
    free(a->out);
    free(a->measured);
}

/* self.write(*lines): RES_MAGIC, then the lines, each ending in a newline */
static void auto_write(const AutoMerge *a, const char *line)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s\n%s\n", GEN_RES_MAGIC, line);
    CHECK(util_write_text(a->measured, sb.s));
    sb_free(&sb);
}

/* the fields of rows()[name]: the last MOVE line of char_00.ml with that name (a dict keeps the last); empty when
 * none */
static StrList auto_row(const AutoMerge *a, const char *name)
{
    StrList row = {0};
    char *path = util_path_join(a->out, "ports/port/dist/movelists/char_00.ml");
    char *text = util_read_text(path);
    CHECK(text != NULL);
    StrList lines = util_py_splitlines(text ? text : "", false);
    for (size_t i = 0; i < lines.n; i++) {
        if (!util_startswith(lines.v[i], "MOVE")) continue;
        StrList f = util_py_split(lines.v[i], "\t");
        if (f.n > 2 && !strcmp(f.v[2], name)) {
            strlist_free(&row);
            row = f;
        } else {
            strlist_free(&f);
        }
    }
    if (!row.n) fprintf(stderr, "pages_movelists4: no row %s in %s\n", name, path);
    CHECK(row.n > 9);
    strlist_free(&lines);
    free(text);
    free(path);
    return row;
}

static const char *fld(const StrList *f, size_t i)
{
    return i < f->n ? f->v[i] : "";
}

static int auto_run(const AutoMerge *a, bool no_measured)
{
    const char *args[] = {"--chars", "00", "--out-root", a->out, "--no-measured"};
    return run_gen_movelists(args, no_measured ? 5 : 4);
}

static void test_auto_merge(void)
{
    /* test_file_in_out_root_is_merged */
    {
        AutoMerge a = auto_setup("tp4_auto_merged");
        auto_write(&a, "RES\t00\tnorm_5mp\tOK\t7\t6\t6\t16\t-3\t-8\t");
        CHECK_INT_EQ(auto_run(&a, false), 0);
        StrList row = auto_row(&a, "Stand MP");
        CHECK_STR_EQ(fld(&row, 9), "M");
        char *json = util_path_join(a.out, "docs/movelists/mismatches/char_00.json");
        CHECK(util_file_exists(json));
        free(json);
        strlist_free(&row);
        auto_free(&a);
    }
    /* test_no_measured_keeps_computed_values */
    {
        AutoMerge a = auto_setup("tp4_auto_none");
        auto_write(&a, "RES\t00\tnorm_5mp\tOK\t7\t6\t6\t16\t-3\t-8\t");
        CHECK_INT_EQ(auto_run(&a, true), 0);
        StrList row = auto_row(&a, "Stand MP");
        CHECK_STR_EQ(fld(&row, 9), "C");
        char *folder = util_path_join(a.out, "docs/movelists/mismatches");
        CHECK(!util_file_exists(folder));
        free(folder);
        strlist_free(&row);
        auto_free(&a);
    }
    /* test_dash_keeps_the_computed_value: hit and blk come back as "-" (no connect, no block): the computed numbers
     * stay, the rest is measured */
    {
        AutoMerge a = auto_setup("tp4_auto_dash");
        auto_write(&a, "RES\t00\tnorm_5mp\tOK\t7\t6\t6\t16\t-\t-\twhiffed");
        CHECK_INT_EQ(auto_run(&a, true), 0);
        StrList computed = auto_row(&a, "Stand MP");
        CHECK_INT_EQ(auto_run(&a, false), 0);
        StrList merged = auto_row(&a, "Stand MP");
        CHECK_STR_EQ(fld(&merged, 9), "M");
        CHECK_STR_EQ(fld(&merged, 4), "7");
        for (size_t i = 7; i < 9; i++) CHECK_STR_EQ(fld(&merged, i), fld(&computed, i));
        strlist_free(&computed);
        strlist_free(&merged);
        auto_free(&a);
    }
    /* test_keep_st_keeps_the_computed_startup */
    {
        AutoMerge a = auto_setup("tp4_auto_keep_st");
        auto_write(&a, "RES\t00\tnorm_5mp\tOK\t0\t0\t0\t0\t-3\t-8\tst_from_hit,keep_act,keep_rec,keep_st,chain");
        CHECK_INT_EQ(auto_run(&a, true), 0);
        StrList computed = auto_row(&a, "Stand MP");
        CHECK_INT_EQ(auto_run(&a, false), 0);
        StrList merged = auto_row(&a, "Stand MP");
        /* st, act and rec stay computed */
        for (size_t i = 4; i < 7; i++) CHECK_STR_EQ(fld(&merged, i), fld(&computed, i));
        strlist_free(&computed);
        strlist_free(&merged);
        auto_free(&a);
    }
}

void suite_pages_movelists4(void)
{
    test_auto_merge();
}
