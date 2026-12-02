/* The test runner shared by tools_c_tests and move_editor_tests.
 *
 * Usage: runner [--jobs N] [--timeout S] [--no-times] [--exact NAME ...] [filter ...]. A suite runs when its name
 * contains a filter or is one of the --exact names; with neither, all of them run. --no-times leaves the suite_times
 * files alone (the children of a parallel run get it; gen_movelists' load-balance cache in suite_times/gen_ms is
 * written regardless), as does MVC2_TEST_NO_TIMES=1 in the environment. The suite list
 * comes from test_suites.inc, which CMake writes from the test_*.c files. Any other --option belongs to a helper
 * process a test starts (the test program run again); it selects nothing, so a lone unknown option runs no suite,
 * and it makes the run stay in this process.
 *
 * With --jobs N (default: the logical processors, at most 8) and more than one suite, this process starts up to N
 * hidden copies of itself (proc_run: CREATE_NO_WINDOW, no activation, output captured), each with `--exact <its share>`
 * and its own scratch folder (MVC2_TEST_TMP=<build>/test_tmp/job<k>). It prints the suite lines in the order of
 * test_suites.inc, then the usual totals line. The shares come from runner_shares (the times of earlier runs are in
 * <build>/suite_times/<suite>.txt). A share that ran past --timeout (default 1800 s), ended without its totals line or
 * exited with a code that disagrees with its failures is named, and each suite it did not report counts one failure.
 * --jobs 1, one suite, or a helper option runs everything in this process, as before. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "proc.h"
#include "runner_shares.h"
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

#define NSUITES (sizeof suites / sizeof suites[0])
#define MAX_JOBS 8
#define DEFAULT_TIMEOUT_S 1800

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

/* The scratch folder of this process: the environment's MVC2_TEST_TMP (a parallel child's own job folder) or the one
 * compiled in, <build>/test_tmp. */
static const char *tmp_path(void)
{
    const char *env = getenv("MVC2_TEST_TMP");
    return env && *env ? env : MVC2_TEST_TMP;
}

const char *test_tmp(void)
{
    const char *dir = tmp_path();
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    return dir;
}

/* The build directory: the folder that holds the compiled-in <build>/test_tmp, whatever the job's own scratch folder. */
const char *test_build_dir(void)
{
    static char dir[MAX_PATH + 1];
    size_t n;
    if (dir[0]) return dir;
    snprintf(dir, sizeof dir, "%s", MVC2_TEST_TMP);
    n = strlen(dir);
    while (n && (dir[n - 1] == '/' || dir[n - 1] == '\\')) dir[--n] = '\0';
    while (n && dir[n - 1] != '/' && dir[n - 1] != '\\') dir[--n] = '\0';
    while (n > 1 && (dir[n - 1] == '/' || dir[n - 1] == '\\')) dir[--n] = '\0';
    return dir;
}

/* ---- the times of the last runs: <build>/suite_times/<suite>.txt, one number of seconds per file ---- */

static char *times_path(const char *name)
{
    char *dir = util_path_join(test_build_dir(), "suite_times"), *file = util_xmalloc(strlen(name) + 5), *path;
    sprintf(file, "%s.txt", name);
    path = util_path_join(dir, file);
    free(dir);
    free(file);
    return path;
}

/* -1 when there is no usable time */
static double read_time(const char *name)
{
    char *path = times_path(name);
    FILE *f = fopen(path, "rb");
    char buf[64] = "";
    double v = -1;
    free(path);
    if (!f) return -1;
    if (fgets(buf, sizeof buf, f)) {
        char *end;
        double x = strtod(buf, &end);
        if (end != buf && x >= 0) v = x;
    }
    fclose(f);
    return v;
}

static void write_time(const char *name, double seconds)
{
    char *dir = util_path_join(test_build_dir(), "suite_times"), *path = times_path(name), text[64];
    snprintf(text, sizeof text, "%.3f\n", seconds);
    if (util_mkdirs(dir)) util_write_text(path, text);
    free(dir);
    free(path);
}

