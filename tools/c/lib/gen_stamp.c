/* gen_stamp: see gen_stamp.h. */
#include "gen_stamp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "repo_values.h"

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
        input_log_file_state(file, &size, &time);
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
    return sb_take(&sb);
}

bool gen_stamp_write(const char *path, const InputLog *log)
{
    bool was = input_log_suspend(true), ok;
    char *text = gen_stamp_to_text(log);
    ok = text && util_write_bytes(path, text, strlen(text));
    free(text);
    input_log_suspend(was);
    return ok;
}

/* f holds the whole line: the kind letter and the fields after it. */
typedef bool (*EntryFn)(char kind, const StrList *f, void *ctx);

/* Calls fn for every line of the text; stops and returns false when it returns false or a line is malformed. */
static bool each_entry(const char *text, EntryFn fn, void *ctx)
{
    bool was = input_log_suspend(true), ok = true;
    StrList lines = util_py_splitlines(text, false);
    for (size_t i = 0; i < lines.n && ok; i++) {
        StrList f = util_py_split(lines.v[i], "\t");
        const char *k = f.n ? f.v[0] : "";
        size_t want = !strcmp(k, "T") ? 5 : (!strcmp(k, "F") || !strcmp(k, "D") || !strcmp(k, "V")) ? 4 : 0;
        ok = want && f.n == want && fn(k[0], &f, ctx);
        strlist_free(&f);
    }
    strlist_free(&lines);
    input_log_suspend(was);
    return ok;
}

static bool check_entry(char kind, const StrList *f, void *ctx)
{
    (void)ctx;
    if (kind == 'F') {
        long long size;
        unsigned long long time;
        char now[64];
        input_log_file_state(f->v[1], &size, &time);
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
        if (strlen(tag) != 6 || sscanf(tag + 2, "%2x", &id) != 1) return false;
        input_log_char_tag_scan(f->v[1], f->v[2], (int)id, NULL, hex);
        return !strcmp(hex, f->v[4]);
    } else {
        char now[128];
        return input_log_value_compute(f->v[1], f->v[2], now, sizeof now) && !strcmp(now, f->v[3]);
    }
}

bool gen_stamp_text_current(const char *text)
{
    repo_values_register(); /* the evaluators of the V entries; and drop an index that no longer matches the disk */
    repo_values_validate();
    return text && each_entry(text, check_entry, NULL);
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
        input_log_add_file(out, f->v[1]);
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
    return text && each_entry(text, add_entry, out);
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
