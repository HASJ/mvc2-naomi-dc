/* app_test_game: Test in Game (tools/move_editor/app.py:5392-5557, and _set_test_button of 1064-1070).
 *
 * app_test_in_game toggles: a press while the test game runs stops it and restores the files; otherwise it backs up
 * the installed PLXX_DAT.BIN (and, with unsaved C edits, mvc2.exe, mvc2dc.exe and each source it writes) into a
 * mvc2_test_ folder, writes the edited movelist page into the game folder, patches parts 5 to 8 of the DAT, builds a
 * temporary mvc2dc.exe when C edits are unsaved (the sources are put back at once), and launches mvc2dc.exe. A 250 ms
 * poll restores everything when the game closes. All of it runs on the Tk thread, the build included.
 *
 * Where it differs from app.py, and why:
 *   - Python exceptions are util_die here. Where app.py catches one (the page write, the restore of the page), a local
 *     recovery point catches the die; where app.py lets one out of the command (the backups, the patch, the writers,
 *     a cmake that cannot start, a failed restore copy), the die goes on to the Tk callback's error handler after the
 *     local cleanup that Python's finally and garbage collection make: the sources are restored, the private backup
 *     folder is removed and no DAT/EXE restore record is published, while the patched DAT, a built EXE and the page
 *     backup stay as they are;
 *   - a die of the source restore (Python's finally) replaces the die of the writers, as a raise in a finally does;
 *   - the page error is the library's text as is: editor_data_write_temp_ml already starts an OSError with
 *     "OSError: ", where app.py prints type(exc).__name__ itself; "Could not restore" drops that "OSError: " again;
 *   - a failed restore keeps its backup: a movelist page that cannot be written keeps test_ml_backup and leaves its
 *     "Could not restore ..." message as the status (neither the poll nor Stop writes over it), and a DAT or EXE that
 *     cannot be written tries the remaining files, keeps only the failed copies and their originals in test_backup, and
 *     still resets the Stop button/menu label before raising the die; any new press or prepare retries the pending
 *     restore first and starts no new test until recovery succeeds;
 *   - a press after the game has ended but before the poll saw it first ends that test as the poll does (restore,
 *     button, status), and starts no new test when the restore fails; app.py discards failed backups and backs up
 *     patched files on the next press instead (the user's rulings of 2026-11-28);
 *   - the launch goes through test_spawn (NULL: proc_spawn) with no hidden or no-window flags and no redirection, as
 *     Popen([exe], cwd=dist_dir): the game window is the one window the editor means to show;
 *   - the paths in messages are full Windows paths (GetFullPathName), as str() of the Python's resolved Path;
 *   - game_root (app_jobs_fields.inc) is a test seam: the DAT, the EXEs, the page, the sources and the build use it in
 *     place of repo_root when set, while the page is still rendered from repo_root; test_temp_parent replaces the
 *     system's temporary folder; with game_root set, a missing rebuild_cmake is a die ("RuntimeError: ...") and a
 *     missing test_spawn a launch failure, so a test that forgot its fake never reaches the real cmake or game;
 *   - app_stop_test_for_close is _on_close's part (app.py:5582-5589) for Task 6.2, and also closes the handle of a game
 *     that has ended; app_test_game_free does the same cleanup with no status and no Tk call but the timer's cancel,
 *     writing an error to stderr, since app_free has no callback to report it to. Both may run twice. */
#include "app.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

/* _test_backup: (bak_files, td) */
struct AppTestBackup {
    StrList orig, bak; /* the (original, backup) pairs, in order */
    char *dir;         /* the mvc2_test_ folder; NULL: not made */
};

static char *fmt(const char *f, ...) UTIL_PRINTF(1, 2);
static char *fmt(const char *f, ...)
{
    StrBuf sb;
    sb_init(&sb);
    va_list ap;
    va_start(ap, f);
    sb_vprintf(&sb, f, ap);
    va_end(ap);
    return sb_take(&sb);
}

/* ---- a local recovery point (Tk thread only) ---- */

