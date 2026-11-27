/* Tests of util. Expected values come from running Python 3, not from memory. */
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "test.h"
#include "util.h"

void suite_util(void);

/* ---- helpers ---- */

static jmp_buf die_jmp;
static char die_msg[256];

static void on_die(const char *msg)
{
    snprintf(die_msg, sizeof die_msg, "%s", msg);
    longjmp(die_jmp, 1);
}

/* Evaluate expr and check that it calls util_die. */
#define DIES(expr)                       \
    do {                                 \
        volatile int died_ = 0;          \
        util_die_hook = on_die;          \
        if (setjmp(die_jmp) == 0) {      \
            (void)(expr);                \
        } else {                         \
            died_ = 1;                   \
        }                                \
        util_die_hook = NULL;            \
        test_check(__FILE__, __LINE__, died_, "dies: " #expr); \
    } while (0)

typedef struct {
    HANDLE hook_set, resume;
    bool started_clear, kept_worker_hook;
} DieHookThread;

static void on_worker_die(const char *msg)
{
    (void)msg;
    abort();
}

static DWORD WINAPI check_worker_hook(LPVOID data)
{
    DieHookThread *worker = data;
    worker->started_clear = util_die_hook == NULL;
    util_die_hook = on_worker_die;
    if (!SetEvent(worker->hook_set) || WaitForSingleObject(worker->resume, 5000) != WAIT_OBJECT_0)
        return 1;
    worker->kept_worker_hook = util_die_hook == on_worker_die;
    util_die_hook = NULL;
    return 0;
}

static void test_die_hook_thread(void)
{
    DieHookThread worker = {0};
    worker.hook_set = CreateEventW(NULL, FALSE, FALSE, NULL);
    worker.resume = CreateEventW(NULL, FALSE, FALSE, NULL);
    CHECK(worker.hook_set && worker.resume);
    if (worker.hook_set && worker.resume) {
        util_die_hook = on_die;
        HANDLE thread = CreateThread(NULL, 0, check_worker_hook, &worker, 0, NULL);
        CHECK(thread);
        if (thread) {
            CHECK(WaitForSingleObject(worker.hook_set, 5000) == WAIT_OBJECT_0);
            CHECK(util_die_hook == on_die);
            util_die_hook = on_die;
            CHECK(SetEvent(worker.resume));
            CHECK(WaitForSingleObject(thread, INFINITE) == WAIT_OBJECT_0);
            DWORD result = 1;
            CHECK(GetExitCodeThread(thread, &result) && result == 0);
            CHECK(worker.started_clear);
            CHECK(worker.kept_worker_hook);
            CHECK(util_die_hook == on_die);
            CloseHandle(thread);
        }
        util_die_hook = NULL;
    }
    if (worker.resume) CloseHandle(worker.resume);
    if (worker.hook_set) CloseHandle(worker.hook_set);
}

/* Check a StrList against an expected array. */
static void check_list(const char *file, int line, const StrList *l, const char *const *want, size_t n)
{
    test_check_int(file, line, (int64_t)l->n, (int64_t)n, "list length", "expected length");
    for (size_t i = 0; i < n && i < l->n; i++) test_check_str(file, line, l->v[i], want[i], "item", "expected item");
}
#define CHECK_LIST(list, ...)                                          \
    do {                                                               \
        static const char *const want_[] = {__VA_ARGS__};              \
        check_list(__FILE__, __LINE__, &(list), want_, sizeof want_ / sizeof want_[0]); \
    } while (0)
#define CHECK_LIST_EMPTY(list) CHECK_INT_EQ((list).n, 0)

/* Check a malloc'ed string and free it. */
static void check_free(const char *file, int line, char *got, const char *want)
{
    test_check_str(file, line, got, want, "result", "expected");
    free(got);
}
#define CHECK_FREE(got, want) check_free(__FILE__, __LINE__, (got), (want))

/* ---- memory, StrBuf, VEC, StrList ---- */

static void test_memory(void)
{
    char *p = util_xmalloc(0);
    CHECK(p != NULL);
    p = util_xrealloc(p, 100);
    memset(p, 'x', 100);
    free(p);
    int *z = util_xcalloc(4, sizeof *z);
    CHECK_INT_EQ(z[0] + z[3], 0);
    free(z);
    CHECK_FREE(util_xstrdup("abc"), "abc");
    CHECK_FREE(util_xstrndup("abcdef", 3), "abc");
    CHECK_FREE(util_xstrndup("", 0), "");
    DIES(util_die("boom %d", 1));
    CHECK_STR_EQ(die_msg, "boom 1");
}

static void test_strbuf(void)
{
    StrBuf sb;
    sb_init(&sb);
    CHECK_STR_EQ(sb.s, "");
    CHECK_INT_EQ(sb.len, 0);
    sb_putc(&sb, 'a');
    sb_puts(&sb, "bcd");
    sb_putn(&sb, "efgh", 2);
    CHECK_STR_EQ(sb.s, "abcdef");
    CHECK_INT_EQ(sb.len, 6);
    sb_printf(&sb, "|%5d|%-5s|%05x|%lld|%zu|%.2f|%.2f", 42, "ab", 255, 9223372036854775807LL, (size_t)7, 0.125, 2.675);
    CHECK_STR_EQ(sb.s, "abcdef|   42|ab   |000ff|9223372036854775807|7|0.12|2.67");
    sb_clear(&sb);
    CHECK_STR_EQ(sb.s, "");
    for (int i = 0; i < 10000; i++) sb_putc(&sb, (char)('a' + i % 26));
    CHECK_INT_EQ(sb.len, 10000);
    CHECK_INT_EQ(strlen(sb.s), 10000);
    sb_clear(&sb);
    {
        char longer[300];
        memset(longer, 'q', sizeof longer - 1);
        longer[sizeof longer - 1] = '\0';
        sb_printf(&sb, "<%s>", longer);
        CHECK_INT_EQ(sb.len, 301);
        CHECK(sb.s[0] == '<' && sb.s[300] == '>' && sb.s[301] == '\0');
    }
    sb_puts(&sb, "tail");
    {
        char *taken = sb_take(&sb);
        CHECK_INT_EQ(strlen(taken), 305);
        free(taken);
    }
    CHECK(sb.s == NULL);
    CHECK_INT_EQ(sb.len, 0);
    CHECK_INT_EQ(sb.cap, 0);
    sb_clear(&sb);
    CHECK(sb.s == NULL);
    sb_puts(&sb, "again");
    CHECK_STR_EQ(sb.s, "again");
    sb_free(&sb);
    CHECK(sb.s == NULL);
    {
        StrBuf none = {0};
        char *empty = sb_take(&none);
        CHECK(empty != NULL);
        CHECK_STR_EQ(empty, "");
        CHECK(none.s == NULL);
        free(empty);
    }
}

static void test_vec_strlist(void)
{
    VEC(int) v = {0};
    for (int i = 0; i < 100; i++) VEC_PUSH(&v, i * 3);
    CHECK_INT_EQ(v.n, 100);
    CHECK_INT_EQ(v.v[0], 0);
    CHECK_INT_EQ(v.v[99], 297);
    CHECK(v.cap >= 100);
    VEC_FREE(&v);
    CHECK(v.v == NULL);
    CHECK_INT_EQ(v.n, 0);

    StrList l = {0};
    char *j = strlist_join(&l, ", ");
    CHECK_FREE(j, "");
    strlist_push(&l, "one");
    strlist_push_n(&l, "twelve", 3);
    strlist_push(&l, "");
    CHECK_LIST(l, "one", "twe", "");
    CHECK_FREE(strlist_join(&l, ", "), "one, twe, ");
    CHECK_FREE(strlist_join(&l, ""), "onetwe");
    strlist_free(&l);
    CHECK_INT_EQ(l.n, 0);
    CHECK(l.v == NULL);
}

/* ---- StrMap ---- */

static void check_keys(const StrMap *m, const char *const *want, size_t n)
{
    size_t it = 0, i = 0;
    const char *k;
    SmapVal v;
    while (smap_next(m, &it, &k, &v)) {
        if (i < n) CHECK_STR_EQ(k, want[i]);
        i++;
    }
    CHECK_INT_EQ(i, n);
    CHECK_INT_EQ(smap_len(m), n);
}

static void test_strmap(void)
{
    StrMap m;
    SmapVal v;
    int marker = 0;
    smap_init(&m);
    CHECK_INT_EQ(smap_len(&m), 0);
    CHECK(!smap_get(&m, "a", &v));
    CHECK(!smap_del(&m, "a"));
    smap_set(&m, "a", smap_val_i(1));
    smap_set(&m, "b", smap_val_i(2));
    smap_set(&m, "c", smap_val_i(3));
    /* Python: d = {a:1, b:2, c:3}; d[a] = 9 keeps the place; del d[b]; d[b] = 4 goes last. */
    smap_set(&m, "a", smap_val_i(9));
    {
        static const char *const want[] = {"a", "b", "c"};
        check_keys(&m, want, 3);
    }
    CHECK(smap_get(&m, "a", &v));
    CHECK_INT_EQ(v.i, 9);
    CHECK(smap_get(&m, "c", NULL));
    CHECK(smap_del(&m, "b"));
    CHECK(!smap_del(&m, "b"));
    CHECK(!smap_get(&m, "b", &v));
    {
        static const char *const want[] = {"a", "c"};
        check_keys(&m, want, 2);
    }
    smap_set(&m, "b", smap_val_i(4));
    {
        static const char *const want[] = {"a", "c", "b"};
        check_keys(&m, want, 3);
    }
    /* A copy keeps the order and is independent. */
    {
        StrMap c;
        smap_copy(&c, &m);
        smap_set(&c, "a", smap_val_i(100));
        smap_del(&c, "c");
        CHECK(smap_get(&m, "a", &v));
        CHECK_INT_EQ(v.i, 9);
        CHECK(smap_get(&m, "c", NULL));
        {
            static const char *const want[] = {"a", "b"};
            check_keys(&c, want, 2);
        }
        smap_free(&c);
    }
    /* A pointer value. */
    smap_set(&m, "ptr", smap_val_p(&marker));
    CHECK(smap_get(&m, "ptr", &v));
    CHECK(v.p == &marker);
    /* Many keys, deletes and re-adds, with the order checked against the rules. */
    smap_free(&m);
    smap_init(&m);
    for (int i = 0; i < 2000; i++) {
        char key[16];
        snprintf(key, sizeof key, "k%d", i);
        smap_set(&m, key, smap_val_i(i));
    }
    for (int i = 0; i < 2000; i += 2) {
        char key[16];
        snprintf(key, sizeof key, "k%d", i);
        CHECK(smap_del(&m, key));
    }
    CHECK_INT_EQ(smap_len(&m), 1000);
    for (int i = 0; i < 400; i += 4) {
        char key[16];
        snprintf(key, sizeof key, "k%d", i);
        smap_set(&m, key, smap_val_i(-i));
    }
    {
        size_t it = 0;
        const char *k;
        int expect_odd = 1, readded = 0, bad = 0;
        while (smap_next(&m, &it, &k, &v)) {
            int n = atoi(k + 1);
            if (n % 2) {
                if (n != expect_odd || v.i != n) bad++;
                expect_odd += 2;
            } else {
                if (readded * 4 != n || v.i != -n) bad++;
                readded++;
            }
        }
        CHECK_INT_EQ(bad, 0);
        CHECK_INT_EQ(expect_odd, 2001);
        CHECK_INT_EQ(readded, 100);
        CHECK_INT_EQ(smap_len(&m), 1100);
    }
    smap_free(&m);
    CHECK_INT_EQ(smap_len(&m), 0);
}

/* ---- files ---- */

static void test_files(void)
{
    char *dir = util_path_join(test_tmp(), "util_test");
    char *f, *text;
    unsigned char *bytes;
    size_t n;
    StrList l;
    CHECK(util_mkdirs(dir));
    CHECK(util_mkdirs(dir)); /* again: already there */
    CHECK(util_file_exists(dir));

    f = util_path_join(dir, "t.txt");
    CHECK(util_write_text(f, "a\nb\n"));
    bytes = util_read_bytes(f, &n);
    CHECK(bytes != NULL);
    CHECK_INT_EQ(n, 6);
    CHECK_MEM_EQ(bytes, "a\r\nb\r\n", 6);
    CHECK_INT_EQ(bytes[n], 0);
    free(bytes);
    CHECK(util_write_text(f, "x\r\ny"));
    bytes = util_read_bytes(f, &n);
    CHECK_INT_EQ(n, 5);
    CHECK_MEM_EQ(bytes, "x\r\r\ny", 5);
    free(bytes);
    CHECK(util_write_bytes(f, "a\r\nb\rc\n\r\nd", 10));
    bytes = util_read_bytes(f, &n);
    CHECK_INT_EQ(n, 10);
    CHECK_MEM_EQ(bytes, "a\r\nb\rc\n\r\nd", 10);
    free(bytes);
    text = util_read_text(f);
    CHECK_STR_EQ(text, "a\nb\nc\n\nd");
    free(text);
    CHECK(util_write_bytes(f, "", 0));
    bytes = util_read_bytes(f, &n);
    CHECK(bytes != NULL);
    CHECK_INT_EQ(n, 0);
    free(bytes);
    text = util_read_text(f);
    CHECK_STR_EQ(text, "");
    free(text);
    CHECK(util_file_exists(f));
    free(f);

    f = util_path_join(dir, "no_such_file.txt");
    CHECK(!util_file_exists(f));
    CHECK(util_read_text(f) == NULL);
    CHECK(util_read_bytes(f, &n) == NULL);
    free(f);

    {
        static const char *const names[] = {"shl03_01.c", "shl03_02.c", "shl04_01.c", "PL00_DAT.BIN", "PL1a_DAT.BIN",
                                            "pl1b_dat.bin", "PL000_DAT.BIN", "PLXX.txt", "Shl03_AA.C"};
        for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
            f = util_path_join(dir, names[i]);
            CHECK(util_write_text(f, "x"));
            free(f);
        }
        f = util_path_join(dir, "shl03_dir.c");
        CHECK(util_mkdirs(f));
        free(f);
    }
    /* What Python's Path.glob gives on Windows for the same files (case-insensitive, sorted, directories included). */
    l = util_list_dir(dir, "shl03_*.c");
    CHECK_LIST(l, "Shl03_AA.C", "shl03_01.c", "shl03_02.c", "shl03_dir.c");
    strlist_free(&l);
    l = util_list_dir(dir, "PL??_DAT.BIN");
    CHECK_LIST(l, "PL00_DAT.BIN", "PL1a_DAT.BIN", "pl1b_dat.bin");
    strlist_free(&l);
    l = util_list_dir(dir, "*.BIN");
    CHECK_LIST(l, "PL000_DAT.BIN", "PL00_DAT.BIN", "PL1a_DAT.BIN", "pl1b_dat.bin");
    strlist_free(&l);
    l = util_list_dir(dir, "PL*");
    CHECK_LIST(l, "PL000_DAT.BIN", "PL00_DAT.BIN", "PL1a_DAT.BIN", "PLXX.txt", "pl1b_dat.bin");
    strlist_free(&l);
    l = util_list_dir(dir, "*");
    CHECK_INT_EQ(l.n, 11); /* the nine files, the directory and t.txt */
    strlist_free(&l);
    l = util_list_dir(dir, "nothing*");
    CHECK_LIST_EMPTY(l);
    strlist_free(&l);
    f = util_path_join(dir, "missing_dir");
    l = util_list_dir(f, "*");
    CHECK_LIST_EMPTY(l);
    strlist_free(&l);
    free(f);

    CHECK_FREE(util_path_join("a", "b"), "a/b");
    CHECK_FREE(util_path_join("a/", "b"), "a/b");
    CHECK_FREE(util_path_join("a\\", "b"), "a\\b");
    CHECK_FREE(util_path_join("", "b"), "b");
    CHECK_FREE(util_path_join("a", ""), "a");
    CHECK_FREE(util_path_join("a", "/x"), "/x");
    CHECK_FREE(util_path_join("a", "C:/x"), "C:/x");
    CHECK_FREE(util_path_join("a/b", "c/d.txt"), "a/b/c/d.txt");
    free(dir);
}

