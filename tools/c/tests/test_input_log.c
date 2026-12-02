/* Tests of input_log and gen_stamp: the log of what a build reads, and the stamps written from it.
 *
 * The cold/warm cases are the point of the module. A page built in a process that has built another page reads fewer
 * files, because the caches of parsed sources answer from memory; the log must still list every file the page depends
 * on, so the set of one page built cold (every cache cleared) must equal the set of the same page built after Ryu's. */
#include <stdio.h>
#include <string.h>

#include "c_data.h"
#include "calc_core.h"
#include "char_props.h"
#include "frame_data.h"
#include "gen_build.h"
#include "gen_build_timing.h"
#include "gen_stamp.h"
#include "input_log.h"
#include "pages_shared.h"
#include "proc.h"
#include "test.h"
#include "util.h"

#include <windows.h> /* last: it defines hyper and other names the project headers use */

void suite_input_log(void);

static char *tmp_path(const char *name)
{
    char *dir = util_path_join(test_tmp(), "input_log");
    char *p;
    util_mkdirs(dir);
    p = util_path_join(dir, name);
    free(dir);
    return p;
}

static void write_file(const char *path, const char *text)
{
    CHECK(util_write_bytes(path, text, strlen(text)));
}

/* Gives the file a last write time of "seconds" after its current one, so that a rewrite is seen as one even when the
 * clock has not moved. */
