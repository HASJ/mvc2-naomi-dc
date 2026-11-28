/* move_editor_save_dump: the C side of Task 6.5's write comparison (stage 6 of the move editor's C port).
 *
 *     move_editor_save_dump.exe --root <fixture> --out <empty folder> --char <00|22|05>
 *
 * It opens the C move editor (tools/c/editor, the mvc2editor library) on a fixture made by handoff/make_fixture.ps1,
 * with its root window withdrawn, applies the fixed edits of the character (the plan's Step 2), saves once with
 * app_save_all, copies every file the Save created or changed (the backups included) and the four data files, the DAT
 * and the override file into --out under the same relative paths, then runs the real temporary page of Test in Game
 * (app_prepare_temp_test_patch with include_src_c false), copies the page it wrote, restores, and checks that the DAT
 * and the page are back byte for byte. Its standard output is the pairing log that handoff/save_dump.py, the Python
 * twin, prints in the same form; errors go to standard error and end the program with an exit code that is not 0.
 *
 * It never touches a live tree. It refuses, before it writes anything, when --root or --out is not an absolute
 * drive path, when they are the same folder or one is inside the other (also through a junction or a link: the final
 * paths are compared too), when --out is not empty, when --root or --out is, or is inside, a git checkout or worktree
 * (a .git entry in the folder or in any folder above it), and when a file the editors need is missing from --root.
 * Every root seam is the fixture before the App is made (calc_root_set, gen_build_set_src_root, the measurer), and
 * the App's are checked after each load (repo_root, the backup manager's folders, the source stage, state_path NULL).
 * No child process can start: the measurer (editor_data_set_tool_argv) and the game launch (test_spawn) are refusing
 * stand-ins, the rebuild's cmake is a path that does not exist and the "C Code Edited" question is answered No; the
 * temporary page builds nothing (include_src_c false). The backup clock is 2026-11-27 12:00:00 at every call and the
 * editor clock (app_clock) a counter, so no real time reaches a file. Any dialog other than "C Code Edited" is a
 * failure.
 *
 * Where it differs from the Python twin, and why:
 *   - the "changed" set is found by a hash (FNV-1a 64) and the size of every file of the fixture before the edits and
 *     after the Save; the twin uses the same hash, so a collision would hide the same file on both sides;
 *   - an --out inside a git checkout is refused too (stricter than the brief's ruling 6); the twin does the same. */
#include "app.h"

#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include "calc_core.h"
#include "constants.h"
#include "gen_build_timing.h"
#include "override_edit.h"

enum { EXIT_REFUSED = 2, EXIT_FAILED = 3 };

static const char *const PROG = "move_editor_save_dump";

/* ---- messages ---- */

static int refuse(const char *f, ...) UTIL_PRINTF(1, 2);
static int refuse(const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    fprintf(stderr, "%s: refused: ", PROG);
    vfprintf(stderr, f, ap);
    fputc('\n', stderr);
    va_end(ap);
    return EXIT_REFUSED;
}

static int failed(const char *f, ...) UTIL_PRINTF(1, 2);
static int failed(const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    fprintf(stderr, "%s: error: ", PROG);
    vfprintf(stderr, f, ap);
    fputc('\n', stderr);
    va_end(ap);
    fflush(stdout);
    return EXIT_FAILED;
}

static void say(const char *f, ...) UTIL_PRINTF(1, 2);
static void say(const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    vprintf(f, ap);
    putchar('\n');
    va_end(ap);
    fflush(stdout);
}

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

/* ---- paths ---- */

