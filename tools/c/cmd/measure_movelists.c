/* Frame-data measurement CLI. The batch runner starts the game only during a measurement. */
#include "measure.h"

#include <stdio.h>
#include <string.h>

#include "mod_version.h"
#include "proc.h"

typedef struct {
    const char *chars, *moves, *root, *pages;
    int64_t batch, timeout;
    bool all, no_gen;
} Options;

static const char *const usage =
    "usage: measure_movelists (--chars IDS | --all | --moves KEYS)\n"
    "                         [--batch N] [--timeout SECONDS] [--no-gen] [--pages DIR]\n";

static bool parse_args(int argc, char **argv, Options *opt)
{
    opt->batch = MEASURE_DEFAULT_BATCH;
    opt->timeout = MEASURE_DEFAULT_TIMEOUT;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!strcmp(arg, "--all")) {
            opt->all = true;
            continue;
        }
        if (!strcmp(arg, "--no-gen")) {
            opt->no_gen = true;
            continue;
        }
        const char *eq = strchr(arg, '=');
        size_t len = eq ? (size_t)(eq - arg) : strlen(arg);
        const char *value = eq ? eq + 1 : i + 1 < argc ? argv[i + 1] : NULL;
        if (!value || (!eq && util_startswith(value, "--"))) return false;
        const struct { const char *name; const char **target; } strings[] = {
            {"--chars", &opt->chars}, {"--moves", &opt->moves},
            {"--repo-root", &opt->root}, {"--pages", &opt->pages},
        };
        bool matched = false;
        for (size_t n = 0; n < sizeof strings / sizeof *strings; n++) {
            if (strlen(strings[n].name) != len || strncmp(arg, strings[n].name, len)) continue;
            *strings[n].target = value;
            matched = true;
            break;
        }
        if (!matched && len == 7 && !strncmp(arg, "--batch", len))
            matched = util_py_int(value, 10, &opt->batch);
        if (!matched && len == 9 && !strncmp(arg, "--timeout", len))
            matched = util_py_int(value, 10, &opt->timeout);
        if (!matched) return false;
        if (!eq) i++;
    }
    return (opt->chars != NULL) + (opt->moves != NULL) + opt->all == 1;
}

static bool select_characters(const Options *opt, const char *jobs, MeasureGroups *moves, GenCharIds *chars)
{
    if (!opt->moves) {
        *chars = opt->all ? gen_outputs_char_files(jobs, ".txt") : gen_page_parse_chars(opt->chars);
        return true;
    }

    char *error = NULL;
    if (!measure_parse_moves(opt->moves, moves, &error)) {
        fprintf(stderr, "FAIL %s\n", error);
        free(error);
        return false;
    }
    for (size_t i = 0; i < moves->n; i++) VEC_PUSH(chars, moves->v[i].char_id);
    MeasureGroups jobs_by_char;
    if (!measure_read_jobs(jobs, chars, &jobs_by_char, &error)) {
        fprintf(stderr, "FAIL %s\n", error);
        free(error);
        return false;
    }
    StrList unknown = {0};
    MeasureGroups selected = measure_select_moves(&jobs_by_char, moves, &unknown);
    measure_groups_free(&selected);
    measure_groups_free(&jobs_by_char);
    bool valid = chars->n && !unknown.n;
    if (!chars->n) {
        fputs("FAIL --moves names no key\n", stderr);
    } else if (unknown.n) {
        char *keys = strlist_join(&unknown, ", ");
        fprintf(stderr, "FAIL no JOB line in movelist_measure_jobs for %s\n", keys);
        free(keys);
    }
    strlist_free(&unknown);
    return valid;
}