/* ---- the run in this process ---- */

static int run_here(const size_t *sel, size_t nsel, bool record_times)
{
    int total_checks = 0, total_failures = 0;
    double t_all = seconds_now();
    for (size_t k = 0; k < nsel; k++) {
        const Suite *s = &suites[sel[k]];
        int c0, f0;
        double t0, dt;
        /* Every suite starts with source mirrors inside its test workspace. */
        src_stage_set_temp_dir(test_tmp());
        c0 = test_checks;
        f0 = test_failures;
        t0 = seconds_now();
        s->run();
        dt = seconds_now() - t0;
        printf("%s: %d checks, %d failures, %.3f s\n", s->name, test_checks - c0, test_failures - f0, dt);
        if (record_times) write_time(s->name, dt);
        total_checks += test_checks - c0;
        total_failures += test_failures - f0;
    }
    src_stage_set_temp_dir(NULL);
    printf("total: %d suites, %d checks, %d failures, %.3f s\n", (int)nsel, total_checks, total_failures,
           seconds_now() - t_all);
    return total_failures ? 1 : 0;
}

/* ---- the run in parallel children ---- */

typedef struct {
    int k;         /* the share and the folder number */
    StrList names; /* the suites of this child, in the order of suites[] */
    StrList argv;  /* the child's command line */
    StrList env;
    unsigned long timeout_ms;
    HANDLE thread;
    bool started;    /* proc_run ran the child */
    char *start_err; /* proc_run could not start it */
    ProcResult res;
    RunnerSuiteResult *sres;
    size_t missing;
    bool has_totals;
    size_t tail_off;
} Job;

static DWORD WINAPI job_thread(LPVOID arg)
{
    Job *j = arg;
    ProcOptions opt;
    unsigned long werr = 0;
    memset(&opt, 0, sizeof opt);
    opt.env = (const char *const *)j->env.v;
    opt.nenv = j->env.n;
    opt.timeout_ms = j->timeout_ms;
    opt.kill_tree_on_close = true;
    j->started = proc_run((const char *const *)j->argv.v, j->argv.n, &opt, &j->res, &j->start_err, &werr);
    return 0;
}

static void print_tail(const char *text, size_t from)
{
    size_t len = strlen(text + from), skip = 0;
    if (len == 0) return;
    if (len > 4000) skip = len - 4000;
    printf("  child output after its last suite line%s:\n%s%s", skip ? " (the last 4000 bytes)" : "", text + from + skip,
           text[from + len - 1] == '\n' ? "" : "\n");
}

