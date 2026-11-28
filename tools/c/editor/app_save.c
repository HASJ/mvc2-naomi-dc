/* app_save: Save and the unsaved prompts (tools/move_editor/app.py:967, 1095-1114, 2287-2293, 4465-4469, 4936-5085,
 * 5562-5594).
 *
 * app_save_all is save_all: the guards (no character, a running measurement), the hit-data flush, the stage's
 * preflight, the backup list and the snapshot, then the writes in the Python's order with no rollback: the four
 * character files, the normal whiff table, the special whiffs, the staged source ops, the movelist page overrides,
 * the bounce and cancel tables and the DAT; then the tail (dirty_data, the editor moves, the baseline, the status, the
 * rebuild question and the measurement of the "Update movelist" option). app_reload_character is the menu's and
 * Ctrl+R's load_char(char_id, prompt_dirty=True), whose question app_load_char asks; app_on_close is _on_close.
 *
 * Where it differs from app.py, and why:
 *   - an exception the Python does not catch is a util_die (the Tk callback error path): a backup failure
 *     ("<type>: <message>" of the backup manager), a stage op that fails with an OSError (preflight or replay), a stage
 *     reset that fails, a DAT patch or open failure (the library's message), a failed rebuild of the editor moves; the
 *     four character writers and the table writers die by themselves. What Save had allocated for itself is freed
 *     first (a local recovery point), then the die goes on to the caller's;
 *   - SrcPatchError, the typed error of preflight and replay, is the only stage error shown in a dialog, as the
 *     Python's except clauses catch only it; the override writer's "OSError: " / "TypeError: " / "ValueError: " prefix
 *     is dropped from its dialog, as str(exc) has none;
 *   - app_save_all returns a bool (save_all returns None): true when the tail was reached and neither the stage replay
 *     nor the override write failed; the toolbar, the menu and the close ignore it;
 *   - a path is compared with another (the backup list's "not in") as Windows paths: the separators and the ASCII
 *     case do not count, as PureWindowsPath's equality;
 *   - game_root (Task 6.3's test seam, NULL: repo_root) is the root of every file Save writes and backs up: the DAT,
 *     data/, src/ and the override folder; the editor moves are read again from repo_root, as the Python's are;
 *   - the rebuild of the editor moves also rebuilds _em_by_key from the new moves (the Python's keeps the old
 *     objects, which stay alive in Python and would dangle in C) and drops the Move dropdown's rows before the old
 *     moves are freed;
 *   - the close's question about the test game is app_stop_test_for_close (terminate, wait up to 3 s, restore), and
 *     the close also stops the progress bar and frees the jobs (app_jobs_free) before it destroys the root, so that no
 *     poll and no ttk timer of the bar runs after it. */
#include "app.h"

#include <setjmp.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

/* ---- helpers ---- */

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

static const char *s0(const char *s)
{
    return s ? s : "";
}

static const char *base_name(const char *p)
{
    const char *b = p;
    for (const char *s = p; *s; s++)
        if (*s == '/' || *s == '\\') b = s + 1;
    return b;
}

/* PureWindowsPath(a) == PureWindowsPath(b) for the paths Save builds: '/' is '\', ASCII case does not count */
static bool same_path(const char *a, const char *b)
{
    for (;; a++, b++) {
        char x = *a == '/' ? '\\' : *a, y = *b == '/' ? '\\' : *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return false;
        if (!x) return true;
    }
}

static bool in_list(const StrList *l, const char *p)
{
    for (size_t i = 0; i < l->n; i++)
        if (same_path(l->v[i], p)) return true;
    return false;
}

/* str(exc) of a typed message: "OSError: x" gives "x" */
static const char *exc_text(const char *msg)
{
    static const char *const prefixes[] = {"OSError: ", "TypeError: ", "ValueError: "};
    if (!msg) return "";
    for (size_t i = 0; i < sizeof prefixes / sizeof prefixes[0]; i++) {
        size_t n = strlen(prefixes[i]);
        if (!strncmp(msg, prefixes[i], n)) return msg + n;
    }
    return msg;
}

