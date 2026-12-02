/* Suite switch: a switch back shows what a fresh load shows. The gate of the speed work that keeps loaded characters
 * in memory: whatever a load puts on screen (app_test_dump: the character box, the Move tree and movelist rows, every
 * widget of the Character and Assists & Timers panels, the choice lists, the Action / State list, the selected state's
 * fields, the dirty and undo state) is the same text after another character was shown in between. Two cases: the
 * real data of two characters (read only), and a character whose field was saved into a scratch copy of the repo.
 *
 * Limit: both sides of a comparison run in this one process, so they share its caches (the source text of
 * load_cached_src and char_props, the per-root name maps of frame_data, the measured table). A cache that keeps stale
 * data for BOTH sides is not seen here; the cases that change a file under a cache are the tests of that cache.
 *
 * Both cases open private editors, not the shared one (app_test.h, "one editor per suite"): they need an editor that
 * starts on a chosen character and, for the second, whose repo root is a scratch copy; neither can be put back. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "app.h"
#include "app_test.h"
#include "test.h"

void suite_switch(void);

#define CHAR_A 0x05 /* the character that is left and come back to */
#define CHAR_B 0x0e /* the one shown in between */

/* On a difference the two texts go to test_tmp() (switch_<name>_1.txt and _2.txt) and the first line that differs is
 * printed, so that a failing CHECK of two whole dumps is not the only clue. Returns true when they are equal. */
static bool same_dump(const char *name, const char *a, const char *b)
{
    if (!strcmp(a, b)) return true;
    const char *pa = a, *pb = b;
    int line = 1;
    while (*pa && *pb) {
        const char *ea = strchr(pa, '\n'), *eb = strchr(pb, '\n');
        size_t na = ea ? (size_t)(ea - pa) : strlen(pa), nb = eb ? (size_t)(eb - pb) : strlen(pb);
        if (na != nb || memcmp(pa, pb, na)) break;
        pa += na + (ea != NULL);
        pb += nb + (eb != NULL);
        line++;
    }
    const char *ea = strchr(pa, '\n'), *eb = strchr(pb, '\n');
    fprintf(stderr, "switch %s: the dumps differ at line %d\n  first:  %.*s\n  second: %.*s\n", name, line,
            (int)(ea ? ea - pa : (long)strlen(pa)), pa, (int)(eb ? eb - pb : (long)strlen(pb)), pb);
    for (int k = 0; k < 2; k++) {
        char path[MAX_PATH];
        snprintf(path, sizeof path, "%s\\switch_%s_%d.txt", test_tmp(), name, k + 1);
        const char *text = k ? b : a;
        util_write_bytes(path, text, strlen(text));
    }
    return false;
}

/* What the checks compare for the shown character: the dump right after the load, and the dump with the first move
 * that has an attack row picked (which also sets the hit-data fields, see app_test_dump_picked). Both malloc'ed. */
typedef struct {
    char *loaded, *picked;
} Shown;

static Shown shown_take(App *app)
{
    Shown s = {app_test_dump(app), NULL};
    const EdMove *pick = NULL;
    for (size_t i = 0; i < app->editor_moves.n && !pick; i++)
        if (app->editor_moves.v[i].atck_no.present && app->editor_moves.v[i].row) pick = &app->editor_moves.v[i];
    CHECK(pick != NULL);
    if (pick) app_pick_editor_move(app, pick);
    app_flush_live_readout(app); /* the Live [C] vs [M] readout runs after a debounce timer: now, not in 150 ms */
    char *a = app_test_dump(app), *b = app_test_dump_picked(app);
    s.picked = util_xmalloc(strlen(a) + strlen(b) + 1);
    strcpy(s.picked, a);
    strcat(s.picked, b);
    free(a);
    free(b);
    return s;
}

static void shown_free(Shown *s)
{
    free(s->loaded);
    free(s->picked);
    s->loaded = s->picked = NULL;
}

/* The dump shows something: a load that left the panels empty would make two empty dumps equal */
static void check_shown_is_full(const Shown *s, int char_id)
{
    char id[24];
    snprintf(id, sizeof id, "char_id=%02x\n", (unsigned)char_id);
    CHECK(strstr(s->loaded, id) != NULL);
    CHECK(strstr(s->loaded, "[move tree]\nf0 |") != NULL);
    CHECK(strstr(s->loaded, "[movelist table]\nsec0 |") != NULL);
    CHECK(strstr(s->loaded, "\nwalk_fwd=") != NULL);
    CHECK(strstr(s->loaded, "[character panel widgets]\n/0 ") != NULL);
    CHECK(strstr(s->loaded, "\nalpha.move=") != NULL);
    CHECK(strstr(s->loaded, "[assists widgets]\n/0 ") != NULL);
    CHECK(strstr(s->loaded, "[timers widgets]\n") != NULL); /* a character may have no timer rows: see case 1 */
    CHECK(strstr(s->loaded, "[move choices] ") != NULL && strstr(s->loaded, "[attack choices] ") != NULL);
    CHECK(strstr(s->loaded, "state=0,0\n") != NULL);
    CHECK(strstr(s->picked, "[picked]\natck_no=") != NULL);
    CHECK(strstr(s->picked, "\nlive_cell.C.") != NULL);
    CHECK(strcmp(s->loaded, s->picked) != 0); /* the pick did change what is shown */
}

