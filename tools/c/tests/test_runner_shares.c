/* Tests of runner_shares.c: the division of the suites among the parallel children, the reading of a child's output and of
 * the runner's command line. */
#include <stdio.h>
#include <string.h>

#include "runner_shares.h"
#include "test.h"

void suite_runner_shares(void);

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

static int count_in(const int *share_of, size_t n, int share)
{
    int c = 0;
    for (size_t i = 0; i < n; i++) c += share_of[i] == share;
    return c;
}

static double total_of(const double *sec, const int *share_of, size_t n, int share)
{
    double t = 0;
    for (size_t i = 0; i < n; i++) {
        if (share_of[i] == share) t += sec[i];
    }
    return t;
}

static void test_pages_together(void)
{
    const char *names[] = {"alpha", "pages_a", "beta", "pages_changed", "gamma", "pages_z", "delta"};
    double sec[] = {5, 20, 5, 300, 5, 20, 5};
    int share_of[N_OF(names)];
    runner_shares(names, sec, N_OF(names), 4, share_of);
    CHECK_INT_EQ(share_of[1], share_of[3]);
    CHECK_INT_EQ(share_of[3], share_of[5]);
    /* the pages share is the heaviest, so the four others spread over the other shares */
    for (size_t i = 0; i < N_OF(names); i++) {
        CHECK(share_of[i] >= 0 && share_of[i] < 4);
        if (strncmp(names[i], "pages_", 6) != 0) CHECK(share_of[i] != share_of[3]);
    }
}

static void test_balance(void)
{
    const char *names[] = {"a", "b", "c", "d", "e"};
    double sec[] = {50, 40, 30, 20, 10};
    int share_of[5];
    double t0, t1;
    runner_shares(names, sec, 5, 2, share_of);
    t0 = total_of(sec, share_of, 5, 0);
    t1 = total_of(sec, share_of, 5, 1);
    CHECK(t0 == 80 && t1 == 70);
    CHECK_INT_EQ(share_of[0], 0); /* the longest suite starts share 0 */
    CHECK_INT_EQ(share_of[1], 1);
    CHECK_INT_EQ(count_in(share_of, 5, 0) + count_in(share_of, 5, 1), 5);
}

static void test_deterministic(void)
{
    const char *names[] = {"s1", "s2", "pages_x", "s3", "s4", "s5", "s6"};
    double sec[] = {7, 7, 12, 7, 3, 7, -1};
    int a[N_OF(names)], b[N_OF(names)];
    runner_shares(names, sec, N_OF(names), 3, a);
    runner_shares(names, sec, N_OF(names), 3, b);
    CHECK_MEM_EQ(a, b, sizeof a);
    /* the input order does not change a suite's share when the times are equal and the names differ */
    {
        const char *rn[] = {"s6", "s5", "s4", "s3", "pages_x", "s2", "s1"};
        double rs[] = {-1, 7, 3, 7, 12, 7, 7};
        int r[N_OF(rn)];
        runner_shares(rn, rs, N_OF(rn), 3, r);
        for (size_t i = 0; i < N_OF(rn); i++) {
            for (size_t j = 0; j < N_OF(names); j++) {
                if (strcmp(rn[i], names[j]) == 0) CHECK_INT_EQ(r[i], a[j]);
            }
        }
    }
}

static void test_edges(void)
{
    const char *names[] = {"a", "b", "c"};
    double unknown[] = {-1, -1, -1};
    int share_of[3];
    runner_shares(names, unknown, 3, 1, share_of);
    CHECK(share_of[0] == 0 && share_of[1] == 0 && share_of[2] == 0);
    runner_shares(names, unknown, 3, 0, share_of); /* fewer than one job counts as one */
    CHECK(share_of[0] == 0 && share_of[1] == 0 && share_of[2] == 0);
    /* an unknown time counts as 10 s: a 12 s suite and two unknown ones fill two shares as 12 and 20 */
    {
        double sec[] = {12, -1, -1};
        int s[3];
        runner_shares(names, sec, 3, 2, s);
        CHECK_INT_EQ(s[0], 0);
        CHECK_INT_EQ(s[1], 1);
        CHECK_INT_EQ(s[2], 1);
    }
    runner_shares(names, unknown, 0, 2, share_of); /* no suites: nothing to do */
}