/* ---- Python integers ---- */

static const struct { const char *s; int base; int ok; long long v; } int_cases[] = {
    {"010", 0, 0, 0},
    {"0x1F", 0, 1, 31LL},
    {"\x20" "\x2d" "0b101\x20" "", 0, 1, -5LL},
    {"1\x5f" "000", 0, 1, 1000LL},
    {"1\x5f" "\x5f" "0", 0, 0, 0},
    {"010", 10, 1, 10LL},
    {"0", 0, 1, 0LL},
    {"00", 0, 1, 0LL},
    {"0\x5f" "0", 0, 1, 0LL},
    {"0\x5f" "7", 0, 0, 0},
    {"\x2d" "0", 0, 1, 0LL},
    {"0o17", 0, 1, 15LL},
    {"0O17", 0, 1, 15LL},
    {"0B11", 0, 1, 3LL},
    {"0X\x5f" "ff", 0, 1, 255LL},
    {"0x", 0, 0, 0},
    {"0x\x5f" "", 0, 0, 0},
    {"0x\x5f" "\x5f" "1", 0, 0, 0},
    {"\x5f" "1", 0, 0, 0},
    {"1\x5f" "", 0, 0, 0},
    {"", 0, 0, 0},
    {"\x20" "\x20" "", 0, 0, 0},
    {"\x2b" "5", 0, 1, 5LL},
    {"\x2d" "", 0, 0, 0},
    {"\x2d" "\x20" "1", 0, 0, 0},
    {"1\x20" "2", 0, 0, 0},
    {"0b2", 0, 0, 0},
    {"0o8", 0, 0, 0},
    {"12a", 0, 0, 0},
    {"ff", 16, 1, 255LL},
    {"0xff", 16, 1, 255LL},
    {"0XFF", 16, 1, 255LL},
    {"\x2d" "0xff", 16, 1, -255LL},
    {"0b1", 16, 1, 177LL},
    {"0o7", 16, 0, 0},
    {"fg", 16, 0, 0},
    {"007", 10, 1, 7LL},
    {"0x10", 10, 0, 0},
    {"1\x5f" "0", 10, 1, 10LL},
    {"9223372036854775807", 10, 1, 9223372036854775807LL},
    {"\x2d" "9223372036854775808", 10, 1, (-9223372036854775807LL - 1)},
    {"\x2d" "0x8000000000000000", 0, 1, (-9223372036854775807LL - 1)},
    {"0x7fffffffffffffff", 0, 1, 9223372036854775807LL},
    {"\x09" "\x0a" "12\x1f" "", 10, 0, 0},
    {"\x1c" "7", 0, 0, 0},
    {"z", 36, 1, 35LL},
    {"Z", 36, 1, 35LL},
    {"10", 2, 1, 2LL},
    {"0b10", 2, 1, 2LL},
    {"0o10", 8, 1, 8LL},
    {"0x10", 8, 0, 0},
    {"\x2d" "\x2d" "1", 0, 0, 0},
    {"\x2b" "\x2d" "1", 0, 0, 0},
    {"1e3", 0, 0, 0},
    {"1\x2e" "0", 0, 0, 0},
    {"0\x5f" "", 0, 0, 0},
    {"00\x5f" "0", 0, 1, 0LL},
    {"0x0\x5f" "f", 0, 1, 15LL},
    {"0b\x5f" "1", 0, 1, 1LL},
    {"1\x5f" "2\x5f" "3", 10, 1, 123LL},
};

