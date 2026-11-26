/* The Tk bridge of the move editor: one Tcl interpreter with Tk 8.6 loaded, driven from C with Tk commands, as tkinter
 * drives it from Python. This header and tkc.c are the only editor files that know Tcl: no other file includes tcl.h or
 * tk.h. Every call is made from the thread that created the Tkc.
 *
 * The program finds Tcl and Tk beside itself: tcl86.dll and tk86.dll in its folder, and the script folders
 * tcl/tcl8.6, tcl/tk8.6 and tcl/tcl8 under it (the build copies them there), so it runs without MSYS2 on the PATH. */
#ifndef MVC2EDITOR_TKC_H
#define MVC2EDITOR_TKC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "util.h"

typedef struct Tkc Tkc; /* one interpreter with Tk loaded */

/* Sets tcl_library and tk_library to <folder of the program>/tcl/tcl8.6 and /tcl/tk8.6 before Tcl_Init and Tk_Init,
 * and the encoding folder to tcl/tcl8.6/encoding, so the system encoding is the Windows code page. With withdrawn the
 * root window is withdrawn before anything is drawn. NULL and *err (malloc'ed) when Tcl or Tk cannot start. */
Tkc *tkc_new(bool withdrawn, char **err);
void tkc_free(Tkc *tk); /* destroys the root window and the interpreter; NULL allowed */

/* One Tk command. Every argument is one word and is never parsed again. */
bool tkc_try_v(Tkc *tk, const char *const *argv, size_t argc); /* false on a Tcl error: see tkc_error */
bool tkc_try(Tkc *tk, const char *first, ...);                 /* the arguments end with NULL */
void tkc_cmd(Tkc *tk, const char *first, ...); /* as tkc_try, but a Tcl error is util_die("tk: <message>") */
#define TKC(tk, ...) tkc_cmd((tk), __VA_ARGS__, (const char *)NULL)
#define TKC_TRY(tk, ...) tkc_try((tk), __VA_ARGS__, (const char *)NULL)
const char *tkc_error(Tkc *tk);  /* the message of the last command that failed; "" before any */
const char *tkc_result(Tkc *tk); /* of the last command; valid until the next one */
bool tkc_result_int(Tkc *tk, int64_t *out);   /* false when the result is not an integer */
bool tkc_result_double(Tkc *tk, double *out); /* false when the result is not a number */
StrList tkc_result_list(Tkc *tk); /* the result read as a Tcl list; not a list: util_die("tk: <message>") */
char *tkc_list(const char *const *items, size_t n); /* one Tcl list word (Tcl_Merge), malloc'ed */

/* Names. The strings live until tkc_free. */
const char *tkc_path(Tkc *tk, const char *parent, const char *stem); /* "<parent>.<stem><n>", n counts up from 1 per
                                                                        Tkc; under "." it is ".<stem><n>" */
/* tkc_path, then "<widget_cmd> <path> <option value ...>"; the options end with NULL; a Tcl error is util_die. */
const char *tkc_widget(Tkc *tk, const char *widget_cmd, const char *parent, const char *stem, ...);
#define TKW(tk, cmd, parent, stem, ...) tkc_widget((tk), (cmd), (parent), (stem), __VA_ARGS__, (const char *)NULL)
void tkc_destroy(Tkc *tk, const char *path); /* destroy the widget; a path that does not exist is nothing */

/* Variables: the Python attribute self.var_x is tkc_var(tk, "var_x"). A read or write that Tcl refuses is
 * util_die("tk: <message>"). */
const char *tkc_var(Tkc *tk, const char *name); /* "::mv::<name>", set to ""; a name in use gets ".2", ".3", ... */
void tkc_var_set(Tkc *tk, const char *var, const char *value);
void tkc_var_set_int(Tkc *tk, const char *var, int64_t value);
const char *tkc_var_get(Tkc *tk, const char *var); /* a copy the Tkc owns: valid until the next tkc_var_get or
                                                      tkc_free, whatever is written to the variable meanwhile */
bool tkc_var_get_int(Tkc *tk, const char *var, int64_t *out); /* false when the value is not an integer ("1.5" too) */
bool tkc_var_get_bool(Tkc *tk, const char *var);              /* false also when the value is not a boolean */
bool tkc_var_get_double(Tkc *tk, const char *var, double *out); /* false when the value is not a number */

void tkc_update(Tkc *tk);   /* "update" */
void tkc_mainloop(Tkc *tk); /* until the root window is destroyed */

#endif