static void test_parse_complete(void)
{
    const char *names[] = {"alpha", "beta"};
    const char out[] = "x.c:3: check failed: a\nalpha: 4 checks, 1 failures, 0.250 s\nnote\nbeta: 2 checks, 0 failures, 1.500 s\n"
                       "total: 2 suites, 6 checks, 1 failures, 1.750 s\n";
    RunnerSuiteResult res[2];
    bool totals = false;
    size_t tail = 0, missing = runner_parse_child(out, names, 2, res, &totals, &tail);
    CHECK_INT_EQ(missing, 0);
    CHECK(totals);
    CHECK(res[0].reported && res[1].reported);
    CHECK_INT_EQ(res[0].checks, 4);
    CHECK_INT_EQ(res[0].failures, 1);
    CHECK(res[0].seconds > 0.249 && res[0].seconds < 0.251);
    CHECK_INT_EQ(res[1].checks, 2);
    CHECK(res[1].seconds > 1.499 && res[1].seconds < 1.501);
    CHECK_INT_EQ(res[0].text_off, 0);
    CHECK(strncmp(out + res[0].text_off, "x.c:3: check failed: a\nalpha: 4 checks", 37) == 0);
    CHECK(strncmp(out + res[1].text_off, "note\nbeta:", 10) == 0);
    CHECK_INT_EQ(res[1].text_off + res[1].text_len, tail);
    CHECK(strncmp(out + tail, "total:", 6) == 0);
}

/* a child that died inside the second suite: no totals line, one failure per suite without a line */
static void test_parse_missing_totals(void)
{
    const char *names[] = {"alpha", "beta", "gamma"};
    const char out[] = "alpha: 4 checks, 0 failures, 0.250 s\nbeta crashed here\n";
    RunnerSuiteResult res[3];
    bool totals = true;
    size_t tail = 0, missing = runner_parse_child(out, names, 3, res, &totals, &tail);
    CHECK_INT_EQ(missing, 2);
    CHECK(!totals);
    CHECK(res[0].reported && !res[1].reported && !res[2].reported);
    CHECK_INT_EQ(res[1].checks, 0);
    CHECK(strcmp(out + tail, "beta crashed here\n") == 0);
}

static void test_parse_empty_and_lookalikes(void)
{
    const char *names[] = {"alpha", "beta"};
    RunnerSuiteResult res[2];
    bool totals = true;
    size_t missing = runner_parse_child("", names, 2, res, &totals, NULL);
    CHECK_INT_EQ(missing, 2);
    CHECK(!totals);
    missing = runner_parse_child(NULL, names, 2, res, &totals, NULL);
    CHECK_INT_EQ(missing, 2);
    /* a line of another suite, a prefix of a name, a name inside a line and a half line are not reports */
    missing = runner_parse_child("gamma: 1 checks, 0 failures, 0.1 s\nalph: 1 checks, 0 failures, 0.1 s\n"
                                 "see alpha: 1 checks, 0 failures, 0.1 s\nbeta: 3 checks, 0 failu",
                                 names, 2, res, &totals, NULL);
    CHECK_INT_EQ(missing, 2);
    /* the last line without a newline still counts when it is whole; a CRLF ending too */
    missing = runner_parse_child("alpha: 1 checks, 0 failures, 0.100 s\r\nbeta: 3 checks, 2 failures, 0.200 s", names, 2, res,
                                 &totals, NULL);
    CHECK_INT_EQ(missing, 0);
    CHECK_INT_EQ(res[1].failures, 2);
}