static void check_same_shown(const char *name, const Shown *a, const Shown *b)
{
    char n1[64], n2[64];
    snprintf(n1, sizeof n1, "%s_loaded", name);
    snprintf(n2, sizeof n2, "%s_picked", name);
    CHECK(same_dump(n1, a->loaded, b->loaded));
    CHECK(same_dump(n2, a->picked, b->picked));
}

/* an editor on repo_root showing char_id from its start (app_new_with_char: a real first load, no earlier character) */
static App *open_on(const char *repo_root, int char_id, int *errors)
{
    Tkc *tk = app_test_open_tk(errors);
    CHECK(tk != NULL); /* a Tk that does not start fails the suite instead of skipping its cases */
    if (!tk) return NULL;
    bool (*saved_theme)(void) = app_theme_uses_dark;
    app_theme_uses_dark = app_test_dark;
    App *app = app_new_with_char(tk, repo_root, char_id);
    app_theme_uses_dark = saved_theme;
    CHECK(app != NULL);
    return app;
}

/* the first load of A, dump; load B, load A, dump: the same text, right after the load and with a move picked. The
 * real data. */
static void test_a_switch_back_shows_what_a_load_shows(void)
{
    int errors = 0;
    App *app = open_on(test_root(), CHAR_A, &errors);
    if (!app) return;
    CHECK_INT_EQ(app->char_id, CHAR_A);
    Shown first = shown_take(app);
    check_shown_is_full(&first, CHAR_A);
    if (app_test_load_char(app, CHAR_B)) {
        Shown other = shown_take(app);
        check_shown_is_full(&other, CHAR_B);
        CHECK(strcmp(first.loaded, other.loaded) != 0); /* the dump does tell two characters apart */
        /* the timer rows are in the dump for at least one of the two (a character may have none) */
        CHECK(strstr(first.loaded, "[timers widgets]\n/0 ") != NULL || strstr(other.loaded, "[timers widgets]\n/0 ") != NULL);
        shown_free(&other);
        if (app_test_load_char(app, CHAR_A)) {
            Shown back = shown_take(app);
            check_same_shown("real", &first, &back);
            shown_free(&back);
        }
    }
    shown_free(&first);
    app_test_close(app, &errors);
}

/* ---- the scratch copy of the repo ---- */

static char scratch[MAX_PATH];

static char *join(const char *a, const char *b)
{
    char *p = util_path_join(a, b);
    for (char *s = p; *s; s++)
        if (*s == '/') *s = '\\';
    return p;
}

/* false when a file did not copy */
static bool copy_tree(const char *src, const char *dst)
{
    bool ok = true;
    util_mkdirs(dst);
    char *pat = join(src, "*");
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    free(pat);
    if (h == INVALID_HANDLE_VALUE) return false;
    do {
        if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue; /* a junction or a link is never followed */
        char *s = join(src, fd.cFileName), *d = join(dst, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            ok = copy_tree(s, d) && ok;
        } else {
            SetFileAttributesA(d, FILE_ATTRIBUTE_NORMAL);
            ok = CopyFileA(s, d, FALSE) && ok;
        }
        free(s);
        free(d);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return ok;
}

/* a folder and everything in it; a junction or a link is removed as a link and never entered */
static void remove_below(const char *dir)
{
    DWORD attr = GetFileAttributesA(dir);
    if (attr == INVALID_FILE_ATTRIBUTES) return;
    if (attr & FILE_ATTRIBUTE_REPARSE_POINT) {
        if (!RemoveDirectoryA(dir)) DeleteFileA(dir);
        return;
    }
    char *pat = join(dir, "*");
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    free(pat);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
            char *p = join(dir, fd.cFileName);
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                remove_below(p);
            } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RemoveDirectoryA(p);
            } else {
                SetFileAttributesA(p, FILE_ATTRIBUTE_NORMAL);
                DeleteFileA(p);
            }
            free(p);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryA(dir);
}

