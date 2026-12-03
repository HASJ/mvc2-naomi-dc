/* The Tk bridge: see tkc.h. The only editor file that includes tcl.h and tk.h. */
#include "tkc.h"

#include <limits.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <tcl.h>
#include <tk.h>
#include <windows.h>

/* A C function behind a Tcl command: of tkc_command / tkc_on_destroy (fn), tkc_command_args (afn), or tkc_bind
 * (efn). Freed when Tcl deletes the command and no call of it is running, so a callback can destroy its own owner. */
typedef struct {
    Tkc *tk;
    Tcl_Command token;
    TkcFn fn;
    TkcArgsFn afn;
    TkcEventFn efn;
    void *ctx;
    char *name;     /* the command's name */
    char *owner;    /* the widget path whose tkc_destroy deletes the command, or NULL */
    char *bind_key; /* "<tag>\x01<sequence>" of a binding, or NULL */
    int busy;       /* calls of it running now */
    bool on_destroy;
    bool destroy_fired;
    bool dead;    /* deleted while a callback ran: it calls nothing, and Tcl deletes it at idle (flush_dead) */
    bool deleted; /* Tcl has deleted the command */
} Cb;

typedef struct {
    Tkc *tk;
    char *var;
    TkcFn fn;
    void *ctx;
    int busy;
    bool dead;
} Trace;

struct TkcTimer {
    Tkc *tk;
    Tcl_TimerToken token;
    TkcTimer **slot; /* NULL: fire and forget */
    TkcFn fn;
    void *ctx;
    bool idle;
    bool deferred;
};

struct TkcImage {
    TkcImage **slot;
    const char *name; /* in tk->names, lives until tkc_free */
};

struct Tkc {
    Tcl_Interp *interp;
    size_t paths;      /* the n of the last tkc_path */
    size_t commands;   /* the n of the last command tkc_command or tkc_bind made */
    size_t image_seq;  /* the n of the last image tkc_photo_png made */
    VEC(char *) names; /* the paths, variable, command and image names handed out, freed by tkc_free */
    StrMap vars;       /* live variables created by tkc_var (1 = live, 0 = dropped) */
    char *err;         /* the message of the last failed command */
    char *var_value;   /* the copy the last tkc_var_get returned */
    VEC(Cb *) cbs;     /* every command's record not freed yet */
    VEC(Trace *) traces;
    VEC(TkcTimer *) timers; /* the pending ones */
    VEC(TkcImage *) images; /* live images, deleted by tkc_image_delete or tkc_free */
    void (*on_error)(void *ctx, const char *msg); /* NULL: the message box */
    void *on_error_ctx;
    TkcMsgHook msg_hook;
    void *msg_hook_ctx;
    int running;                  /* entries of this Tkc running now: tkc_free refuses to run inside one */
    int idle_depth;               /* idle timer callbacks running now */
    Tcl_TimerToken promote_token; /* 0ms timer promoting deferred idle calls */
    bool idle_pending;            /* flush_dead is scheduled with Tcl_DoWhenIdle */
    bool closing;                 /* in tkc_free: no C function runs any more */
    bool quiet;                   /* withdrawn: this thread's windows are never activated (see quiet_start) */
};

static int depth; /* the entries from Tcl into C running now that have a recovery point, of every Tkc */

/* ---- the program's folder and Tcl's process-wide start ---- */

static char *exe_dir; /* the program's folder with forward slashes, malloc'ed once */

static void tcl_start(void)
{
    static bool started;
    if (started) return;
    started = true;
    wchar_t wpath[32768];
    DWORD n = GetModuleFileNameW(NULL, wpath, (DWORD)(sizeof wpath / sizeof *wpath));
    if (n == 0 || n >= sizeof wpath / sizeof *wpath) util_die("tk: cannot read the program's path");
    int len = WideCharToMultiByte(CP_UTF8, 0, wpath, (int)n, NULL, 0, NULL, NULL);
    char *path = util_xmalloc((size_t)len + 1);
    WideCharToMultiByte(CP_UTF8, 0, wpath, (int)n, path, len, NULL, NULL);
    path[len] = '\0';
    for (char *p = path; *p; p++)
        if (*p == '\\') *p = '/';
    Tcl_FindExecutable(path);
    char *slash = strrchr(path, '/');
    if (slash) *slash = '\0';
    exe_dir = path;

    /* Tcl looked for its encodings at the place MSYS2 built it for; the program's own copy is in tcl/tcl8.6. */
    StrBuf enc;
    sb_init(&enc);
    sb_printf(&enc, "%s/tcl/tcl8.6/encoding", exe_dir);
    Tcl_Obj *dirs = Tcl_NewListObj(0, NULL);
    Tcl_IncrRefCount(dirs);
    Tcl_ListObjAppendElement(NULL, dirs, Tcl_NewStringObj(enc.s, -1));
    Tcl_SetEncodingSearchPath(dirs);
    Tcl_DecrRefCount(dirs);
    sb_free(&enc);
    Tcl_DString name;
    Tcl_SetSystemEncoding(NULL, Tcl_GetEncodingNameFromEnvironment(&name));
    Tcl_DStringFree(&name);
}

static int bgerror_proc(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[]);
static char *trace_proc(ClientData cd, Tcl_Interp *interp, const char *part1, const char *part2, int flags);
static void timer_proc(ClientData cd);
static void promote_deferred_idle(ClientData cd);
static void cb_free(Tkc *tk, Cb *cb);
static void cb_delete(Tkc *tk, Cb *cb);
static void flush_dead(ClientData cd);
static void unwait(Tkc *tk);

static const char *keep(Tkc *tk, char *s)
{
    VEC_PUSH(&tk->names, s);
    return s;
}

static void set_err(Tkc *tk, const char *msg)
{
    free(tk->err);
    tk->err = util_xstrdup(msg);
}

