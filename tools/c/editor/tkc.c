/* The Tk bridge: see tkc.h. The only editor file that includes tcl.h and tk.h. */
#include "tkc.h"

#include <limits.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include <tcl.h>
#include <tk.h>
#include <windows.h>

struct Tkc {
    Tcl_Interp *interp;
    size_t paths;      /* the n of the last tkc_path */
    VEC(char *) names; /* the paths and variable names handed out, freed by tkc_free */
    char *err;         /* the message of the last failed command */
    char *var_value;   /* the copy the last tkc_var_get returned */
};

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

Tkc *tkc_new(bool withdrawn, char **err)
{
    if (err) *err = NULL;
    tcl_start();
    Tcl_Interp *interp = Tcl_CreateInterp();
    const char *stage = "Tcl";
    if (!set_library(interp, "tcl_library", "tcl8.6") || !set_library(interp, "tk_library", "tk8.6")) goto fail;
    if (Tcl_Init(interp) != TCL_OK) goto fail;
    stage = "Tk";
    if (Tk_Init(interp) != TCL_OK) goto fail;
    Tkc *tk = util_xcalloc(1, sizeof *tk);
    tk->interp = interp;
    TKC(tk, "namespace", "eval", "::mv", "");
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
    return NULL;
}

void tkc_free(Tkc *tk)
{
    if (!tk) return;
    if (!Tcl_InterpDeleted(tk->interp)) {
        tkc_try(tk, "destroy", ".", (const char *)NULL);
        Tcl_DeleteInterp(tk->interp);
    }
    for (size_t i = 0; i < tk->names.n; i++) free(tk->names.v[i]);
    VEC_FREE(&tk->names);
    free(tk->err);
    free(tk->var_value);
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