/* ---- a local recovery point (the Tk thread) ---- */

typedef struct SaveCatch {
    jmp_buf jump;
    char *volatile msg; /* written by catch_hook after the setjmp and read after the longjmp: volatile keeps it defined */
    void (*old_hook)(const char *);
    struct SaveCatch *prev;
} SaveCatch;

static SaveCatch *catch_top;

static void catch_hook(const char *msg)
{
    SaveCatch *c = catch_top;
    free(c->msg);
    size_t n = strlen(msg) + 1;
    c->msg = malloc(n);
    if (c->msg) memcpy(c->msg, msg, n);
    longjmp(c->jump, 1);
}

typedef struct Save Save;
typedef void (*SaveStepFn)(Save *s);

/* fn(s); false when it died, with the die's text in *msg (the caller's) */
static bool run_caught(SaveStepFn fn, Save *s, char **msg)
{
    SaveCatch c;
    memset(&c, 0, sizeof c);
    c.old_hook = util_die_hook;
    c.prev = catch_top;
    catch_top = &c;
    util_die_hook = catch_hook;
    if (setjmp(c.jump)) {
        util_die_hook = c.old_hook;
        catch_top = c.prev;
        *msg = c.msg ? c.msg : util_xstrdup("MemoryError");
        return false;
    }
    fn(s);
    util_die_hook = c.old_hook;
    catch_top = c.prev;
    *msg = NULL;
    return true;
}

/* ---- save_all ---- */

/* What one Save owns while it runs: freed by save_free on every way out */
struct Save {
    App *app;
    const char *root;  /* game_root or repo_root (borrowed) */
    char hx[8], HX[8]; /* f"{char_id:02x}", f"{char_id:02X}" */
    char *dat_path;
    StrList files;     /* files_to_backup */
    char *ov_dir, *ov_path;
    char *summary;
    BackupGitInfo snap;
    BackupGitErr berr;
    SrcPatchErr perr;
    StrList written;
    char *ov_err;
    char *tmp;         /* a message or a path of the step that runs */
    uint8_t *parts[4];
    PlDatArchive *arc;
    char *key_cat, *key_id, *key_input; /* _rebuild_editor_moves's (category, move_id, input) */
    bool has_key;
    EdMoves moves;
    char *build_err;
    bool code_changed, had_src_ops, ok;
};

static void save_free(Save *s)
{
    free(s->dat_path);
    strlist_free(&s->files);
    free(s->ov_dir);
    free(s->ov_path);
    free(s->summary);
    backup_git_info_free(&s->snap);
    free(s->berr.msg);
    src_patch_err_free(&s->perr);
    strlist_free(&s->written);
    free(s->ov_err);
    free(s->tmp);
    for (int i = 0; i < 4; i++) free(s->parts[i]);
    if (s->arc) {
        pl_dat_close(s->arc);
        free(s->arc);
    }
    free(s->key_cat);
    free(s->key_id);
    free(s->key_input);
    editor_data_moves_free(&s->moves);
    free(s->build_err);
    memset(s, 0, sizeof *s);
}

/* a die whose text Save formatted: the text is kept in s->tmp, which save_free frees */
static void save_die(Save *s, char *msg)
{
    free(s->tmp);
    s->tmp = msg;
    util_die("%s", msg);
}

/* the "except SrcPatchError" test: any other stage error is an exception the Python does not catch */
static bool is_patch_error(const SrcPatchErr *e)
{
    return e->type && !strcmp(e->type, "SrcPatchError");
}

static void die_stage_error(Save *s)
{
    save_die(s, fmt("%s: %s", s0(s->perr.type), s0(s->perr.msg)));
}

/* app.py:4964-4971: the hit flush and the preflight; false is the refusal (nothing was written) */
static bool preflight(Save *s)
{
    App *app = s->app;
    if (!app->no_active_hit_data) app_on_hit_data_changed(app);
    if (!app->src_stage || !app->src_stage->ops.n) return true;
    if (src_stage_preflight(app->src_stage, &s->perr)) return true;
    if (!is_patch_error(&s->perr)) die_stage_error(s);
    char *body = fmt("%s\n\nNothing was saved.", s0(s->perr.msg));
    tkc_msg_error(app->tk, NULL, "Cannot save the assist and timer edits", body);
    free(body);
    return false;
}