/* ---- start and end ---- */

static bool set_library(Tcl_Interp *interp, const char *var, const char *sub)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s/tcl/%s", exe_dir, sub);
    bool ok = Tcl_SetVar2(interp, var, NULL, sb.s, TCL_GLOBAL_ONLY | TCL_LEAVE_ERR_MSG) != NULL;
    sb_free(&sb);
    return ok;
}

/* ---- no foreground ----
 * Tk makes the first wrapper window it creates the thread's active window and gives it the focus (UpdateWrapper, even
 * for a withdrawn root), and "wm deiconify" ends in SetForegroundWindow; Windows then makes that window the foreground
 * one whenever the process may take it (it started from the foreground process, or the foreground lock timeout has run
 * out), which takes the user's keyboard focus from them. A CBT hook that refuses the activation comes too late: Windows
 * has already deactivated the user's window and left no foreground window at all. So the calls themselves are
 * refused: the import table of tk86.dll sends SetActiveWindow, SetFocus, SetForegroundWindow, ShowWindow and
 * SetWindowPos to the stubs below, which do what the real call does without the activation, for a thread that holds
 * a withdrawn Tkc (quiet_count) and call the real function for any other. */
static __thread int quiet_count;
static HWND(WINAPI *real_set_active)(HWND);
static HWND(WINAPI *real_set_focus)(HWND);
static BOOL(WINAPI *real_set_foreground)(HWND);
static BOOL(WINAPI *real_show_window)(HWND, int);
static BOOL(WINAPI *real_set_window_pos)(HWND, HWND, int, int, int, int, UINT);

static HWND WINAPI quiet_set_active(HWND h)
{
    return quiet_count ? GetActiveWindow() : real_set_active(h);
}

static HWND WINAPI quiet_set_focus(HWND h)
{
    return quiet_count ? GetFocus() : real_set_focus(h);
}

static BOOL WINAPI quiet_set_foreground(HWND h)
{
    return quiet_count ? FALSE : real_set_foreground(h);
}

static BOOL WINAPI quiet_show_window(HWND h, int cmd)
{
    if (quiet_count) {
        if (cmd == SW_SHOW) cmd = SW_SHOWNA;
        else if (cmd == SW_SHOWNORMAL || cmd == SW_RESTORE) cmd = SW_SHOWNOACTIVATE;
        else if (cmd == SW_SHOWMINIMIZED || cmd == SW_MINIMIZE || cmd == SW_FORCEMINIMIZE) cmd = SW_SHOWMINNOACTIVE;
        else if (cmd == SW_SHOWMAXIMIZED) cmd = SW_SHOWNOACTIVATE;
    }
    return real_show_window(h, cmd);
}

static BOOL WINAPI quiet_set_window_pos(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags)
{
    return real_set_window_pos(h, after, x, y, cx, cy, quiet_count ? flags | SWP_NOACTIVATE : flags);
}

/* Replaces the import-table entry of tk86.dll that points at user32's `name` with stub; *real gets the old target. */
typedef void (*AnyFn)(void);
static bool patch_import(HMODULE mod, const char *name, AnyFn stub, AnyFn *real)
{
    char *base = (char *)mod;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress); d->Name; d++) {
        if (_stricmp(base + d->Name, "user32.dll") != 0) continue;
        /* The loader has already replaced the IAT entries with function addresses. */
        if (!d->OriginalFirstThunk || !d->FirstThunk) return false;
        IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + d->OriginalFirstThunk);
        IMAGE_THUNK_DATA *addrs = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, addrs++) {
            if (names->u1.Ordinal & IMAGE_ORDINAL_FLAG) continue;
            IMAGE_IMPORT_BY_NAME *by_name = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
            if (strcmp((const char *)by_name->Name, name) != 0) continue;
            DWORD old;
            if (!VirtualProtect(&addrs->u1.Function, sizeof addrs->u1.Function, PAGE_READWRITE, &old)) return false;
            *real = (AnyFn)addrs->u1.Function;
            addrs->u1.Function = (DWORD_PTR)stub;
            VirtualProtect(&addrs->u1.Function, sizeof addrs->u1.Function, old, &old);
            return true;
        }
    }
    return false;
}

/* Once per process; false (and one warning on stderr) when Tk's import table is not what it expects, and then the
 * process may take the foreground as before. */
static bool quiet_install(void)
{
    static int state; /* 0 not tried, 1 installed, -1 failed */
    if (state) return state > 0;
    HMODULE tk = GetModuleHandleA("tk86.dll");
    bool ok = tk != NULL;
    ok = ok && patch_import(tk, "SetActiveWindow", (AnyFn)quiet_set_active, (AnyFn *)&real_set_active);
    ok = ok && patch_import(tk, "SetFocus", (AnyFn)quiet_set_focus, (AnyFn *)&real_set_focus);
    ok = ok && patch_import(tk, "SetForegroundWindow", (AnyFn)quiet_set_foreground, (AnyFn *)&real_set_foreground);
    ok = ok && patch_import(tk, "ShowWindow", (AnyFn)quiet_show_window, (AnyFn *)&real_show_window);
    ok = ok && patch_import(tk, "SetWindowPos", (AnyFn)quiet_set_window_pos, (AnyFn *)&real_set_window_pos);
    if (!ok)
        fprintf(stderr, "tkc: warning: Tk window activation could not be turned off; it may take the foreground\n");
    state = ok ? 1 : -1;
    return ok;
}