/* only a folder inside test_tmp() (the slashes of the two paths may differ) */
static void remove_tree(const char *dir)
{
    char *root = util_xstrdup(test_tmp()), *d = util_xstrdup(dir);
    for (char *s = root; *s; s++)
        if (*s == '/') *s = '\\';
    for (char *s = d; *s; s++)
        if (*s == '/') *s = '\\';
    size_t n = strlen(root);
    bool inside = strlen(d) > n + 1 && !_strnicmp(d, root, n) && d[n] == '\\';
    free(root);
    free(d);
    CHECK(inside);
    if (inside) remove_below(dir);
}

/* A fresh scratch repo, named by the process id so that two runs sharing a build directory do not meet: what a load
 * and a Save read and write (data/, src/, include/, the overrides) and the disc files of the characters the case shows
 * (the editor's first load is A, and 00 is the fallback of a failed one). One check on the whole copy. */
static void fresh_scratch(void)
{
    snprintf(scratch, sizeof scratch, "%s\\switch_root_%lu", test_tmp(), (unsigned long)GetCurrentProcessId());
    remove_tree(scratch);
    util_mkdirs(scratch);
    bool copied = true;
    static const char *const trees[] = {"data", "src", "include", "tools\\move_editor"};
    for (size_t i = 0; i < sizeof trees / sizeof trees[0]; i++) {
        char *s = join(test_root(), trees[i]), *d = join(scratch, trees[i]);
        copied = copy_tree(s, d) && copied;
        free(s);
        free(d);
    }
    static const char *const dats[] = {"PL00_DAT.BIN", "PL05_DAT.BIN", "PL0E_DAT.BIN"};
    char *ddir = join(scratch, "ports\\build-dist\\disc");
    util_mkdirs(ddir);
    for (size_t i = 0; i < sizeof dats / sizeof dats[0]; i++) {
        char *rel = join("ports\\build-dist\\disc", dats[i]);
        char *s = join(test_root(), rel), *d = join(scratch, rel);
        copied = CopyFileA(s, d, FALSE) && copied;
        free(rel);
        free(s);
        free(d);
    }
    free(ddir);
    CHECK(copied);
}

/* the Character panel's field walk_fwd, NULL (after a failed CHECK) when it is not there */
static const AppCharField *walk_field(App *app)
{
    SmapVal v;
    bool found = smap_get(&app->char_fields, "walk_fwd", &v);
    CHECK(found);
    return found ? v.p : NULL;
}

/* a field saved to the scratch repo is what the editor shows after another character and back, and what a fresh load of
 * the scratch repo shows */
static void test_a_saved_field_shows_after_a_switch_back_as_in_a_fresh_load(void)
{
    fresh_scratch();
    char saved_value[32] = "";
    Shown back = {0};
    int errors = 0;
    App *app = open_on(scratch, CHAR_A, &errors);
    if (app) {
        const AppCharField *f = walk_field(app);
        if (f) {
            int64_t old = 0;
            CHECK(util_py_int(tkc_var_get(app->tk, f->var), 10, &old));
            snprintf(saved_value, sizeof saved_value, "%lld", (long long)(old == 900 ? 904 : 900));
            tkc_var_set(app->tk, f->var, saved_value);
            app_field_commit(f->field, "enter");
            tkc_update(app->tk);
            CHECK(app->dirty_src_c);
            CHECK(app_save_all(app));
            CHECK(!app->dirty_src_c);
            f = walk_field(app);
            if (f) CHECK_STR_EQ(tkc_var_get(app->tk, f->var), saved_value);
        }
        if (*saved_value && app_test_load_char(app, CHAR_B) && app_test_load_char(app, CHAR_A)) {
            const AppCharField *g = walk_field(app);
            if (g) CHECK_STR_EQ(tkc_var_get(app->tk, g->var), saved_value);
            back = shown_take(app);
            check_shown_is_full(&back, CHAR_A);
            char want[48];
            snprintf(want, sizeof want, "\nwalk_fwd=%s\n", saved_value);
            CHECK(strstr(back.loaded, want) != NULL);
        }
        app_test_close(app, &errors);
    }
    if (back.loaded) {
        App *fresh = open_on(scratch, CHAR_A, &errors);
        if (fresh) {
            Shown now = shown_take(fresh);
            check_same_shown("saved", &back, &now);
            shown_free(&now);
            app_test_close(fresh, &errors);
        }
    }
    shown_free(&back);
    remove_tree(scratch);
}

void suite_switch(void)
{
    test_a_switch_back_shows_what_a_load_shows();
    test_a_saved_field_shows_after_a_switch_back_as_in_a_fresh_load();
}