/* app.py:4973-5004: files_to_backup, in the Python's order */
static void backup_list(Save *s)
{
    App *app = s->app;
    static const char *const data[4] = {"data\\char_%s.c", "data\\frame_box%s.c", "data\\hit_%s.c", "data\\hit_dt%s.c"};
    s->dat_path = fmt("%s\\ports\\build-dist\\disc\\PL%s_DAT.BIN", s->root, s->HX);
    if (util_file_exists(s->dat_path)) strlist_push(&s->files, s->dat_path);
    for (int i = 0; i < 4; i++) {
        char *rel = fmt(data[i], s->hx);
        char *p = util_path_join(s->root, rel);
        free(rel);
        if (util_file_exists(p)) strlist_push(&s->files, p);
        free(p);
    }
    for (size_t i = 0; i < app->edited_whiffs.n; i++) {
        const char *fp = app->edited_whiffs.v[i].entry->file_path;
        if (!in_list(&s->files, fp) && util_file_exists(fp)) strlist_push(&s->files, fp);
    }
    static const char *const srcs[3] = {"src\\pl_act.c", "src\\pl_bounce.c", "src\\pl_com.c"};
    const bool dirty[3] = {app->normal_whiff_dirty, app->bounce_dirty, app->cancel_dirty};
    for (int i = 0; i < 3; i++) {
        if (!dirty[i]) continue;
        char *p = util_path_join(s->root, srcs[i]);
        strlist_push(&s->files, p);
        free(p);
    }
    if (app->src_stage) {
        StrList bf = src_stage_backup_files(app->src_stage);
        for (size_t i = 0; i < bf.n; i++)
            if (!in_list(&s->files, bf.v[i]) && util_file_exists(bf.v[i])) strlist_push(&s->files, bf.v[i]);
        strlist_free(&bf);
    }
    s->ov_dir = move_catalog_override_dir(s->root);
    s->ov_path = move_catalog_override_path(s->ov_dir, app->char_id);
    if (app_overrides_dirty(app) && util_file_exists(s->ov_path)) strlist_push(&s->files, s->ov_path);
}

/* app.py:5007-5012: the original baseline and the snapshot, before any write */
static void snapshot(Save *s)
{
    App *app = s->app;
    char name[64];
    int64_t no = app->current_atck_no; /* f"{no:02x}": a negative number is "-" and its digits */
    unsigned long long mag = no < 0 ? 0ULL - (unsigned long long)no : (unsigned long long)no;
    s->summary = fmt(no < 0 ? "Pre-save backup for %s (atck 0x-%llx)" : "Pre-save backup for %s (atck 0x%02llx)",
                     c_data_char_name(app->char_id, name, sizeof name), mag);
    BackupGitCharId cid = {true, app->char_id};
    if (!backup_git_create_snapshot(&app->backup_mgr, cid, "pre_save", s->summary, &s->files, &s->snap, &s->berr))
        save_die(s, s->berr.type ? fmt("%s: %s", s->berr.type, s0(s->berr.msg)) : util_xstrdup(s0(s->berr.msg)));
}

/* app.py:5015-5028: the four character files, the normal whiff table, the special whiffs */
static void write_tables(Save *s)
{
    App *app = s->app;
    char *(*const writers[4])(const char *, const CharSourceData *) = {c_data_save_hit_c, c_data_save_frame_box_c,
                                                                       c_data_save_hit_dt_c, c_data_save_char_c};
    for (int i = 0; i < 4; i++) {
        free(s->tmp);
        s->tmp = NULL;
        s->tmp = writers[i](s->root, app->char_data);
    }
    free(s->tmp);
    s->tmp = NULL;
    if (app->normal_whiff_dirty) {
        c_data_save_atck_gauge_tbl(s->root, app->atck_gauge_tbl.v, app->atck_gauge_tbl.n);
        s->code_changed = true;
        app->normal_whiff_dirty = false;
    }
    for (size_t i = 0; i < app->edited_whiffs.n; i++) {
        c_data_save_whiff_gauge_entry(app->edited_whiffs.v[i].entry, app->edited_whiffs.v[i].amount);
        s->code_changed = true;
    }
    for (size_t i = 0; i < app->edited_whiffs.n; i++) free(app->edited_whiffs.v[i].file_path);
    VEC_FREE(&app->edited_whiffs);
}