Tkc *tkc_new(bool withdrawn, char **err)
{
    if (err) *err = NULL;
    tcl_start();
    bool quiet = withdrawn && quiet_install();
    if (quiet) quiet_count++;
    Tcl_Interp *interp = Tcl_CreateInterp();
    const char *stage = "Tcl";
    if (!set_library(interp, "tcl_library", "tcl8.6") || !set_library(interp, "tk_library", "tk8.6")) goto fail;
    if (Tcl_Init(interp) != TCL_OK) goto fail;
    stage = "Tk";
    if (Tk_Init(interp) != TCL_OK) goto fail;
    Tkc *tk = util_xcalloc(1, sizeof *tk);
    tk->interp = interp;
    tk->quiet = quiet;
    smap_init(&tk->vars);
    TKC(tk, "namespace", "eval", "::mv", "");
    Tcl_CreateObjCommand(interp, "::mv::bgerror", bgerror_proc, tk, NULL);
    TKC(tk, "interp", "bgerror", "", "::mv::bgerror");
    if (withdrawn) TKC(tk, "wm", "withdraw", ".");
    return tk;
fail:
    if (err) {
        StrBuf sb;
        sb_init(&sb);
        sb_printf(&sb, "%s cannot start: %s", stage, Tcl_GetStringResult(interp));
        *err = sb_take(&sb);
    }
    Tcl_DeleteInterp(interp);
    if (quiet) quiet_count--;
    return NULL;
}

void tkc_free(Tkc *tk)
{
    if (!tk) return;
    if (tk->running) util_die("tk: tkc_free inside a callback of the same Tkc");
    tk->closing = true;
    if (tk->idle_pending) Tcl_CancelIdleCall(flush_dead, tk);
    if (tk->promote_token) {
        Tcl_DeleteTimerHandler(tk->promote_token);
        tk->promote_token = NULL;
    }
    unwait(tk);
    flush_dead(tk); /* depth 0 for this Tkc: its dead commands are deleted now */
    for (size_t i = 0; i < tk->timers.n; i++) {
        TkcTimer *t = tk->timers.v[i];
        if (t->idle && !t->deferred) Tcl_CancelIdleCall(timer_proc, t);
        else if (!t->idle) Tcl_DeleteTimerHandler(t->token);
        if (t->slot && *t->slot == t) *t->slot = NULL;
        free(t);
    }
    VEC_FREE(&tk->timers);
    for (size_t i = 0; i < tk->images.n; i++) {
        TkcImage *img = tk->images.v[i];
        if (!Tcl_InterpDeleted(tk->interp)) tkc_try(tk, "image", "delete", img->name, (const char *)NULL);
        if (img->slot && *img->slot == img) *img->slot = NULL;
        free(img);
    }
    VEC_FREE(&tk->images);
    for (size_t i = 0; i < tk->traces.n; i++) {
        Trace *tr = tk->traces.v[i];
        Tcl_UntraceVar2(tk->interp, tr->var, NULL, TCL_TRACE_WRITES | TCL_GLOBAL_ONLY, trace_proc, tr);
        free(tr->var);
        free(tr);
    }
    VEC_FREE(&tk->traces);
    if (!Tcl_InterpDeleted(tk->interp)) {
        tkc_try(tk, "destroy", ".", (const char *)NULL);
        Tcl_DeleteInterp(tk->interp); /* deletes the commands: cmd_deleted frees their records */
    }
    while (tk->cbs.n) cb_free(tk, tk->cbs.v[tk->cbs.n - 1]);
    VEC_FREE(&tk->cbs);
    smap_free(&tk->vars);
    for (size_t i = 0; i < tk->names.n; i++) free(tk->names.v[i]);
    VEC_FREE(&tk->names);
    free(tk->err);
    free(tk->var_value);
    if (tk->quiet) quiet_count--;
    free(tk);
}

/* ---- commands ---- */

bool tkc_try_v(Tkc *tk, const char *const *argv, size_t argc)
{
    if (argc == 0) util_die("tk: a command with no words");
    if (argc > INT_MAX) util_die("tk: a command of %zu words", argc);
    Tcl_Obj *small[16];
    Tcl_Obj **objv = argc <= sizeof small / sizeof *small ? small : util_xmalloc(argc * sizeof *objv);
    for (size_t i = 0; i < argc; i++) {
        objv[i] = Tcl_NewStringObj(argv[i], -1);
        Tcl_IncrRefCount(objv[i]);
    }
    int rc = Tcl_EvalObjv(tk->interp, (int)argc, objv, TCL_EVAL_GLOBAL);
    for (size_t i = 0; i < argc; i++) Tcl_DecrRefCount(objv[i]);
    if (objv != small) free(objv);
    if (tk->promote_token && tk->idle_depth == 0) {
        Tcl_DeleteTimerHandler(tk->promote_token);
        promote_deferred_idle(tk);
    }
    if (rc == TCL_OK) return true;
    set_err(tk, Tcl_GetStringResult(tk->interp));
    return false;
}

typedef VEC(const char *) Words;

static void collect(Words *w, const char *first, va_list ap)
{
    VEC_PUSH(w, first);
    for (const char *s = va_arg(ap, const char *); s; s = va_arg(ap, const char *)) VEC_PUSH(w, s);
}

bool tkc_try(Tkc *tk, const char *first, ...)
{
    Words w = {0};
    va_list ap;
    va_start(ap, first);
    collect(&w, first, ap);
    va_end(ap);
    bool ok = tkc_try_v(tk, w.v, w.n);
    VEC_FREE(&w);
    return ok;
}

void tkc_cmd(Tkc *tk, const char *first, ...)
{
    Words w = {0};
    va_list ap;
    va_start(ap, first);
    collect(&w, first, ap);
    va_end(ap);
    bool ok = tkc_try_v(tk, w.v, w.n);
    VEC_FREE(&w);
    if (!ok) util_die("tk: %s", tk->err);
}

const char *tkc_error(Tkc *tk)
{
    return tk->err ? tk->err : "";
}

const char *tkc_result(Tkc *tk)
{
    return Tcl_GetStringResult(tk->interp);
}

