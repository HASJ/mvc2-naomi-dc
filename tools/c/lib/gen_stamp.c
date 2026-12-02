/* gen_stamp: see gen_stamp.h. */
#include "gen_stamp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "repo_values.h"
#include "span.h"

#include <windows.h> /* last: it defines names the project headers use */

static bool clean(const char *s)
{
    return !strpbrk(s, "\t\n\r");
}

char *gen_stamp_to_text(const InputLog *log)
{
    StrBuf sb;
    bool ok = true, was = input_log_suspend(true);
    sb_init(&sb);
    for (size_t i = 0; i < input_log_file_count(log) && ok; i++) {
        const char *file = input_log_file_at(log, i);
        long long size;
        unsigned long long time;
        /* the state the log took when it first saw the file, not the state at the end of the run: a file edited meanwhile makes the stamp stale */
        if (!input_log_file_recorded(log, file, &size, &time)) input_log_file_state(file, &size, &time);
        ok = clean(file);
        sb_printf(&sb, "F\t%s\t%lld\t%llu\n", file, size, time);
    }
    for (size_t i = 0; i < input_log_dir_count(log) && ok; i++) {
        const char *dir, *pattern, *hash;
        input_log_dir_at(log, i, &dir, &pattern, &hash);
        ok = clean(dir) && clean(pattern);
        sb_printf(&sb, "D\t%s\t%s\t%s\n", dir, pattern, hash);
    }
    for (size_t i = 0; i < input_log_tag_count(log) && ok; i++) {
        const char *dir, *pattern, *tag, *hash;
        input_log_tag_at(log, i, &dir, &pattern, &tag, &hash);
        ok = clean(dir) && clean(pattern);
        sb_printf(&sb, "T\t%s\t%s\t%s\t%s\n", dir, pattern, tag, hash);
    }
    for (size_t i = 0; i < input_log_value_count(log) && ok; i++) {
        const char *domain, *key, *value;
        input_log_value_at(log, i, &domain, &key, &value);
        ok = clean(domain) && clean(key) && clean(value);
        sb_printf(&sb, "V\t%s\t%s\t%s\n", domain, key, value);
    }
    input_log_suspend(was);
    if (!ok) {
        sb_free(&sb);
        return NULL;
    }
    /* the closing line: a stamp is whole only with it, and with as many entry lines as it says */
    sb_printf(&sb, "E\t%zu\n", input_log_file_count(log) + input_log_dir_count(log) + input_log_tag_count(log) +
                                   input_log_value_count(log));
    return sb_take(&sb);
}

/* Makes the folder of path when it is missing. */
static void make_parent(const char *path)
{
    const char *slash = NULL;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\') slash = p;
    if (slash && slash != path) {
        char *dir = util_xstrndup(path, (size_t)(slash - path));
        util_mkdirs(dir);
        free(dir);
    }
}

bool gen_stamp_write(const char *path, const InputLog *log)
{
    bool was = input_log_suspend(true), ok = false;
    char *text = gen_stamp_to_text(log);
    if (text) {
        /* written beside the stamp and renamed over it, so that a run killed in the middle leaves the old stamp */
        char tmp[1024];
        if ((size_t)snprintf(tmp, sizeof tmp, "%s.tmp%lu", path, (unsigned long)GetCurrentProcessId()) < sizeof tmp) {
            make_parent(tmp);
            ok = util_write_bytes(tmp, text, strlen(text));
            if (ok) ok = MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;
            if (!ok) remove(tmp);
        }
    }
    free(text);
    input_log_suspend(was);
    return ok;
}

/* f holds the whole line: the kind letter and the fields after it. */
typedef bool (*EntryFn)(char kind, const StrList *f, void *ctx);

/* Calls fn for every entry line of the text; stops and returns false when it returns false or a line is malformed, or when
 * the text does not end with the closing line `E<TAB>count` that names the number of entry lines before it. *count gets
 * that number (NULL: not wanted). */
static bool each_entry(const char *text, EntryFn fn, void *ctx, size_t *count)
{
    bool was = input_log_suspend(true), ok;
    StrList lines = util_py_splitlines(text, false);
    size_t want_n = 0;
    {
        StrList last = {0};
        ok = lines.n > 0;
        if (ok) last = util_py_split(lines.v[lines.n - 1], "\t");
        ok = ok && last.n == 2 && !strcmp(last.v[0], "E") && last.v[1][0] >= '0' && last.v[1][0] <= '9' &&
             last.v[1][strspn(last.v[1], "0123456789")] == '\0' && strlen(last.v[1]) < 10;
        if (ok) {
            want_n = (size_t)strtoul(last.v[1], NULL, 10);
            ok = want_n == lines.n - 1;
        }
        strlist_free(&last);
    }
    for (size_t i = 0; ok && i + 1 < lines.n; i++) {
        StrList f = util_py_split(lines.v[i], "\t");
        const char *k = f.n ? f.v[0] : "";
        size_t want = !strcmp(k, "T") ? 5 : (!strcmp(k, "F") || !strcmp(k, "D") || !strcmp(k, "V")) ? 4 : 0;
        ok = want && f.n == want && fn(k[0], &f, ctx);
        strlist_free(&f);
    }
    strlist_free(&lines);
    input_log_suspend(was);
    if (count) *count = want_n;
    return ok;
}

/* Time spent in each kind of check, summed while MVC2_TIMING is on and written by gen_stamp_check_spans_note. */
static _Thread_local double span_ms[5]; /* F, D, T, V, validate */
static _Thread_local unsigned long span_n[5];

