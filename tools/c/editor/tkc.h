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
 * root window is withdrawn before anything is drawn, and Tk's window activation, focus and forced foreground calls
 * are turned off for this thread until tkc_free (see quiet_install in tkc.c), so the process never takes the user's
 * foreground window, a shown root (wm deiconify) included. NULL and *err (malloc'ed) when Tcl or Tk cannot start. */
Tkc *tkc_new(bool withdrawn, char **err);
void tkc_free(Tkc *tk); /* destroys the root window and the interpreter; NULL allowed */

/* One Tk command. Every argument is one word and is never parsed again. */
bool tkc_try_v(Tkc *tk, const char *const *argv, size_t argc); /* false on a Tcl error: see tkc_error */
bool tkc_try(Tkc *tk, const char *first, ...);                 /* the arguments end with NULL */
void tkc_cmd(Tkc *tk, const char *first, ...); /* as tkc_try, but a Tcl error is util_die("tk: <message>") */
#define TKC(tk, ...) tkc_cmd((tk), __VA_ARGS__, (const char *)NULL)
#define TKC_TRY(tk, ...) tkc_try((tk), __VA_ARGS__, (const char *)NULL)
/* tkc_error: the message of the last command that failed, "" before any; it holds until the next command that fails,
 * one a callback runs included (a callback runs inside tkc_update, tkc_mainloop, tkc_var_set, tkc_var_set_int and
 * any command that sends an event, writes a variable, invokes a widget or destroys one). tkc_result: the result of
 * the last command; it holds until the next command runs, a callback's included. tkc_var_set and the tkc_var_get
 * forms keep it: a trace that runs commands during a write gets the result put back before the write returns. */
const char *tkc_error(Tkc *tk);
const char *tkc_result(Tkc *tk);
bool tkc_result_int(Tkc *tk, int64_t *out);   /* false when the result is not an integer */
bool tkc_result_double(Tkc *tk, double *out); /* false when the result is not a number */
StrList tkc_result_list(Tkc *tk); /* the result read as a Tcl list; not a list: util_die("tk: <message>") */
char *tkc_list(const char *const *items, size_t n); /* one Tcl list word (Tcl_Merge), malloc'ed */

/* Names. The strings live until tkc_free (measured over 10,000 frame + command + bind + on_destroy + destroy rounds:
 * 4,415,488 private bytes total, ~442 bytes/round). */
const char *tkc_path(Tkc *tk, const char *parent, const char *stem); /* "<parent>.<stem><n>", n counts up from 1 per
                                                                        Tkc; under "." it is ".<stem><n>" */
/* tkc_path, then "<widget_cmd> <path> <option value ...>"; the options end with NULL; a Tcl error is util_die. */
const char *tkc_widget(Tkc *tk, const char *widget_cmd, const char *parent, const char *stem, ...);
#define TKW(tk, cmd, parent, stem, ...) tkc_widget((tk), (cmd), (parent), (stem), __VA_ARGS__, (const char *)NULL)
/* Destroys the widget and deletes the commands it and the widgets under it own (tkc_command, tkc_bind); "." deletes
 * those of every owner that starts with ".". A path that does not exist is nothing; one that does not start with "."
 * ("" too) deletes no command. Inside a callback the commands are deleted at idle (see tkc_command). */
void tkc_destroy(Tkc *tk, const char *path);

/* Variables: the Python attribute self.var_x of the app is tkc_var(tk, "x") (app_vars.c; the name tooltips_apply
 * looks up), a widget's own variable has the name its module gives it. A read or write that Tcl refuses is
 * util_die("tk: <message>"). */
const char *tkc_var(Tkc *tk, const char *name); /* "::mv::<name>", set to ""; a name in use gets ".2", ".3", ... */
void tkc_var_set(Tkc *tk, const char *var, const char *value);
void tkc_var_set_int(Tkc *tk, const char *var, int64_t value);
/* A copy the Tkc owns: valid until the next tkc_var_get (one a trace or a callback makes during a write or an update
 * included) or tkc_free; a write to the variable alone leaves it as it is. */
const char *tkc_var_get(Tkc *tk, const char *var);
bool tkc_var_get_int(Tkc *tk, const char *var, int64_t *out); /* false when the value is not an integer ("1.5" too) */
bool tkc_var_get_bool(Tkc *tk, const char *var);              /* false also when the value is not a boolean */
bool tkc_var_get_double(Tkc *tk, const char *var, double *out); /* false when the value is not a number */

/* Callbacks: C functions that Tk calls. Every entry from Tk into C (a command, a binding, a trace, a timer, Tcl's
 * background error) runs under a recovery point of its own: during the call util_die_hook is the bridge's, and a
 * util_die jumps back to the innermost entry, which hands the message to the error handler, returns to Tk as a
 * success and puts back the hook that was there before. A jump never crosses a frame of Tcl's own: a callback's die
 * either happens in its own C code or inside a deeper entry, which has its own recovery point. What the dying
 * function had allocated and not yet freed (malloc'ed memory, a StrBuf, a StrList, a held Tcl_Obj) is lost. A hook the
 * function puts in util_die_hook itself gets its dies while it is there; the entry puts back the hook from before it
 * when it returns. Entries nest up to 16 deep with a recovery point each; a die in a 17th nested entry ends the
 * program. Outside a callback util_die ends the program as before. No callback runs during tkc_free; tkc_free called
 * while a callback of the same Tkc runs is util_die("tk: tkc_free inside a callback of the same Tkc"), which that
 * callback's recovery point hands to the error handler, and the Tkc stays. */
typedef void (*TkcFn)(void *ctx);
/* As TkcFn, but fn gets the words Tk appends to the command (a scrollbar's first and last). The strings end with the
 * call. */
typedef void (*TkcArgsFn)(void *ctx, int argc, const char *const *argv);
typedef struct {
    const char *widget;        /* %W */
    int x, y, x_root, y_root;  /* %x %y %X %Y */
    unsigned state;            /* %s */
    int keycode;               /* %k */
    const char *keysym, *text; /* %K %A */
    int delta, width, height;  /* %D %w %h */
} TkcEvent; /* a field Tk reports as "??" is 0 or ""; the strings end with the call */
typedef bool (*TkcEventFn)(void *ctx, const TkcEvent *ev); /* true is tkinter's return "break" */
typedef struct TkcTimer TkcTimer;

/* A new Tcl command "::mv::cmd<n>" for -command; owner: a widget path or NULL. tkc_destroy of the owner, or of a
 * widget above it, deletes the command. Outside a callback the command goes at once. While a callback runs (of any
 * Tkc), Tk may already hold a script that names the command (the later lines of a "+" chain, which Tk expands before
 * it runs the first), so it is marked dead (it returns at once and calls nothing) and deleted at idle, when no
 * callback runs: "info commands" still lists it until then. A record whose function is running is freed when the
 * function returns, so a function may destroy its own owner. A widget destroyed otherwise (a Tcl "destroy", the
 * window manager) keeps its commands until tkc_free, and a command with no owner lives until tkc_free. The name
 * lives until tkc_free. */
const char *tkc_command(Tkc *tk, const char *owner, TkcFn fn, void *ctx);
/* As tkc_command, but fn gets the words Tk appends to the command. */
const char *tkc_command_args(Tkc *tk, const char *owner, TkcArgsFn fn, void *ctx);
/* "bind <tag> <sequence> [+]<command> %W %x ..."; tag: a path, a class or "all"; a path owns the binding's command.
 * Without add the earlier bindings of the tag and sequence are replaced and their commands deleted, matched by the text
 * of tag and sequence: another spelling of the same event (<Button-1> and <ButtonPress-1>), or an unbind through
 * TKC(tk, "bind", tag, seq, ""), leaves the earlier command until tkc_destroy of its owner or tkc_free. */
void tkc_bind(Tkc *tk, const char *tag, const char *sequence, bool add, TkcEventFn fn, void *ctx);
/* fn once when the widget is destroyed, by tkc_destroy of it or of a widget above it, by a Tcl "destroy" or by the
 * window manager; not at tkc_free. Other <Destroy> bindings of the widget stay. For a toplevel, the <Destroy> of a
 * widget inside it does not run fn. fn may not use the widget. */
void tkc_on_destroy(Tkc *tk, const char *path, TkcFn fn, void *ctx);
void tkc_var_trace(Tkc *tk, const char *var, TkcFn fn, void *ctx); /* fn after every write; until tkc_free */
/* Removes the trace matching (var, fn, ctx), if present. */
void tkc_var_untrace(Tkc *tk, const char *var, TkcFn fn, void *ctx);
/* Removes the variable's traces (none runs again; one that is running ends its call) and unsets the variable. A name
 * tkc_var did not give is nothing. */
void tkc_var_drop(Tkc *tk, const char *var);
/* *slot holds the timer and is set to NULL just before fn runs, so fn may arm the slot again; a slot that holds a
 * timer is cancelled first. The slot must outlive the timer or be cancelled. slot NULL: fire and forget
 * (Tcl_CreateTimerHandler). ms below 0 is 0. tkc_free deletes the timers that have not fired and sets their slots
 * to NULL. */
void tkc_after(Tkc *tk, TkcTimer **slot, int ms, TkcFn fn, void *ctx);
/* "after idle": fn once, when Tk is next idle. The slot rules of tkc_after; tkc_after_cancel cancels it too. */
void tkc_after_idle(Tkc *tk, TkcTimer **slot, TkcFn fn, void *ctx);
void tkc_after_cancel(Tkc *tk, TkcTimer **slot); /* nothing when *slot is NULL */
/* fn gets the message of every die in a callback and of every Tcl background error; NULL fn: the default, which
 * shows "tk_messageBox -icon error -title {Move Editor} -message <msg>". The handler runs under a recovery point too:
 * a die inside it writes "error: the error handler died: <its message> (while it reported: <msg>)" to stderr, and
 * the entry returns to Tk as a success. */
void tkc_set_error_handler(Tkc *tk, void (*fn)(void *ctx, const char *msg), void *ctx);

/* Message boxes (tk_messageBox); parent NULL defaults to ".". Tests install tkc_set_msg_hook to answer without UI. */
typedef enum { TKC_MSG_INFO, TKC_MSG_ERROR, TKC_MSG_YESNO, TKC_MSG_YESNOCANCEL } TkcMsgKind;
typedef enum { TKC_MSG_OK = 0, TKC_MSG_YES = 1, TKC_MSG_NO = 2, TKC_MSG_CANCEL = 3 } TkcMsgResult;
typedef TkcMsgResult (*TkcMsgHook)(void *ctx, TkcMsgKind kind, const char *parent, const char *title,
                                   const char *msg);
void tkc_set_msg_hook(Tkc *tk, TkcMsgHook fn, void *ctx); /* NULL restores native tk_messageBox */
void tkc_msg_info(Tkc *tk, const char *parent, const char *title, const char *msg);
void tkc_msg_error(Tkc *tk, const char *parent, const char *title, const char *msg);
bool tkc_msg_yesno(Tkc *tk, const char *parent, const char *title, const char *msg);
TkcMsgResult tkc_msg_yesnocancel(Tkc *tk, const char *parent, const char *title, const char *msg);

typedef struct TkcImage TkcImage; /* one Tk photo image */
/* "image create photo <name> -format png -data <the bytes as one byte array>" (tk.PhotoImage(data=png,
 * format="png"), app.py:3475). An image in *slot is deleted first. The name "::mv::img<n>" lives until tkc_free.
 * Data Tk cannot read: util_die("tk: <message>") with *slot NULL. tkc_free deletes the images still in a slot and
 * sets the slot to NULL; the slot must outlive the image or be deleted, as tkc_after's. */
const char *tkc_photo_png(Tkc *tk, TkcImage **slot, const uint8_t *png, size_t len);
const char *tkc_image_name(const TkcImage *img); /* the name for "-image" */
/* "image delete"; *slot NULL; nothing (tk not read) when *slot is NULL */
void tkc_image_delete(Tkc *tk, TkcImage **slot);

void tkc_update(Tkc *tk);   /* "update" */
void tkc_mainloop(Tkc *tk); /* until the root window is destroyed */

#endif