bool tkc_result_int(Tkc *tk, int64_t *out)
{
    Tcl_WideInt w;
    if (Tcl_GetWideIntFromObj(NULL, Tcl_GetObjResult(tk->interp), &w) != TCL_OK) return false;
    *out = (int64_t)w;
    return true;
}

bool tkc_result_double(Tkc *tk, double *out)
{
    return Tcl_GetDoubleFromObj(NULL, Tcl_GetObjResult(tk->interp), out) == TCL_OK;
}

StrList tkc_result_list(Tkc *tk)
{
    StrList out = {0};
    int n;
    Tcl_Obj **items;
    if (Tcl_ListObjGetElements(tk->interp, Tcl_GetObjResult(tk->interp), &n, &items) != TCL_OK)
        util_die("tk: %s", Tcl_GetStringResult(tk->interp));
    for (int i = 0; i < n; i++) strlist_push(&out, Tcl_GetString(items[i]));
    return out;
}

char *tkc_list(const char *const *items, size_t n)
{
    tcl_start();
    if (n > INT_MAX) util_die("tk: a list of %zu items", n);
    char *merged = Tcl_Merge((int)n, items);
    char *out = util_xstrdup(merged);
    Tcl_Free(merged);
    return out;
}

/* ---- names ---- */

const char *tkc_path(Tkc *tk, const char *parent, const char *stem)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s.%s%zu", strcmp(parent, ".") ? parent : "", stem, ++tk->paths);
    return keep(tk, sb_take(&sb));
}

const char *tkc_widget(Tkc *tk, const char *widget_cmd, const char *parent, const char *stem, ...)
{
    const char *path = tkc_path(tk, parent, stem);
    Words w = {0};
    VEC_PUSH(&w, widget_cmd);
    va_list ap;
    va_start(ap, stem);
    collect(&w, path, ap);
    va_end(ap);
    bool ok = tkc_try_v(tk, w.v, w.n);
    VEC_FREE(&w);
    if (!ok) util_die("tk: %s", tk->err);
    return path;
}

void tkc_destroy(Tkc *tk, const char *path)
{
    TKC(tk, "destroy", path);
    if (path[0] != '.') return; /* not a widget path ("" included): no owner is under it */
    size_t len = strlen(path);
    bool all = !strcmp(path, ".");
    for (size_t i = 0; i < tk->cbs.n;) {
        Cb *cb = tk->cbs.v[i];
        const char *o = cb->owner;
        bool under = o && o[0] == '.' && (all || (!strncmp(o, path, len) && (o[len] == '\0' || o[len] == '.')));
        if (!cb->deleted && !cb->dead && under) {
            cb_delete(tk, cb); /* cmd_deleted may free cb and move the last here */
            if (i < tk->cbs.n && tk->cbs.v[i] == cb) i++;
            continue;
        }
        i++;
    }
}

/* ---- variables ---- */

const char *tkc_var(Tkc *tk, const char *name)
{
    StrBuf sb;
    sb_init(&sb);
    for (size_t k = 1;; k++) {
        sb_clear(&sb);
        if (k == 1) sb_printf(&sb, "::mv::%s", name);
        else sb_printf(&sb, "::mv::%s.%zu", name, k);
        if (!Tcl_GetVar2Ex(tk->interp, sb.s, NULL, TCL_GLOBAL_ONLY)) break;
    }
    const char *var = keep(tk, sb_take(&sb));
    smap_set(&tk->vars, var, smap_val_i(1));
    tkc_var_set(tk, var, "");
    return var;
}

/* value is a new object: held across the write, so it is freed on both paths (a die can be recovered from). */
static void var_write(Tkc *tk, const char *var, Tcl_Obj *value)
{
    Tcl_IncrRefCount(value);
    bool ok = Tcl_SetVar2Ex(tk->interp, var, NULL, value, TCL_GLOBAL_ONLY | TCL_LEAVE_ERR_MSG) != NULL;
    Tcl_DecrRefCount(value);
    if (!ok) util_die("tk: %s", Tcl_GetStringResult(tk->interp));
}

void tkc_var_set(Tkc *tk, const char *var, const char *value)
{
    var_write(tk, var, Tcl_NewStringObj(value, -1));
}

void tkc_var_set_int(Tkc *tk, const char *var, int64_t value)
{
    var_write(tk, var, Tcl_NewWideIntObj((Tcl_WideInt)value));
}

static Tcl_Obj *var_read(Tkc *tk, const char *var)
{
    Tcl_Obj *o = Tcl_GetVar2Ex(tk->interp, var, NULL, TCL_GLOBAL_ONLY | TCL_LEAVE_ERR_MSG);
    if (!o) util_die("tk: %s", Tcl_GetStringResult(tk->interp));
    return o;
}

const char *tkc_var_get(Tkc *tk, const char *var)
{
    char *copy = util_xstrdup(Tcl_GetString(var_read(tk, var)));
    free(tk->var_value);
    tk->var_value = copy;
    return copy;
}

bool tkc_var_get_int(Tkc *tk, const char *var, int64_t *out)
{
    Tcl_WideInt w;
    if (Tcl_GetWideIntFromObj(NULL, var_read(tk, var), &w) != TCL_OK) return false;
    *out = (int64_t)w;
    return true;
}

bool tkc_var_get_bool(Tkc *tk, const char *var)
{
    int b;
    return Tcl_GetBooleanFromObj(NULL, var_read(tk, var), &b) == TCL_OK && b;
}

bool tkc_var_get_double(Tkc *tk, const char *var, double *out)
{
    return Tcl_GetDoubleFromObj(NULL, var_read(tk, var), out) == TCL_OK;
}

/* ---- recovery from a die inside a callback ---- */

#define TKC_MAX_DEPTH 16

