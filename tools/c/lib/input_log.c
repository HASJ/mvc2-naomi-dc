/* input_log: see input_log.h. */
#include "input_log.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sha256.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#endif

#define LOG_STACK_MAX 8

typedef struct {
    char *dir, *pattern, hash[65];
} DirEntry;

typedef struct {
    char *dir, *pattern, tag[8], hash[65];
} TagEntry;

typedef struct {
    char *domain, *key, *value;
} ValueEntry;

struct InputLog {
    StrMap file_set; /* key: the normalised path */
    StrList files;   /* the same paths, sorted once sorted_files is set */
    bool sorted_files;
    StrMap dir_set; /* key: dir \n pattern; only the keys count */
    VEC(DirEntry) dirs;
    bool sorted_dirs;
    StrMap tag_set; /* key: dir, pattern and tag */
    VEC(TagEntry) tags;
    bool sorted_tags;
    StrMap value_set; /* key: domain and key */
    VEC(ValueEntry) values;
    bool sorted_values;
};

static _Thread_local InputLog *stack[LOG_STACK_MAX];
static _Thread_local int depth;
static _Thread_local bool noting; /* set while a note lists a folder, so that the listing is not noted again */

InputLog *input_log_new(void)
{
    InputLog *log = util_xcalloc(1, sizeof *log);
    smap_init(&log->file_set);
    smap_init(&log->dir_set);
    smap_init(&log->tag_set);
    smap_init(&log->value_set);
    return log;
}

void input_log_free(InputLog *log)
{
    if (!log) return;
    smap_free(&log->file_set);
    strlist_free(&log->files);
    smap_free(&log->dir_set);
    for (size_t i = 0; i < log->dirs.n; i++) {
        free(log->dirs.v[i].dir);
        free(log->dirs.v[i].pattern);
    }
    VEC_FREE(&log->dirs);
    smap_free(&log->tag_set);
    for (size_t i = 0; i < log->tags.n; i++) {
        free(log->tags.v[i].dir);
        free(log->tags.v[i].pattern);
    }
    VEC_FREE(&log->tags);
    smap_free(&log->value_set);
    for (size_t i = 0; i < log->values.n; i++) {
        free(log->values.v[i].domain);
        free(log->values.v[i].key);
        free(log->values.v[i].value);
    }
    VEC_FREE(&log->values);
    free(log);
}

void input_log_push(InputLog *log)
{
    if (depth >= LOG_STACK_MAX) util_die("input_log_push: more than %d logs pushed", LOG_STACK_MAX);
    stack[depth++] = log;
}

void input_log_pop(void)
{
    if (depth > 0) depth--;
}

InputLog *input_log_private_begin(InputLogSaved *saved)
{
    InputLog *log = input_log_new();
    memcpy(saved->stack, stack, sizeof stack);
    saved->depth = depth;
    saved->noting = noting;
    depth = 0;
    noting = false;
    stack[depth++] = log;
    return log;
}

void input_log_private_end(const InputLogSaved *saved)
{
    memcpy(stack, saved->stack, sizeof stack);
    depth = saved->depth;
    noting = saved->noting;
}

bool input_log_active(void)
{
    return depth > 0 && !noting;
}

bool input_log_suspend(bool on)
{
    bool was = noting;
    noting = on;
    return was;
}

char *input_log_normalize(const char *path)
{
    char *out;
#ifdef _WIN32
    char full[MAX_PATH * 4];
    DWORD n = GetFullPathNameA(path, sizeof full, full, NULL);
    out = util_xstrdup(n > 0 && n < sizeof full ? full : path);
#else
    out = util_xstrdup(path);
#endif
    for (char *p = out; *p; p++)
        if (*p == '\\') *p = '/';
    if (out[0] && out[1] == ':' && out[0] >= 'A' && out[0] <= 'Z') out[0] = (char)(out[0] + 32);
    return out;
}

static void add_file(InputLog *log, const char *norm)
{
    if (smap_get(&log->file_set, norm, NULL)) return;
    smap_set(&log->file_set, norm, smap_val_i(1));
    strlist_push(&log->files, norm);
    log->sorted_files = false;
}

void input_log_add_file(InputLog *log, const char *path)
{
    char *norm = input_log_normalize(path);
    add_file(log, norm);
    free(norm);
}

void input_log_note_file(const char *path)
{
    char *norm;
    if (!input_log_active() || !path || !*path) return;
    norm = input_log_normalize(path);
    for (int i = 0; i < depth; i++) add_file(stack[i], norm);
    free(norm);
}

void input_log_note_join(const char *root, const char *rel)
{
    char *path;
    if (!input_log_active()) return;
    path = util_path_join(root, rel);
    input_log_note_file(path);
    free(path);
}