/* a test may echo another run's output (test_input_log prints the cold run's): the last line of a suite counts and a
 * totals line counts only after the last suite line */
static void test_parse_echoed_output(void)
{
    const char *names[] = {"alpha", "beta"};
    const char out[] = "alpha: 1 checks, 1 failures, 0.100 s\ntotal: 1 suites, 1 checks, 1 failures, 0.100 s\n"
                       "alpha: 5 checks, 0 failures, 0.200 s\nbeta: 2 checks, 0 failures, 0.300 s\n";
    RunnerSuiteResult res[2];
    bool totals = true;
    size_t tail = 0, missing = runner_parse_child(out, names, 2, res, &totals, &tail);
    CHECK_INT_EQ(missing, 0);
    CHECK_INT_EQ(res[0].checks, 5);
    CHECK_INT_EQ(res[0].failures, 0);
    CHECK(!totals); /* the only totals line is the echoed one, before the last suite line */
    CHECK_INT_EQ(res[0].text_off, 0);
    CHECK(strncmp(out + res[1].text_off, "beta:", 5) == 0);
    CHECK_INT_EQ(tail, sizeof out - 1);
    /* the same with the real totals line at the end */
    {
        char more[512];
        snprintf(more, sizeof more, "%stotal: 2 suites, 7 checks, 0 failures, 0.5 s\n", out);
        missing = runner_parse_child(more, names, 2, res, &totals, &tail);
        CHECK_INT_EQ(missing, 0);
        CHECK(totals);
    }
    /* the suites in another order than their lines: the chunks follow the lines */
    {
        const char *rn[] = {"beta", "alpha"};
        RunnerSuiteResult r2[2];
        missing = runner_parse_child("alpha: 1 checks, 0 failures, 0.1 s\nbeta: 1 checks, 0 failures, 0.1 s\n", rn, 2, r2, NULL,
                                     NULL);
        CHECK_INT_EQ(missing, 0);
        CHECK_INT_EQ(r2[1].text_off, 0);
        CHECK_INT_EQ(r2[0].text_off, r2[1].text_len);
    }
}

static void test_strip_cr(void)
{
    char a[] = "x\r\ny\r\n\r\nz\r";
    size_t n = runner_strip_cr(a, sizeof a - 1);
    CHECK_INT_EQ(n, 7);
    CHECK(memcmp(a, "x\ny\n\nz\r", 7) == 0);
    CHECK_INT_EQ(runner_strip_cr(a, 0), 0);
}

static void test_share_problem(void)
{
    CHECK_INT_EQ(runner_share_problem(true, false, true, 0, 0), RUNNER_SHARE_OK);
    CHECK_INT_EQ(runner_share_problem(true, false, true, 1, 3), RUNNER_SHARE_OK);
    CHECK_INT_EQ(runner_share_problem(true, false, true, 1, 0), RUNNER_SHARE_BAD_EXIT); /* ended badly after its totals */
    CHECK_INT_EQ(runner_share_problem(true, false, true, 0, 2), RUNNER_SHARE_BAD_EXIT); /* reported failures, exit 0 */
    CHECK_INT_EQ(runner_share_problem(true, false, true, (int)0xC0000005, 0), RUNNER_SHARE_BAD_EXIT);
    CHECK_INT_EQ(runner_share_problem(true, false, false, 1, 0), RUNNER_SHARE_NO_TOTALS);
    CHECK_INT_EQ(runner_share_problem(true, true, true, -1, 0), RUNNER_SHARE_TIMED_OUT); /* all reported, a descendant ran on */
    CHECK_INT_EQ(runner_share_problem(false, false, false, 0, 0), RUNNER_SHARE_OK);
}