/* _write_src_stage (app.py:4936-4945) inside the try of 5030-5036 */
static void write_src_stage(Save *s)
{
    App *app = s->app;
    SrcStage *stage = app->src_stage;
    s->had_src_ops = stage && stage->ops.n;
    if (!s->had_src_ops) return;
    if (!src_stage_commit(stage, &s->written, &s->perr)) {
        if (!is_patch_error(&s->perr)) die_stage_error(s);
        char *body = fmt("%s\n\nSome of them may already be in src/; the backup has the originals.", s0(s->perr.msg));
        tkc_msg_error(app->tk, NULL, "Assist and timer edits not fully written", body);
        free(body);
        src_patch_err_free(&s->perr);
        strlist_free(&s->written);
        s->code_changed = true;
        s->ok = false;
        return;
    }
    if (!src_stage_reset(stage, NULL, 0, &s->perr)) {
        if (!is_patch_error(&s->perr)) die_stage_error(s);
        /* the Python's reset raises the SrcPatchError, which save_all's except catches */
        char *body = fmt("%s\n\nSome of them may already be in src/; the backup has the originals.", s0(s->perr.msg));
        tkc_msg_error(app->tk, NULL, "Assist and timer edits not fully written", body);
        free(body);
        src_patch_err_free(&s->perr);
        strlist_free(&s->written);
        s->code_changed = true;
        s->ok = false;
        return;
    }
    app_refresh_src_panels(app, false);
    if (s->written.n) s->code_changed = true;
    strlist_free(&s->written);
}

/* app.py:5037-5042 */
static void write_overrides(Save *s)
{
    App *app = s->app;
    if (!app_overrides_dirty(app)) return;
    if (move_catalog_save_overrides(s->ov_dir, app->char_id, app->overrides, &s->written, &s->ov_err)) {
        PyJson *copy = pyjson_copy(app->overrides);
        pyjson_free(app->overrides_saved);
        app->overrides_saved = copy;
        strlist_free(&s->written);
        return;
    }
    strlist_free(&s->written);
    char *body = fmt("%s could not be written: %s\n\nThe backup has the original.", base_name(s->ov_path),
                     exc_text(s->ov_err));
    tkc_msg_error(app->tk, NULL, "Movelist page not saved", body);
    free(body);
    s->ok = false;
}

/* app.py:5043-5059: the bounce and cancel tables, then the DAT */
static void write_rules_and_dat(Save *s)
{
    App *app = s->app;
    if (app->bounce_dirty) {
        c_data_save_bounce_rules(s->root, app->bounce_rules.v, app->bounce_rules.n);
        s->code_changed = true;
        app->bounce_dirty = false;
    }
    if (app->cancel_dirty) {
        c_data_save_cancel_rules(s->root, app->cancel_rules.v, app->cancel_rules.n);
        s->code_changed = true;
        app->cancel_dirty = false;
    }
    if (!util_file_exists(s->dat_path)) return;
    const CharSourceData *cd = app->char_data;
    size_t n[4];
    s->parts[0] = c_data_compile_char_bin(cd, &n[0]);
    s->parts[1] = c_data_compile_frame_box_bin(cd->frame_boxes.v, cd->frame_boxes.n, &n[1]);
    s->parts[2] = c_data_compile_hit_box_bin(cd->hit_boxes.v, cd->hit_boxes.n, &n[2]);
    s->parts[3] = c_data_compile_hit_data_bin(cd->hit_data.v, cd->hit_data.n, 128, &n[3]);
    char err[1024] = "";
    if (pl_dat_patch_pl_dat(s->dat_path, (PlSlice){s->parts[0], n[0]}, (PlSlice){s->parts[1], n[1]},
                            (PlSlice){s->parts[2], n[2]}, (PlSlice){s->parts[3], n[3]}, NULL, err, sizeof err) < 0)
        save_die(s, util_xstrdup(err));
    s->arc = calloc(1, sizeof *s->arc);
    if (!s->arc) util_die("MemoryError");
    if (!pl_dat_open(s->arc, s->dat_path, err, sizeof err)) {
        free(s->arc);
        s->arc = NULL;
        save_die(s, util_xstrdup(err));
    }
    if (app->pl_archive) {
        pl_dat_close(app->pl_archive);
        free(app->pl_archive);
    }
    app->pl_archive = s->arc;
    s->arc = NULL;
}