void input_log_names_hash(const StrList *names, char hex[65])
{
    Sha256 c;
    unsigned char digest[32];
    sha256_init(&c);
    for (size_t i = 0; names && i < names->n; i++) {
        sha256_update(&c, names->v[i], strlen(names->v[i]));
        sha256_update(&c, "\n", 1);
    }
    sha256_final(&c, digest);
    sha256_hex(digest, hex);
}

static char *dir_key(const char *dir, const char *pattern)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s\n%s", dir, pattern);
    return sb_take(&sb);
}

static void add_dir(InputLog *log, const char *norm_dir, const char *pattern, const char *hash)
{
    char *key = dir_key(norm_dir, pattern);
    if (smap_get(&log->dir_set, key, NULL)) {
        free(key);
        return; /* the first state of a folder is kept */
    }
    DirEntry e;
    e.dir = util_xstrdup(norm_dir);
    e.pattern = util_xstrdup(pattern);
    memcpy(e.hash, hash, 65);
    smap_set(&log->dir_set, key, smap_val_i(1));
    VEC_PUSH(&log->dirs, e);
    log->sorted_dirs = false;
    free(key);
}

static char *normalize_dir(const char *dir)
{
    char *norm = input_log_normalize(dir && *dir ? dir : ".");
    size_t n = strlen(norm);
    while (n > 1 && norm[n - 1] == '/' && !(n == 3 && norm[1] == ':')) norm[--n] = '\0';
    return norm;
}

void input_log_note_dir(const char *dir, const char *pattern, const StrList *names)
{
    char *norm, hex[65];
    if (!input_log_active() || !dir || !pattern) return;
    norm = normalize_dir(dir);
    if (names) input_log_names_hash(names, hex);
    else input_log_hash_dir(dir, pattern, hex);
    for (int i = 0; i < depth; i++) add_dir(stack[i], norm, pattern, hex);
    free(norm);
}

void input_log_add_dir_hash(InputLog *log, const char *dir, const char *pattern, const char *hash)
{
    char *norm = normalize_dir(dir);
    add_dir(log, norm, pattern, hash);
    free(norm);
}

