#include "measure.h"
#include "test.h"

#include <string.h>

#include "measure_cases.inc"

static void jobs_and_batches(void)
{
    MeasureGroups blocks;
    char *error = NULL;
    CHECK(measure_parse_jobs(jobs, &blocks, &error));
    CHECK_INT_EQ(blocks.n, 2);
    if (blocks.n == 2) {
        CHECK_INT_EQ(blocks.v[0].char_id, 0);
        CHECK_INT_EQ(blocks.v[1].char_id, 5);
        CHECK_INT_EQ(blocks.v[0].items.n, 3);
        int64_t only[] = {5};
        GenCharIds ids = {only, 1, 1};
        char *text = measure_batch_text(&blocks, &ids);
        CHECK_STR_EQ(text, GEN_JOB_MAGIC "\nCHAR\t05\tStrider\nJOB\tnorm_5lp\tNORM\t5LP\tauto\tclose\n");
        free(text);
    }
    measure_groups_free(&blocks);
    CHECK(!measure_parse_jobs("nope\nCHAR\t00\tRyu\n", &blocks, &error));
    CHECK_STR_EQ(error, "first line must be '" GEN_JOB_MAGIC "'");
    free(error);

    int64_t group[] = {0, 1, 2, 3, 4};
    GenCharIds ids = {group, 5, 5};
    MeasureBatches batches = measure_make_batches(&ids, 2);
    CHECK_INT_EQ(batches.n, 3);
    if (batches.n == 3) {
        size_t offset = 0;
        for (size_t i = 0; i < batches.n; i++) {
            CHECK_INT_EQ(batches.v[i].n, i == 2 ? 1 : 2);
            for (size_t j = 0; j < batches.v[i].n; j++) CHECK_INT_EQ(batches.v[i].v[j], group[offset++]);
        }
    }
    measure_batches_free(&batches);
    ids.n = 2;
    batches = measure_make_batches(&ids, 0);
    CHECK_INT_EQ(batches.n, 2);
    if (batches.n == 2) {
        CHECK_INT_EQ(batches.v[0].n, 1);
        CHECK_INT_EQ(batches.v[1].n, 1);
    }
    measure_batches_free(&batches);
    ids.n = 0;
    batches = measure_make_batches(&ids, 6);
    CHECK_INT_EQ(batches.n, 0);
    measure_batches_free(&batches);
}

static void parsed_and_merged_results(void)
{
    MeasureResults old = measure_parse_results(old_results);
    MeasureResults fresh = measure_parse_results(new_results);
    MeasureResults junk = measure_parse_results("junk\nRES\t00\tx\n");
    CHECK_INT_EQ(old.n, 2);
    CHECK_INT_EQ(fresh.n, 1);
    CHECK_INT_EQ(junk.n, 0);
    MeasureResults merged = measure_merge_results(&old, &fresh);
    char *text = measure_render_results(&merged);
    CHECK_STR_EQ(text, merged_results);
    free(text);
    measure_results_free(&merged);
    measure_results_free(&junk);
    measure_results_free(&fresh);
    measure_results_free(&old);

    measure_results_set(&old, 0, "a", "x");
    measure_results_set(&old, 0, "gone", "y");
    measure_results_set(&old, 5, "b", "z");
    measure_results_set(&fresh, 0, "a", "x2");
    merged = measure_merge_results(&old, &fresh);
    CHECK_INT_EQ(merged.n, 2);
    if (merged.n == 2) {
        CHECK_STR_EQ(merged.v[0].line, "z");
        CHECK_STR_EQ(merged.v[1].line, "x2");
    }
    measure_results_free(&merged);
    merged = measure_merge_moves(&old, &fresh);
    CHECK_INT_EQ(merged.n, 3);
    if (merged.n == 3) {
        CHECK_STR_EQ(merged.v[0].line, "x2");
        CHECK_STR_EQ(merged.v[1].line, "y");
        CHECK_STR_EQ(merged.v[2].line, "z");
    }
    measure_results_free(&merged);
    measure_results_free(&fresh);
    measure_results_free(&old);
}

static void summarize(void)
{
    char *values[] = {"RES\t00\ta\tOK\t1", "RES\t00\tb\tOK\t1", "RES\t00\tc\tNO_ATTACK\t-", "bad"};
    StrList rows = {values, 4, 4};
    StrMap counts = measure_summarize(&rows);
    CHECK_INT_EQ(smap_len(&counts), 3);
    SmapVal count = {0};
    CHECK(smap_get(&counts, "OK", &count));
    CHECK_INT_EQ(count.i, 2);
    CHECK(smap_get(&counts, "NO_ATTACK", &count));
    CHECK_INT_EQ(count.i, 1);
    CHECK(smap_get(&counts, "?", &count));
    CHECK_INT_EQ(count.i, 1);
    smap_free(&counts);
}