static void test_parse_args(void)
{
    {
        char *argv[] = {"runner", "--jobs", "3", "--timeout", "9", "util", "span"};
        RunnerArgs a;
        CHECK(runner_parse_args(7, argv, &a));
        CHECK_INT_EQ(a.jobs, 3);
        CHECK_INT_EQ(a.timeout_s, 9);
        CHECK(!a.foreign && !a.no_times && a.have_selector);
        CHECK_INT_EQ(a.nfilters, 2);
        CHECK_STR_EQ(a.filters[1], "span");
        runner_args_free(&a);
    }
    {
        char *argv[] = {"runner", "--no-times", "--exact", "a", "b", "--jobs", "1", "c"};
        RunnerArgs a;
        CHECK(runner_parse_args(8, argv, &a));
        CHECK(a.no_times);
        CHECK_INT_EQ(a.nexact, 2);
        CHECK_STR_EQ(a.exact[1], "b");
        CHECK_INT_EQ(a.jobs, 1);
        CHECK_INT_EQ(a.nfilters, 1);
        CHECK_STR_EQ(a.filters[0], "c");
        runner_args_free(&a);
    }
    { /* a test's helper process: move_editor_tests app_save --save-helper wait=x */
        char *argv[] = {"runner", "app_save", "--save-helper", "wait=x"};
        RunnerArgs a;
        CHECK(runner_parse_args(4, argv, &a));
        CHECK(a.foreign);
        CHECK_INT_EQ(a.jobs, 0);
        CHECK_INT_EQ(a.nfilters, 2);
        CHECK_STR_EQ(a.filters[0], "app_save");
        CHECK_STR_EQ(a.filters[1], "wait=x");
        CHECK_INT_EQ(a.nexact, 0);
        runner_args_free(&a);
    }
    { /* --jobs-helper is not --jobs */
        char *argv[] = {"runner", "app_jobs", "--jobs-helper", "x", "exit=3"};
        RunnerArgs a;
        CHECK(runner_parse_args(5, argv, &a));
        CHECK(a.foreign);
        CHECK_INT_EQ(a.jobs, 0);
        CHECK_INT_EQ(a.timeout_s, 0);
        CHECK_INT_EQ(a.nfilters, 3);
        runner_args_free(&a);
    }
    {
        char *argv[] = {"runner", "editor_data", "--stream-owner-helper"};
        RunnerArgs a;
        CHECK(runner_parse_args(3, argv, &a));
        CHECK(a.foreign && a.nfilters == 1 && a.nexact == 0);
        runner_args_free(&a);
    }
    { /* a bad or missing value names the argument */
        char *bad[] = {"runner", "--jobs", "x"};
        char *none[] = {"runner", "--timeout"};
        char *zero[] = {"runner", "--jobs", "0"};
        RunnerArgs a;
        CHECK(!runner_parse_args(3, bad, &a));
        CHECK_STR_EQ(a.error, "x");
        runner_args_free(&a);
        CHECK(!runner_parse_args(2, none, &a));
        CHECK_STR_EQ(a.error, "--timeout");
        runner_args_free(&a);
        CHECK(!runner_parse_args(3, zero, &a));
        runner_args_free(&a);
    }
    { /* a lone unknown option (a typo such as --job 4) selects nothing; main then runs in this process */
        char *argv[] = {"runner", "--foo"};
        RunnerArgs a;
        CHECK(runner_parse_args(2, argv, &a));
        CHECK(a.foreign && a.have_selector);
        CHECK_INT_EQ(a.nfilters, 0);
        CHECK_INT_EQ(a.nexact, 0);
        runner_args_free(&a);
    }
    { /* no arguments: nothing selected, so every suite */
        char *argv[] = {"runner"};
        RunnerArgs a;
        CHECK(runner_parse_args(1, argv, &a));
        CHECK(!a.have_selector && !a.foreign && a.jobs == 0);
        runner_args_free(&a);
    }
}

void suite_runner_shares(void)
{
    test_pages_together();
    test_balance();
    test_deterministic();
    test_edges();
    test_parse_complete();
    test_parse_missing_totals();
    test_parse_empty_and_lookalikes();
    test_parse_echoed_output();
    test_strip_cr();
    test_share_problem();
    test_parse_args();
}