typedef struct Catch {
    jmp_buf jump;
    char *volatile msg; /* written by catch_hook after the setjmp and read after the longjmp: volatile keeps it defined */
    void (*old_hook)(const char *);
    struct Catch *prev;
} Catch;

static Catch *catch_top;

static void catch_hook(const char *msg)
{
    Catch *c = catch_top;
    free(c->msg);
    size_t n = strlen(msg) + 1;
    c->msg = malloc(n);
    if (c->msg) memcpy(c->msg, msg, n);
    longjmp(c->jump, 1);
}

typedef void (*CaughtFn)(void *ctx);

/* fn(ctx); false when it died, with the die's text in *msg (the caller's) */
static bool run_caught(CaughtFn fn, void *ctx, char **msg)
{
    Catch c;
    memset(&c, 0, sizeof c);
    c.old_hook = util_die_hook;
    c.prev = catch_top;
    catch_top = &c;
    util_die_hook = catch_hook;
    if (setjmp(c.jump)) {
        util_die_hook = c.old_hook;
        catch_top = c.prev;
        if (msg) *msg = c.msg ? c.msg : util_xstrdup("MemoryError");
        else free(c.msg);
        return false;
    }
    fn(ctx);
    util_die_hook = c.old_hook;
    catch_top = c.prev;
    if (msg) *msg = NULL;
    return true;
}

/* ---- files ---- */

/* str(Path(p).resolve()) as far as the messages need it: the full path with backslashes; malloc'ed */
static char *full_path(const char *p)
{
    char buf[MAX_PATH * 4];
    DWORD n = GetFullPathNameA(p, (DWORD)sizeof buf, buf, NULL);
    if (!n || n >= sizeof buf) return util_replace(p, "/", "\\");
    return util_xstrdup(buf);
}

static char *game_root(const App *app)
{
    return full_path(app->game_root ? app->game_root : app->repo_root);
}

static const char *base_name(const char *p)
{
    const char *b = p;
    for (const char *s = p; *s; s++)
        if (*s == '/' || *s == '\\') b = s + 1;
    return b;
}

/* shutil.copy2: the bytes, the times and the attributes */
static void copy2(const char *src, const char *dst)
{
    if (!CopyFileA(src, dst, FALSE))
        util_die("OSError: cannot copy %s to %s: [WinError %lu]", src, dst, (unsigned long)GetLastError());
}

/* tempfile.mkdtemp(prefix="mvc2_test_") in test_temp_parent, else the system's temporary folder */
static char *make_temp_dir(const App *app)
{
    static const char alphabet[] = "abcdefghijklmnopqrstuvwxyz0123456789_";
    static unsigned counter;
    char tmp[MAX_PATH + 1];
    const char *parent = app->test_temp_parent;
    if (!parent) {
        DWORD n = GetTempPathA((DWORD)sizeof tmp, tmp);
        if (!n || n > MAX_PATH) util_die("OSError: cannot find the temporary folder");
        if (n > 3 && (tmp[n - 1] == '\\' || tmp[n - 1] == '/')) tmp[n - 1] = 0;
        parent = tmp;
    }
    for (int tries = 0; tries < 100; tries++) {
        unsigned long long x = GetTickCount64() ^ ((unsigned long long)GetCurrentProcessId() << 20) ^
                               ((unsigned long long)++counter * 0x9E3779B97F4A7C15ULL);
        char name[9];
        for (int i = 0; i < 8; i++) {
            x ^= x << 13;
            x ^= x >> 7;
            x ^= x << 17;
            name[i] = alphabet[x % (sizeof alphabet - 1)];
        }
        name[8] = 0;
        char *dir = fmt("%s\\mvc2_test_%s", parent, name);
        if (CreateDirectoryA(dir, NULL)) return dir;
        DWORD e = GetLastError();
        free(dir);
        if (e != ERROR_ALREADY_EXISTS) util_die("OSError: cannot create a folder in %s: [WinError %lu]", parent,
                                                (unsigned long)e);
    }
    util_die("FileExistsError: No usable temporary directory name found");
}

