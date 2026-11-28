/* theme: tools/move_editor/theme.py, the colour roles and the light / dark theme of the move editor (no editor state,
 * only Tk, through the bridge tkc.h).
 *
 * The window follows the Windows app setting (AppsUseLightTheme), or is forced Light or Dark from View > Theme. One
 * palette of named roles (THEME_ROLES) feeds every colour: the ttk styles (clam, since the native vista theme ignores
 * most colours), the plain Tk widgets through the option database and theme_listen, the canvas drawing, and the
 * tooltips. The box colours of the canvas are not roles: they identify the box type and stay the same in both themes.
 *
 *     Theme *th = theme_new(tk, "follow", NULL);   applies at once
 *     theme_listen(th, fn, ctx);                    fn(ctx, th) after every apply
 *     theme_set_mode(th, "dark");  theme_refresh(th);  theme_recolor(th, ".");
 *     theme_window_title_bar(th, win);              for each titled toplevel, when it is made
 *     theme_free(th);                               before or after tkc_free: it makes no Tk call
 *
 * A Tcl error while applying (the Python's TclError, which Theme.apply lets out) is util_die("tk: <message>").
 *
 * Differences from the Python:
 *   - the user's ruling of 2026-11-28 (dark theme): every titled toplevel under "." gets the title bar of the theme,
 *     through theme_window_title_bar when it is made and through each apply; theme.py does it for the root alone.
 *   - recolor walks every child "winfo children" lists; tkinter's winfo_children skips the windows tkinter did not
 *     make (a menubar's clones, a combobox's drop-down). recolor treats only Text and Menu, so the drop-down's listbox
 *     is left as it is in both; a menubar's clone gets the colours the master menu already passed to it.
 *   - windows_uses_dark reads a DWORD, a QWORD or a string ("0" with spaces around is dark) and calls any other type of
 *     value light; the Python's int(value) also reads bytes and raises on a list.
 *   - theme_new takes the function that reads Windows' setting (the tests give a fake); theme.py calls
 *     windows_uses_dark itself.
 *   - an apply that the title bar's "update idletasks" interrupts with another apply (an idle handler that changes the
 *     mode) stops after that step: the newer apply has set the title bar, title_bar_ok and run the listeners. The
 *     Python goes on with its stale dark: it sets the title bar back, writes title_bar_ok and runs every listener
 *     again. A listener that changes the mode does not stop the loop it runs in (as the Python). */
#ifndef MVC2EDITOR_THEME_H
#define MVC2EDITOR_THEME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "tkc.h"

typedef struct Theme Theme;
typedef void (*ThemeListenFn)(void *ctx, Theme *th);

extern const char *const THEME_ROLES[]; /* ROLES, in the Python's order */
extern const size_t THEME_N_ROLES;      /* 43 */
const char *theme_light(const char *role); /* LIGHT[role]; an unknown role dies */
const char *theme_dark(const char *role);  /* DARK[role] */

/* windows_uses_dark(): AppsUseLightTheme == 0 under HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize;
 * a missing value (or key) is light. */
bool theme_windows_uses_dark(void);
/* set_dark_title_bar(root, dark): "update idletasks", then DwmSetWindowAttribute (DWMWA_USE_IMMERSIVE_DARK_MODE, 20) on
 * the HWND of "wm frame ."; false when Tk refuses either command or Windows has no such setting (before 10 20H1). */
bool theme_set_dark_title_bar(Tkc *tk, bool dark);
/* The call that sets the attribute on a frame: NULL is DwmSetWindowAttribute; the tests give a fake. */
extern bool (*theme_dwm_call)(uintptr_t hwnd, bool dark);

/* Theme(root, mode): mode NULL or unknown is "follow"; uses_dark NULL is theme_windows_uses_dark. Applies at once, as
 * Theme.__init__ does. */
Theme *theme_new(Tkc *tk, const char *mode, bool (*uses_dark)(void));
void theme_free(Theme *th); /* NULL allowed; no Tk call, so the Tkc may be gone */
/* The title bar of a titled toplevel that was just made: "update idletasks", then the attribute with the theme of now
 * on its "wm frame"; false when the window is gone or Windows refuses. Later changes reach it through theme_apply. */
bool theme_window_title_bar(const Theme *th, const char *window);
const char *theme_mode(const Theme *th); /* "follow", "light" or "dark" */
bool theme_is_dark(const Theme *th);     /* Theme.dark: what is applied now */
bool theme_title_bar_ok(const Theme *th);
const char *theme_c(const Theme *th, const char *role); /* Theme.c[role]; an unknown role dies */
bool theme_wants_dark(const Theme *th);
/* listen(fn): fn(ctx, th) after every apply, in the order given. A listener added during an apply runs from the next
 * one on; a listener may change the mode (the nested apply runs every listener, then the outer one goes on). */
void theme_listen(Theme *th, ThemeListenFn fn, void *ctx);
void theme_set_mode(Theme *th, const char *mode); /* an unknown mode changes nothing */
bool theme_refresh(Theme *th); /* follow only: Windows read again; true when the applied theme changed */
void theme_apply(Theme *th);
/* recolor(widget): a Text or Menu made before the last change gets the colours of now, then its children, each in
 * turn; a widget that does not exist (or that refuses the options) is left with its children. */
void theme_recolor(Theme *th, const char *widget);

#endif