static jmp_buf frames[TKC_MAX_DEPTH]; /* the recovery points of the entries from Tcl into C running now (depth) */
static char died[512];               /* the message of the die that jumped */

static void die_hook(const char *msg)
{
    snprintf(died, sizeof died, "%s", msg);
    longjmp(frames[depth - 1], 1); /* the innermost entry: no frame of Tcl's own lies between it and here */
}

typedef struct {
    TkcFn fn;
    TkcArgsFn afn;
    TkcEventFn efn;
    void *ctx;
    int argc;
    const char *const *argv;
    const TkcEvent *ev;
    void (*handler)(void *ctx, const char *msg);
    const char *msg;
    bool brk; /* efn's answer */
} Call;

static void call_run(Call *c)
{
    if (c->fn) c->fn(c->ctx);
    else if (c->afn) c->afn(c->ctx, c->argc, c->argv);
    else if (c->efn) c->brk = c->efn(c->ctx, c->ev);
    else c->handler(c->ctx, c->msg);
}

/* Runs c under a recovery point of its own; false and *msg (the die's text) when it died. The 16 outer nestings get
 * one; a 17th nested entry runs without: a die there ends the program. */
static bool guarded(Call *c, char *msg, size_t cap)
{
    void (*before)(const char *) = util_die_hook;
    if (depth >= TKC_MAX_DEPTH) {
        util_die_hook = NULL;
        call_run(c);
        util_die_hook = before;
        return true;
    }
    int mine = depth++;
    util_die_hook = die_hook;
    if (setjmp(frames[mine]) == 0) {
        call_run(c);
        depth = mine;
        util_die_hook = before;
        return true;
    }
    depth = mine;
    util_die_hook = before;
    snprintf(msg, cap, "%s", died);
    return false;
}

static void default_handler(void *ctx, const char *msg)
{
    Tkc *tk = ctx;
    tkc_try(tk, "tk_messageBox", "-icon", "error", "-title", "Move Editor", "-message", msg, (const char *)NULL);
}

/* The message of a die (or of a background error) to the error handler, itself under a recovery point. */
static void report(Tkc *tk, const char *msg)
{
    Call c = {0};
    char again[512];
    c.handler = tk->on_error ? tk->on_error : default_handler;
    c.ctx = tk->on_error ? tk->on_error_ctx : tk;
    c.msg = msg;
    if (!guarded(&c, again, sizeof again)) {
        fflush(stdout);
        fprintf(stderr, "error: the error handler died: %s (while it reported: %s)\n", again, msg);
    }
}

/* Tkcs whose flush_dead ran while a callback was running: they are scheduled again when the outermost entry ends. */
static VEC(Tkc *) waiting;

static void unwait(Tkc *tk)
{
    for (size_t i = 0; i < waiting.n; i++) {
        if (waiting.v[i] == tk) {
            waiting.v[i] = waiting.v[--waiting.n];
            return;
        }
    }
}

static void schedule_flush(Tkc *tk)
{
    if (tk->idle_pending || tk->closing) return;
    tk->idle_pending = true;
    Tcl_DoWhenIdle(flush_dead, tk);
}

/* After an entry: when it was the outermost, the flushes that had to wait are scheduled. */
static void entry_done(void)
{
    if (depth > 0) return;
    while (waiting.n) schedule_flush(waiting.v[--waiting.n]);
    if (!waiting.v) return;
    VEC_FREE(&waiting);
}

/* One entry from Tk into C. */
static bool enter(Tkc *tk, Call *c)
{
    char msg[512];
    tk->running++;
    bool ok = guarded(c, msg, sizeof msg);
    if (!ok) report(tk, msg);
    tk->running--;
    entry_done();
    return ok;
}

void tkc_set_error_handler(Tkc *tk, void (*fn)(void *ctx, const char *msg), void *ctx)
{
    tk->on_error = fn;
    tk->on_error_ctx = ctx;
}

static int bgerror_proc(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    Tkc *tk = cd;
    if (!tk->closing) {
        tk->running++;
        report(tk, objc > 1 ? Tcl_GetString(objv[1]) : "a background error");
        tk->running--;
        entry_done();
    }
    Tcl_ResetResult(interp);
    return TCL_OK;
}

/* ---- commands and bindings ---- */

static void cb_free(Tkc *tk, Cb *cb)
{
    for (size_t i = 0; i < tk->cbs.n; i++) {
        if (tk->cbs.v[i] == cb) {
            tk->cbs.v[i] = tk->cbs.v[--tk->cbs.n];
            break;
        }
    }
    free(cb->name);
    free(cb->owner);
    free(cb->bind_key);
    free(cb);
}

static void cmd_deleted(ClientData cd)
{
    Cb *cb = cd;
    cb->deleted = true;
    if (!cb->busy) cb_free(cb->tk, cb);
}

/* Outside a callback the command goes at once. While one runs, Tk may already hold a script that names it (the later
 * lines of a "+" chain, which Tk expands before it runs the first), so it is marked dead and deleted at idle. */
static void cb_delete(Tkc *tk, Cb *cb)
{
    if (cb->deleted || cb->dead) return;
    if (depth == 0) {
        Tcl_DeleteCommandFromToken(tk->interp, cb->token);
        return;
    }
    cb->dead = true;
    schedule_flush(tk);
}

static void flush_dead(ClientData cd)
{
    Tkc *tk = cd;
    tk->idle_pending = false;
    if (depth > 0 && !tk->closing) { /* an update inside a callback: wait for the outermost entry to end */
        unwait(tk);
        VEC_PUSH(&waiting, tk);
        return;
    }
    for (size_t i = 0; i < tk->cbs.n;) {
        Cb *cb = tk->cbs.v[i];
        if (cb->dead && !cb->deleted) {
            Tcl_DeleteCommandFromToken(tk->interp, cb->token);
            if (i < tk->cbs.n && tk->cbs.v[i] == cb) i++;
            continue;
        }
        i++;
    }
}