static int run_parallel(const size_t *sel, size_t nsel, int jobs, unsigned long timeout_ms, bool record_times)
{
    const char *names[NSUITES];
    double secs[NSUITES];
    int share_of[NSUITES];
    Job job[MAX_JOBS];
    int nj = 0, job_of_share[MAX_JOBS];
    int total_checks = 0, total_failures = 0;
    char exe[MAX_PATH + 1];
    double t_all = seconds_now();
    char *base;
    DWORD n = GetModuleFileNameA(NULL, exe, sizeof exe);
    if (n == 0 || n >= sizeof exe) util_die("GetModuleFileName failed");
    base = util_xstrdup(tmp_path());
    for (size_t k = 0; k < nsel; k++) {
        names[k] = suites[sel[k]].name;
        secs[k] = read_time(names[k]);
    }
    /* a crashing child must not open an error-report window that takes the focus (the mode is inherited) */
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    runner_shares(names, secs, nsel, jobs, share_of);
    memset(job, 0, sizeof job);
    for (int s = 0; s < jobs; s++) job_of_share[s] = -1;
    for (size_t k = 0; k < nsel; k++) {
        int s = share_of[k];
        Job *j;
        if (job_of_share[s] < 0) {
            char num[16], *dir;
            job_of_share[s] = nj;
            j = &job[nj++];
            j->k = s;
            j->timeout_ms = timeout_ms;
            strlist_push(&j->argv, exe);
            strlist_push(&j->argv, "--jobs");
            strlist_push(&j->argv, "1");
            strlist_push(&j->argv, "--no-times");
            strlist_push(&j->argv, "--exact");
            j->env = proc_env_current();
            snprintf(num, sizeof num, "job%d", s);
            dir = util_path_join(base, num);
            proc_env_set(&j->env, "MVC2_TEST_TMP", dir);
            free(dir);
        }
        j = &job[job_of_share[s]];
        strlist_push(&j->names, names[k]);
        strlist_push(&j->argv, names[k]);
    }
    for (int i = 0; i < nj; i++) {
        job[i].thread = CreateThread(NULL, 0, job_thread, &job[i], 0, NULL);
        if (!job[i].thread) util_die("cannot start a thread for share %d", job[i].k);
    }
    for (int i = 0; i < nj; i++) {
        WaitForSingleObject(job[i].thread, INFINITE);
        CloseHandle(job[i].thread);
    }
    for (int i = 0; i < nj; i++) {
        Job *j = &job[i];
        const char *out = "";
        if (j->started) {
            /* the child wrote text-mode lines ("\r\n"): this process writes them again in text mode */
            if (j->res.out) j->res.out_len = runner_strip_cr(j->res.out, j->res.out_len), j->res.out[j->res.out_len] = '\0';
            if (j->res.err) j->res.err_len = runner_strip_cr(j->res.err, j->res.err_len), j->res.err[j->res.err_len] = '\0';
            if (j->res.out) out = j->res.out;
        }
        j->sres = util_xmalloc((j->names.n ? j->names.n : 1) * sizeof *j->sres);
        j->missing = runner_parse_child(out, (const char *const *)j->names.v, j->names.n, j->sres, &j->has_totals,
                                        &j->tail_off);
    }
    /* the suite lines in the order of suites[] */
    for (size_t k = 0; k < nsel; k++) {
        Job *j = &job[job_of_share[share_of[k]]];
        size_t idx = 0;
        const RunnerSuiteResult *r;
        while (strcmp(j->names.v[idx], names[k]) != 0) idx++;
        r = &j->sres[idx];
        if (r->reported) {
            fwrite(j->res.out + r->text_off, 1, r->text_len, stdout);
            total_checks += r->checks;
            total_failures += r->failures;
            if (record_times) write_time(names[k], r->seconds);
        } else {
            printf("%s: no result, 1 failure: ", names[k]);
            if (!j->started) printf("the child of share %d did not start (%s)\n", j->k, j->start_err ? j->start_err : "?");
            else if (j->res.timed_out)
                printf("the child of share %d ran past %lu s and was stopped\n", j->k, j->timeout_ms / 1000);
            else printf("the child of share %d ended with exit code %d without a line for it\n", j->k, j->res.code);
            total_failures++;
        }
    }
    for (int i = 0; i < nj; i++) {
        Job *j = &job[i];
        int reported_failures = 0;
        RunnerShareProblem problem;
        for (size_t s = 0; s < j->names.n; s++) {
            if (j->sres[s].reported) reported_failures += j->sres[s].failures;
        }
        problem = runner_share_problem(j->started, j->started && j->res.timed_out, j->has_totals, j->res.code,
                                       reported_failures);
        if (problem != RUNNER_SHARE_OK) {
            StrBuf who;
            char *list;
            sb_init(&who);
            list = strlist_join(&j->names, ", ");
            sb_printf(&who, "share %d (%s)", j->k, list);
            free(list);
            if (problem == RUNNER_SHARE_TIMED_OUT) printf("%s: its child ran past %lu s and was stopped", who.s, j->timeout_ms / 1000);
            else if (problem == RUNNER_SHARE_NO_TOTALS)
                printf("%s: its child ended (exit code %d) without a totals line", who.s, j->res.code);
            else printf("%s: its child's exit code %d does not match the %d failures it reported", who.s, j->res.code, reported_failures);
            /* the suites it did not report are failures already; a share whose suites all reported counts one more */
            if (!j->missing) {
                printf(": 1 failure");
                total_failures++;
            }
            printf("\n");
            sb_free(&who);
            if (j->res.out) print_tail(j->res.out, j->tail_off);
        } else if (j->missing && j->started && j->res.out) {
            print_tail(j->res.out, j->tail_off);
        }
        if (j->started && j->res.err && j->res.err_len) {
            char *list = strlist_join(&j->names, ", ");
            fprintf(stderr, "share %d (%s) stderr:\n", j->k, list);
            free(list);
            fwrite(j->res.err, 1, j->res.err_len, stderr);
            if (j->res.err[j->res.err_len - 1] != '\n') fputc('\n', stderr);
        }
        if (j->started) proc_result_free(&j->res);
        free(j->start_err);
        free(j->sres);
        strlist_free(&j->names);
        strlist_free(&j->argv);
        strlist_free(&j->env);
    }
    free(base);
    printf("total: %d suites, %d checks, %d failures, %.3f s\n", (int)nsel, total_checks, total_failures,
           seconds_now() - t_all);
    return total_failures ? 1 : 0;
}