static void bump_time(const char *path, int seconds)
{
    HANDLE h = CreateFileA(path, GENERIC_READ | FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    FILETIME ft;
    ULARGE_INTEGER u;
    CHECK(h != INVALID_HANDLE_VALUE);
    if (h == INVALID_HANDLE_VALUE) return;
    GetFileTime(h, NULL, NULL, &ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    u.QuadPart += (unsigned long long)seconds * 10000000ULL;
    ft.dwLowDateTime = u.LowPart;
    ft.dwHighDateTime = u.HighPart;
    SetFileTime(h, NULL, NULL, &ft);
    CloseHandle(h);
}

static InputLog *log_of_files(const char *const *paths, size_t n)
{
    InputLog *log = input_log_new();
    input_log_push(log);
    for (size_t i = 0; i < n; i++) input_log_note_file(paths[i]);
    input_log_pop();
    return log;
}

static void test_normalised_dedup(void)
{
    char *a = tmp_path("dedup.txt");
    char *back = util_xstrdup(a), *upper_drive = util_xstrdup(a), *dotted;
    StrBuf sb;
    InputLog *log = input_log_new();
    for (char *p = back; *p; p++)
        if (*p == '/') *p = '\\';
    if (upper_drive[1] == ':') upper_drive[0] = (char)(upper_drive[0] & ~0x20);
    sb_init(&sb);
    sb_printf(&sb, "%s/input_log/../input_log/dedup.txt", test_tmp());
    dotted = sb_take(&sb);
    write_file(a, "x");
    input_log_push(log);
    input_log_note_file(a);
    input_log_note_file(back);
    input_log_note_file(upper_drive);
    input_log_note_file(dotted);
    input_log_pop();
    CHECK_INT_EQ(input_log_file_count(log), 1);
    if (input_log_file_count(log) == 1) {
        const char *p = input_log_file_at(log, 0);
        CHECK(strchr(p, '\\') == NULL);
        CHECK(p[1] == ':' ? (p[0] >= 'a' && p[0] <= 'z') : 1);
        CHECK(strstr(p, "..") == NULL);
    }
    {
        InputLog *two = input_log_new();
        input_log_push(two);
        input_log_note_file("zz_after.txt");
        input_log_note_file("aa_before.txt");
        input_log_pop();
        CHECK_INT_EQ(input_log_file_count(two), 2);
        CHECK(strcmp(input_log_file_at(two, 0), input_log_file_at(two, 1)) < 0); /* sorted */
        input_log_free(two);
    }
    input_log_free(log);
    free(dotted);
    free(upper_drive);
    free(back);
    free(a);
}

static void test_stack_and_inactive(void)
{
    InputLog *outer = input_log_new(), *inner = input_log_new();
    CHECK(!input_log_active());
    input_log_note_file("nothing_listens.txt"); /* no log: a no-op */
    input_log_push(outer);
    input_log_note_file("one.txt");
    input_log_push(inner);
    CHECK(input_log_active());
    input_log_note_file("two.txt");
    input_log_pop();
    input_log_note_file("three.txt");
    input_log_pop();
    CHECK(!input_log_active());
    CHECK_INT_EQ(input_log_file_count(outer), 3);
    CHECK_INT_EQ(input_log_file_count(inner), 1);
    {
        InputLog *into = input_log_new();
        input_log_merge(into, inner);
        input_log_merge(into, outer);
        CHECK_INT_EQ(input_log_file_count(into), 3);
        input_log_free(into);
    }
    input_log_free(outer);
    input_log_free(inner);
}

static void test_util_hooks(void)
{
    char *dir = tmp_path("hooks"), *f = util_path_join(dir, "a.c"), *missing = util_path_join(dir, "nope.c");
    InputLog *log = input_log_new();
    size_t n;
    char *t;
    util_mkdirs(dir);
    write_file(f, "int a;\n");
    input_log_push(log);
    t = util_read_text(f);
    free(t);
    CHECK(util_read_bytes(missing, &n) == NULL);
    {
        StrList names = util_list_dir(dir, "*.c");
        CHECK_INT_EQ(names.n, 1);
        strlist_free(&names);
    }
    input_log_pop();
    CHECK_INT_EQ(input_log_file_count(log), 2); /* the read file and the missing one */
    CHECK_INT_EQ(input_log_dir_count(log), 1);
    input_log_free(log);
    free(missing);
    free(f);
    free(dir);
}

static void test_stamp_files(void)
{
    char *a = tmp_path("stamp_a.txt"), *b = tmp_path("stamp_b.txt"), *stamp = tmp_path("two_files.stamp");
    const char *paths[2];
    InputLog *log, *back;
    write_file(a, "aaaa");
    write_file(b, "bbbb");
    paths[0] = a;
    paths[1] = b;
    log = log_of_files(paths, 2);
    CHECK(gen_stamp_write(stamp, log));
    CHECK(gen_stamp_current(stamp));
    back = input_log_new();
    CHECK(gen_stamp_read(stamp, back));
    CHECK_INT_EQ(input_log_file_count(back), 2);
    input_log_free(back);

    write_file(b, "cccc"); /* same size, new content */
    bump_time(b, 5);
    CHECK(!gen_stamp_current(stamp));
    CHECK(gen_stamp_write(stamp, log));
    CHECK(gen_stamp_current(stamp));

    remove(b);
    CHECK(!gen_stamp_current(stamp));
    CHECK(gen_stamp_write(stamp, log)); /* a missing file is a state too */
    CHECK(gen_stamp_current(stamp));
    write_file(b, "dddd"); /* and its appearing is a change */
    CHECK(!gen_stamp_current(stamp));

    remove(stamp);
    CHECK(!gen_stamp_current(stamp)); /* no stamp */
    input_log_free(log);
    free(stamp);
    free(b);
    free(a);
}

static void test_stamp_dir(void)
{
    char *dir = tmp_path("stamp_dir"), *one = util_path_join(dir, "one.c"), *two = util_path_join(dir, "new.c");
    char *stamp = tmp_path("dir.stamp");
    InputLog *log = input_log_new();
    StrList names;
    util_mkdirs(dir);
    remove(two);
    write_file(one, "1");
    input_log_push(log);
    names = util_list_dir(dir, "*.c");
    strlist_free(&names);
    input_log_pop();
    CHECK_INT_EQ(input_log_dir_count(log), 1);
    CHECK(gen_stamp_write(stamp, log));
    CHECK(gen_stamp_current(stamp));
    write_file(two, "2");
    CHECK(!gen_stamp_current(stamp));
    remove(two);
    CHECK(gen_stamp_current(stamp));
    {
        char *other = util_path_join(dir, "readme.txt"); /* a file of another pattern does not matter */
        write_file(other, "x");
        CHECK(gen_stamp_current(stamp));
        remove(other);
        free(other);
    }
    {
        InputLog *back = input_log_new();
        CHECK(gen_stamp_read(stamp, back));
        CHECK_INT_EQ(input_log_dir_count(back), 1);
        input_log_free(back);
    }
    input_log_free(log);
    free(stamp);
    free(two);
    free(one);
    free(dir);
}


/* ---- cold versus warm ---- */

static void clear_everything(void)
{
    pages_shared_clear_caches();
    char_props_clear_cache();
}

/* The work gen_movelists does before its loop and, with want_page, for one page of it, on the tree at root. */
static bool prelude_and_page(const char *root, int64_t cid, bool want_page)
{
    FdI64Map ref_damage = {0};
    BounceVec bounce = {0};
    GenBuildOptions options = {root, NULL, &ref_damage, &bounce};
    FdPlDatCharData ref;
    char *error = NULL;
    bool ok = true;
    calc_root_set(root);
    gen_build_set_src_root(root);
    if (frame_data_load_char_binary(root, 0, NULL, &ref, &error) != FD_OK) {
        free(error);
        return false;
    }
    frame_data_damage_durations(&ref, &ref_damage);
    frame_data_free(&ref);
    c_data_parse_bounce_rules(root, &bounce);
    if (want_page) {
        GenCharPage page;
        ok = gen_build_page(&options, cid, NULL, NULL, NULL, &page, &error);
        if (ok) gen_page_free(&page);
        free(error);
    }
    for (size_t i = 0; i < bounce.n; i++) free(bounce.v[i].comment);
    VEC_FREE(&bounce);
    frame_data_map_free(&ref_damage);
    return ok;
}

/* How many entries of a are not in b (of any kind); the first ones are printed. */
static size_t missing_from(const InputLog *a, const InputLog *b, const char *what)
{
    size_t miss = 0;
    for (size_t i = 0; i < input_log_file_count(a); i++) {
        const char *p = input_log_file_at(a, i);
        bool found = false;
        for (size_t j = 0; j < input_log_file_count(b); j++)
            if (!strcmp(p, input_log_file_at(b, j))) found = true;
        if (!found) {
            if (miss < 12) printf("  %s: %s\n", what, p);
            miss++;
        }
    }
    for (size_t i = 0; i < input_log_dir_count(a); i++) {
        const char *d, *pat, *h;
        bool found = false;
        input_log_dir_at(a, i, &d, &pat, &h);
        for (size_t j = 0; j < input_log_dir_count(b); j++) {
            const char *d2, *pat2, *h2;
            input_log_dir_at(b, j, &d2, &pat2, &h2);
            if (!strcmp(d, d2) && !strcmp(pat, pat2) && !strcmp(h, h2)) found = true;
        }
        if (!found) {
            if (miss < 12) printf("  %s dir: %s/%s\n", what, d, pat);
            miss++;
        }
    }
    for (size_t i = 0; i < input_log_tag_count(a); i++) {
        const char *d, *pat, *tag, *h;
        bool found = false;
        input_log_tag_at(a, i, &d, &pat, &tag, &h);
        for (size_t j = 0; j < input_log_tag_count(b); j++) {
            const char *d2, *pat2, *tag2, *h2;
            input_log_tag_at(b, j, &d2, &pat2, &tag2, &h2);
            if (!strcmp(d, d2) && !strcmp(pat, pat2) && !strcmp(tag, tag2) && !strcmp(h, h2)) found = true;
        }
        if (!found) {
            if (miss < 12) printf("  %s tag: %s/%s %s\n", what, d, pat, tag);
            miss++;
        }
    }
    for (size_t i = 0; i < input_log_value_count(a); i++) {
        const char *dom, *key, *val;
        bool found = false;
        input_log_value_at(a, i, &dom, &key, &val);
        for (size_t j = 0; j < input_log_value_count(b); j++) {
            const char *dom2, *key2, *val2;
            input_log_value_at(b, j, &dom2, &key2, &val2);
            if (!strcmp(dom, dom2) && !strcmp(key, key2) && !strcmp(val, val2)) found = true;
        }
        if (!found) {
            if (miss < 12) printf("  %s value: %s %s = %s\n", what, dom, key, val);
            miss++;
        }
    }
    return miss;
}

/* The cold run is made by a child process of this runner: the caches that live for the whole process (those of the
 * routine run) cannot be cleared, so only a process of its own starts with every one of them empty. The child is
 * `tools_c_tests input_log` with MVC2_INPUT_LOG_COLD set to "<id>|<stamp path>" or "<id>|<stamp path>|<root>"; it builds
 * the page of the id on the tree at root (the repo root when none) with a log pushed and writes the log as a stamp. */
#define COLD_ENV "MVC2_INPUT_LOG_COLD"

static bool run_cold_child(const char *root, int64_t cid, const char *stamp)
{
    char exe[MAX_PATH], spec[3 * MAX_PATH];
    const char *argv[2];
    ProcOptions opt = {0};
    ProcResult res;
    char *err = NULL;
    bool ran;
    DWORD n = GetModuleFileNameA(NULL, exe, sizeof exe);
    if (n == 0 || n >= sizeof exe) return false;
    snprintf(spec, sizeof spec, "%lld|%s|%s", (long long)cid, stamp, root);
    _putenv_s(COLD_ENV, spec);
    argv[0] = exe;
    argv[1] = "input_log";
    opt.timeout_ms = 300000;
    ran = proc_run(argv, 2, &opt, &res, &err, NULL);
    _putenv_s(COLD_ENV, "");
    if (!ran) {
        printf("input_log: cannot start the cold child: %s\n", err ? err : "");
        free(err);
        return false;
    }
    if (res.code != 0) printf("input_log: the cold child failed (%d):\n%s%s\n", res.code, res.out, res.err);
    ran = res.code == 0;
    proc_result_free(&res);
    return ran;
}

static void cold_child_main(const char *spec)
{
    char *bar = strchr(spec, '|'), *bar2 = bar ? strchr(bar + 1, '|') : NULL;
    char *stamp, *root;
    InputLog *log = input_log_new();
    bool ok;
    if (!bar) {
        CHECK(false);
        input_log_free(log);
        return;
    }
    stamp = bar2 ? util_xstrndup(bar + 1, (size_t)(bar2 - bar - 1)) : util_xstrdup(bar + 1);
    root = util_xstrdup(bar2 ? bar2 + 1 : test_root());
    input_log_push(log);
    ok = prelude_and_page(root, strtoll(spec, NULL, 10), true);
    input_log_pop();
    CHECK(ok);
    CHECK(gen_stamp_write(stamp, log));
    input_log_free(log);
    free(stamp);
    free(root);
}

static void cold_versus_warm(int64_t cid)
{
    InputLog *cold = input_log_new(), *warm = input_log_new(), *ryu = input_log_new();
    char name[32], *stamp;
    bool ok;
    snprintf(name, sizeof name, "cold_%02llx.stamp", (unsigned long long)cid);
    stamp = tmp_path(name);
    remove(stamp);
    CHECK(run_cold_child(test_root(), cid, stamp));
    CHECK(gen_stamp_read(stamp, cold));

    clear_everything();
    input_log_push(ryu);
    CHECK(prelude_and_page(test_root(), 0, true)); /* Ryu's page first: fills the caches */
    input_log_pop();
    input_log_push(warm);
    ok = prelude_and_page(test_root(), cid, true);
    input_log_pop();
    CHECK(ok);
    printf("input_log: char %02llx cold F%zu D%zu T%zu V%zu, warm F%zu D%zu T%zu V%zu\n", (unsigned long long)cid,
           input_log_file_count(cold), input_log_dir_count(cold), input_log_tag_count(cold), input_log_value_count(cold),
           input_log_file_count(warm), input_log_dir_count(warm), input_log_tag_count(warm), input_log_value_count(warm));
    /* The files Ryu's page also read are the ones a cache could hide from the warm run: there must be many. */
    {
        size_t both = 0;
        for (size_t i = 0; i < input_log_file_count(cold); i++) {
            for (size_t j = 0; j < input_log_file_count(ryu); j++)
                if (!strcmp(input_log_file_at(cold, i), input_log_file_at(ryu, j))) both++;
        }
        printf("input_log: char %02llx shares %zu files with Ryu's page\n", (unsigned long long)cid, both);
        CHECK(both > 8);
    }
    CHECK(input_log_file_count(cold) > 15);
    CHECK(input_log_value_count(cold) > 0);
    CHECK(input_log_tag_count(cold) > 0);
    CHECK_INT_EQ(missing_from(cold, warm, "cold only"), 0);
    CHECK_INT_EQ(missing_from(warm, cold, "warm only"), 0);
    input_log_free(cold);
    input_log_free(warm);
    input_log_free(ryu);
    clear_everything();
    free(stamp);
}

/* ---- what a stamp depends on, by edits of a copy of the inputs ---- */

static bool get_mtime(const char *path, FILETIME *ft)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    bool ok;
    if (h == INVALID_HANDLE_VALUE) return false;
    ok = GetFileTime(h, NULL, NULL, ft) != 0;
    CloseHandle(h);
    return ok;
}

static void set_mtime(const char *path, const FILETIME *ft)
{
    HANDLE h = CreateFileA(path, GENERIC_READ | FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(h != INVALID_HANDLE_VALUE);
    if (h == INVALID_HANDLE_VALUE) return;
    SetFileTime(h, NULL, NULL, ft);
    CloseHandle(h);
}

static void make_parent(const char *path)
{
    char *dir = util_xstrdup(path), *cut = strrchr(dir, '/');
    char *back = strrchr(dir, '\\');
    if (back && (!cut || back > cut)) cut = back;
    if (cut) {
        *cut = 0;
        util_mkdirs(dir);
    }
    free(dir);
}

static void copy_one(const char *from_root, const char *to_root, const char *rel)
{
    char *a = util_path_join(from_root, rel), *b = util_path_join(to_root, rel);
    make_parent(b);
    CHECK(CopyFileA(a, b, FALSE) != 0);
    free(a);
    free(b);
}

static void copy_glob(const char *from_root, const char *to_root, const char *dir, const char *pattern)
{
    char *from = util_path_join(from_root, dir);
    StrList names = util_list_dir(from, pattern);
    for (size_t i = 0; i < names.n; i++) {
        char *rel = util_path_join(dir, names.v[i]);
        copy_one(from_root, to_root, rel);
        free(rel);
    }
    strlist_free(&names);
    free(from);
}

/* The inputs the builds of Ryu and Strider read: the sources the repo index scans, the two data files, the overrides. */
static void copy_inputs(const char *to_root)
{
    copy_glob(test_root(), to_root, "src", "*.c");
    copy_glob(test_root(), to_root, "src/dc", "*.c");
    copy_glob(test_root(), to_root, "include", "*.h");
    copy_one(test_root(), to_root, "ports/build-dist/disc/PL00_DAT.BIN");
    copy_one(test_root(), to_root, "ports/build-dist/disc/PL05_DAT.BIN");
    copy_one(test_root(), to_root, "tools/move_editor/move_overrides/char_00.json");
    copy_one(test_root(), to_root, "tools/move_editor/move_overrides/char_05.json");
}

/* One edit of a file of the copy: the first from becomes to; undo puts the old text and the old time back. */
typedef struct {
    char *path, *old_text;
    FILETIME old_time;
} FileEdit;

static FileEdit edit_file(const char *root, const char *rel, const char *from, const char *to)
{
    FileEdit e = {0};
    char *at, *text;
    StrBuf sb;
    e.path = util_path_join(root, rel);
    e.old_text = util_read_text(e.path);
    CHECK(e.old_text != NULL);
    CHECK(get_mtime(e.path, &e.old_time));
    if (!e.old_text) return e;
    at = strstr(e.old_text, from);
    CHECK(at != NULL);
    if (!at) return e;
    sb_init(&sb);
    sb_printf(&sb, "%.*s%s%s", (int)(at - e.old_text), e.old_text, to, at + strlen(from));
    text = sb_take(&sb);
    write_file(e.path, text);
    bump_time(e.path, 2); /* a rewrite is a change even when the clock has not moved */
    free(text);
    return e;
}

static void undo_edit(FileEdit *e)
{
    if (e->old_text) {
        write_file(e->path, e->old_text);
        set_mtime(e->path, &e->old_time);
    }
    free(e->old_text);
    free(e->path);
    memset(e, 0, sizeof *e);
}

static bool ends_with_icase(const char *s, const char *tail)
{
    size_t n = strlen(s), t = strlen(tail);
    return n >= t && !_stricmp(s + n - t, tail);
}

static bool log_has_file(const InputLog *log, const char *tail)
{
    for (size_t i = 0; i < input_log_file_count(log); i++)
        if (ends_with_icase(input_log_file_at(log, i), tail)) return true;
    return false;
}

static bool log_has_value(const InputLog *log, const char *name)
{
    for (size_t i = 0; i < input_log_value_count(log); i++) {
        const char *dom, *key, *val;
        input_log_value_at(log, i, &dom, &key, &val);
        if (ends_with_icase(key, name) && key[strlen(key) - strlen(name) - 1] == '|') return true;
    }
    return false;
}

/* Every file of the log is under root and exists in the copy: the build read the copy and the copy was complete. */
static void check_log_inside(const InputLog *log, const char *root)
{
    char *norm = input_log_normalize(root);
    size_t n = strlen(norm), outside = 0, missing = 0;
    for (size_t i = 0; i < input_log_file_count(log); i++) {
        const char *p = input_log_file_at(log, i);
        long long size;
        unsigned long long time;
        if (_strnicmp(p, norm, n)) outside++;
        input_log_file_state(p, &size, &time);
        if (size == -1) missing++;
    }
    CHECK_INT_EQ(outside, 0);
    CHECK_INT_EQ(missing, 0);
    free(norm);
}

static void check_currents(const char *s00, const char *s05, bool want00, bool want05, const char *what)
{
    bool c00 = gen_stamp_current(s00), c05 = gen_stamp_current(s05);
    if (c00 != want00 || c05 != want05)
        printf("input_log: %s: Ryu current %d (want %d), Strider current %d (want %d)\n", what, c00, want00, c05, want05);
    CHECK(c00 == want00);
    CHECK(c05 == want05);
}

static void test_dependencies(void)
{
    char *root = tmp_path("copy"), *s00 = tmp_path("copy_00.stamp"), *s05 = tmp_path("copy_05.stamp");
    char *tagged = util_path_join(root, "src/zz_tag_test.c");
    InputLog *ryu = input_log_new(), *strider = input_log_new();
    remove(tagged);
    copy_inputs(root);
    remove(s00);
    remove(s05);
    CHECK(run_cold_child(root, 0x00, s00));
    CHECK(run_cold_child(root, 0x05, s05));
    CHECK(gen_stamp_read(s00, ryu));
    CHECK(gen_stamp_read(s05, strider));
    check_log_inside(ryu, root);
    check_log_inside(strider, root);
    printf("input_log: copy: Ryu F%zu D%zu T%zu V%zu, Strider F%zu D%zu T%zu V%zu\n", input_log_file_count(ryu),
           input_log_dir_count(ryu), input_log_tag_count(ryu), input_log_value_count(ryu), input_log_file_count(strider),
           input_log_dir_count(strider), input_log_tag_count(strider), input_log_value_count(strider));

    /* Ryu's page does not read the files of Strider; Strider's reads its own. */
    CHECK(!log_has_file(ryu, "/src/s_pl05.c"));
    CHECK(!log_has_file(ryu, "/include/pl05_def.h"));
    CHECK(log_has_file(ryu, "/src/s_pl00.c"));
    CHECK(log_has_file(strider, "/src/s_pl05.c"));
    CHECK(log_has_file(strider, "/include/pl05_def.h"));
    CHECK(!log_has_file(strider, "/src/s_pl00.c"));
    CHECK(log_has_value(ryu, "pl_jump_move") && log_has_value(strider, "pl_jump_move"));
    CHECK(!log_has_value(ryu, "pl_smoke_set2") && log_has_value(strider, "pl_smoke_set2"));
    check_currents(s00, s05, true, true, "untouched copy");

    { /* a value of Strider's own file, out of the reach of every name the logs hold: only Strider's stamp changes */
        FileEdit e = edit_file(root, "src/s_pl05.c", "pl_w->timer1 = 8 ;", "pl_w->timer1 = 9 ;");
        check_currents(s00, s05, true, false, "a value of s_pl05.c");
        undo_edit(&e);
        check_currents(s00, s05, true, true, "s_pl05.c restored");
    }
    { /* a value of a shared function the logs hold a name of: the answers of the index do not change, so no stamp does */
        FileEdit e = edit_file(root, "src/pl_sub.c", "pl_w->jump_move_flag = 1 ;", "pl_w->jump_move_flag = 2 ;");
        check_currents(s00, s05, true, true, "a value of pl_jump_move");
        undo_edit(&e);
        check_currents(s00, s05, true, true, "pl_jump_move restored");
    }
    { /* what a name reaches changes: every stamp that holds that name changes (only Strider's holds pl_smoke_set2) */
        FileEdit e = edit_file(root, "src/pl_sub.c", "if( Sys->game_timer0 % no ) return ;",
                           "if( Sys->game_timer0 % no ) return ;\n\tpl_stand_ret( pl_w ) ;");
        check_currents(s00, s05, true, false, "pl_smoke_set2 reaches more");
        undo_edit(&e);
        check_currents(s00, s05, true, true, "pl_smoke_set2 restored");
    }
    { /* the same for a name both stamps hold */
        FileEdit e = edit_file(root, "src/pl_sub.c", "pl_w->jump_move_flag = 1 ;",
                           "pl_w->jump_move_flag = 1 ;\n\tpl_stand_ret( pl_w ) ;");
        check_currents(s00, s05, false, false, "pl_jump_move reaches more");
        undo_edit(&e);
        check_currents(s00, s05, true, true, "pl_jump_move restored");
    }
    { /* a new file with the tag of one character changes the tag entry of that character only */
        write_file(tagged, "/* PL05_L: a table of Strider */\n");
        check_currents(s00, s05, true, false, "a new file with PL05_L");
        write_file(tagged, "/* PL00_L: a table of Ryu */\n");
        check_currents(s00, s05, false, true, "a new file with PL00_L");
        write_file(tagged, "/* pl05_l in lower case counts as well */\n");
        check_currents(s00, s05, true, false, "a new file with pl05_l");
        write_file(tagged, "/* a file of nobody */\n");
        check_currents(s00, s05, true, true, "a new file with no tag");
        remove(tagged);
        check_currents(s00, s05, true, true, "the new file removed");
    }
    { /* the tag put into a file that is there already (pl_sub.c is in no log, its text is not read by either build) */
        FileEdit e = edit_file(root, "src/pl_sub.c", "pl_w->jump_move_flag = 1 ;", "pl_w->jump_move_flag = 1 ; /* PL05_L */");
        check_currents(s00, s05, true, false, "PL05_L written into pl_sub.c");
        undo_edit(&e);
        check_currents(s00, s05, true, true, "pl_sub.c restored");
    }
    input_log_free(ryu);
    input_log_free(strider);
    free(tagged);
    free(s05);
    free(s00);
    free(root);
}

void suite_input_log(void)
{
    const char *cold_spec = getenv(COLD_ENV);
    if (cold_spec && *cold_spec) { /* the child of cold_versus_warm */
        cold_child_main(cold_spec);
        return;
    }
    test_normalised_dedup();
    test_stack_and_inactive();
    test_util_hooks();
    test_stamp_files();
    test_stamp_dir();
    cold_versus_warm(0x05);
    cold_versus_warm(0x22);
    test_dependencies();
}