static void test_py_int(void)
{
    for (size_t i = 0; i < sizeof int_cases / sizeof int_cases[0]; i++) {
        int64_t v = 12345;
        bool ok = util_py_int(int_cases[i].s, int_cases[i].base, &v);
        char what[96];
        snprintf(what, sizeof what, "int(case %zu, base %d)", i, int_cases[i].base);
        test_check(__FILE__, __LINE__, ok == (bool)int_cases[i].ok, what);
        if (ok && int_cases[i].ok) test_check_int(__FILE__, __LINE__, v, int_cases[i].v, what, "expected");
    }
    DIES(util_py_int("9223372036854775808", 10, &(int64_t){0}));
    DIES(util_py_int("-9223372036854775809", 10, &(int64_t){0}));
    DIES(util_py_int("0x10000000000000000", 0, &(int64_t){0}));
    DIES(util_py_int("1", 1, &(int64_t){0}));
}

static void test_py_arith(void)
{
    CHECK_INT_EQ(util_py_floordiv(-7LL, 2), -4LL);
    CHECK_INT_EQ(util_py_mod(-7LL, 2), 1LL);
    CHECK_INT_EQ(util_py_floordiv(7LL, -2), -4LL);
    CHECK_INT_EQ(util_py_mod(7LL, -2), -1LL);
    CHECK_INT_EQ(util_py_floordiv(-7LL, -2), 3LL);
    CHECK_INT_EQ(util_py_mod(-7LL, -2), -1LL);
    CHECK_INT_EQ(util_py_floordiv(7LL, 2), 3LL);
    CHECK_INT_EQ(util_py_mod(7LL, 2), 1LL);
    CHECK_INT_EQ(util_py_floordiv(6LL, 3), 2LL);
    CHECK_INT_EQ(util_py_mod(6LL, 3), 0LL);
    CHECK_INT_EQ(util_py_floordiv(-6LL, 3), -2LL);
    CHECK_INT_EQ(util_py_mod(-6LL, 3), 0LL);
    CHECK_INT_EQ(util_py_floordiv(0LL, 5), 0LL);
    CHECK_INT_EQ(util_py_mod(0LL, 5), 0LL);
    CHECK_INT_EQ(util_py_floordiv(5LL, -1), -5LL);
    CHECK_INT_EQ(util_py_mod(5LL, -1), 0LL);
    CHECK_INT_EQ(util_py_floordiv(-5LL, -1), 5LL);
    CHECK_INT_EQ(util_py_mod(-5LL, -1), 0LL);
    CHECK_INT_EQ(util_py_floordiv(1LL, 3), 0LL);
    CHECK_INT_EQ(util_py_mod(1LL, 3), 1LL);
    CHECK_INT_EQ(util_py_floordiv(-1LL, 3), -1LL);
    CHECK_INT_EQ(util_py_mod(-1LL, 3), 2LL);
    CHECK_INT_EQ(util_py_floordiv(9223372036854775807LL, -1), -9223372036854775807LL);
    CHECK_INT_EQ(util_py_mod(9223372036854775807LL, -1), 0LL);
    CHECK_INT_EQ(util_py_floordiv(-9223372036854775807LL, -1), 9223372036854775807LL);
    CHECK_INT_EQ(util_py_mod(-9223372036854775807LL, -1), 0LL);
    CHECK_INT_EQ(util_py_floordiv(INT64_MIN, 3), -3074457345618258603LL);
    CHECK_INT_EQ(util_py_mod(INT64_MIN, 3), 1LL);
    CHECK_INT_EQ(util_py_floordiv(INT64_MIN, 7), -1317624576693539402LL);
    CHECK_INT_EQ(util_py_mod(INT64_MIN, 7), 6LL);
    CHECK_INT_EQ(util_py_floordiv(9223372036854775807LL, 2), 4611686018427387903LL);
    CHECK_INT_EQ(util_py_mod(9223372036854775807LL, 2), 1LL);
    CHECK_INT_EQ(util_shr(5LL, 1), 2LL);
    CHECK_INT_EQ(util_shr(-5LL, 1), -3LL);
    CHECK_INT_EQ(util_shr(-1LL, 70), -1LL);
    CHECK_INT_EQ(util_shr(1LL, 70), 0LL);
    CHECK_INT_EQ(util_shr(INT64_MIN, 63), -1LL);
    CHECK_INT_EQ(util_shr(9223372036854775807LL, 63), 0LL);
    CHECK_INT_EQ(util_shr(0LL, 64), 0LL);
    CHECK_INT_EQ(util_shr(7LL, 0), 7LL);
    CHECK_INT_EQ(util_shr(-8LL, 2), -2LL);
    CHECK_INT_EQ(util_shr(-9LL, 2), -3LL);
    CHECK_INT_EQ(util_shl(1LL, 62), 4611686018427387904LL);
    CHECK_INT_EQ(util_shl(3LL, 2), 12LL);
    CHECK_INT_EQ(util_shl(-1LL, 62), -4611686018427387904LL);
    CHECK_INT_EQ(util_shl(-1LL, 63), INT64_MIN);
    CHECK_INT_EQ(util_shl(0LL, 100), 0LL);
    CHECK_INT_EQ(util_shl(1LL, 0), 1LL);
    CHECK_INT_EQ(util_shl(-3LL, 4), -48LL);
    CHECK_INT_EQ(util_shl(3LL, 61), 6917529027641081856LL);
    CHECK_INT_EQ(util_shl(4611686018427387903LL, 1), 9223372036854775806LL);
    DIES(util_py_floordiv(1, 0));
    DIES(util_py_mod(1, 0));
    DIES(util_py_floordiv(INT64_MIN, -1));
    DIES(util_shr(1, -1));
    DIES(util_shl(1, -1));
    DIES(util_shl(1, 63));
    DIES(util_shl(3, 62));
    DIES(util_shl(-3, 62));
    DIES(util_shl(1, 64));
    CHECK_INT_EQ(util_add(INT64_MAX - 1, 1), INT64_MAX);
    CHECK_INT_EQ(util_add(INT64_MIN + 1, -1), INT64_MIN);
    CHECK_INT_EQ(util_add(-5, 3), -2);
    DIES(util_add(INT64_MAX, 1));
    DIES(util_add(INT64_MIN, -1));
    CHECK_INT_EQ(util_sub(INT64_MIN + 1, 1), INT64_MIN);
    CHECK_INT_EQ(util_sub(0, INT64_MAX), -INT64_MAX);
    CHECK_INT_EQ(util_sub(-1, INT64_MIN), INT64_MAX);
    DIES(util_sub(INT64_MIN, 1));
    DIES(util_sub(0, INT64_MIN));
    DIES(util_sub(INT64_MAX, -1));
    CHECK_INT_EQ(util_mul(-4611686018427387904LL, 2), INT64_MIN);
    CHECK_INT_EQ(util_mul(2147483648LL, 2147483648LL), 4611686018427387904LL);
    CHECK_INT_EQ(util_mul(-3, -4), 12);
    CHECK_INT_EQ(util_mul(0, INT64_MIN), 0);
    CHECK_INT_EQ(util_mul(INT64_MAX, 1), INT64_MAX);
    CHECK_INT_EQ(util_mul(INT64_MIN, 1), INT64_MIN);
    DIES(util_mul(3037000500LL, 3037000500LL));
    DIES(util_mul(4294967296LL, 2147483648LL));
    DIES(util_mul(INT64_MIN, -1));
    DIES(util_mul(-1, INT64_MIN));
    DIES(util_mul(-4294967296LL, -2147483648LL));
    DIES(util_mul(INT64_MIN, 2));
    DIES(util_mul(-2, INT64_MAX));
}