static MeasureBatchResult fake_runner(const char *dist, const char *jobs_name, const char *out_name,
                                      int64_t timeout, void *context)
{
    (void)timeout;
    size_t *calls = context;
    (*calls)++;
    char *jobs_path = util_path_join(dist, jobs_name);
    char *text = util_read_text(jobs_path);
    CHECK(text != NULL);
    if (text && strstr(text, "CHAR\t00\t")) {
        char *out_path = util_path_join(dist, out_name);
        gen_outputs_write_text(out_path, fake_result);
        free(out_path);
    }
    free(text);
    free(jobs_path);
    return (MeasureBatchResult){0, util_xstrdup("")};
}

static void orchestration(void)
{
    char *dist = util_path_join(test_tmp(), "measure_fake_dist");
    char *jobdir = util_path_join(dist, "jobs");
    char *ryu = gen_outputs_char_file(jobdir, 0, ".txt");
    char *strider = gen_outputs_char_file(jobdir, 5, ".txt");
    MeasureGroups blocks;
    if (measure_parse_jobs(jobs, &blocks, NULL)) {
        for (size_t i = 0; i < blocks.n; i++) {
            int64_t id = blocks.v[i].char_id;
            GenCharIds one = {&id, 1, 1};
            char *text = measure_batch_text(&blocks, &one);
            gen_outputs_write_text(id == 0 ? ryu : strider, text);
            free(text);
        }
    }
    measure_groups_free(&blocks);
    int64_t requested[] = {0, 5, 9};
    GenCharIds ids = {requested, 3, 3};
    size_t calls = 0;
    MeasureRun result = measure_run(&ids, dist, jobdir, 1, 10, fake_runner, &calls, NULL);
    CHECK_INT_EQ(calls, 2);
    CHECK_INT_EQ(result.rows.n, 1);
    if (result.rows.n) {
        CHECK_INT_EQ(result.rows.v[0].char_id, 0);
        CHECK_STR_EQ(result.rows.v[0].move_id, "norm_5lp");
    }
    CHECK_INT_EQ(result.problems.n, 2);
    if (result.problems.n == 2) {
        CHECK_STR_EQ(result.problems.v[0], "no jobs for character 09");
        CHECK_STR_EQ(result.problems.v[1], "character 05: no results");
    }
    StrList entries = util_list_dir(dist, "measure_*.tmp");
    CHECK_INT_EQ(entries.n, 0);
    strlist_free(&entries);
    /* the characters the regeneration is limited to: 09 has no jobs file, so it is not passed to gen_movelists */
    CHECK_INT_EQ(result.measured.n, 2);
    if (result.measured.n == 2) {
        CHECK_INT_EQ(result.measured.v[0], 0);
        CHECK_INT_EQ(result.measured.v[1], 5);
    }
    StrList regen = measure_regen_args(false, false, &result.measured);
    CHECK_INT_EQ(regen.n, 3);
    if (regen.n == 3) CHECK_STR_EQ(regen.v[2], "00,05");
    strlist_free(&regen);
    measure_run_free(&result);
    free(strider);
    free(ryu);
    free(jobdir);
    free(dist);
}

static void regen_args(void)
{
    int64_t one[] = {5}, two[] = {5, 0x0a};
    GenCharIds ids = {one, 1, 1}, both = {two, 2, 2};
    StrList a = measure_regen_args(false, false, &ids); /* --chars 05 */
    CHECK_INT_EQ(a.n, 3);
    if (a.n == 3) {
        CHECK_STR_EQ(a.v[0], "--changed");
        CHECK_STR_EQ(a.v[1], "--chars");
        CHECK_STR_EQ(a.v[2], "05");
    }
    strlist_free(&a);
    a = measure_regen_args(false, false, &both); /* --chars 05,0a */
    CHECK_INT_EQ(a.n, 3);
    if (a.n == 3) CHECK_STR_EQ(a.v[2], "05,0a");
    strlist_free(&a);
    a = measure_regen_args(true, false, &ids); /* --moves 05:x */
    CHECK_INT_EQ(a.n, 2);
    if (a.n == 2) {
        CHECK_STR_EQ(a.v[0], "--chars");
        CHECK_STR_EQ(a.v[1], "05");
    }
    strlist_free(&a);
    a = measure_regen_args(false, true, &both); /* --all */
    CHECK_INT_EQ(a.n, 0);
    strlist_free(&a);
}

static void batch_note(void)
{
    char *note = measure_batch_note(batch_stderr, sizeof batch_stderr - 1);
    CHECK_STR_EQ(note, "  last diagnostic");
    free(note);
    note = measure_batch_note(" \r\n\t", 4);
    CHECK_STR_EQ(note, "");
    free(note);
}

void suite_measure(void);
void suite_measure(void)
{
    jobs_and_batches();
    parsed_and_merged_results();
    summarize();
    orchestration();
    batch_note();
    regen_args();
}