/* ---- the command line ---- */

static int default_jobs(void)
{
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    if (si.dwNumberOfProcessors < 1) return 1;
    return si.dwNumberOfProcessors > MAX_JOBS ? MAX_JOBS : (int)si.dwNumberOfProcessors;
}

static int usage(const char *bad)
{
    fprintf(stderr, "%s%s\nusage: [--jobs N] [--timeout SECONDS] [--no-times] [--exact NAME ...] [filter ...]\n", bad ? bad : "",
            bad ? ":" : "");
    return 2;
}

int main(int argc, char **argv)
{
    int jobs, timeout_s;
    bool no_times;
    RunnerArgs args;
    size_t sel[NSUITES], nsel = 0;
    int rc;
    const char *env_no_times = getenv("MVC2_TEST_NO_TIMES");
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!runner_parse_args(argc, argv, &args)) return usage(args.error);
    jobs = args.jobs ? (args.jobs > MAX_JOBS ? MAX_JOBS : args.jobs) : default_jobs();
    timeout_s = args.timeout_s ? args.timeout_s : DEFAULT_TIMEOUT_S;
    no_times = args.no_times || (env_no_times && *env_no_times);
    /* an option of a test's own helper process (see runner_parse_args): this process runs the suites itself */
    if (args.foreign) jobs = 1;
    _putenv("MVC2_TEST_NO_TIMES=1"); /* the runs this process starts (children, a test's own cold run) leave the times to it */
    for (size_t e = 0; e < args.nexact; e++) {
        bool found = false;
        for (size_t s = 0; s < NSUITES && !found; s++) found = strcmp(suites[s].name, args.exact[e]) == 0;
        if (!found) {
            printf("no suite is named %s\n", args.exact[e]);
            runner_args_free(&args);
            return 1;
        }
    }
    for (size_t s = 0; s < NSUITES; s++) {
        bool want = !args.have_selector;
        for (size_t i = 0; i < args.nfilters && !want; i++) want = strstr(suites[s].name, args.filters[i]) != NULL;
        for (size_t i = 0; i < args.nexact && !want; i++) want = strcmp(suites[s].name, args.exact[i]) == 0;
        if (want) sel[nsel++] = s;
    }
    runner_args_free(&args);
    if (nsel == 0) {
        printf("no suite matches the filters\n");
        return 1;
    }
    if (jobs > (int)nsel) jobs = (int)nsel;
    if (jobs <= 1) rc = run_here(sel, nsel, !no_times);
    else rc = run_parallel(sel, nsel, jobs, (unsigned long)timeout_s * 1000UL, !no_times);
    return rc;
}