/* TemporaryDirectory.cleanup: the folder holds files only; errors are ignored */
static void remove_dir(const char *dir)
{
    if (!dir) return;
    char *pattern = fmt("%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    free(pattern);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
            char *p = fmt("%s\\%s", dir, fd.cFileName);
            SetFileAttributesA(p, FILE_ATTRIBUTE_NORMAL);
            DeleteFileA(p);
            free(p);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryA(dir);
}

static void backup_free(struct AppTestBackup *bk)
{
    if (!bk) return;
    strlist_free(&bk->orig);
    strlist_free(&bk->bak);
    free(bk->dir);
    free(bk);
}

/* the record and its folder (a TemporaryDirectory collected) */
static void backup_discard(struct AppTestBackup *bk)
{
    if (!bk) return;
    remove_dir(bk->dir);
    backup_free(bk);
}

/* ---- _prepare_temp_test_patch (app.py:5392-5475) ---- */

typedef struct {
    App *app;
    char *root, *dat_path;
    struct AppTestBackup *bk; /* owned until published */
    StrList src_orig, src_bak;
    char *page_err;
    bool build_ok;
    char *build_msg;
} Prep;

static void prep_free(Prep *p)
{
    backup_discard(p->bk);
    free(p->root);
    free(p->dat_path);
    strlist_free(&p->src_orig);
    strlist_free(&p->src_bak);
    free(p->page_err);
    free(p->build_msg);
    free(p);
}

static void die_owned(char *msg)
{
    char buf[512];
    snprintf(buf, sizeof buf, "%s", msg ? msg : "MemoryError");
    free(msg);
    util_die("%s", buf);
}

/* fn, or the local cleanup and the die passed on */
static void run_or_rethrow(Prep *p, CaughtFn fn)
{
    char *die = NULL;
    if (run_caught(fn, p, &die)) return;
    prep_free(p);
    die_owned(die);
}

/* _bak */
static void bak(Prep *p, const char *path, const char *tag)
{
    if (!util_file_exists(path)) return;
    char *dst = fmt("%s\\%s_%s", p->bk->dir, tag, base_name(path));
    copy2(path, dst);
    strlist_push(&p->bk->orig, path);
    strlist_push(&p->bk->bak, dst);
    free(dst);
}

/* _bak_src */
static void bak_src(Prep *p, const char *path)
{
    if (!util_file_exists(path)) return;
    for (size_t i = 0; i < p->src_orig.n; i++)
        if (!strcmp(p->src_orig.v[i], path)) return;
    char *dst = fmt("%s\\src_%s", p->bk->dir, base_name(path));
    copy2(path, dst);
    strlist_push(&p->src_orig, path);
    strlist_push(&p->src_bak, dst);
    free(dst);
}

static void step_dat(void *ctx)
{
    Prep *p = ctx;
    p->bk = util_xcalloc(1, sizeof *p->bk);
    p->bk->dir = make_temp_dir(p->app);
    bak(p, p->dat_path, "dat");
}

/* the training movelist page, rendered before the DAT is patched (app.py:5411-5420) */
static void step_page(void *ctx)
{
    Prep *p = ctx;
    App *app = p->app;
    if (app->test_ml_backup) {
        editor_data_backup_free(app->test_ml_backup);
        free(app->test_ml_backup);
        app->test_ml_backup = NULL;
    }
    char *dist = app->game_root ? editor_data_dist_movelist_dir(app->game_root) : NULL;
    EdMlBackup b;
    char *err = NULL;
    bool ok = editor_data_write_temp_ml(app->repo_root, app->char_id, app->char_data, app->char_catalog,
                                        &app->bounce_rules, dist, app->overrides, &b, &err);
    free(dist);
    if (ok) {
        app->test_ml_backup = util_xmalloc(sizeof *app->test_ml_backup);
        *app->test_ml_backup = b;
        free(err);
    } else {
        p->page_err = err ? err : util_xstrdup("");
    }
}

static void step_page_status(void *ctx)
{
    Prep *p = ctx;
    char *status = fmt("Test in Game: the movelist page was not updated (%s).", p->page_err);
    app_set_status(p->app, status);
    free(status);
}

static void step_patch(void *ctx)
{
    Prep *p = ctx;
    const CharSourceData *cd = p->app->char_data;
    size_t n5, n6, n7, n8;
    uint8_t *p5 = c_data_compile_char_bin(cd, &n5);
    uint8_t *p6 = c_data_compile_frame_box_bin(cd->frame_boxes.v, cd->frame_boxes.n, &n6);
    uint8_t *p7 = c_data_compile_hit_box_bin(cd->hit_boxes.v, cd->hit_boxes.n, &n7);
    uint8_t *p8 = c_data_compile_hit_data_bin(cd->hit_data.v, cd->hit_data.n, 128, &n8);
    char err[1024] = "";
    int64_t written = pl_dat_patch_pl_dat(p->dat_path, (PlSlice){p5, n5}, (PlSlice){p6, n6}, (PlSlice){p7, n7},
                                          (PlSlice){p8, n8}, NULL, err, sizeof err);
    free(p5);
    free(p6);
    free(p7);
    free(p8);
    if (written < 0) util_die("%s", err);
}

static void step_exe(void *ctx)
{
    Prep *p = ctx;
    char *exe1 = fmt("%s\\ports\\build-dist\\mvc2.exe", p->root);
    char *exe2 = fmt("%s\\ports\\build-dist\\mvc2dc.exe", p->root);
    bak(p, exe1, "exe");
    bak(p, exe2, "exe");
    free(exe1);
    free(exe2);
}

/* the try of app.py:5441-5462: the dirty sources are written, the temporary EXE is built */
static void step_sources(void *ctx)
{
    Prep *p = ctx;
    App *app = p->app;
    if (app->bounce_dirty) {
        char *path = fmt("%s\\src\\pl_bounce.c", p->root);
        bak_src(p, path);
        free(path);
        c_data_save_bounce_rules(p->root, app->bounce_rules.v, app->bounce_rules.n);
    }
    if (app->cancel_dirty) {
        char *path = fmt("%s\\src\\pl_com.c", p->root);
        bak_src(p, path);
        free(path);
        c_data_save_cancel_rules(p->root, app->cancel_rules.v, app->cancel_rules.n);
    }
    if (app->normal_whiff_dirty) {
        char *path = fmt("%s\\src\\pl_act.c", p->root);
        bak_src(p, path);
        free(path);
        c_data_save_atck_gauge_tbl(p->root, app->atck_gauge_tbl.v, app->atck_gauge_tbl.n);
    }
    for (size_t i = 0; i < app->edited_whiffs.n; i++) {
        WhiffGaugeEntry *w = app->edited_whiffs.v[i].entry;
        bak_src(p, w->file_path);
        int64_t orig_amt = w->amount;
        c_data_save_whiff_gauge_entry(w, app->edited_whiffs.v[i].amount);
        w->amount = orig_amt; /* keep the in-memory object untouched since not saved */
    }
    app_set_status(app, "Building temporary test mvc2dc.exe (bounce/whiff edits, C files will be restored)...");
    TKC(app->tk, "update", "idletasks");
    BackupGitErr err = {0};
    bool ok = false;
    char *msg = NULL;
    if (app->game_root && !app->rebuild_cmake) /* a test root never runs the real cmake */
        util_die("RuntimeError: game_root is a test root and rebuild_cmake is not set; cmake was not run");
    if (!backup_git_rebuild_pc_port(p->root, app->rebuild_cmake, &ok, &msg, &err)) {
        free(msg);
        char *text = err.type ? fmt("%s: %s", err.type, err.msg ? err.msg : "") : util_xstrdup(err.msg ? err.msg : "");
        backup_git_err_free(&err);
        util_die("%s", text);
    }
    p->build_ok = ok;
    p->build_msg = msg;
}

/* the finally of app.py:5463-5467: the sources go back at once, so they stay unsaved */
static void step_restore_sources(void *ctx)
{
    Prep *p = ctx;
    for (size_t i = 0; i < p->src_orig.n; i++)
        if (util_file_exists(p->src_bak.v[i])) copy2(p->src_bak.v[i], p->src_orig.v[i]);
}

static void publish(App *app, Prep *p)
{
    backup_discard(app->test_backup);
    app->test_backup = p->bk;
    p->bk = NULL;
}

static bool restore(App *app, bool ui, bool *failed);

static void ui_restore(void *ctx)
{
    restore(ctx, true, NULL);
}

static bool root_alive(App *app)
{
    return app->tk && TKC_TRY(app->tk, "winfo", "exists", ".") && !strcmp(tkc_result(app->tk), "1");
}

bool app_prepare_temp_test_patch(App *app, bool include_src_c, char **err)
{
    if (err) *err = NULL;
    if (!app->char_data) {
        if (err) *err = util_xstrdup("No character loaded.");
        return false;
    }
    if (app->test_backup || app->test_ml_backup) {
        bool failed = false;
        restore(app, true, &failed);
        if (failed || app->test_backup || app->test_ml_backup) {
            if (err) {
                const char *st = (app->tk && app->var_status) ? tkc_var_get(app->tk, app->var_status) : NULL;
                *err = util_xstrdup(st && st[0] ? st : "Could not restore files from the previous test.");
            }
            return false;
        }
    }
    char *root = game_root(app);
    char *dat = fmt("%s\\ports\\build-dist\\disc\\PL%02X_DAT.BIN", root, app->char_id);
    if (!util_file_exists(dat)) {
        if (err) *err = fmt("Could not find %s.", dat);
        free(dat);
        free(root);
        return false;
    }
    Prep *p = util_xcalloc(1, sizeof *p);
    p->app = app;
    p->root = root;
    p->dat_path = dat;
    run_or_rethrow(p, step_dat);

    /* the training movelist overlay shows the edited page; rendered before PLXX_DAT.BIN is patched, while the
     * installed data is still the measured reference */
    char *page_die = NULL;
    if (!run_caught(step_page, p, &page_die)) {
        free(p->page_err);
        p->page_err = page_die;
    }
    if (p->page_err) run_or_rethrow(p, step_page_status);

    run_or_rethrow(p, step_patch);

    if (include_src_c && app->dirty_src_c) {
        run_or_rethrow(p, step_exe);
        char *die = NULL, *die2 = NULL;
        bool fine = run_caught(step_sources, p, &die);
        if (!run_caught(step_restore_sources, p, &die2)) {
            free(die);
            die = die2;
            fine = false;
        }
        if (!fine) {
            prep_free(p);
            die_owned(die);
        }
        if (!p->build_ok) {
            publish(app, p);
            char *build_msg = p->build_msg;
            p->build_msg = NULL;
            prep_free(p);
            char *rdie = NULL;
            if (!run_caught(ui_restore, app, &rdie)) {
                free(build_msg);
                die_owned(rdie);
            }
            if (err) *err = fmt("Temporary build failed:\n%s", build_msg ? build_msg : "");
            free(build_msg);
            return false;
        }
    }
    publish(app, p);
    prep_free(p);
    return true;
}

/* ---- _restore_temp_test_patch (app.py:5477-5500) ---- */

/* failed (may be NULL): set when the page could not be restored; a failed copy of the DAT or an EXE keeps only the
 * failed copies and their originals in test_backup and dies with the first copy error. */
static bool restore(App *app, bool ui, bool *failed)
{
    bool ml_restored = false;
    if (app->test_ml_backup) {
        EdMlBackup *b = app->test_ml_backup;
        char *err = NULL;
        if (editor_data_restore_ml(b, &err)) {
            app->test_ml_backup = NULL;
            editor_data_backup_free(b);
            free(b);
            ml_restored = true;
        } else {
            const char *exc = err ? err : "";
            if (util_startswith(exc, "OSError: ")) exc += strlen("OSError: ");
            char *status = fmt("Could not restore %s: %s", b->path, exc);
            if (ui) app_set_status(app, status);
            else fprintf(stderr, "error: %s\n", status);
            free(status);
            if (failed) *failed = true;
        }
        free(err);
    }
    if (!app->test_backup) return ml_restored;
    struct AppTestBackup *bk = app->test_backup;
    char *fail = NULL;
    size_t keep = 0;
    for (size_t i = 0; i < bk->orig.n; i++) {
        bool ok = !util_file_exists(bk->bak.v[i]);
        if (!ok) {
            ok = CopyFileA(bk->bak.v[i], bk->orig.v[i], FALSE) != 0;
            if (ok) {
                SetFileAttributesA(bk->bak.v[i], FILE_ATTRIBUTE_NORMAL);
                DeleteFileA(bk->bak.v[i]);
            } else if (!fail) {
                fail = fmt("OSError: cannot copy %s to %s: [WinError %lu]", bk->bak.v[i], bk->orig.v[i],
                           (unsigned long)GetLastError());
            }
        }
        if (ok) {
            free(bk->orig.v[i]);
            free(bk->bak.v[i]);
        } else {
            bk->orig.v[keep] = bk->orig.v[i];
            bk->bak.v[keep] = bk->bak.v[i];
            keep++;
        }
    }
    bk->orig.n = keep;
    bk->bak.n = keep;
    if (keep == 0) {
        app->test_backup = NULL;
        backup_discard(bk);
    }
    if (fail) die_owned(fail);
    return true;
}

bool app_restore_temp_test_patch(App *app)
{
    return restore(app, true, NULL);
}

/* ---- test_in_game (app.py:5502-5544) and its poll (5546-5556) ---- */

/* _set_test_button (app.py:1064-1070) */
static void set_test_button(App *app, bool running)
{
    Tkc *tk = app->tk;
    const char *text = running ? "Stop Test & Restore" : "Test in Game";
    if (app->btn_test_game) TKC(tk, app->btn_test_game, "configure", "-text", text);
    const char *menu = NULL;
    int index = 0;
    if (app_menu_entry(app, "test_game", &menu, &index)) {
        char num[16];
        snprintf(num, sizeof num, "%d", index);
        TKC(tk, menu, "entryconfigure", num, "-label", text);
    }
}

static void close_child(App *app)
{
    if (!app->test_proc) return;
    proc_close(app->test_proc);
    free(app->test_proc);
    app->test_proc = NULL;
}

/* terminate(), then wait(timeout=3); a failure of either is ignored */
static void stop_child(App *app)
{
    if (!app->test_proc || proc_poll(app->test_proc)) return;
    proc_kill(app->test_proc);
    proc_wait(app->test_proc, 3000);
}

bool app_test_game_running(App *app)
{
    return app->test_proc && !proc_poll(app->test_proc);
}

/* Ends an already-exited test or retries a failed restore: false when the page could not be restored (the status
 * keeps the "Could not restore ..." message even when the DAT copy succeeded). */
static bool end_ended_test(App *app)
{
    bool had_proc = app->test_proc != NULL;
    close_child(app);
    set_test_button(app, false);
    bool failed = false;
    bool restored = restore(app, true, &failed);
    if (restored && !failed)
        app_set_status(app, had_proc
                                ? "Test game closed; restored original PLXX_DAT.BIN (unsaved edits kept in editor)."
                                : "Restored original files from previous test (unsaved edits kept in editor).");
    return !failed;
}

static void poll_test(void *ctx)
{
    App *app = ctx;
    if (!app->test_proc) return;
    if (!proc_poll(app->test_proc)) {
        tkc_after(app->tk, &app->test_after_id, 250, poll_test, app);
        return;
    }
    end_ended_test(app);
}

void app_test_in_game(App *app)
{
    if (!app->char_data) return;
    if (app_test_game_running(app)) {
        tkc_after_cancel(app->tk, &app->test_after_id);
        stop_child(app);
        close_child(app);
        set_test_button(app, false);
        bool failed = false;
        restore(app, true, &failed);
        if (!failed)
            app_set_status(app, "Stopped test game and restored original files (unsaved changes remain in editor).");
        return;
    }
    if (app->test_proc || app->test_backup || app->test_ml_backup) {
        tkc_after_cancel(app->tk, &app->test_after_id);
        if (!end_ended_test(app)) return; /* retry failed restores and block new tests until recovered */
    }
    if (app_measure_running(app)) {
        tkc_msg_error(app->tk, NULL, "Test in Game",
                      "A measurement is running in the game folder. Wait for it to finish, then test.");
        return;
    }
    char *root = game_root(app);
    /* PLXX_DAT.BIN edits and the training movelist exist only in the Dreamcast program */
    char *dist = fmt("%s\\ports\\build-dist", root);
    char *exe = fmt("%s\\mvc2dc.exe", dist);
    free(root);
    if (!util_file_exists(exe)) {
        char *msg = fmt("Could not find %s.\nBuild the PC port first.", exe);
        tkc_msg_error(app->tk, NULL, "Test in Game", msg);
        free(msg);
        free(exe);
        free(dist);
        return;
    }
    char *err = NULL;
    if (!app_prepare_temp_test_patch(app, true, &err)) {
        tkc_msg_error(app->tk, NULL, "Test in Game", err && err[0] ? err : "Failed to prepare temporary test build.");
        free(err);
        free(exe);
        free(dist);
        return;
    }
    const char *argv[1] = {exe};
    ProcSpawnOptions opt;
    memset(&opt, 0, sizeof opt);
    opt.cwd = dist;
    opt.show_window = -1;
    opt.std_nul = false;
    ProcChild *child = util_xcalloc(1, sizeof *child);
    char *perr = NULL;
    unsigned long winerr = 0;
    bool started = false;
    if (app->game_root && !app->test_spawn) /* a test root never starts the real game */
        perr = util_xstrdup("game_root is a test root and test_spawn is not set; nothing was started");
    else
        started = (app->test_spawn ? app->test_spawn : proc_spawn)(argv, 1, &opt, child, &perr, &winerr);
    if (!started) {
        free(child);
        char *msg = fmt("Failed to launch %s:\n%s", base_name(exe), perr ? perr : "");
        free(perr);
        free(exe);
        free(dist);
        char *rdie = NULL;
        if (!run_caught(ui_restore, app, &rdie)) {
            free(msg);
            die_owned(rdie);
        }
        tkc_msg_error(app->tk, NULL, "Test in Game", msg);
        free(msg);
        return;
    }
    free(perr);
    app->test_proc = child;
    set_test_button(app, true);
    char *status = fmt("Testing unsaved changes in %s (C files untouched; will auto-restore when game closes).",
                       base_name(exe));
    app_set_status(app, status);
    free(status);
    free(exe);
    free(dist);
    tkc_after(app->tk, &app->test_after_id, 250, poll_test, app);
}

/* ---- closing ---- */

void app_stop_test_for_close(App *app)
{
    tkc_after_cancel(app->tk, &app->test_after_id);
    stop_child(app);
    close_child(app);
    if (root_alive(app)) set_test_button(app, false);
    app_restore_temp_test_patch(app);
}

static void quiet_restore(void *ctx)
{
    restore(ctx, false, NULL);
}

void app_test_game_free(App *app)
{
    if (!app) return;
    tkc_after_cancel(app->tk, &app->test_after_id);
    stop_child(app);
    close_child(app);
    char *die = NULL;
    if (!run_caught(quiet_restore, app, &die)) {
        fprintf(stderr, "error: %s\n", die);
        free(die);
    }
    if (app->test_backup) {
        backup_free(app->test_backup);
        app->test_backup = NULL;
    }
}