static int ev_int(Tcl_Obj *const objv[], int objc, int i)
{
    if (i >= objc) return 0;
    const char *s = Tcl_GetString(objv[i]);
    char *end;
    long v = strtol(s, &end, 10);
    return *s && !*end ? (int)v : 0;
}

static const char *ev_str(Tcl_Obj *const objv[], int objc, int i)
{
    if (i >= objc) return "";
    const char *s = Tcl_GetString(objv[i]);
    return strcmp(s, "??") ? s : "";
}

static int cmd_proc(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    Cb *cb = cd;
    Tkc *tk = cb->tk;
    bool brk = false;
    if (!tk->closing && !cb->dead) {
        if (cb->on_destroy) {
            const char *w = ev_str(objv, objc, 1);
            if (!cb->destroy_fired && cb->owner && !strcmp(w, cb->owner)) {
                cb->destroy_fired = true;
                Call c = {0};
                c.ctx = cb->ctx;
                c.fn = cb->fn;
                cb->busy++;
                enter(tk, &c);
                cb_delete(tk, cb);
                cb->busy--;
            }
        } else if (cb->afn) {
            int argc = objc > 1 ? objc - 1 : 0;
            const char *small[16];
            const char **argv =
                argc <= (int)(sizeof small / sizeof *small) ? small : util_xmalloc((size_t)argc * sizeof *argv);
            for (int i = 0; i < argc; i++) argv[i] = Tcl_GetString(objv[i + 1]);
            Call c = {0};
            c.ctx = cb->ctx;
            c.afn = cb->afn;
            c.argc = argc;
            c.argv = argv;
            cb->busy++;
            enter(tk, &c);
            cb->busy--;
            if (argv != small) free(argv);
        } else {
            Call c = {0};
            TkcEvent ev;
            c.ctx = cb->ctx;
            if (cb->efn) {
                ev.widget = ev_str(objv, objc, 1);
                ev.x = ev_int(objv, objc, 2);
                ev.y = ev_int(objv, objc, 3);
                ev.x_root = ev_int(objv, objc, 4);
                ev.y_root = ev_int(objv, objc, 5);
                ev.state = (unsigned)ev_int(objv, objc, 6);
                ev.keycode = ev_int(objv, objc, 7);
                ev.keysym = ev_str(objv, objc, 8);
                ev.text = ev_str(objv, objc, 9);
                ev.delta = ev_int(objv, objc, 10);
                ev.width = ev_int(objv, objc, 11);
                ev.height = ev_int(objv, objc, 12);
                c.efn = cb->efn;
                c.ev = &ev;
            } else {
                c.fn = cb->fn;
            }
            cb->busy++;
            brk = enter(tk, &c) && c.brk;
            cb->busy--;
        }
    }
    if (cb->deleted && !cb->busy) cb_free(tk, cb);
    Tcl_ResetResult(interp);
    return brk ? TCL_BREAK : TCL_OK; /* break: the binding's later scripts and tags do not run */
}

static Cb *cb_new(Tkc *tk, const char *owner, TkcFn fn, TkcArgsFn afn, TkcEventFn efn, void *ctx)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "::mv::cmd%zu", ++tk->commands);
    Cb *cb = util_xcalloc(1, sizeof *cb);
    cb->name = sb_take(&sb);
    cb->tk = tk;
    cb->fn = fn;
    cb->afn = afn;
    cb->efn = efn;
    cb->ctx = ctx;
    cb->owner = owner ? util_xstrdup(owner) : NULL;
    VEC_PUSH(&tk->cbs, cb);
    cb->token = Tcl_CreateObjCommand(tk->interp, cb->name, cmd_proc, cb, cmd_deleted);
    return cb;
}

const char *tkc_command(Tkc *tk, const char *owner, TkcFn fn, void *ctx)
{
    return keep(tk, util_xstrdup(cb_new(tk, owner, fn, NULL, NULL, ctx)->name));
}

const char *tkc_command_args(Tkc *tk, const char *owner, TkcArgsFn fn, void *ctx)
{
    return keep(tk, util_xstrdup(cb_new(tk, owner, NULL, fn, NULL, ctx)->name));
}

void tkc_bind(Tkc *tk, const char *tag, const char *sequence, bool add, TkcEventFn fn, void *ctx)
{
    Cb *cb = cb_new(tk, tag[0] == '.' ? tag : NULL, NULL, NULL, fn, ctx);
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s\x01%s", tag, sequence);
    cb->bind_key = sb_take(&sb);
    sb_printf(&sb, "%s%s %%W %%x %%y %%X %%Y %%s %%k %%K %%A %%D %%w %%h", add ? "+" : "", cb->name);
    char *script = sb_take(&sb);
    bool ok = tkc_try(tk, "bind", tag, sequence, script, (const char *)NULL);
    free(script);
    if (!ok) {
        Tcl_DeleteCommandFromToken(tk->interp, cb->token);
        util_die("tk: %s", tk->err);
    }
    if (add) return;
    /* The script replaced the earlier ones of this tag and sequence: their commands go too. */
    for (size_t i = 0; i < tk->cbs.n;) {
        Cb *old = tk->cbs.v[i];
        if (old != cb && !old->deleted && !old->dead && old->bind_key && !strcmp(old->bind_key, cb->bind_key)) {
            cb_delete(tk, old);
            if (i < tk->cbs.n && tk->cbs.v[i] == old) i++;
            continue;
        }
        i++;
    }
}

