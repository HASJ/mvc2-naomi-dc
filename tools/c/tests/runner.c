/* tools_c_tests [filter ...]: runs every suite whose name contains one of the filters (all without
 * a filter). The suite list comes from test_suites.inc, which CMake writes from tests/test_*.c. */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "src_stage.h"
#include "test.h"
#include "util.h"

#define SUITE(name) void suite_##name(void);
#include "test_suites.inc"
#undef SUITE

typedef struct {
    const char *name;
    void (*run)(void);
} Suite;

static const Suite suites[] = {
#define SUITE(name) {#name, suite_##name},
#include "test_suites.inc"
#undef SUITE
};

/* Seconds on the performance counter; only differences mean anything. */
static double seconds_now(void)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart / (double)f.QuadPart;
}

int test_checks = 0;
int test_failures = 0;

void test_check(const char *file, int line, int ok, const char *expr)
{
    test_checks++;
    if (!ok) {
        test_failures++;
        printf("%s:%d: check failed: %s\n", file, line, expr);
    }
}

void test_check_int(const char *file, int line, int64_t a, int64_t b, const char *ea, const char *eb)
{
    test_checks++;
    if (a != b) {
        test_failures++;
        printf("%s:%d: %s == %s failed: %lld != %lld\n", file, line, ea, eb, (long long)a, (long long)b);
    }
}

void test_check_str(const char *file, int line, const char *a, const char *b, const char *ea, const char *eb)
{
    test_checks++;
    if (a == b || (a && b && strcmp(a, b) == 0)) return;
    test_failures++;
    printf("%s:%d: %s == %s failed: \"%s\" != \"%s\"\n", file, line, ea, eb, a ? a : "(null)", b ? b : "(null)");
}

void test_check_mem(const char *file, int line, const void *a, const void *b, size_t n, const char *ea, const char *eb)
{
    const unsigned char *pa = a, *pb = b;
    test_checks++;
    for (size_t i = 0; i < n; i++) {
        if (pa[i] != pb[i]) {
            test_failures++;
            printf("%s:%d: %s == %s failed at offset %zu: 0x%02x != 0x%02x\n", file, line, ea, eb, i, pa[i], pb[i]);
            return;
        }
    }
}

const char *test_root(void)
{
    return MVC2_REPO_ROOT;
}

const char *test_tmp(void)
{
    if (!util_mkdirs(MVC2_TEST_TMP)) util_die("cannot create %s", MVC2_TEST_TMP);
    return MVC2_TEST_TMP;
}

static int wanted(const char *name, int nfilters, char **filters)
{
    if (nfilters == 0) return 1;
    for (int i = 0; i < nfilters; i++) {
        if (strstr(name, filters[i])) return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    int ran = 0, total_checks = 0, total_failures = 0;
    double t_all = seconds_now();
    for (size_t i = 0; i < sizeof suites / sizeof suites[0]; i++) {
        int c0, f0;
        double t0;
        if (!wanted(suites[i].name, argc - 1, argv + 1)) continue;
        /* Every suite starts with source mirrors inside its test workspace. */
        src_stage_set_temp_dir(test_tmp());
        c0 = test_checks;
        f0 = test_failures;
        t0 = seconds_now();
        suites[i].run();
        printf("%s: %d checks, %d failures, %.3f s\n", suites[i].name, test_checks - c0, test_failures - f0,
               seconds_now() - t0);
        total_checks += test_checks - c0;
        total_failures += test_failures - f0;
        ran++;
    }
    src_stage_set_temp_dir(NULL);
    if (ran == 0) {
        printf("no suite matches the filters\n");
        return 1;
    }
    printf("total: %d suites, %d checks, %d failures, %.3f s\n", ran, total_checks, total_failures,
           seconds_now() - t_all);
    return total_failures ? 1 : 0;
}
