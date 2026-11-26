#ifndef MVC2TOOLS_MEASURE_H
#define MVC2TOOLS_MEASURE_H

#include "gen_page.h"

#define MEASURE_EXE "mvc2dc.exe"
#define MEASURE_DEFAULT_BATCH 6
#define MEASURE_DEFAULT_TIMEOUT 180

typedef struct {
    int64_t char_id;
    StrList items; /* complete lines for parsed jobs, move IDs for parsed --moves */
} MeasureGroup;

typedef VEC(MeasureGroup) MeasureGroups;
typedef VEC(GenCharIds) MeasureBatches;

typedef struct {
    int64_t char_id;
    char *move_id, *line;
} MeasureResult;

typedef VEC(MeasureResult) MeasureResults;

typedef struct {
    int code;
    char *note; /* malloc'ed */
} MeasureBatchResult;

typedef MeasureBatchResult (*MeasureRunner)(const char *dist, const char *jobs_name,
                                           const char *out_name, int64_t timeout, void *context);

typedef struct {
    MeasureResults rows;
    StrList problems;
} MeasureRun;

const MeasureGroup *measure_find_group(const MeasureGroups *groups, int64_t id);
void measure_groups_free(MeasureGroups *groups);
bool measure_parse_jobs(const char *text, MeasureGroups *out, char **error);
bool measure_read_jobs(const char *folder, const GenCharIds *chars, MeasureGroups *out, char **error);
char *measure_batch_text(const MeasureGroups *blocks, const GenCharIds *chars);
bool measure_parse_moves(const char *spec, MeasureGroups *out, char **error);
MeasureGroups measure_select_moves(const MeasureGroups *blocks, const MeasureGroups *moves, StrList *unknown);
MeasureBatches measure_make_batches(const GenCharIds *chars, int64_t size);
void measure_batches_free(MeasureBatches *batches);

void measure_results_set(MeasureResults *rows, int64_t cid, const char *move, const char *line);
void measure_results_free(MeasureResults *results);
MeasureResults measure_parse_results(const char *text);
MeasureResults measure_read_results(const char *folder);
StrList measure_write_results(const char *folder, const MeasureResults *rows);
MeasureResults measure_merge_results(const MeasureResults *old, const MeasureResults *fresh);
MeasureResults measure_merge_moves(const MeasureResults *old, const MeasureResults *fresh);
char *measure_render_results(const MeasureResults *rows);
StrMap measure_summarize(const StrList *lines);

StrList measure_game_env(void);
char *measure_batch_note(const char *stderr_data, size_t stderr_len);
MeasureBatchResult measure_run_batch(const char *dist, const char *jobs_name, const char *out_name,
                                     int64_t timeout, void *context);
MeasureRun measure_run(const GenCharIds *chars, const char *dist, const char *jobs_dir,
                       int64_t batch, int64_t timeout, MeasureRunner runner, void *context,
                       const MeasureGroups *moves);
void measure_run_free(MeasureRun *run);

#endif