static bool is_abs_drive_path(const char *p)
{
    return ((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':' &&
           (p[2] == '\\' || p[2] == '/');
}

/* GetFullPathName with backslashes and no trailing separator (but "X:\"); malloc'ed, NULL on failure */
static char *full_path(const char *p)
{
    char buf[MAX_PATH * 4];
    DWORD n = GetFullPathNameA(p, (DWORD)sizeof buf, buf, NULL);
    if (!n || n >= sizeof buf) return NULL;
    for (char *s = buf; *s; s++)
        if (*s == '/') *s = '\\';
    while (n > 3 && buf[n - 1] == '\\') buf[--n] = 0;
    return util_xstrdup(buf);
}

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static bool same_path(const char *a, const char *b)
{
    for (;; a++, b++) {
        if (lower(*a) != lower(*b)) return false;
        if (!*a) return true;
    }
}

/* a is b or inside b (both from full_path or final_path) */
static bool inside(const char *a, const char *b)
{
    size_t n = strlen(b);
    if (strlen(a) < n) return false;
    for (size_t i = 0; i < n; i++)
        if (lower(a[i]) != lower(b[i])) return false;
    return !a[n] || a[n] == '\\' || b[n - 1] == '\\';
}

static bool is_dir(const char *p)
{
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static bool exists(const char *p)
{
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}

/* the parent of a full path, or NULL at the drive's root; malloc'ed */
static char *parent_of(const char *p)
{
    const char *cut = strrchr(p, '\\');
    if (!cut || strlen(p) <= 3) return NULL;
    size_t n = (size_t)(cut - p);
    if (n < 3) n = 3; /* "X:\" */
    char *r = util_xstrdup(p);
    r[n] = 0;
    if (n == 3) r[2] = '\\';
    return r;
}

/* The final path (links and junctions followed) of the nearest folder of p that exists, with the rest of p after it;
 * malloc'ed. NULL when no folder of it can be opened. */
static char *final_path(const char *p)
{
    char *cur = util_xstrdup(p);
    char *tail = util_xstrdup("");
    while (cur && !exists(cur)) {
        const char *base = strrchr(cur, '\\');
        char *t = fmt("\\%s%s", base ? base + 1 : cur, tail);
        free(tail);
        tail = t;
        char *up = parent_of(cur);
        free(cur);
        cur = up;
    }
    if (!cur) {
        free(tail);
        return NULL;
    }
    HANDLE h = CreateFileA(cur, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS, NULL);
    free(cur);
    if (h == INVALID_HANDLE_VALUE) {
        free(tail);
        return NULL;
    }
    char buf[MAX_PATH * 4];
    DWORD n = GetFinalPathNameByHandleA(h, buf, (DWORD)sizeof buf, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    CloseHandle(h);
    if (!n || n >= sizeof buf) {
        free(tail);
        return NULL;
    }
    const char *s = buf;
    if (!strncmp(s, "\\\\?\\UNC\\", 8)) s += 6; /* "\\server\share" from "\\?\UNC\server\share" */
    else if (!strncmp(s, "\\\\?\\", 4)) s += 4;
    char *r = fmt("%s%s", s, tail);
    free(tail);
    size_t len = strlen(r);
    while (len > 3 && r[len - 1] == '\\') r[--len] = 0;
    return r;
}

/* the first folder of p, p included, that holds a .git entry (a folder or a file); malloc'ed, NULL: none */
static char *git_above(const char *p)
{
    char *cur = util_xstrdup(p);
    while (cur) {
        char *g = fmt("%s%s.git", cur, cur[strlen(cur) - 1] == '\\' ? "" : "\\");
        bool found = exists(g);
        free(g);
        if (found) return cur;
        char *up = parent_of(cur);
        free(cur);
        cur = up;
    }
    return NULL;
}

static bool dir_is_empty(const char *p)
{
    char *pat = fmt("%s\\*", p);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    free(pat);
    if (h == INVALID_HANDLE_VALUE) return true;
    bool empty = true;
    do {
        if (strcmp(fd.cFileName, ".") && strcmp(fd.cFileName, "..")) empty = false;
    } while (empty && FindNextFileA(h, &fd));
    FindClose(h);
    return empty;
}

/* ---- the fixture's files: (relative path, size, hash) ---- */

typedef struct {
    char *rel; /* '/' separators */
    unsigned long long size, hash;
} Ent;
typedef VEC(Ent) Ents;

static unsigned long long fnv1a(const unsigned char *b, size_t n)
{
    unsigned long long h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++) {
        h ^= b[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static void ents_free(Ents *e)
{
    for (size_t i = 0; i < e->n; i++) free(e->v[i].rel);
    VEC_FREE(e);
}

static int ent_cmp(const void *a, const void *b)
{
    return strcmp(((const Ent *)a)->rel, ((const Ent *)b)->rel);
}

/* every file under base\rel (reparse points are not followed); false when a file cannot be read */
static bool scan_dir(const char *base, const char *rel, Ents *out)
{
    char *dir = rel[0] ? fmt("%s\\%s", base, rel) : util_xstrdup(base);
    char *pat = fmt("%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    free(pat);
    bool ok = true;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            char *r = rel[0] ? fmt("%s/%s", rel, fd.cFileName) : util_xstrdup(fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                ok = scan_dir(base, r, out) && ok;
                free(r);
                continue;
            }
            char *path = fmt("%s\\%s", base, r);
            for (char *s = path; *s; s++)
                if (*s == '/') *s = '\\';
            size_t n = 0;
            unsigned char *b = util_read_bytes(path, &n);
            free(path);
            if (!b) {
                fprintf(stderr, "%s: error: cannot read %s\n", PROG, r);
                free(r);
                ok = false;
                continue;
            }
            Ent e = {r, n, fnv1a(b, n)};
            free(b);
            VEC_PUSH(out, e);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    free(dir);
    return ok;
}

static bool scan(const char *base, Ents *out)
{
    memset(out, 0, sizeof *out);
    bool ok = scan_dir(base, "", out);
    if (out->n) qsort(out->v, out->n, sizeof *out->v, ent_cmp);
    return ok;
}

static const Ent *ent_find(const Ents *e, const char *rel)
{
    for (size_t i = 0; i < e->n; i++)
        if (!strcmp(e->v[i].rel, rel)) return &e->v[i];
    return NULL;
}

static char *native(const char *base, const char *rel)
{
    char *p = fmt("%s\\%s", base, rel);
    for (char *s = p; *s; s++)
        if (*s == '/') *s = '\\';
    return p;
}

/* ---- the run ---- */

static struct {
    const char *root, *out;
    int char_id;
    char hx[4], HX[4];
    int tk_errors;
    bool bad_dialog, tool_asked, spawn_asked;
    int code_edited_asked;
    StrList emitted; /* relative paths written into --out */
} run;

static int clock_ticks;

static double fixed_app_clock(void)
{
    return 1000.0 + clock_ticks++ * 0.001;
}

static void fixed_backup_clock(struct tm *now, void *ctx)
{
    (void)ctx;
    memset(now, 0, sizeof *now);
    now->tm_year = 2026 - 1900;
    now->tm_mon = 10;
    now->tm_mday = 27;
    now->tm_hour = 12;
    now->tm_isdst = -1;
}

static bool light_theme(void)
{
    return false;
}

static bool refusing_tool(void *ctx, const char *root, const char *name, StrList *argv)
{
    (void)ctx;
    (void)root;
    (void)argv;
    run.tool_asked = true;
    fprintf(stderr, "%s: error: the editor asked for the program %s: refused\n", PROG, name);
    return false;
}

static bool refusing_spawn(const char *const *argv, size_t argc, const ProcSpawnOptions *opt, ProcChild *child,
                           char **err, unsigned long *winerr)
{
    (void)argc;
    (void)opt;
    (void)child;
    (void)winerr;
    run.spawn_asked = true;
    fprintf(stderr, "%s: error: the editor tried to start %s: refused\n", PROG, argc ? argv[0] : "?");
    if (err) *err = util_xstrdup("refused by move_editor_save_dump");
    return false;
}

static const char *kind_name(TkcMsgKind k)
{
    return k == TKC_MSG_INFO ? "info" : k == TKC_MSG_ERROR ? "error" : k == TKC_MSG_YESNO ? "yesno" : "yesnocancel";
}

static TkcMsgResult on_dialog(void *ctx, TkcMsgKind kind, const char *parent, const char *title, const char *msg)
{
    (void)ctx;
    (void)parent;
    if (kind == TKC_MSG_YESNO && title && !strcmp(title, "C Code Edited")) {
        run.code_edited_asked++;
        say("dialog yesno C Code Edited -> no");
        return TKC_MSG_NO;
    }
    run.bad_dialog = true;
    say("dialog %s %s -> refused", kind_name(kind), s0(title));
    fprintf(stderr, "%s: error: unexpected dialog (%s) \"%s\": %s\n", PROG, kind_name(kind), s0(title), s0(msg));
    return kind == TKC_MSG_YESNOCANCEL ? TKC_MSG_CANCEL : kind == TKC_MSG_YESNO ? TKC_MSG_NO : TKC_MSG_OK;
}

static void on_tk_error(void *ctx, const char *msg)
{
    (void)ctx;
    run.tk_errors++;
    fprintf(stderr, "%s: error: a callback died: %s\n", PROG, msg);
}

static jmp_buf die_jump;
static char die_text[2048];

static void die_hook(const char *msg)
{
    snprintf(die_text, sizeof die_text, "%s", msg);
    longjmp(die_jump, 1);
}

/* ---- the fixture's required files ---- */

static int check_fixture(void)
{
    const char *hx = run.hx, *HX = run.HX;
    char *need[24];
    size_t n = 0;
    need[n++] = fmt("data\\char_%s.c", hx);
    need[n++] = fmt("data\\frame_box%s.c", hx);
    need[n++] = fmt("data\\hit_%s.c", hx);
    need[n++] = fmt("data\\hit_dt%s.c", hx);
    need[n++] = fmt("include\\fighter.h");
    need[n++] = fmt("include\\pl%s_def.h", hx);
    need[n++] = fmt("src\\s_pl%s.c", hx);
    need[n++] = fmt("src\\pl_act.c");
    need[n++] = fmt("src\\pl_bounce.c");
    need[n++] = fmt("src\\pl_com.c");
    need[n++] = fmt("ports\\build-dist\\disc\\PL%s_DAT.BIN", HX);
    need[n++] = fmt("ports\\build-dist\\disc\\PL00_DAT.BIN");
    need[n++] = fmt("ports\\build-dist\\movelists\\char_%s.ml", hx);
    need[n++] = fmt("ports\\build-dist\\mvc2dc.exe");
    need[n++] = fmt("ports\\port\\data\\fmac_dc.tsv");
    need[n++] = fmt("tools\\move_editor\\move_overrides\\char_%s.json", hx);
    need[n++] = fmt("tools\\movelist_measured");
    if (run.char_id == 0x05) need[n++] = fmt("src\\shl05_00.c");
    int rc = 0;
    for (size_t i = 0; i < n; i++) {
        char *p = fmt("%s\\%s", run.root, need[i]);
        if (!rc && !exists(p)) rc = refuse("the fixture has no %s", need[i]);
        free(p);
        free(need[i]);
    }
    char *backups = fmt("%s\\backups", run.root);
    if (!rc && exists(backups)) rc = refuse("the fixture already has a backups folder (%s)", backups);
    free(backups);
    char *state = fmt("%s\\tools\\move_editor\\editor_state.json", run.root);
    if (!rc && exists(state)) rc = refuse("the fixture has a session state (%s)", state);
    free(state);
    return rc;
}

static int check_paths(const char *root_arg, const char *out_arg, char **root_full, char **out_full)
{
    *root_full = *out_full = NULL;
    if (!is_abs_drive_path(root_arg)) return refuse("--root is not an absolute path: %s", root_arg);
    if (!is_abs_drive_path(out_arg)) return refuse("--out is not an absolute path: %s", out_arg);
    char *r = full_path(root_arg), *o = full_path(out_arg);
    if (!r || !o) {
        free(r);
        free(o);
        return refuse("cannot resolve --root or --out");
    }
    int rc = 0;
    char *rf = NULL, *of = NULL, *g = NULL;
    if (!is_dir(r)) rc = refuse("--root is not a folder: %s", r);
    if (!rc && exists(o) && !is_dir(o)) rc = refuse("--out is not a folder: %s", o);
    if (!rc && (same_path(r, o) || inside(r, o) || inside(o, r)))
        rc = refuse("--root and --out are the same folder or one is inside the other: %s, %s", r, o);
    if (!rc && is_dir(o) && !dir_is_empty(o)) rc = refuse("--out is not empty: %s", o);
    if (!rc) {
        rf = final_path(r);
        of = final_path(o);
        if (!rf || !of) rc = refuse("cannot resolve the final path of --root or --out");
    }
    if (!rc && (inside(rf, of) || inside(of, rf)))
        rc = refuse("--root and --out are the same folder or one is inside the other once links are followed: %s, %s",
                    rf, of);
    const char *checks[4] = {r, rf, o, of};
    const char *names[4] = {"--root", "--root", "--out", "--out"};
    for (int i = 0; i < 4 && !rc; i++) {
        g = git_above(checks[i]);
        if (g) rc = refuse("%s is in a git checkout or worktree (%s\\.git): %s", names[i], g, checks[i]);
        free(g);
        g = NULL;
    }
    free(rf);
    free(of);
    if (rc) {
        free(r);
        free(o);
        return rc;
    }
    *root_full = r;
    *out_full = o;
    return 0;
}

/* the App's roots are the fixture's (after every load) */
static int check_app_roots(App *app)
{
    const char *root = run.root;
    int rc = 0;
    if (!same_path(s0(app->repo_root), root)) rc = failed("the App's repo root is %s", s0(app->repo_root));
    else if (app->state_path) rc = failed("the App has a state path: %s", app->state_path);
    else if (app->game_root && !same_path(app->game_root, root)) rc = failed("the game root is %s", app->game_root);
    else if (!same_path(s0(app->backup_mgr.repo_root), root))
        rc = failed("the backup manager's root is %s", s0(app->backup_mgr.repo_root));
    else if (!inside(s0(app->backup_mgr.backup_root), root) || !inside(s0(app->backup_mgr.original_dir), root) ||
             !inside(s0(app->backup_mgr.snapshots_dir), root))
        rc = failed("the backup folder is outside the fixture: %s", s0(app->backup_mgr.backup_root));
    else if (!app->src_stage || !same_path(s0(app->src_stage->repo_root), root))
        rc = failed("the source stage is not on the fixture: %s",
                    app->src_stage ? s0(app->src_stage->repo_root) : "none");
    else if (app->backup_mgr.clock != fixed_backup_clock)
        rc = failed("the backup clock is not the fixed one");
    return rc;
}

/* ---- picking ---- */

static const EdMove *pick_move(App *app, const char *category, const char *move_id, const char *catalog_key,
                               const char *vkey)
{
    for (size_t i = 0; i < app->move_dd.n; i++) {
        const AppMoveDdRow *r = &app->move_dd.v[i];
        if (strcmp(r->kind, "move") || !r->em) continue;
        const EdMove *em = r->em;
        if (strcmp(s0(em->category), category)) continue;
        if (move_id && strcmp(s0(em->move_id), move_id)) continue;
        if (catalog_key && strcmp(s0(em->catalog_key), catalog_key)) continue;
        if (vkey && strcmp(s0(em->vkey), vkey)) continue;
        app_pick_editor_move(app, em);
        if (app->current_editor_move != em) return NULL;
        say("pick %s/%s key=%s vkey=%s label=%s", s0(em->category), s0(em->move_id), s0(em->catalog_key),
            s0(em->vkey), s0(em->label));
        if (app->current_action)
            say("action group=%lld anim=%lld", (long long)app->current_action->group,
                (long long)app->current_action->anim_idx);
        else say("action none");
        return em;
    }
    return NULL;
}

static const char *var_of(const StrMap *m, const char *key)
{
    SmapVal v;
    return smap_get(m, key, &v) ? v.p : NULL;
}

/* ---- the edits ---- */

/* 1. norm_5lp: frame 0's ctr + 3 and se ^ 1, then the first editable box one unit right */
static int edit_frame_and_box(App *app)
{
    Tkc *tk = app->tk;
    if (!pick_move(app, "Normals", "norm_5lp", NULL, NULL)) return failed("edit 1: no Normals/norm_5lp move");
    app_first_frame(app);
    CGFrame *fr = app_current_frame(app);
    if (!fr) return failed("edit 1: norm_5lp has no frame");
    say("frame %lld", (long long)app->current_frame_idx);
    int64_t ctr = fr->ctr, se = fr->se;
    tkc_var_set_int(tk, app->var_fr_ctr, ctr + 3);
    tkc_var_set_int(tk, app->var_fr_se, se ^ 1);
    app_on_frame_fields_changed(app);
    fr = app_current_frame(app);
    if (!fr || fr->ctr != ((ctr + 3) & 0xFF) || fr->se != ((se ^ 1) & 0xFF))
        return failed("edit 1: the frame's ctr/se did not change");
    say("edit frame.ctr %lld -> %lld", (long long)ctr, (long long)fr->ctr);
    say("edit frame.se %lld -> %lld", (long long)se, (long long)fr->se);

    size_t n = 0;
    CGFrame **frs = app_current_frames(app, &n);
    int64_t at = -1;
    const char *slot = NULL;
    for (size_t f = 0; f < n && !slot; f++) {
        FrameBox *fb = app_get_frame_box(app, frs[f]->box);
        for (int s = 0; s < 8 && !slot; s++) {
            const char *name = APP_BOX_SLOT_ORDER[s];
            if (!strcmp(name, "push_box") || (app_get_slot_raw(app, fb, name) & CONST_BOX_MASK) <= 0) continue;
            HitBox *hb = NULL;
            int64_t idx = app_resolve_box_for_slot(app, fb, name, &hb);
            if (hb && idx > 0) {
                slot = name;
                at = (int64_t)f;
            }
        }
    }
    free(frs);
    if (!slot) return failed("edit 1: no frame of norm_5lp has an editable box");
    app->current_frame_idx = at;
    app_sync_frame_to_ui(app);
    app->selected_box_slot = slot;
    tkc_var_set(tk, app->var_hb_slot, slot);
    app_sync_hitbox_fields_to_ui(app);
    fr = app_current_frame(app);
    int64_t fb_old = fr->box;
    HitBox *hb = NULL;
    int64_t hb_old = app_resolve_box_for_slot(app, app_get_frame_box(app, fr->box), slot, &hb);
    int64_t x_old = hb ? hb->x : 0;
    if (!app_nudge_box(app, 1, 0, 0, 0, "move")) return failed("edit 1: the box move was refused");
    fr = app_current_frame(app);
    hb = NULL;
    int64_t hb_new = app_resolve_box_for_slot(app, app_get_frame_box(app, fr->box), slot, &hb);
    if (!hb || hb->x == x_old) return failed("edit 1: the box did not move");
    say("box frame=%lld slot=%s face_right=%s fb=%lld->%lld hb=%lld->%lld x=%lld->%lld", (long long)at, slot,
        tkc_var_get(tk, app->var_face_right), (long long)fb_old, (long long)fr->box, (long long)hb_old,
        (long long)hb_new, (long long)x_old, (long long)hb->x);
    return 0;
}

/* 2. the move's active hit row: damage + 1, a ground bounce of height 64 */
static int edit_hit_and_bounce(App *app)
{
    Tkc *tk = app->tk;
    if (app->no_active_hit_data) return failed("edit 2: norm_5lp has no active hit row");
    HitData *hd = app_current_hit_data(app);
    if (!hd) return failed("edit 2: no hit row");
    say("hit atck_no=%lld", (long long)app->current_atck_no);
    int64_t dmg = hd->damage;
    tkc_var_set_int(tk, app->var_hd_damage, (dmg + 1) & 255);
    app_on_hit_data_changed(app);
    hd = app_current_hit_data(app);
    if (!hd || hd->damage != ((dmg + 1) & 255)) return failed("edit 2: the damage did not change");
    say("edit hit.damage %lld -> %lld", (long long)dmg, (long long)hd->damage);

    size_t before = app->bounce_rules.n;
    tkc_var_set(tk, app->var_bounce_prop, "1");
    tkc_var_set(tk, app->var_bounce_need_air, "0");
    tkc_var_set(tk, app->var_bounce_no_fly, "0");
    tkc_var_set(tk, app->var_bounce_height, "64");
    app_on_bounce_changed(app);
    size_t idx = app->bounce_rules.n;
    for (size_t i = 0; i < app->bounce_rules.n; i++) {
        const BounceRule *r = &app->bounce_rules.v[i];
        if (r->pl_type == run.char_id && r->atck_no == app->current_atck_no) idx = i;
    }
    if (idx == app->bounce_rules.n || !app->bounce_dirty) return failed("edit 2: no bounce rule was set");
    const BounceRule *r = &app->bounce_rules.v[idx];
    if (r->prop != 1 || r->need_air || r->no_fly_screen || r->height != 64.0)
        return failed("edit 2: the bounce rule is not the one asked for");
    say("bounce index=%zu of=%zu->%zu prop=%lld need_air=%lld no_fly=%lld height=%.2f comment=%s", idx, before,
        app->bounce_rules.n, (long long)r->prop, (long long)r->need_air, (long long)r->no_fly_screen, r->height,
        s0(r->comment));
    return 0;
}

/* 3. the first normal whiff entry + 1, Alpha = pl00_sp_hadou level 0, walk_fwd 1100, sp_hadou renamed */
static int edit_ryu_rest(App *app)
{
    Tkc *tk = app->tk;
    if (!app->n_whiff_normal || !app->atck_gauge_tbl.n) return failed("edit 3: no normal whiff table");
    int64_t w0 = app->atck_gauge_tbl.v[0];
    tkc_var_set_int(tk, app->var_whiff_normal[0], w0 + 1);
    app_apply_normal_whiff_table(app);
    if (!app->normal_whiff_dirty || app->atck_gauge_tbl.v[0] != w0 + 1)
        return failed("edit 3: the normal whiff entry did not change");
    say("edit whiff_normal[0] %lld -> %lld", (long long)w0, (long long)app->atck_gauge_tbl.v[0]);

    if (!app->src_stage) return failed("edit 3: no source stage");
    FdAssists as = {0};
    src_stage_assists(app->src_stage, &as);
    const FdAssistInfo *alpha = NULL;
    for (size_t i = 0; i < as.n; i++)
        if (!strcmp(as.v[i].slot, "alpha")) alpha = &as.v[i];
    if (!alpha) {
        frame_data_assists_free(&as);
        return failed("edit 3: Ryu has no alpha assist");
    }
    char *old = alpha->has_level ? fmt("%s/%lld", s0(alpha->macro), (long long)alpha->level)
                                 : fmt("%s/None", s0(alpha->macro));
    frame_data_assists_free(&as);
    SmapVal wv;
    if (!smap_get(&app->assist_widgets, "alpha", &wv)) {
        free(old);
        return failed("edit 3: the Assists workspace has no alpha slot");
    }
    const StrMap *w = wv.p;
    size_t ops0 = app->src_stage->ops.n;
    tkc_var_set(tk, var_of(w, "move"), "pl00_sp_hadou");
    app_assist_changed(app, "alpha", "move", false, 0);
    size_t ops1 = app->src_stage->ops.n;
    if (!smap_get(&app->assist_widgets, "alpha", &wv)) {
        free(old);
        return failed("edit 3: the alpha slot went away");
    }
    w = wv.p;
    tkc_var_set(tk, var_of(w, "level"), "L");
    app_assist_changed(app, "alpha", "level", false, 0);
    size_t ops2 = app->src_stage->ops.n;
    src_stage_assists(app->src_stage, &as);
    alpha = NULL;
    for (size_t i = 0; i < as.n; i++)
        if (!strcmp(as.v[i].slot, "alpha")) alpha = &as.v[i];
    bool good = alpha && !strcmp(s0(alpha->macro), "pl00_sp_hadou") && alpha->has_level && alpha->level == 0;
    char *now = alpha ? fmt("%s/%lld", s0(alpha->macro), (long long)alpha->level) : util_xstrdup("none");
    frame_data_assists_free(&as);
    if (!good || ops2 == ops0) {
        int rc = failed("edit 3: the alpha assist is %s, not pl00_sp_hadou/0", now);
        free(old);
        free(now);
        return rc;
    }
    say("edit assist.alpha %s -> %s ops=%zu->%zu->%zu", old, now, ops0, ops1, ops2);
    free(old);
    free(now);

    SmapVal fv;
    if (!smap_get(&app->char_fields, "walk_fwd", &fv)) return failed("edit 3: the Character workspace has no walk_fwd");
    const AppCharField *f = fv.p;
    int64_t walk = f->prop ? f->prop->value : 0;
    size_t ops3 = app->src_stage->ops.n;
    tkc_var_set(tk, f->var, "1100");
    SrcOp op;
    if (!app_char_field_op(app, "walk_fwd", &op) || !app_stage_op(app, &op) || app->src_stage->ops.n == ops3)
        return failed("edit 3: walk_fwd was not staged");
    say("edit prop.walk_fwd %lld -> 1100 ops=%zu->%zu", (long long)walk, ops3, app->src_stage->ops.n);

    const EdMove *em = pick_move(app, "Specials", NULL, "sp_hadou", "LP");
    if (!em) return failed("edit 3: no Specials sp_hadou LP move");
    const char *nv = var_of(&app->ov_vars, "name");
    if (!nv) return failed("edit 3: the Movelist workspace has no name field");
    char *old_name = util_xstrdup(tkc_var_get(tk, nv));
    tkc_var_set(tk, nv, "Stage 6 Fireball");
    app_override_field_edited(app, "name");
    const PyJson *moves = pyjson_obj_get(app->overrides, "moves");
    const PyJson *had = moves ? pyjson_obj_get(moves, "sp_hadou") : NULL;
    const PyJson *name = had ? pyjson_obj_get(had, "name") : NULL;
    bool renamed = name && pyjson_type(name) == PYJSON_STRING && !strcmp(pyjson_get_str(name), "Stage 6 Fireball");
    if (!renamed || !app_overrides_dirty(app)) {
        free(old_name);
        return failed("edit 3: sp_hadou was not renamed");
    }
    say("edit override.sp_hadou.name %s -> Stage 6 Fireball", old_name);
    free(old_name);
    return 0;
}

/* 4. Sakura's traits */
static int edit_traits(App *app)
{
    Tkc *tk = app->tk;
    if (app->form_idx != 0) return failed("edit 4: Sakura is not in her default form");
    say("form %d", app->form_idx);
    StrList old = override_edit_get_traits(app->overrides);
    StrBuf sb;
    sb_init(&sb);
    for (size_t i = 0; i < old.n; i++) {
        if (i) sb_puts(&sb, " | ");
        sb_puts(&sb, old.v[i]);
    }
    strlist_free(&old);
    TKC(tk, app->txt_traits, "delete", "1.0", "end");
    TKC(tk, app->txt_traits, "insert", "1.0", "Stage 6 Sakura");
    app_override_traits_edited(app);
    StrList now = override_edit_get_traits(app->overrides);
    bool good = now.n == 1 && !strcmp(now.v[0], "Stage 6 Sakura") && app_overrides_dirty(app);
    strlist_free(&now);
    if (!good) {
        sb_free(&sb);
        return failed("edit 4: the traits did not change");
    }
    say("edit override.traits %s -> Stage 6 Sakura", sb.s ? sb.s : "");
    sb_free(&sb);
    return 0;
}

/* 5. Strider: sp_gram LP's jump + special cancels, the Ouroboros timer 270 */
static int edit_strider(App *app)
{
    Tkc *tk = app->tk;
    if (!pick_move(app, "Specials", NULL, "sp_gram", "LP")) return failed("edit 5: no Specials sp_gram LP move");
    size_t n_before = app->cancel_rules.n;
    tkc_var_set(tk, app->var_cancel_jump, "1");
    tkc_var_set(tk, app->var_cancel_special, "1");
    tkc_var_set(tk, app->var_cancel_hyper, "0");
    app_on_cancel_changed(app);
    size_t idx = app->cancel_rules.n;
    for (size_t i = 0; i < app->cancel_rules.n; i++) {
        const CancelRule *r = &app->cancel_rules.v[i];
        if (r->pl_type == run.char_id && r->flags == 0x03 && r->act_kind == 1 && r->vers == 0) idx = i;
    }
    if (idx == app->cancel_rules.n || !app->cancel_dirty) return failed("edit 5: no special-move cancel rule was set");
    const CancelRule *r = &app->cancel_rules.v[idx];
    say("cancel index=%zu of=%zu->%zu act_kind=%lld move_id=%lld flags=0x%02llx comment=%s", idx, n_before,
        app->cancel_rules.n, (long long)r->act_kind, (long long)r->move_id, (unsigned long long)r->flags,
        s0(r->comment));

    const char *tv = var_of(&app->timer_vars, "pl05_sp_ouroboros");
    if (!tv || !app->src_stage) return failed("edit 5: the Assists workspace has no pl05_sp_ouroboros timer");
    FdTimers ts = {0};
    src_stage_timers(app->src_stage, &ts);
    int64_t old = -1;
    for (size_t i = 0; i < ts.n; i++)
        if (!strcmp(ts.v[i].macro, "pl05_sp_ouroboros")) old = ts.v[i].frames;
    frame_data_timers_free(&ts);
    if (old != 240) return failed("edit 5: the Ouroboros timer is %lld, not 240", (long long)old);
    size_t ops0 = app->src_stage->ops.n;
    tkc_var_set(tk, tv, "270");
    app_timer_changed(app, "pl05_sp_ouroboros");
    src_stage_timers(app->src_stage, &ts);
    int64_t now = -1;
    for (size_t i = 0; i < ts.n; i++)
        if (!strcmp(ts.v[i].macro, "pl05_sp_ouroboros")) now = ts.v[i].frames;
    frame_data_timers_free(&ts);
    if (now != 270 || app->src_stage->ops.n == ops0) return failed("edit 5: the Ouroboros timer was not staged");
    say("edit timer.pl05_sp_ouroboros %lld -> %lld ops=%zu->%zu", (long long)old, (long long)now, ops0,
        app->src_stage->ops.n);
    return 0;
}

/* ---- the outputs ---- */

static int emit(const char *rel)
{
    char *src = native(run.root, rel), *dst = native(run.out, rel);
    char *dir = util_xstrdup(dst);
    char *cut = strrchr(dir, '\\');
    if (cut) *cut = 0;
    int rc = 0;
    if (!util_mkdirs(dir) || !CopyFileA(src, dst, FALSE))
        rc = failed("cannot copy %s into --out (error %lu)", rel, (unsigned long)GetLastError());
    else strlist_push(&run.emitted, rel);
    free(src);
    free(dst);
    free(dir);
    return rc;
}

static int str_cmp(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static bool emitted(const char *rel)
{
    for (size_t i = 0; i < run.emitted.n; i++)
        if (!strcmp(run.emitted.v[i], rel)) return true;
    return false;
}

/* every file the Save created or changed, the four data files, the DAT and the override file */
static int emit_saved(const Ents *before, const Ents *after)
{
    int rc = 0;
    for (size_t i = 0; i < before->n && !rc; i++)
        if (!ent_find(after, before->v[i].rel)) rc = failed("the Save removed %s", before->v[i].rel);
    for (size_t i = 0; i < after->n && !rc; i++) {
        const Ent *e = &after->v[i], *b = ent_find(before, e->rel);
        if (!b || b->size != e->size || b->hash != e->hash) rc = emit(e->rel);
    }
    char *always[6];
    size_t n = 0;
    always[n++] = fmt("ports/build-dist/disc/PL%s_DAT.BIN", run.HX);
    always[n++] = fmt("data/char_%s.c", run.hx);
    always[n++] = fmt("data/frame_box%s.c", run.hx);
    always[n++] = fmt("data/hit_%s.c", run.hx);
    always[n++] = fmt("data/hit_dt%s.c", run.hx);
    always[n++] = fmt("tools/move_editor/move_overrides/char_%s.json", run.hx);
    for (size_t i = 0; i < n; i++) {
        if (!rc && !emitted(always[i]) && ent_find(after, always[i])) rc = emit(always[i]);
        free(always[i]);
    }
    return rc;
}

static bool same_bytes(const char *path, const unsigned char *b, size_t n, bool had)
{
    size_t m = 0;
    unsigned char *now = util_read_bytes(path, &m);
    bool same = had ? now && m == n && (!n || !memcmp(now, b, n)) : !now && !exists(path);
    free(now);
    return same;
}

/* Step 3: the real temporary page on the saved copy, then the restore */
static int temp_page(App *app)
{
    char *dat = fmt("%s\\ports\\build-dist\\disc\\PL%s_DAT.BIN", run.root, run.HX);
    char *page_rel = fmt("ports/build-dist/movelists/char_%s.ml", run.hx);
    char *page = native(run.root, page_rel);
    char *tmp = fmt("%s\\save_dump_tmp", run.root);
    size_t dat_n = 0, page_n = 0;
    unsigned char *dat_b = util_read_bytes(dat, &dat_n), *page_b = util_read_bytes(page, &page_n);
    bool page_had = page_b != NULL;
    int rc = 0;
    char *err = NULL;
    if (!dat_b) rc = failed("cannot read the saved DAT");
    else if (exists(tmp) || !util_mkdirs(tmp)) rc = failed("cannot make the temporary folder %s", tmp);
    bool prepared = false;
    if (!rc) {
        app->test_temp_parent = tmp;
        prepared = app_prepare_temp_test_patch(app, false, &err);
        if (!prepared) rc = failed("the temporary page failed: %s", s0(err));
        else if (!app->test_ml_backup)
            rc = failed("the temporary page was not written: %s", tkc_var_get(app->tk, app->var_status));
    }
    free(err);
    if (!rc) {
        size_t n = 0;
        unsigned char *b = util_read_bytes(page, &n);
        if (!b) rc = failed("the temporary page %s cannot be read", page_rel);
        else say("page written %s size=%zu", page_rel, n);
        free(b);
        if (!rc) rc = emit(page_rel);
    }
    if (prepared) {
        bool restored = app_restore_temp_test_patch(app);
        if (!rc && !restored) rc = failed("the restore said nothing was restored");
    }
    app->test_temp_parent = NULL;
    if (!rc && !same_bytes(dat, dat_b, dat_n, true)) rc = failed("the saved DAT is not back byte for byte");
    if (!rc && !same_bytes(page, page_b, page_n, page_had))
        rc = failed("the installed page is not back byte for byte");
    if (!rc) say("restored PL%s_DAT.BIN size=%zu, char_%s.ml %s", run.HX, dat_n, run.hx,
                 page_had ? "as before" : "absent as before");
    if (exists(tmp) && !RemoveDirectoryA(tmp) && !rc)
        rc = failed("the temporary folder %s is not empty after the restore", tmp);
    free(dat);
    free(page_rel);
    free(page);
    free(tmp);
    free(dat_b);
    free(page_b);
    return rc;
}

/* the edits of one character, then the Save, the outputs and the temporary page */
static int run_char(App *app)
{
    int rc = check_app_roots(app);
    if (rc) return rc;
    say("char %s", run.hx);
    if (run.char_id == 0x00) {
        if (!rc) rc = edit_frame_and_box(app);
        if (!rc) rc = edit_hit_and_bounce(app);
        if (!rc) rc = edit_ryu_rest(app);
    } else if (run.char_id == 0x22) {
        rc = edit_traits(app);
    } else {
        rc = edit_strider(app);
    }
    if (rc) return rc;
    if (run.bad_dialog || run.tk_errors) return failed("an edit showed a dialog or a callback died");

    Ents before;
    if (!scan(run.root, &before)) {
        ents_free(&before);
        return failed("cannot read the fixture before the Save");
    }
    tkc_var_set(app->tk, app->var_update_ml, "0");
    rc = check_app_roots(app);
    bool saved = !rc && app_save_all(app);
    say("status %s", tkc_var_get(app->tk, app->var_status));
    if (!rc && !saved) rc = failed("the Save did not finish");
    if (!rc && (run.bad_dialog || run.tk_errors)) rc = failed("the Save showed a dialog or a callback died");
    if (!rc && app_measure_running(app)) rc = failed("the Save started a measurement");
    if (!rc && app_rebuild_running(app)) rc = failed("the Save started a rebuild");
    if (!rc && (run.tool_asked || run.spawn_asked)) rc = failed("the Save asked for a child process");
    if (!rc && app->src_stage && app->src_stage->ops.n) rc = failed("source edits are still staged after the Save");
    Ents after = {0};
    if (!rc && !scan(run.root, &after)) rc = failed("cannot read the fixture after the Save");
    if (!rc) rc = emit_saved(&before, &after);
    if (!rc) rc = check_app_roots(app);
    if (!rc) rc = temp_page(app);
    if (!rc && (run.bad_dialog || run.tk_errors || run.tool_asked || run.spawn_asked))
        rc = failed("the temporary page showed a dialog, a callback died or a child process was asked for");
    Ents last = {0};
    if (!rc && !scan(run.root, &last)) rc = failed("cannot read the fixture after the restore");
    for (size_t i = 0; !rc && i < last.n; i++) {
        const Ent *a = ent_find(&after, last.v[i].rel);
        if (!a || a->size != last.v[i].size || a->hash != last.v[i].hash)
            rc = failed("%s changed after the Save (the temporary page or the restore)", last.v[i].rel);
    }
    if (!rc && last.n != after.n) rc = failed("a file of the saved fixture is gone after the restore");
    ents_free(&before);
    ents_free(&after);
    ents_free(&last);
    if (rc) return rc;
    if (run.emitted.n) qsort(run.emitted.v, run.emitted.n, sizeof *run.emitted.v, str_cmp);
    for (size_t i = 0; i < run.emitted.n; i++) {
        char *p = native(run.out, run.emitted.v[i]);
        size_t n = 0;
        unsigned char *b = util_read_bytes(p, &n);
        free(p);
        if (!b) return failed("the output %s cannot be read", run.emitted.v[i]);
        free(b);
        say("emitted %s size=%zu", run.emitted.v[i], n);
    }
    say("done %s files=%zu", run.hx, run.emitted.n);
    return 0;
}

static void usage(void)
{
    fprintf(stderr, "usage: %s --root <fixture> --out <empty folder> --char <00|22|05>\n", PROG);
}

int main(int argc, char **argv)
{
    const char *root_arg = NULL, *out_arg = NULL, *char_arg = NULL;
    for (int i = 1; i < argc; i++) {
        const char **slot = !strcmp(argv[i], "--root") ? &root_arg
                            : !strcmp(argv[i], "--out") ? &out_arg
                            : !strcmp(argv[i], "--char") ? &char_arg
                                                         : NULL;
        if (!slot || i + 1 >= argc) {
            usage();
            return EXIT_REFUSED;
        }
        *slot = argv[++i];
    }
    if (!root_arg || !out_arg || !char_arg) {
        usage();
        return EXIT_REFUSED;
    }
    if (!strcmp(char_arg, "00")) run.char_id = 0x00;
    else if (!strcmp(char_arg, "22")) run.char_id = 0x22;
    else if (!strcmp(char_arg, "05")) run.char_id = 0x05;
    else return refuse("--char must be 00, 22 or 05 (the comparison's three characters), not %s", char_arg);
    snprintf(run.hx, sizeof run.hx, "%02x", (unsigned)run.char_id);
    snprintf(run.HX, sizeof run.HX, "%02X", (unsigned)run.char_id);

    char *root = NULL, *out = NULL;
    int rc = check_paths(root_arg, out_arg, &root, &out);
    if (rc) return rc;
    run.root = root;
    run.out = out;
    rc = check_fixture();
    if (rc) return rc;
    if (!exists(out) && !util_mkdirs(out)) return failed("cannot make %s", out);

    /* every root seam is the fixture before the App is made; nothing may start a child process */
    calc_root_set(root);
    gen_build_set_src_root(root);
    editor_data_set_tool_argv(refusing_tool, NULL);
    app_theme_uses_dark = light_theme;
    app_clock = fixed_app_clock;
    char *no_cmake = fmt("%s\\save_dump_no_cmake\\cmake.exe", out);

    char *err = NULL;
    Tkc *tk = tkc_new(true, &err);
    if (!tk) {
        rc = failed("Tk did not start: %s", s0(err));
        free(err);
        return rc;
    }
    tkc_set_error_handler(tk, on_tk_error, NULL);
    tkc_set_msg_hook(tk, on_dialog, NULL);
    App *volatile app = NULL;
    util_die_hook = die_hook;
    if (setjmp(die_jump)) {
        util_die_hook = NULL;
        rc = failed("the editor stopped: %s", die_text);
        fflush(stdout);
        return rc; /* the process ends: nothing else of the App may run after a die in the middle of it */
    }
    app = app_new(tk, root);
    app->game_root = NULL;
    app->rebuild_cmake = no_cmake;
    app->test_spawn = refusing_spawn;
    app->test_temp_parent = NULL;
    app->backup_mgr.clock = fixed_backup_clock;
    app->backup_mgr.clock_ctx = NULL;
    if (!app->char_data) rc = failed("Ryu did not load: %s", tkc_var_get(tk, app->var_status));
    if (!rc && run.char_id != 0x00 && !app_load_char(app, run.char_id, false))
        rc = failed("pl%s did not load: %s", run.hx, tkc_var_get(tk, app->var_status));
    if (!rc && app->char_id != run.char_id) rc = failed("the loaded character is %02x", (unsigned)app->char_id);
    if (!rc) rc = run_char(app);
    if (!rc && (run.bad_dialog || run.tk_errors || run.tool_asked || run.spawn_asked))
        rc = failed("a dialog, a callback error or a child process came up");
    if (!rc && run.char_id != 0x22 && run.code_edited_asked != 1)
        rc = failed("\"C Code Edited\" was asked %d times, not once", run.code_edited_asked);
    if (!rc && run.char_id == 0x22 && run.code_edited_asked)
        rc = failed("\"C Code Edited\" was asked for Sakura, whose edit writes no source");

    if (TKC_TRY(tk, "winfo", "exists", ".") && !strcmp(tkc_result(tk), "1")) tkc_destroy(tk, ".");
    app_free(app);
    tkc_free(tk);
    util_die_hook = NULL;
    editor_data_set_tool_argv(NULL, NULL);
    strlist_free(&run.emitted);
    free(no_cmake);
    free(root);
    free(out);
    return rc;
}