void tkc_on_destroy(Tkc *tk, const char *path, TkcFn fn, void *ctx)
{
    Cb *cb = cb_new(tk, path, fn, NULL, NULL, ctx);
    cb->on_destroy = true;
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "+%s %%W", cb->name);
    char *script = sb_take(&sb);
    bool ok = tkc_try(tk, "bind", path, "<Destroy>", script, (const char *)NULL);
    free(script);
    if (!ok) {
        Tcl_DeleteCommandFromToken(tk->interp, cb->token);
        util_die("tk: %s", tk->err);
    }
}

/* ---- variable traces ---- */

static char *trace_proc(ClientData cd, Tcl_Interp *interp, const char *part1, const char *part2, int flags)
{
    Trace *tr = cd;
    (void)part1;
    (void)part2;
    if ((flags & TCL_INTERP_DESTROYED) || tr->tk->closing || tr->dead) return NULL;
    Tcl_InterpState saved = Tcl_SaveInterpState(interp, TCL_OK); /* the writer's tkc_result stays */
    Call c = {0};
    c.fn = tr->fn;
    c.ctx = tr->ctx;
    tr->busy++;
    enter(tr->tk, &c);
    tr->busy--;
    bool free_it = tr->dead && !tr->busy;
    Tcl_RestoreInterpState(interp, saved);
    if (free_it) {
        free(tr->var);
        free(tr);
    }
    return NULL;
}

void tkc_var_trace(Tkc *tk, const char *var, TkcFn fn, void *ctx)
{
    Trace *tr = util_xcalloc(1, sizeof *tr);
    tr->tk = tk;
    tr->var = util_xstrdup(var);
    tr->fn = fn;
    tr->ctx = ctx;
    if (Tcl_TraceVar2(tk->interp, var, NULL, TCL_TRACE_WRITES | TCL_GLOBAL_ONLY | TCL_LEAVE_ERR_MSG, trace_proc, tr) !=
        TCL_OK) {
        free(tr->var);
        free(tr);
        util_die("tk: %s", Tcl_GetStringResult(tk->interp));
    }
    VEC_PUSH(&tk->traces, tr);
}

void tkc_var_drop(Tkc *tk, const char *var)
{
    SmapVal val;
    if (!var || !smap_get(&tk->vars, var, &val) || val.i == 0) return;
    smap_set(&tk->vars, var, smap_val_i(0));
    for (size_t i = 0; i < tk->traces.n;) {
        Trace *tr = tk->traces.v[i];
        if (!strcmp(tr->var, var)) {
            tr->dead = true;
            Tcl_UntraceVar2(tk->interp, tr->var, NULL, TCL_TRACE_WRITES | TCL_GLOBAL_ONLY, trace_proc, tr);
            tk->traces.v[i] = tk->traces.v[--tk->traces.n];
            if (!tr->busy) {
                free(tr->var);
                free(tr);
            }
            continue;
        }
        i++;
    }
    Tcl_UnsetVar2(tk->interp, var, NULL, TCL_GLOBAL_ONLY);
}

/* ---- timers ---- */

static void timer_unlink(Tkc *tk, TkcTimer *t)
{
    for (size_t i = 0; i < tk->timers.n; i++) {
        if (tk->timers.v[i] == t) {
            tk->timers.v[i] = tk->timers.v[--tk->timers.n];
            return;
        }
    }
}

static void promote_deferred_idle(ClientData cd)
{
    Tkc *tk = cd;
    tk->promote_token = NULL;
    if (tk->closing) return;
    for (size_t i = 0; i < tk->timers.n; i++) {
        TkcTimer *t = tk->timers.v[i];
        if (t->idle && t->deferred) {
            t->deferred = false;
            Tcl_DoWhenIdle(timer_proc, t);
        }
    }
}

static void timer_proc(ClientData cd)
{
    TkcTimer *t = cd;
    Tkc *tk = t->tk;
    bool was_idle = t->idle;
    timer_unlink(tk, t);
    if (t->slot && *t->slot == t) *t->slot = NULL;
    Call c = {0};
    c.fn = t->fn;
    c.ctx = t->ctx;
    free(t); /* nothing of t is read below: the function may arm its slot again */
    if (was_idle) tk->idle_depth++;
    enter(tk, &c);
    if (was_idle) tk->idle_depth--;
}

static void arm_timer(Tkc *tk, TkcTimer **slot, int ms, bool idle, TkcFn fn, void *ctx)
{
    if (slot) tkc_after_cancel(tk, slot);
    TkcTimer *t = util_xcalloc(1, sizeof *t);
    t->tk = tk;
    t->slot = slot;
    t->fn = fn;
    t->ctx = ctx;
    t->idle = idle;
    VEC_PUSH(&tk->timers, t);
    if (idle) {
        if (tk->idle_depth > 0) {
            t->deferred = true;
            if (!tk->promote_token) tk->promote_token = Tcl_CreateTimerHandler(0, promote_deferred_idle, tk);
        } else {
            Tcl_DoWhenIdle(timer_proc, t);
        }
    } else {
        t->token = Tcl_CreateTimerHandler(ms < 0 ? 0 : ms, timer_proc, t);
    }
    if (slot) *slot = t;
}

void tkc_after(Tkc *tk, TkcTimer **slot, int ms, TkcFn fn, void *ctx)
{
    arm_timer(tk, slot, ms, false, fn, ctx);
}

void tkc_after_idle(Tkc *tk, TkcTimer **slot, TkcFn fn, void *ctx)
{
    arm_timer(tk, slot, 0, true, fn, ctx);
}

void tkc_after_cancel(Tkc *tk, TkcTimer **slot)
{
    TkcTimer *t = *slot;
    if (!t) return;
    *slot = NULL;
    if (t->idle && !t->deferred) Tcl_CancelIdleCall(timer_proc, t);
    else if (!t->idle) Tcl_DeleteTimerHandler(t->token);
    timer_unlink(tk, t);
    free(t);
}