void input_log_file_state(const char *path, long long *size, unsigned long long *time)
{
    *size = -1;
    *time = 0;
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &fa)) return;
    if (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        *size = -2;
        return;
    }
    *size = (long long)(((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow);
    *time = ((unsigned long long)fa.ftLastWriteTime.dwHighDateTime << 32) | fa.ftLastWriteTime.dwLowDateTime;
#else
    struct stat st;
    if (stat(path, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        *size = -2;
        return;
    }
    *size = (long long)st.st_size;
    *time = (unsigned long long)st.st_mtime;
#endif
}

/* ---- tag entries: the files of a folder that hold the tag PLxx_L of a character ---- */

static void tag_text(int char_id, char tag[8])
{
    snprintf(tag, 8, "PL%02X_L", (unsigned)(char_id & 0xFF));
}

static char *tag_key(const char *dir, const char *pattern, const char *tag)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s\n%s\n%s", dir, pattern, tag);
    return sb_take(&sb);
}

static void add_tag(InputLog *log, const char *norm_dir, const char *pattern, const char *tag, const char *hash)
{
    char *key = tag_key(norm_dir, pattern, tag);
    TagEntry e;
    if (smap_get(&log->tag_set, key, NULL)) {
        free(key);
        return; /* the first state is kept */
    }
    e.dir = util_xstrdup(norm_dir);
    e.pattern = util_xstrdup(pattern);
    memcpy(e.tag, tag, 8);
    memcpy(e.hash, hash, 65);
    smap_set(&log->tag_set, key, smap_val_i(1));
    VEC_PUSH(&log->tags, e);
    log->sorted_tags = false;
    free(key);
}

static bool tag_well_formed(const char *tag)
{
    return strlen(tag) == 6 && tag[0] == 'P' && tag[1] == 'L' && isxdigit((unsigned char)tag[2]) &&
           !islower((unsigned char)tag[2]) && isxdigit((unsigned char)tag[3]) && !islower((unsigned char)tag[3]) &&
           tag[4] == '_' && tag[5] == 'L';
}

bool input_log_add_tag(InputLog *log, const char *dir, const char *pattern, const char *tag, const char *hash)
{
    char *norm;
    if (!tag_well_formed(tag) || strlen(hash) != 64) return false;
    norm = normalize_dir(dir);
    add_tag(log, norm, pattern, tag, hash);
    free(norm);
    return true;
}

void input_log_note_char_tag(const char *dir, const char *pattern, int char_id, const char hash[65])
{
    char *norm, tag[8];
    if (!input_log_active() || !dir || !pattern) return;
    norm = normalize_dir(dir);
    tag_text(char_id, tag);
    for (int i = 0; i < depth; i++) add_tag(stack[i], norm, pattern, tag, hash);
    free(norm);
}

/* The scan of each file for tags is kept while the file's size and time stay the same, so that checking 59 stamps does
 * not read the 676 sources 59 times. mask has bit id set when the text holds PLxx_L for that id (xx in either case). */
typedef struct {
    long long size;
    unsigned long long time;
    uint8_t mask[32];
} TagMemo;
static _Thread_local StrMap tag_memo; /* path -> TagMemo * */

static int hex_digit(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void scan_tags(const char *text, uint8_t mask[32])
{
    memset(mask, 0, 32);
    for (const char *p = text; *p; p++) {
        int h, l;
        if ((p[0] != 'P' && p[0] != 'p') || (p[1] != 'L' && p[1] != 'l') || !p[2] || !p[3] || !p[4] || !p[5]) continue;
        h = hex_digit(p[2]);
        l = hex_digit(p[3]);
        if (h >= 0 && l >= 0 && p[4] == '_' && (p[5] == 'L' || p[5] == 'l')) mask[(h * 16 + l) / 8] |= (uint8_t)(1u << ((h * 16 + l) % 8));
    }
}

static const uint8_t *file_tag_mask(const char *path)
{
    long long size;
    unsigned long long time;
    SmapVal v;
    TagMemo *m;
    char *text;
    input_log_file_state(path, &size, &time);
    if (smap_get(&tag_memo, path, &v)) {
        m = v.p;
        if (m->size == size && m->time == time) return m->mask;
    } else {
        m = util_xcalloc(1, sizeof *m);
        smap_set(&tag_memo, path, smap_val_p(m));
    }
    m->size = size;
    m->time = time;
    text = size >= 0 ? util_read_text(path) : NULL;
    if (text) scan_tags(text, m->mask);
    else memset(m->mask, 0, 32);
    free(text);
    return m->mask;
}

static bool name_ends_c(const char *s)
{
    size_t n = strlen(s);
    return n >= 2 && s[n - 2] == '.' && (s[n - 1] == 'c' || s[n - 1] == 'C');
}

void input_log_char_tag_scan(const char *dir, const char *pattern, int char_id, StrList *tagged, char hash[65])
{
    bool was = input_log_suspend(true);
    StrList names = util_list_dir(dir, pattern), mine = {0};
    int id = char_id & 0xFF;
    for (size_t i = 0; i < names.n; i++) {
        char *path;
        const uint8_t *mask;
        if (!name_ends_c(names.v[i])) continue;
        path = util_path_join(dir, names.v[i]);
        mask = file_tag_mask(path);
        free(path);
        if (mask[id / 8] & (1u << (id % 8))) strlist_push(&mine, names.v[i]);
    }
    input_log_suspend(was);
    input_log_names_hash(&mine, hash);
    if (tagged) *tagged = mine;
    else strlist_free(&mine);
    strlist_free(&names);
}

/* ---- value entries ---- */

typedef struct {
    char *domain;
    InputLogValueFn fn;
} ValueDomain;
static _Thread_local VEC(ValueDomain) value_domains;

void input_log_value_register(const char *domain, InputLogValueFn fn)
{
    ValueDomain d;
    for (size_t i = 0; i < value_domains.n; i++)
        if (!strcmp(value_domains.v[i].domain, domain)) {
            value_domains.v[i].fn = fn;
            return;
        }
    d.domain = util_xstrdup(domain);
    d.fn = fn;
    VEC_PUSH(&value_domains, d);
}

bool input_log_value_compute(const char *domain, const char *key, char *out, size_t cap)
{
    bool was = input_log_suspend(true), ok = false;
    for (size_t i = 0; i < value_domains.n && !ok; i++)
        if (!strcmp(value_domains.v[i].domain, domain)) ok = value_domains.v[i].fn(key, out, cap);
    input_log_suspend(was);
    return ok;
}

static char *value_key(const char *domain, const char *key)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s\n%s", domain, key);
    return sb_take(&sb);
}

void input_log_add_value(InputLog *log, const char *domain, const char *key, const char *value)
{
    char *k = value_key(domain, key);
    ValueEntry e;
    if (smap_get(&log->value_set, k, NULL)) {
        free(k);
        return;
    }
    e.domain = util_xstrdup(domain);
    e.key = util_xstrdup(key);
    e.value = util_xstrdup(value);
    smap_set(&log->value_set, k, smap_val_i(1));
    VEC_PUSH(&log->values, e);
    log->sorted_values = false;
    free(k);
}

void input_log_note_value(const char *domain, const char *key, const char *value)
{
    if (!input_log_active()) return;
    for (int i = 0; i < depth; i++) input_log_add_value(stack[i], domain, key, value);
}

void input_log_merge(InputLog *into, const InputLog *from)
{
    for (size_t i = 0; i < from->files.n; i++) add_file(into, from->files.v[i]);
    for (size_t i = 0; i < from->dirs.n; i++) add_dir(into, from->dirs.v[i].dir, from->dirs.v[i].pattern, from->dirs.v[i].hash);
    for (size_t i = 0; i < from->tags.n; i++) add_tag(into, from->tags.v[i].dir, from->tags.v[i].pattern, from->tags.v[i].tag, from->tags.v[i].hash);
    for (size_t i = 0; i < from->values.n; i++) input_log_add_value(into, from->values.v[i].domain, from->values.v[i].key, from->values.v[i].value);
}

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static int cmp_dir(const void *a, const void *b)
{
    const DirEntry *x = a, *y = b;
    int c = strcmp(x->dir, y->dir);
    return c ? c : strcmp(x->pattern, y->pattern);
}

size_t input_log_file_count(const InputLog *log)
{
    return log->files.n;
}

const char *input_log_file_at(const InputLog *log, size_t i)
{
    InputLog *l = (InputLog *)log;
    if (!l->sorted_files) {
        if (l->files.n > 1) qsort(l->files.v, l->files.n, sizeof *l->files.v, cmp_str);
        l->sorted_files = true;
    }
    return i < l->files.n ? l->files.v[i] : NULL;
}

size_t input_log_dir_count(const InputLog *log)
{
    return log->dirs.n;
}

void input_log_dir_at(const InputLog *log, size_t i, const char **dir, const char **pattern, const char **hash)
{
    InputLog *l = (InputLog *)log;
    if (!l->sorted_dirs) {
        if (l->dirs.n > 1) qsort(l->dirs.v, l->dirs.n, sizeof *l->dirs.v, cmp_dir);
        l->sorted_dirs = true;
    }
    *dir = l->dirs.v[i].dir;
    *pattern = l->dirs.v[i].pattern;
    *hash = l->dirs.v[i].hash;
}

void input_log_hash_dir(const char *dir, const char *pattern, char hex[65])
{
    bool was = input_log_suspend(true);
    StrList names = util_list_dir(dir, pattern);
    input_log_suspend(was);
    input_log_names_hash(&names, hex);
    strlist_free(&names);
}

void input_log_note_log(const InputLog *from)
{
    if (!input_log_active() || !from) return;
    for (int i = 0; i < depth; i++)
        if (stack[i] != from) input_log_merge(stack[i], from);
}

InputLog *input_log_capture_begin(void)
{
    InputLog *log = input_log_new();
    input_log_push(log);
    return log;
}

void input_log_capture_end(StrMap *table, const char *key, InputLog *log)
{
    SmapVal old;
    input_log_pop();
    if (smap_get(table, key, &old)) input_log_free(old.p);
    smap_set(table, key, smap_val_p(log));
}

void input_log_capture_replay(const StrMap *table, const char *key)
{
    SmapVal v;
    if (input_log_active() && smap_get(table, key, &v)) input_log_note_log(v.p);
}

void input_log_capture_table_free(StrMap *table)
{
    size_t it = 0;
    const char *k;
    SmapVal v;
    while (smap_next(table, &it, &k, &v)) input_log_free(v.p);
    smap_free(table);
    smap_init(table);
}

static int cmp_tag(const void *a, const void *b)
{
    const TagEntry *x = a, *y = b;
    int c = strcmp(x->dir, y->dir);
    if (!c) c = strcmp(x->pattern, y->pattern);
    return c ? c : strcmp(x->tag, y->tag);
}

static int cmp_value(const void *a, const void *b)
{
    const ValueEntry *x = a, *y = b;
    int c = strcmp(x->domain, y->domain);
    return c ? c : strcmp(x->key, y->key);
}

size_t input_log_tag_count(const InputLog *log)
{
    return log->tags.n;
}

void input_log_tag_at(const InputLog *log, size_t i, const char **dir, const char **pattern, const char **tag, const char **hash)
{
    InputLog *l = (InputLog *)log;
    if (!l->sorted_tags) {
        if (l->tags.n > 1) qsort(l->tags.v, l->tags.n, sizeof *l->tags.v, cmp_tag);
        l->sorted_tags = true;
    }
    *dir = l->tags.v[i].dir;
    *pattern = l->tags.v[i].pattern;
    *tag = l->tags.v[i].tag;
    *hash = l->tags.v[i].hash;
}

size_t input_log_value_count(const InputLog *log)
{
    return log->values.n;
}

void input_log_value_at(const InputLog *log, size_t i, const char **domain, const char **key, const char **value)
{
    InputLog *l = (InputLog *)log;
    if (!l->sorted_values) {
        if (l->values.n > 1) qsort(l->values.v, l->values.n, sizeof *l->values.v, cmp_value);
        l->sorted_values = true;
    }
    *domain = l->values.v[i].domain;
    *key = l->values.v[i].key;
    *value = l->values.v[i].value;
}