static LONGLONG qpc_now(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

static void span_add(int slot, LONGLONG start)
{
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    span_ms[slot] += (double)(qpc_now() - start) * 1000.0 / (double)f.QuadPart;
    span_n[slot]++;
}

void gen_stamp_check_spans_note(void)
{
    static const char *const names[] = {"gen.changed.files", "gen.changed.dirs", "gen.changed.tags", "gen.changed.values",
                                        "gen.changed.validate"};
    for (int i = 0; i < 5; i++) {
        if (span_n[i]) span_note(names[i], span_ms[i]);
        span_ms[i] = 0;
        span_n[i] = 0;
    }
}

static _Thread_local int check_part; /* a GenStampPart: which entries check_entry looks at, the others pass */

static bool check_entry_raw(char kind, const StrList *f)
{
    if (check_part == GEN_STAMP_FILES && kind == 'V') return true;
    if (check_part == GEN_STAMP_VALUES && kind != 'V') return true;
    if (check_part == GEN_STAMP_FILE_STATES && kind != 'F') return true;
    if (kind == 'F') {
        long long size;
        unsigned long long time;
        char now[64];
        input_log_file_state_cached(f->v[1], &size, &time);
        snprintf(now, sizeof now, "%lld", size);
        if (strcmp(now, f->v[2])) return false;
        snprintf(now, sizeof now, "%llu", time);
        return !strcmp(now, f->v[3]);
    } else if (kind == 'D') {
        char hex[65];
        input_log_hash_dir(f->v[1], f->v[2], hex);
        return !strcmp(hex, f->v[3]);
    } else if (kind == 'T') {
        char hex[65];
        const char *tag = f->v[3];
        unsigned id;
        if (!input_log_tag_well_formed(tag) || sscanf(tag + 2, "%2x", &id) != 1) return false;
        input_log_char_tag_scan(f->v[1], f->v[2], (int)id, NULL, hex);
        return !strcmp(hex, f->v[4]);
    } else {
        char now[128];
        return input_log_value_compute(f->v[1], f->v[2], now, sizeof now) && !strcmp(now, f->v[3]);
    }
}

static bool check_entry(char kind, const StrList *f, void *ctx)
{
    LONGLONG start;
    bool ok;
    int slot = kind == 'F' ? 0 : kind == 'D' ? 1 : kind == 'T' ? 2 : 3;
    (void)ctx;
    if (!span_enabled()) return check_entry_raw(kind, f);
    start = qpc_now();
    ok = check_entry_raw(kind, f);
    span_add(slot, start);
    return ok;
}

bool gen_stamp_text_current(const char *text)
{
    int part = check_part;
    LONGLONG start = span_enabled() ? qpc_now() : 0;
    check_part = 0; /* the check of the index the values are computed from (repo_values_validate) is a whole one */
    repo_values_register(); /* the evaluators of the V entries; and drop an index that no longer matches the disk */
    repo_values_validate();
    check_part = part;
    if (start) span_add(4, start);
    size_t n = 0;
    /* a stamp with no entries says nothing about any input: it is never current */
    return text && each_entry(text, check_entry, NULL, &n) && n > 0;
}

bool gen_stamp_current(const char *path)
{
    bool was = input_log_suspend(true), ok;
    char *text = util_read_text(path);
    ok = text && gen_stamp_text_current(text);
    free(text);
    input_log_suspend(was);
    return ok;
}

static bool add_entry(char kind, const StrList *f, void *ctx)
{
    InputLog *out = ctx;
    if (kind == 'F') {
        long long size;
        unsigned long long time;
        if (sscanf(f->v[2], "%lld", &size) != 1 || sscanf(f->v[3], "%llu", &time) != 1) return false;
        input_log_add_file_state(out, f->v[1], size, time);
    } else if (kind == 'D') {
        if (strlen(f->v[3]) != 64) return false;
        input_log_add_dir_hash(out, f->v[1], f->v[2], f->v[3]);
    } else if (kind == 'T') {
        return input_log_add_tag(out, f->v[1], f->v[2], f->v[3], f->v[4]);
    } else {
        input_log_add_value(out, f->v[1], f->v[2], f->v[3]);
    }
    return true;
}

bool gen_stamp_text_read(const char *text, InputLog *out)
{
    return text && each_entry(text, add_entry, out, NULL);
}

bool gen_stamp_read(const char *path, InputLog *out)
{
    bool was = input_log_suspend(true), ok;
    char *text = util_read_text(path);
    ok = text && gen_stamp_text_read(text, out);
    free(text);
    input_log_suspend(was);
    return ok;
}

/* ---- a snapshot in memory ---- */

struct GenStamp {
    char *text;
};

GenStamp *gen_stamp_snapshot(const InputLog *log)
{
    char *text = gen_stamp_to_text(log);
    if (!text) return NULL;
    GenStamp *snap = util_xcalloc(1, sizeof *snap);
    snap->text = text;
    return snap;
}

bool gen_stamp_snapshot_current_part(const GenStamp *snap, GenStampPart part)
{
    bool was = input_log_suspend(true), ok;
    int saved = check_part;
    check_part = (int)part;
    ok = snap && gen_stamp_text_current(snap->text);
    check_part = saved;
    input_log_suspend(was);
    return ok;
}

bool gen_stamp_snapshot_current(const GenStamp *snap)
{
    return gen_stamp_snapshot_current_part(snap, GEN_STAMP_ALL);
}

void gen_stamp_snapshot_free(GenStamp *snap)
{
    if (!snap) return;
    free(snap->text);
    free(snap);
}