static int regenerate(const char *pages, const char *root, const GenCharIds *subset)
{
    const char *args[] = {"gen_movelists.exe", "--pages", pages, "--out-root", root, "--chars", NULL};
    size_t argc = 5;
    StrBuf chars;
    sb_init(&chars);
    if (subset) {
        for (size_t i = 0; i < subset->n; i++) {
            char id[24];
            gen_page_format_id(subset->v[i], id);
            sb_printf(&chars, "%s%s", i ? "," : "", id);
        }
        args[6] = chars.s;
        argc = 7;
    }
    ProcResult child;
    char *error = NULL;
    fflush(stdout);
    bool ran = proc_run(args, argc, NULL, &child, &error, NULL);
    sb_free(&chars);
    if (!ran) {
        fprintf(stderr, "FAIL %s\n", error);
        free(error);
        return 2;
    }
    /* The captured child streams already use Windows line endings. */
    char *out = proc_text(child.out, child.out_len, NULL);
    char *err = proc_text(child.err, child.err_len, NULL);
    fputs(out, stdout);
    fputs(err, stderr);
    free(out);
    free(err);
    int code = child.code;
    proc_result_free(&child);
    return code;
}

static void print_missing(const char *path, const char *hint)
{
    char *windows = util_xstrdup(path);
    for (char *p = windows; *p; p++) if (*p == '/') *p = '\\';
    fprintf(stderr, "FAIL %s is missing: %s\n", windows, hint);
    free(windows);
}

static int run_measurement(const Options *opt, const char *root, const char *dist, const GenOutputs *outs)
{
    MeasureGroups moves = {0};
    GenCharIds chars = {0};
    int status = 2;
    char *default_pages = NULL;
    if (!select_characters(opt, outs->jobs, &moves, &chars)) goto done;
    const char *pages = opt->pages;
    if (!opt->no_gen && !pages) {
        default_pages = util_path_join(root, "handoff/gm-pages");
        if (!util_file_exists(default_pages)) {
            fputs("FAIL regeneration requires --pages DIR or --no-gen\n", stderr);
            goto done;
        }
        pages = default_pages;
    }
    MeasureRun run = measure_run(&chars, dist, outs->jobs, opt->batch, opt->timeout, measure_run_batch,
                                 NULL, opt->moves ? &moves : NULL);
    MeasureResults old = measure_read_results(outs->measured);
    MeasureResults merged = opt->moves ? measure_merge_moves(&old, &run.rows) : measure_merge_results(&old, &run.rows);
    if (run.rows.n) {
        StrList written = measure_write_results(outs->measured, &merged);
        strlist_free(&written);
    }
    printf("measured %zu rows for %zu characters; movelist_measured now holds %zu\n", run.rows.n, chars.n, merged.n);
    for (size_t i = 0; i < run.problems.n; i++) printf("PROBLEM %s\n", run.problems.v[i]);
    status = run.problems.n ? 1 : 0;
    if (!opt->no_gen && run.rows.n) {
        int generated = regenerate(pages, root, opt->moves ? &chars : NULL);
        if (generated) status = generated;
    }
    measure_results_free(&merged);
    measure_results_free(&old);
    measure_run_free(&run);

done:
    free(default_pages);
    VEC_FREE(&chars);
    measure_groups_free(&moves);
    return status;
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            fputs(usage, stdout);
            return 0;
        }
    }
    Options opts = {0};
    if (!parse_args(argc, argv, &opts)) {
        fputs(usage, stderr);
        return 2;
    }
    char *found_root = NULL;
    const char *root = opts.root;
    if (!root) {
        found_root = mod_version_find_root(".");
        if (!found_root) util_die("no repository found above the current directory");
        root = found_root;
    }
    GenOutputs outs = gen_outputs_under(root);
    char *dist = util_path_join(root, "ports/build-dist");
    char *exe = util_path_join(dist, MEASURE_EXE);

    int status = 2;
    if (!util_file_exists(exe)) {
        print_missing(exe, "build and install the port first");
    } else if (!util_file_exists(outs.jobs)) {
        print_missing(outs.jobs, "run tools/gen_movelists.py first");
    } else {
        status = run_measurement(&opts, root, dist, &outs);
    }
    free(exe);
    free(dist);
    gen_outputs_free(&outs);
    free(found_root);
    return status;
}