static char *editor_key(const EdMove *m)
{
    SgEditorMove sg;
    editor_data_sg_move(m, &sg);
    char *k = state_groups_editor_key(&sg);
    state_groups_editor_move_free(&sg);
    return k;
}

/* _rebuild_editor_moves (app.py:4947-4956) */
static void rebuild_editor_moves(Save *s)
{
    App *app = s->app;
    const EdMove *old = app->current_editor_move;
    if (old) {
        s->has_key = true;
        s->key_cat = util_xstrdup(s0(old->category));
        s->key_id = util_xstrdup(s0(old->move_id));
        s->key_input = util_xstrdup(s0(old->input));
    }
    if (!editor_data_build_editor_moves(app->repo_root, app->char_id, app->char_data, app->char_catalog,
                                        &app->bounce_rules, app->overrides, &s->moves, &s->build_err))
        save_die(s, util_xstrdup(s0(s->build_err)));
    const EdMove *match = NULL;
    for (size_t i = 0; s->has_key && !match && i < s->moves.n; i++) {
        const EdMove *m = &s->moves.v[i];
        if (!strcmp(s0(m->category), s->key_cat) && !strcmp(s0(m->move_id), s->key_id) &&
            !strcmp(s0(m->input), s->key_input))
            match = m;
    }
    /* what points into the old moves goes first */
    VEC_FREE(&app->move_dd);
    smap_free(&app->em_by_key);
    smap_init(&app->em_by_key);
    app->current_editor_move = NULL;
    editor_data_moves_free(&app->editor_moves);
    app->editor_moves = s->moves;
    s->moves = (EdMoves){0};
    if (match) app->current_editor_move = match;
    for (size_t i = 0; i < app->editor_moves.n; i++) {
        char *k = editor_key(&app->editor_moves.v[i]);
        smap_set(&app->em_by_key, k, smap_val_p(&app->editor_moves.v[i]));
        free(k);
    }
    app_refresh_move_dropdown(app);
    app_refresh_movelist_table(app);
}

/* _measure_after_save (app.py:5078-5085) */
static void measure_after_save(App *app, bool bin_installed)
{
    if (!tkc_var_get_bool(app->tk, app->var_update_ml) || !bin_installed) return;
    if (app->dirty_src_c) {
        char *st = fmt("%s Movelist not updated: rebuild the EXE first, then use Measure & Update Movelist.",
                       tkc_var_get(app->tk, app->var_status));
        app_set_status(app, st);
        free(st);
        return;
    }
    app_start_measure(app, app->char_id);
}

/* app.py:5061-5076 */
static void tail(Save *s)
{
    App *app = s->app;
    app->dirty_data = false;
    if (s->had_src_ops) rebuild_editor_moves(s);
    EditorSnapshot *base = app_capture_snapshot(app);
    app_snapshot_free(app->saved_baseline);
    app->saved_baseline = base;
    const char *snap_name = base_name(s0(s->snap.backup_dir));
    if (s->code_changed) {
        app->dirty_src_c = true;
        char *st = fmt("Saved C + PL%s_DAT.BIN + Backup (%s). Click 'Rebuild EXE' to compile src/*.c edits.", s->HX,
                       snap_name);
        app_set_status(app, st);
        free(st);
        if (tkc_msg_yesno(app->tk, NULL, "C Code Edited",
                          "Changes were written to src/*.c (bounce rules or whiff meter). "
                          "Rebuild mvc2dc.exe now so the PC port uses them?"))
            app_on_rebuild_exe(app);
    } else {
        char *st = fmt("Saved C sources, patched PL%s_DAT.BIN, and kept backup '%s'.", s->HX, snap_name);
        app_set_status(app, st);
        free(st);
    }
    measure_after_save(app, util_file_exists(s->dat_path));
}

