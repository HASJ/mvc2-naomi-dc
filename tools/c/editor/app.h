/* The shell of the move editor (tools/move_editor/app.py, the window without its panels): the main window with its
 * menus, toolbar, status bar and five empty workspaces, the light and dark theme, and the state remembered between
 * runs. A menu entry or button whose command belongs to a later stage sets the status line to
 * "Not built yet: <label>."; File > Quit, View > Workspace and View > Theme work.
 *
 * Where the C differs from the Python:
 *   - _on_theme reaches the shell (theme_recolor(th, "."), var_theme) and updates tooltip colours
 *     (tips_set_colors with tip_bg / tip_fg); toolbar and status bar tooltips, tooltips_apply and key_add_hints run
 *     during app_new; Help > Keyboard Shortcuts opens key_help, while Find, Go to and Move tree menu entries keep
 *     "Not built yet: <label>." until Stage 3 mounts move_tree;
 *   - app_new sets the character box and the status bar to character 00 without loading its data (load_char is a later
 *     stage), and a remembered character does the same;
 *   - the four remembered keys no panel applies yet (tree_search, inspector, folded, sashes) are kept as read
 *     (state_kept) and written back unchanged by app_state_snapshot;
 *   - a character picked in the toolbar's box sets the same three things; a palette or a form picked sets the status
 *     line to "Not built yet: Palette." or "Not built yet: Form.";
 *   - the menubar is made with -tearoff 0: tk.Menu(root) has no tear-off entry under the Tk 9 the Python editor runs
 *     on, while Tk 8.6 adds one at index 0 by default, which would move every entry of the menubar by one;
 *   - no keyboard shortcut is bound yet (_bind_shortcuts is Stage 3); the menus show the keymap's accelerators;
 *   - a remembered zoomed window is zoomed at once only when the root is in the normal state: a withdrawn or iconic
 *     root (the tests, a hidden or minimised start) would be shown by "wm state . zoomed" (it waits: see below);
 *   - app_find_repo_root tries the folder three above the program's folder (tools/c/build/move_editor.exe gives the
 *     repository) where the Python tries the folder two above app.py's;
 *   - the window of the state: while the root has not been mapped since app_new, or a remembered zoomed still
 *     waits, app_state_snapshot writes the "window" app_restore_state last applied (as cleaned) unchanged, and no
 *     "window" when none was; after a <Map> of the root it reads Tk as app.py does. A remembered zoomed that the root
 *     could not take (withdrawn or iconic) is applied at the first <Map> of the root in the normal state. So a start
 *     that is never shown, or a minimised one closed from the taskbar, leaves the remembered window as it was;
 *   - a die inside app_save_state (the snapshot or the write) is caught and gives false, as app.py's
 *     "except Exception"; what that save had allocated is lost;
 *   - app_run_gui honours the show command its parent gave (GetStartupInfoW), read before Tk starts: SW_HIDE keeps
 *     the window withdrawn, SW_SHOWMINIMIZED, SW_MINIMIZE and SW_SHOWMINNOACTIVE iconify it before it is first
 *     mapped, anything else shows it as run_gui does. A hidden start reads the state and never writes it
 *     (state_path is NULL after the restore);
 *   - with no stderr handle (started from a console without a redirection), the error lines of app_run_gui and a die
 *     before the main loop attach to the parent's console first (app_attach_console).
 *
 * The const char * fields of App (paths and variable names, plus goto_/help_ window paths and variable names while
 * open) and the menu of app_menu_entry belong to the Tkc and live until tkc_free; tips belongs to App. */
#ifndef MVC2EDITOR_APP_H
#define MVC2EDITOR_APP_H

#include <stdbool.h>
#include <stdio.h>

#include "move_tree_view.h"
#include "pyjson.h"
#include "theme.h"
#include "tkc.h"
#include "tooltip.h"

typedef struct App { /* MoveEditorApp; later stages add their fields */
    Tkc *tk;
    Theme *theme;
    char *repo_root;
    char *state_path; /* NULL: nothing is remembered (the tests); malloc'ed, app_free frees it */
    int char_id;
    const char *menubar, *workspaces, *ws_move, *ws_char, *ws_assist, *ws_movelist, *ws_gauge;
    const char *workspace_pages[5]; /* the five pages in the notebook's order */
    PyJson *state_kept;             /* the remembered keys this stage cannot apply: see above */
    const char *cb_char, *cb_pal, *frm_form, *cb_form, *btn_undo, *btn_redo, *btn_save, *btn_test_game;
    const char *status_lbl, *progress_bar;
    const char *var_status, *var_theme, *var_char, *var_palette, *var_form, *var_update_ml;
    const char *var_sb_char, *var_sb_dirty, *var_sb_version;
    Tips *tips;
    MoveTreeView *move_tree; /* NULL until the Move workspace is built (stage 3); the tests set one */
    const char *goto_win, *goto_var, *goto_entry, *goto_list, *help_win, *help_text; /* NULL while closed */
    MtvMatches goto_rows;                                                            /* _goto_rows */
    /* _menu_items and _menu_keys: private to app_shell.c behind the three functions below */
} App;

/* "Move", "Character", "Assists & Timers", "Movelist", "Gauge tables" */
extern const char *const APP_WORKSPACE_TITLES[5];
/* The function the theme reads Windows' app setting with (theme_new's third argument); NULL, the default, is
 * theme_windows_uses_dark. Set it before app_new: the tests give a fake. */
extern bool (*app_theme_uses_dark)(void);
/* find_repo_root: start when it holds data/ and include/fighter.h, else the folder three above the program's, the
 * working folder, or its mvc2-naomi-dc; malloc'ed; NULL when none is found. */
char *app_find_repo_root(const char *start);
/* MoveEditorApp(root, repo): builds the window on tk, reads no state. A Tcl error is util_die("tk: ..."). */
App *app_new(Tkc *tk, const char *repo_root);
void app_free(App *app); /* no Tk call: before tkc_free with no event in between, or after it; NULL allowed */
void app_set_status(App *app, const char *text);
void app_set_theme(App *app, const char *mode); /* View > Theme; the status line names the mode */
bool app_menu_entry(const App *app, const char *name, const char **menu, int *index); /* _menu_items[name] */
bool app_menu_has_key(const App *app, const char *key_id);                           /* key_id in _menu_keys */
void app_menu_state(App *app, const char *name, bool enabled); /* an unknown name is nothing */
/* The pattern of state_snapshot, (\d+)x(\d+)\+(-?\d+)\+(-?\d+) at the start of geometry; false when it does not
 * match or a number does not fit in an int. */
bool app_parse_geometry(const char *geometry, int *w, int *h, int *x, int *y);
PyJson *app_state_snapshot(App *app); /* the caller frees it */
bool app_save_state(App *app);        /* false when state_path is NULL or the file cannot be written */
/* NULL: read state_path; returns what was applied (the cleaned state, an empty object for none); the caller frees
 * it. */
PyJson *app_restore_state(App *app, const PyJson *state);
void app_on_close(App *app); /* saves the state, then destroys the root */
/* run_gui: finds the repository, makes the process DPI aware, opens the window, restores the state, applies char_id
 * when it is not 0, and runs the main loop. 0 when the window was closed; 1 when no repository was found or Tk could
 * not start (a line on stderr). */
int app_run_gui(const char *repo_root, int char_id);
/* A program of the GUI subsystem started from a console without a redirection has no standard handles: stream (stdout
 * or stderr) is reopened on the console of the parent, when it has one. Nothing when the handle exists. */
void app_attach_console(FILE *stream);

#endif