void tkc_var_untrace(Tkc *tk, const char *var, TkcFn fn, void *ctx)
{
    if (!tk || !var) return;
    for (size_t i = 0; i < tk->traces.n;) {
        Trace *tr = tk->traces.v[i];
        if (!strcmp(tr->var, var) && tr->fn == fn && tr->ctx == ctx) {
            tr->dead = true;
            Tcl_UntraceVar2(tk->interp, tr->var, NULL, TCL_TRACE_WRITES | TCL_GLOBAL_ONLY, trace_proc, tr);
            tk->traces.v[i] = tk->traces.v[--tk->traces.n];
            if (!tr->busy) {
                free(tr->var);
                free(tr);
            }
            return;
        }
        i++;
    }
}

/* ---- message boxes ---- */

void tkc_set_msg_hook(Tkc *tk, TkcMsgHook fn, void *ctx)
{
    if (!tk) return;
    tk->msg_hook = fn;
    tk->msg_hook_ctx = ctx;
}

static TkcMsgResult msg_dispatch(Tkc *tk, TkcMsgKind kind, const char *parent, const char *title, const char *msg)
{
    const char *p = (parent && *parent) ? parent : ".";
    const char *t = title ? title : "";
    const char *m = msg ? msg : "";
    if (tk->msg_hook) return tk->msg_hook(tk->msg_hook_ctx, kind, p, t, m);
    const char *icon = kind == TKC_MSG_ERROR ? "error" : (kind == TKC_MSG_INFO ? "info" : "question");
    const char *type = kind == TKC_MSG_YESNO ? "yesno" : (kind == TKC_MSG_YESNOCANCEL ? "yesnocancel" : "ok");
    TKC(tk, "tk_messageBox", "-icon", icon, "-type", type, "-parent", p, "-title", t, "-message", m);
    const char *res = tkc_result(tk);
    if (!strcmp(res, "yes")) return TKC_MSG_YES;
    if (!strcmp(res, "no")) return TKC_MSG_NO;
    if (!strcmp(res, "cancel")) return TKC_MSG_CANCEL;
    return TKC_MSG_OK;
}

void tkc_msg_info(Tkc *tk, const char *parent, const char *title, const char *msg)
{
    msg_dispatch(tk, TKC_MSG_INFO, parent, title, msg);
}

void tkc_msg_error(Tkc *tk, const char *parent, const char *title, const char *msg)
{
    msg_dispatch(tk, TKC_MSG_ERROR, parent, title, msg);
}

bool tkc_msg_yesno(Tkc *tk, const char *parent, const char *title, const char *msg)
{
    return msg_dispatch(tk, TKC_MSG_YESNO, parent, title, msg) == TKC_MSG_YES;
}

TkcMsgResult tkc_msg_yesnocancel(Tkc *tk, const char *parent, const char *title, const char *msg)
{
    return msg_dispatch(tk, TKC_MSG_YESNOCANCEL, parent, title, msg);
}

/* ---- photo images ---- */

static void image_unlink(Tkc *tk, TkcImage *img)
{
    for (size_t i = 0; i < tk->images.n; i++) {
        if (tk->images.v[i] == img) {
            tk->images.v[i] = tk->images.v[--tk->images.n];
            return;
        }
    }
}

const char *tkc_photo_png(Tkc *tk, TkcImage **slot, const uint8_t *png, size_t len)
{
    if (!slot) util_die("tk: null image slot");
    tkc_image_delete(tk, slot);
    if (len > (size_t)INT_MAX) util_die("tk: photo image too large (%zu bytes)", len);
    if (len > 0 && !png) util_die("tk: null photo image data");
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "::mv::img%zu", ++tk->image_seq);
    Tcl_Obj *objv[8];
    objv[0] = Tcl_NewStringObj("image", -1);
    objv[1] = Tcl_NewStringObj("create", -1);
    objv[2] = Tcl_NewStringObj("photo", -1);
    objv[3] = Tcl_NewStringObj(sb.s, -1);
    objv[4] = Tcl_NewStringObj("-format", -1);
    objv[5] = Tcl_NewStringObj("png", -1);
    objv[6] = Tcl_NewStringObj("-data", -1);
    objv[7] = Tcl_NewByteArrayObj(len ? (const unsigned char *)png : (const unsigned char *)"", (int)len);
    for (int i = 0; i < 8; i++) Tcl_IncrRefCount(objv[i]);
    int rc = Tcl_EvalObjv(tk->interp, 8, objv, TCL_EVAL_GLOBAL);
    for (int i = 0; i < 8; i++) Tcl_DecrRefCount(objv[i]);
    if (tk->promote_token && tk->idle_depth == 0) {
        Tcl_DeleteTimerHandler(tk->promote_token);
        promote_deferred_idle(tk);
    }
    if (rc != TCL_OK) {
        sb_free(&sb);
        set_err(tk, Tcl_GetStringResult(tk->interp));
        util_die("tk: %s", tk->err);
    }
    const char *name = keep(tk, sb_take(&sb));
    TkcImage *img = util_xcalloc(1, sizeof *img);
    img->slot = slot;
    img->name = name;
    VEC_PUSH(&tk->images, img);
    *slot = img;
    return name;
}

const char *tkc_image_name(const TkcImage *img)
{
    return img ? img->name : "";
}

void tkc_image_delete(Tkc *tk, TkcImage **slot)
{
    if (!slot) return;
    TkcImage *img = *slot;
    if (!img) return;
    *slot = NULL;
    image_unlink(tk, img);
    if (!Tcl_InterpDeleted(tk->interp)) tkc_try(tk, "image", "delete", img->name, (const char *)NULL);
    free(img);
}

/* ---- the event loop ---- */

void tkc_update(Tkc *tk)
{
    TKC(tk, "update");
}

void tkc_mainloop(Tkc *tk)
{
    (void)tk;
    Tk_MainLoop();
}
