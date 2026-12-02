/* char_keep: see char_keep.h. */
#include "char_keep.h"

#include <stdlib.h>
#include <string.h>

#include "code_timing_priv.h"
#include "gen_stamp.h"
#include "span.h"

typedef struct {
    int char_id;
    NavLoad *ld;
    GenStamp *snap;
} KeepEntry;

struct CharKeep {
    int max;
    VEC(KeepEntry) entries; /* in the order they were put: the oldest first */
};

int char_keep_max_from_env(void)
{
    const char *s = getenv("MVC2_EDITOR_KEEP");
    if (s && *s) {
        char *end = NULL;
        long n = strtol(s, &end, 10);
        if (end && !*end && n >= 0 && n <= 255) return (int)n;
    }
    return CHAR_KEEP_DEFAULT_MAX;
}

CharKeep *char_keep_new(int max)
{
    CharKeep *keep = util_xcalloc(1, sizeof *keep);
    keep->max = max < 0 ? 0 : max;
    return keep;
}

static void entry_free(KeepEntry *e)
{
    nav_load_free(e->ld);
    gen_stamp_snapshot_free(e->snap);
    e->ld = NULL;
    e->snap = NULL;
}

/* The index of the entry of char_id, or -1. */
static int find(const CharKeep *keep, int char_id)
{
    for (size_t i = 0; i < keep->entries.n; i++)
        if (keep->entries.v[i].char_id == char_id) return (int)i;
    return -1;
}

static void remove_at(CharKeep *keep, int i)
{
    memmove(&keep->entries.v[i], &keep->entries.v[i + 1], (keep->entries.n - (size_t)i - 1) * sizeof keep->entries.v[0]);
    keep->entries.n--;
}

/* Is the entry's snapshot current? The file, folder and tag entries are checked against the disk. The V entries (the answers the
 * page build took from the source index, repo_values.h) are a function of the files that index scanned, and ld->idx_gen says
 * which index gave them all: when that is the page-build index that exists now (same generation) and every file and listing
 * its scan read is as the scan saw it (ct_repo_index_reads_current), recomputing the answers from the disk would give the same
 * values (the same files, the same scan), so they are current without being computed (the computation builds a second index,
 * 700 ms). Otherwise (an unknown or an older index, a changed file) every V entry is computed and compared, as before. */
static bool snapshot_current(const KeepEntry *e)
{
    span_begin("keep.take.files");
    bool ok = gen_stamp_snapshot_current_part(e->snap, GEN_STAMP_FILES);
    span_end();
    if (!ok) return false;
    span_begin("keep.take.index");
    bool values_known = e->ld->idx_gen != 0 && e->ld->idx_gen == ct_repo_index_generation() && ct_repo_index_reads_current();
    span_end();
    if (values_known) return true;
    span_begin("keep.take.values");
    ok = gen_stamp_snapshot_current_part(e->snap, GEN_STAMP_VALUES);
    span_end();
    return ok;
}

bool char_keep_take(CharKeep *keep, int char_id, NavLoad *out)
{
    int i = keep ? find(keep, char_id) : -1;
    if (i < 0) return false;
    KeepEntry e = keep->entries.v[i];
    remove_at(keep, i);
    if (!snapshot_current(&e)) {
        entry_free(&e);
        return false;
    }
    *out = *e.ld;
    free(e.ld); /* the shell only: its contents moved to *out */
    gen_stamp_snapshot_free(e.snap);
    return true;
}

void char_keep_put(CharKeep *keep, int char_id, NavLoad *ld, InputLog *log)
{
    if (log) {
        input_log_free(ld->log);
        ld->log = log;
    }
    GenStamp *snap = ld->log ? gen_stamp_snapshot(ld->log) : NULL;
    if (!keep || !keep->max || !snap) {
        gen_stamp_snapshot_free(snap);
        nav_load_free(ld);
        return;
    }
    char_keep_drop(keep, char_id);
    KeepEntry e = {char_id, ld, snap};
    VEC_PUSH(&keep->entries, e);
    while ((int)keep->entries.n > keep->max) {
        entry_free(&keep->entries.v[0]);
        remove_at(keep, 0);
    }
}

void char_keep_drop(CharKeep *keep, int char_id)
{
    int i = keep ? find(keep, char_id) : -1;
    if (i < 0) return;
    entry_free(&keep->entries.v[i]);
    remove_at(keep, i);
}

void char_keep_clear(CharKeep *keep)
{
    if (!keep) return;
    for (size_t i = 0; i < keep->entries.n; i++) entry_free(&keep->entries.v[i]);
    keep->entries.n = 0;
}

void char_keep_free(CharKeep *keep)
{
    if (!keep) return;
    for (size_t i = 0; i < keep->entries.n; i++) entry_free(&keep->entries.v[i]);
    VEC_FREE(&keep->entries);
    free(keep);
}

int char_keep_count(const CharKeep *keep)
{
    return keep ? (int)keep->entries.n : 0;
}