/* ---- Python strings ---- */

static void test_py_strings(void)
{
    StrList l;
    CHECK(util_py_isspace(' ') && util_py_isspace('\t') && util_py_isspace('\n') && util_py_isspace('\r'));
    CHECK(util_py_isspace('\v') && util_py_isspace('\f'));
    CHECK(util_py_isspace(0x1c) && util_py_isspace(0x1d) && util_py_isspace(0x1e) && util_py_isspace(0x1f));
    CHECK(!util_py_isspace('a') && !util_py_isspace(0) && !util_py_isspace(0x1b) && !util_py_isspace(0x20 + 1) &&
          !util_py_isspace(0xa0));

    CHECK_FREE(util_py_strip("\x1c" "a\x1f"), "a");
    CHECK_FREE(util_py_strip("\x1c\x1d\x1e\x1f \t\n\r\v\fa b\x1f"), "a b");
    CHECK_FREE(util_py_strip("   "), "");
    CHECK_FREE(util_py_strip(""), "");
    CHECK_FREE(util_py_lstrip("  a b  "), "a b  ");
    CHECK_FREE(util_py_rstrip("  a b  "), "  a b");
    CHECK_FREE(util_py_strip_chars("xxhixx", "x"), "hi");
    CHECK_FREE(util_py_strip_chars("}{a}{", "}{"), "a");
    CHECK_FREE(util_py_strip_chars("  a  ", "x"), "  a  ");
    CHECK_FREE(util_py_strip_chars("xxx", "x"), "");
    CHECK_FREE(util_py_lstrip_chars("xxa", "x"), "a");
    CHECK_FREE(util_py_rstrip_chars("axx", "x"), "a");
    CHECK_FREE(util_py_lstrip_chars("axx", "x"), "axx");
    CHECK_FREE(util_py_rstrip_chars("xxa", "x"), "xxa");

    l = util_py_split("a,,b", ",");
    CHECK_LIST(l, "a", "", "b");
    strlist_free(&l);
    l = util_py_split("", ",");
    CHECK_LIST(l, "");
    strlist_free(&l);
    l = util_py_split("abc", "bc");
    CHECK_LIST(l, "a", "");
    strlist_free(&l);
    l = util_py_split("a--b--", "--");
    CHECK_LIST(l, "a", "b", "");
    strlist_free(&l);
    l = util_py_split("nosep", ",");
    CHECK_LIST(l, "nosep");
    strlist_free(&l);
    DIES(util_py_split("abc", ""));

    l = util_py_split_ws(" a  b ");
    CHECK_LIST(l, "a", "b");
    strlist_free(&l);
    l = util_py_split_ws("");
    CHECK_LIST_EMPTY(l);
    strlist_free(&l);
    l = util_py_split_ws("  \x1f \t");
    CHECK_LIST_EMPTY(l);
    strlist_free(&l);
    l = util_py_split_ws("a\x1f" "b\tc\nd");
    CHECK_LIST(l, "a", "b", "c", "d");
    strlist_free(&l);

    l = util_py_splitlines("x\r\ny\rz\n", false);
    CHECK_LIST(l, "x", "y", "z");
    strlist_free(&l);
    l = util_py_splitlines("a\x1c\x1d\x1e\x1f" "b\v\fc\r\n\r\nd\n", false);
    CHECK_LIST(l, "a", "", "", "\x1f" "b", "", "c", "", "d");
    strlist_free(&l);
    l = util_py_splitlines("a\x1c\x1d\x1e\x1f" "b\v\fc\r\n\r\nd\n", true);
    CHECK_LIST(l, "a\x1c", "\x1d", "\x1e", "\x1f" "b\v", "\f", "c\r\n", "\r\n", "d\n");
    strlist_free(&l);
    l = util_py_splitlines("", false);
    CHECK_LIST_EMPTY(l);
    strlist_free(&l);
    l = util_py_splitlines("\n", false);
    CHECK_LIST(l, "");
    strlist_free(&l);
    l = util_py_splitlines("tail", true);
    CHECK_LIST(l, "tail");
    strlist_free(&l);

    CHECK(util_startswith("abc", "ab") && util_startswith("abc", "") && util_startswith("abc", "abc"));
    CHECK(!util_startswith("abc", "abcd") && !util_startswith("abc", "b") && !util_startswith("", "a"));
    CHECK(util_endswith("abc", "bc") && util_endswith("abc", "") && util_endswith("abc", "abc"));
    CHECK(!util_endswith("abc", "xabc") && !util_endswith("abc", "b") && !util_endswith("", "a"));

    CHECK_INT_EQ(util_count("ab", ""), 3);
    CHECK_INT_EQ(util_count("", ""), 1);
    CHECK_INT_EQ(util_count("aaaa", "aa"), 2);
    CHECK_INT_EQ(util_count("abcabc", "bc"), 2);
    CHECK_INT_EQ(util_count("abc", "x"), 0);

    CHECK_FREE(util_replace("abc", "", "-"), "-a-b-c-");
    CHECK_FREE(util_replace("", "", "-"), "-");
    CHECK_FREE(util_replace("aaa", "aa", "b"), "ba");
    CHECK_FREE(util_replace("a.b.c", ".", ""), "abc");
    CHECK_FREE(util_replace("abc", "x", "y"), "abc");
    CHECK_FREE(util_replace("abab", "ab", "abab"), "abababab");
}

/* ---- hashing ---- */

static void test_hash(void)
{
    CHECK(util_fnv1a64("", 0) == 0xcbf29ce484222325ULL);
    CHECK(util_fnv1a64("\x61" "", 1) == 0xaf63dc4c8601ec8cULL);
    CHECK(util_fnv1a64("\x66" "\x6f" "\x6f" "\x62" "\x61" "\x72" "", 6) == 0x85944171f73967e8ULL);
    CHECK(util_fnv1a64("\x00" "\xff" "", 2) == 0x0831c907b4ea2b60ULL);
}

void suite_util(void)
{
    test_memory();
    test_die_hook_thread();
    test_strbuf();
    test_vec_strlist();
    test_strmap();
    test_files();
    test_py_int();
    test_py_arith();
    test_py_strings();
    test_hash();
}
