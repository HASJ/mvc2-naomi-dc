/* Recorded movelist pages shared by the page builder and the output writers. */
#ifndef MVC2TOOLS_GEN_PAGE_H
#define MVC2TOOLS_GEN_PAGE_H

#include "input_log.h"
#include "pyjson.h"
#include "util.h"

#define GEN_ALL_CHARS 0x3b
#define GEN_MAX_FIELD 7
#define GEN_ML_MAGIC "MVC2ML 1"
#define GEN_JOB_MAGIC "MVC2MJOB 1"
#define GEN_RES_MAGIC "MVC2MRES 1"

typedef VEC(int64_t) GenCharIds;

typedef struct {
    bool present;
    int64_t value;
} GenOptionalInt;

typedef struct {
    bool present;
    bool value;
} GenOptionalBool;

typedef struct {
    int64_t group, anim;
    bool effect;
} GenState;

typedef struct {
    char *sec, *name, *input;
    char *st, *act, *rec, *hit, *blk, *src;
    StrList props;
    char *move_id, *measure_input, *guard, *setup;
    StrList timers, notes;
    PyJson *computed;
    char *measured_note;
    bool non_attack, child;
    VEC(GenState) states;
    GenOptionalInt atck_no;
    PyJson *routines; /* group:anim -> array of function names */
    PyJson *spawn;
    bool unused;
    char *form; /* NULL for all forms */
    PyJson *recipe;
    StrList adv_dash;
    GenOptionalInt run_busy;
} GenRow;

typedef struct {
    char *slot, *name, *kind, *thc;
    StrList props;
    GenOptionalBool air;
} GenAssistRow;

typedef struct {
    int64_t char_id;
    char *name;
    bool full;
    VEC(GenAssistRow) assists;
    StrList traits;
    VEC(GenRow) rows;
    StrList notes;
} GenCharPage;

typedef VEC(GenCharPage) GenPages;

GenRow gen_row_new(const char *sec, const char *name, const char *input);
GenAssistRow gen_assist_new(const char *slot, const char *name, const char *kind, const char *thc);
GenCharPage gen_page_new(int64_t char_id, const char *name);
void gen_row_free(GenRow *row);
void gen_assist_free(GenAssistRow *assist);
void gen_page_free(GenCharPage *page);
void gen_pages_free(GenPages *pages);

GenCharPage gen_page_read(const char *path);
void gen_page_write(const GenCharPage *page, const char *path);
char *gen_page_char_name(int64_t char_id);
char *gen_page_slug(const GenCharPage *page);
GenCharIds gen_page_parse_chars(const char *spec);
void gen_page_format_id(int64_t id, char buf[24]);
size_t gen_page_text_width(const char *s);

char *gen_render_clean(const char *text);
char *gen_render_row_props(const GenRow *row, bool abbreviated);
char *gen_render_ml(const GenCharPage *page);
char *gen_render_txt(const GenCharPage *page);
char *gen_render_jobs(const GenCharPage *page);
char *gen_render_index(const GenPages *pages, const char *previous);
char *gen_render_mismatch_index(const PyJson *entries);
char *gen_render_mismatches(const PyJson *entries, const char *title);
PyJson *gen_render_mismatch_files(const PyJson *entries);

typedef struct {
    char *ml_dir, *docs_dir, *jobs, *measured;
} GenOutputs;

GenOutputs gen_outputs_under(const char *root);
void gen_outputs_free(GenOutputs *outs);
char *gen_outputs_char_file(const char *folder, int64_t id, const char *ext);
GenCharIds gen_outputs_char_files(const char *folder, const char *ext);
void gen_outputs_write_text(const char *path, const char *text);
PyJson *gen_outputs_read_mismatches(const char *folder);
void gen_outputs_write_mismatches(const char *folder, const PyJson *entries, const GenCharIds *chars);
void gen_outputs_write_all(const GenPages *pages, const GenOutputs *outs, bool subset);
/* The same, with a log per page (logs[i] for pages->v[i], NULL entries allowed, logs NULL for none): each log is pushed
 * while its page is rendered and written, and afterwards holds the page's three output files (.ml, text, jobs). */
void gen_outputs_write_all_logged(const GenPages *pages, const GenOutputs *outs, bool subset, InputLog *const *logs);

/* The stamps of the characters, one text file each: <out_root>/tools/movelist_stamps/char_XX.txt (gen_stamp.h). */
char *gen_outputs_stamp_path(const char *out_root, int64_t id);
/* The characters --changed builds: every id of extra, and every one of the 59 whose stamp is not current (missing,
 * unreadable, damaged, made for another repository root, disc folder or generator program, or with an entry that no longer matches
 * the disk).
 * All of them when <out_root>/docs/movelists/INDEX.md is missing, since a subset run merges into it. Sorted by id (an id of extra beyond the 59
 * follows them), no duplicates. repo_root is the repository the pages are built from, disc the folder given with --disc (NULL: the default),
 * exe the path of the generator program that would build them (NULL: the running program): a stamp that does not list that
 * path was made by another program, which may differ in code. */
GenCharIds gen_outputs_changed_chars(const char *out_root, const char *repo_root, const char *disc, const char *exe,
                                     const GenCharIds *extra);

typedef struct {
    int64_t char_id;
    char *move_id, *status, *st, *act, *act_hits, *rec, *hit, *blk, *note;
} GenMeasured;
typedef VEC(GenMeasured) GenMeasurements;

GenMeasurements gen_merge_parse_measured(const char *path);
void gen_merge_measurements_free(GenMeasurements *measurements);
PyJson *gen_merge_measured_page_values(const GenMeasured *res, const PyJson *computed);
/* Mutates the pages and returns an owned array of mismatches. */
PyJson *gen_merge_measured(GenPages *pages, const GenMeasurements *measurements);
/* Groups are returned in character ID order. Entries within each group retain their input order. */
PyJson *gen_merge_mismatch_groups(const PyJson *entries);
PyJson *gen_merge_mismatches(const PyJson *entries, const PyJson *previous, const GenCharIds *chars);

#endif