static void save_body(Save *s)
{
    if (!preflight(s)) {
        s->ok = false;
        return;
    }
    backup_list(s);
    snapshot(s);
    s->ok = true;
    write_tables(s);
    write_src_stage(s);
    write_overrides(s);
    write_rules_and_dat(s);
    tail(s);
}

bool app_save_all(App *app)
{
    if (!app->char_data) return false;
    if (app_measure_running(app)) {
        tkc_msg_error(app->tk, NULL, "Save",
                      "A measurement is running in the game folder. Wait for it to finish, then save.");
        return false;
    }
    Save *s = calloc(1, sizeof *s);
    if (!s) util_die("MemoryError");
    s->app = app;
    s->root = app->game_root ? app->game_root : app->repo_root;
    snprintf(s->hx, sizeof s->hx, "%02x", (unsigned)(app->char_id & 0xff));
    snprintf(s->HX, sizeof s->HX, "%02X", (unsigned)(app->char_id & 0xff));
    char *msg = NULL;
    bool done = run_caught(save_body, s, &msg);
    bool ok = done && s->ok;
    save_free(s);
    free(s);
    if (!done) {
        /* the exception goes on to the caller's recovery point (the Tk callback's), as the Python's raises; the text
         * is kept until the next one */
        static char *rethrown;
        free(rethrown);
        rethrown = msg;
        util_die("%s", rethrown);
    }
    return ok;
}

/* the menu's and Ctrl+R's lambda: self.load_char(self.char_id, prompt_dirty=True) (app.py:967) */
void app_reload_character(App *app)
{
    app_load_char(app, app->char_id, true);
}

/* _on_close (app.py:5562-5594) */
void app_on_close(App *app)
{
    if (app_measure_running(app) &&
        !tkc_msg_yesno(app->tk, NULL, "Measurement running",
                       "A measurement is still running. Closing the editor does not stop the game or the scripts it "
                       "started, and the last step (copying the page into the game folder) would be skipped.\n\n"
                       "Close anyway?"))
        return;
    if (app_rebuild_running(app) &&
        !tkc_msg_yesno(app->tk, NULL, "Rebuild running",
                       "A rebuild is still running. Closing the editor does not stop the compiler, so ports/build-dist "
                       "may be left half installed.\n\nClose anyway?"))
        return;
    StrList areas = app_unsaved_areas(app);
    bool save_first = false;
    if (areas.n) {
        StrBuf sb;
        sb_init(&sb);
        sb_puts(&sb, "Save changes before closing?\n\nUnsaved: ");
        for (size_t i = 0; i < areas.n; i++) {
            if (i) sb_puts(&sb, ", ");
            sb_puts(&sb, areas.v[i]);
        }
        sb_puts(&sb, ".");
        strlist_free(&areas);
        TkcMsgResult res = tkc_msg_yesnocancel(app->tk, NULL, "Unsaved Changes", sb.s);
        sb_free(&sb);
        if (res != TKC_MSG_YES && res != TKC_MSG_NO) return;
        save_first = res == TKC_MSG_YES;
    } else {
        strlist_free(&areas);
    }
    app_stop_test_for_close(app);
    if (save_first) app_save_all(app);
    app_save_state(app);
    app_stop_play(app);
    if (app->progress_bar) TKC_TRY(app->tk, app->progress_bar, "stop"); /* its ttk timer would outlive the root */
    app_jobs_free(app);
    tkc_destroy(app->tk, ".");
}

void app_save_free(App *app)
{
    (void)app;
}
