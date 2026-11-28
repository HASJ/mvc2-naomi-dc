/* app_shell: the shell of the move editor (tools/move_editor/app.py without its panels); see app.h. The variables of
 * _init_vars and the rest of __init__ are app_vars.c's (app_vars_init); _refresh_statusbar is app_nav.c's.
 *
 * Stage 3 is wired in: app_new
 * builds the Move workspace (app_build_move_workspace), binds the shortcuts (app_bind_shortcuts) and loads character
 * 00 (app_load_char); Reload, Undo, Redo, Discard Action, Find, Go to, Focus pane, Move tree and Previous / Next state
 * run their app.h functions, as do the character, palette and form boxes and the Undo and Redo buttons; the snapshot
 * reads tree_search from the move tree and the sashes from the panes, and a restore applies both, so only inspector and
 * folded are still kept as read (state_kept). Where it differs from app.py, and why:
 *   - app_new still sets the character box to 00 before app_load_char (set_char), so the box and the status bar name
 *     a character when the load cannot run;
 *   - with no move tree (none was built) the snapshot's tree_search is "" and a restored one is not applied. */
#include "app.h"

#include <limits.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include "calc_core.h"
#include "constants.h"
#include "key_actions.h"
#include "keymap.h"
#include "session.h"
#include "util.h"

const char *const APP_WORKSPACE_TITLES[5] = {"Move", "Character", "Assists & Timers", "Movelist", "Gauge tables"};
bool (*app_theme_uses_dark)(void) = NULL;

typedef struct {
    const char *menu;
    int index;
} MenuItem;

/* What a menu entry, a button or a binding needs when it runs: the app, the text it shows, a number. */
typedef struct {
    App *app;
    char *text;
    int n;
} Act;

typedef struct {
    App pub; /* first, so that an App * is an AppPriv * */
    StrMap menu_items; /* _menu_items: name -> MenuItem * */
    StrMap menu_keys;  /* _menu_keys */
    VEC(Act *) acts;
    PyJson *window_restored; /* the "window" app_restore_state last applied, as cleaned; NULL for none */
    bool mapped;             /* a <Map> of the root since app_new */
    bool zoom_pending;       /* a remembered zoomed that restore_window could not apply yet */
} AppPriv;

static AppPriv *priv(const App *app)
{
    return (AppPriv *)app;
}

static Act *act_new(App *app, const char *text, int n)
{
    Act *a = util_xcalloc(1, sizeof *a);
    a->app = app;
    a->text = util_xstrdup(text ? text : "");
    a->n = n;
    VEC_PUSH(&priv(app)->acts, a);
    return a;
}

/* f"{v:02X}" and f"{v:02x}" as Python writes them (a negative number keeps its sign before the digits) */
static void py_hex02(char *out, size_t size, int v, bool upper)
{
    long long m = v;
    const char *sign = m < 0 ? "-" : "";
    if (m < 0) m = -m;
    if (*sign) snprintf(out, size, upper ? "%s%llX" : "%s%llx", sign, m);
    else snprintf(out, size, upper ? "%02llX" : "%02llx", m);
}

char *app_char_label(int char_id)
{
    char up[24], low[24];
    py_hex02(up, sizeof up, char_id, true);
    py_hex02(low, sizeof low, char_id, false);
    const ConstChar *c = constants_char_by_id(char_id);
    StrBuf sb;
    sb_init(&sb);
    if (c) sb_printf(&sb, "%s: %s", up, c->name);
    else sb_printf(&sb, "%s: pl%s", up, low);
    return sb_take(&sb);
}

void app_set_status(App *app, const char *text)
{
    tkc_var_set(app->tk, app->var_status, text);
    app_refresh_statusbar(app);
}

/* The part of load_char the shell has: the character box and the status bar, no data */
static void set_char(App *app, int char_id)
{
    app->char_id = char_id;
    char *label = app_char_label(char_id);
    tkc_var_set(app->tk, app->var_char, label);
    free(label);
    app_refresh_statusbar(app);
}

/* The command of every menu entry, button and selection a later stage builds */
static void not_built(void *ctx)
{
    Act *a = ctx;
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "Not built yet: %s.", a->text);
    app_set_status(a->app, sb.s);
    sb_free(&sb);
}

/* ---- theme ---- */

/* _on_theme: the shell theme and tooltip colours */
static void on_theme(void *ctx, Theme *th)
{
    App *app = ctx;
    theme_recolor(th, ".");
    if (app->move_tree) move_tree_view_apply_theme(app->move_tree, th);
    if (app->tips) tips_set_colors(app->tips, theme_c(th, "tip_bg"), theme_c(th, "tip_fg"));
    tkc_var_set(app->tk, app->var_theme, theme_mode(th));
}

void app_set_theme(App *app, const char *mode)
{
    theme_set_mode(app->theme, mode);
    StrBuf sb;
    sb_init(&sb);
    if (!strcmp(mode, "follow"))
        sb_printf(&sb, "Theme: follow Windows (%s).", theme_is_dark(app->theme) ? "dark" : "light");
    else sb_printf(&sb, "Theme: %s.", mode);
    app_set_status(app, sb.s);
    sb_free(&sb);
}

static void on_theme_entry(void *ctx)
{
    Act *a = ctx;
    app_set_theme(a->app, a->text);
}

static bool on_root_focus_in(void *ctx, const TkcEvent *ev)
{
    App *app = ctx;
    if (!strcmp(ev->widget, ".")) theme_refresh(app->theme);
    return false;
}

/* ---- menus ---- */

/* _mcmd: key_id ("" for none) names the keymap entry that gives the accelerator; accel (not NULL) replaces it. */
static void mcmd(App *app, const char *menu, const char *name, const char *label, TkcFn fn, void *ctx,
                 const char *key_id, const char *accel)
{
    Tkc *tk = app->tk;
    const char *text = accel ? accel : (*key_id ? keymap_accel(key_id) : "");
    const char *cmd = tkc_command(tk, menu, fn, ctx);
    TKC(tk, menu, "add", "command", "-label", label, "-command", cmd, "-accelerator", text);
    TKC(tk, menu, "index", "end");
    int64_t index = 0;
    if (!tkc_result_int(tk, &index)) util_die("tk: menu index end of %s is %s", menu, tkc_result(tk));
    MenuItem *item = util_xmalloc(sizeof *item);
    item->menu = menu;
    item->index = (int)index;
    SmapVal old;
    if (smap_get(&priv(app)->menu_items, name, &old)) free(old.p);
    smap_set(&priv(app)->menu_items, name, smap_val_p(item));
    if (*key_id) smap_set(&priv(app)->menu_keys, key_id, smap_val_i(1));
}

/* An entry whose command belongs to a later stage */
static void mcmd_later(App *app, const char *menu, const char *name, const char *label, const char *key_id,
                       const char *accel)
{
    mcmd(app, menu, name, label, not_built, act_new(app, label, 0), key_id, accel);
}

bool app_menu_entry(const App *app, const char *name, const char **menu, int *index)
{
    SmapVal v;
    if (!smap_get(&priv(app)->menu_items, name, &v)) return false;
    const MenuItem *item = v.p;
    if (menu) *menu = item->menu;
    if (index) *index = item->index;
    return true;
}

bool app_menu_has_key(const App *app, const char *key_id)
{
    return smap_get(&priv(app)->menu_keys, key_id, NULL);
}

void app_menu_state(App *app, const char *name, bool enabled)
{
    const char *menu;
    int index;
    if (!app_menu_entry(app, name, &menu, &index)) return;
    char idx[16];
    snprintf(idx, sizeof idx, "%d", index);
    TKC(app->tk, menu, "entryconfigure", idx, "-state", enabled ? "normal" : "disabled");
}

static const char *sub_menu(App *app, const char *parent)
{
    return TKW(app->tk, "menu", parent, "menu", "-tearoff", "0");
}

static void on_quit(void *ctx)
{
    app_on_close(ctx);
}

/* key_workspace (key_actions.py:51-57) */
static void on_workspace_entry(void *ctx)
{
    Act *a = ctx;
    key_workspace(a->app, a->n);
}

static void on_help_entry(void *ctx)
{
    key_help(ctx);
}

/* the stage 3 commands (app.py:962-1062) */
static void on_reload(void *ctx)
{
    App *app = ctx;
    app_load_char(app, app->char_id, true);
}

static void on_undo(void *ctx)
{
    app_undo(ctx);
}

static void on_redo(void *ctx)
{
    app_redo(ctx);
}

static void on_discard(void *ctx)
{
    app_discard_selected_action(ctx);
}

static void on_find(void *ctx)
{
    key_find(ctx);
}

static void on_goto(void *ctx)
{
    key_goto(ctx);
}

static void on_pane_next(void *ctx)
{
    app_cycle_pane(ctx, 1);
}

static void on_pane_prev(void *ctx)
{
    app_cycle_pane(ctx, -1);
}

static void on_tree_pick(void *ctx)
{
    key_tree_pick(ctx);
}

static void on_tree_fold(void *ctx)
{
    key_tree_fold(ctx);
}

static void on_tree_unfold(void *ctx)
{
    key_tree_unfold(ctx);
}

static void on_state_prev(void *ctx)
{
    app_step_state(ctx, -1);
}

static void on_state_next(void *ctx)
{
    app_step_state(ctx, 1);
}

/* _build_menus (app.py:947-1062) */
static void build_menus(App *app)
{
    Tkc *tk = app->tk;
    const char *mb = TKW(tk, "menu", ".", "menu", "-tearoff", "0"); /* tk.Menu(root): see app.h */
    app->menubar = mb;
    const char *m_file = sub_menu(app, mb);
    mcmd_later(app, m_file, "save", "Save (C + BIN + backup)", "save", NULL);
    mcmd(app, m_file, "reload", "Reload character", on_reload, app, "reload", NULL);
    TKC(tk, m_file, "add", "separator");
    mcmd_later(app, m_file, "backups", "Backups / Restore...", "", NULL);
    mcmd_later(app, m_file, "git", "Git Commit...", "", NULL);
    TKC(tk, m_file, "add", "separator");
    mcmd(app, m_file, "quit", "Quit", on_quit, app, "", NULL);
    TKC(tk, mb, "add", "cascade", "-label", "File", "-menu", m_file, "-underline", "0");

    const char *m_edit = sub_menu(app, mb);
    mcmd(app, m_edit, "undo", "Undo", on_undo, app, "undo", NULL);
    mcmd(app, m_edit, "redo", "Redo", on_redo, app, "redo", NULL);
    mcmd(app, m_edit, "redo_alt", "Redo (second key)", on_redo, app, "redo_alt", NULL);
    TKC(tk, m_edit, "add", "separator");
    mcmd_later(app, m_edit, "dup_frame", "Duplicate Frame", "dup_frame", NULL);
    mcmd_later(app, m_edit, "del_frame", "Delete Frame", "del_frame", NULL);
    TKC(tk, m_edit, "add", "separator");
    mcmd(app, m_edit, "find", "Find Move", on_find, app, "find", NULL);
    mcmd(app, m_edit, "goto", "Go to...", on_goto, app, "goto", NULL);
    TKC(tk, m_edit, "add", "separator");
    mcmd(app, m_edit, "discard", "Discard Action", on_discard, app, "", NULL);
    TKC(tk, mb, "add", "cascade", "-label", "Edit", "-menu", m_edit, "-underline", "0");

    const char *m_build = sub_menu(app, mb);
    mcmd_later(app, m_build, "test_game", "Test in Game", "test_game", NULL);
    mcmd_later(app, m_build, "rebuild", "Rebuild EXE", "rebuild", NULL);
    TKC(tk, m_build, "add", "separator");
    mcmd_later(app, m_build, "measure", "Measure & Update Movelist", "measure", NULL);
    TKC(tk, m_build, "add", "checkbutton", "-label", "Update movelist (.ml) on Save", "-variable", app->var_update_ml);
    TKC(tk, mb, "add", "cascade", "-label", "Build", "-menu", m_build, "-underline", "0");

    const char *m_view = sub_menu(app, mb);
    const char *m_ws = sub_menu(app, m_view);
    for (int n = 1; n <= 5; n++) {
        char name[8];
        snprintf(name, sizeof name, "ws_%d", n);
        mcmd(app, m_ws, name, APP_WORKSPACE_TITLES[n - 1], on_workspace_entry, act_new(app, NULL, n), name, NULL);
    }
    TKC(tk, m_view, "add", "cascade", "-label", "Workspace", "-menu", m_ws);
    const char *m_insp = sub_menu(app, m_view);
    mcmd_later(app, m_insp, "insp_next", "Next tab", "insp_next", NULL);
    mcmd_later(app, m_insp, "insp_prev", "Previous tab", "insp_prev", NULL);
    TKC(tk, m_view, "add", "cascade", "-label", "Inspector", "-menu", m_insp);
    const char *m_pane = sub_menu(app, m_view);
    mcmd(app, m_pane, "pane_next", "Next pane", on_pane_next, app, "pane_next", NULL);
    mcmd(app, m_pane, "pane_prev", "Previous pane", on_pane_prev, app, "pane_prev", NULL);
    TKC(tk, m_view, "add", "cascade", "-label", "Focus pane", "-menu", m_pane);
    const char *m_tree = sub_menu(app, m_view);
    mcmd(app, m_tree, "tree_pick", "Select Move", on_tree_pick, app, "tree_pick", NULL);
    mcmd(app, m_tree, "tree_fold", "Fold Row", on_tree_fold, app, "tree_fold", NULL);
    mcmd(app, m_tree, "tree_unfold", "Unfold Row", on_tree_unfold, app, "tree_unfold", NULL);
    TKC(tk, m_view, "add", "cascade", "-label", "Move tree", "-menu", m_tree);
    const char *m_play = sub_menu(app, m_view);
    static const char *const play[][2] = {
        {"play", "Play / Pause"},       {"frame_back", "Frame back"},     {"frame_fwd", "Frame forward"},
        {"frame_first", "First frame"}, {"frame_last", "Last frame"},     {"state_prev", "Previous state"},
        {"state_next", "Next state"},
    };
    for (size_t i = 0; i < sizeof play / sizeof play[0]; i++) {
        TkcFn fn = !strcmp(play[i][0], "state_prev") ? on_state_prev
                   : !strcmp(play[i][0], "state_next") ? on_state_next
                                                       : NULL;
        if (fn) mcmd(app, m_play, play[i][0], play[i][1], fn, app, play[i][0], NULL);
        else mcmd_later(app, m_play, play[i][0], play[i][1], play[i][0], NULL);
    }
    TKC(tk, m_view, "add", "cascade", "-label", "Playback", "-menu", m_play);
    TKC(tk, m_view, "add", "separator");
    mcmd_later(app, m_view, "zoom_in", "Zoom In", "zoom_in", NULL);
    mcmd_later(app, m_view, "zoom_out", "Zoom Out", "zoom_out", NULL);
    mcmd_later(app, m_view, "center", "Center View", "", NULL);
    const char *m_theme = sub_menu(app, m_view);
    static const char *const modes[][2] = {{"follow", "Follow Windows"}, {"light", "Light"}, {"dark", "Dark"}};
    for (size_t i = 0; i < 3; i++) {
        const char *cmd = tkc_command(tk, m_theme, on_theme_entry, act_new(app, modes[i][0], 0));
        TKC(tk, m_theme, "add", "radiobutton", "-label", modes[i][1], "-value", modes[i][0], "-variable",
            app->var_theme, "-command", cmd);
    }
    TKC(tk, m_view, "add", "cascade", "-label", "Theme", "-menu", m_theme);
    TKC(tk, mb, "add", "cascade", "-label", "View", "-menu", m_view, "-underline", "0");

    const char *m_box = sub_menu(app, mb);
    mcmd_later(app, m_box, "box_next", "Next Box", "box_next", NULL);
    mcmd_later(app, m_box, "box_prev", "Previous Box", "box_prev", NULL);
    mcmd_later(app, m_box, "box_add", "Add Box", "box_add", NULL);
    mcmd_later(app, m_box, "box_delete", "Remove Box", "box_delete", NULL);
    TKC(tk, m_box, "add", "separator");
    const char *m_mv = sub_menu(app, m_box);
    const char *m_rs = sub_menu(app, m_box);
    static const char *const dirs[][3] = {
        {"Left", "left", "Narrow"}, {"Right", "right", "Widen"}, {"Up", "up", "Shorten"}, {"Down", "down", "Heighten"}};
    for (size_t i = 0; i < 4; i++) {
        char name[32], label[32];
        snprintf(name, sizeof name, "box_move_%s", dirs[i][0]);
        snprintf(label, sizeof label, "Move %s", dirs[i][1]);
        char *seq = keymap_seq_for("box_move", dirs[i][0]);
        mcmd_later(app, m_mv, name, label, "box_move", seq);
        free(seq);
        snprintf(name, sizeof name, "box_resize_%s", dirs[i][0]);
        seq = keymap_seq_for("box_resize", dirs[i][0]);
        mcmd_later(app, m_rs, name, dirs[i][2], "box_resize", seq);
        free(seq);
    }
    TKC(tk, m_box, "add", "cascade", "-label", "Move Box", "-menu", m_mv);
    TKC(tk, m_box, "add", "cascade", "-label", "Resize Box", "-menu", m_rs);
    const char *m_lay = sub_menu(app, m_box);
    for (int n = 1; n <= 8; n++) {
        char name[16], accel[8];
        snprintf(name, sizeof name, "layer_%d", n);
        snprintf(accel, sizeof accel, "%d", n);
        mcmd_later(app, m_lay, name, APP_BOX_SLOT_ORDER[n - 1], "layer_toggle", accel);
    }
    TKC(tk, m_box, "add", "cascade", "-label", "Toggle Layer", "-menu", m_lay);
    TKC(tk, mb, "add", "cascade", "-label", "Box", "-menu", m_box, "-underline", "0");

    const char *m_help = sub_menu(app, mb);
    mcmd(app, m_help, "help", "Keyboard Shortcuts", on_help_entry, app, "help", NULL);
    TKC(tk, mb, "add", "cascade", "-label", "Help", "-menu", m_help, "-underline", "0");
    TKC(tk, ".", "configure", "-menu", mb);
}

/* ---- toolbar, status bar, workspaces ---- */

/* the character, palette and form boxes (_on_char_selected, _on_palette_selected, _on_form_selected) */
static bool on_char_selected(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    app_on_char_selected(ctx);
    return false;
}

static bool on_palette_selected(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    app_on_palette_selected(ctx);
    return false;
}

static bool on_form_selected(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    app_on_form_selected(ctx);
    return false;
}

/* ttk.Button(parent, text=label, command=fn, **options) */
static const char *button(App *app, const char *parent, const char *label, const char *state, TkcFn fn, void *ctx)
{
    Tkc *tk = app->tk;
    const char *path = tkc_path(tk, parent, "button");
    const char *cmd = tkc_command(tk, path, fn, ctx);
    if (state) TKC(tk, "ttk::button", path, "-text", label, "-command", cmd, "-state", state);
    else TKC(tk, "ttk::button", path, "-text", label, "-command", cmd);
    return path;
}

/* a button whose command belongs to a later stage */
static const char *later_button(App *app, const char *parent, const char *label, const char *state)
{
    return button(app, parent, label, state, not_built, act_new(app, label, 0));
}

/* _build_toolbar (app.py:1162-1204) */
static void build_toolbar(App *app)
{
    Tkc *tk = app->tk;
    const char *top = TKW(tk, "ttk::frame", ".", "frame", "-padding", "6 4");
    TKC(tk, "pack", top, "-fill", "x");

    TKC(tk, "pack", TKW(tk, "ttk::label", top, "label", "-text", "Character:"), "-side", "left");
    const char *vals[CONSTANTS_N_CHARACTERS];
    char *owned[CONSTANTS_N_CHARACTERS];
    for (size_t i = 0; i < CONSTANTS_N_CHARACTERS; i++) owned[i] = app_char_label(constants_characters[i].id);
    for (size_t i = 0; i < CONSTANTS_N_CHARACTERS; i++) vals[i] = owned[i];
    char *char_vals = tkc_list(vals, CONSTANTS_N_CHARACTERS);
    app->cb_char = TKW(tk, "ttk::combobox", top, "combobox", "-textvariable", app->var_char, "-values", char_vals,
                       "-state", "readonly", "-width", "20");
    free(char_vals);
    for (size_t i = 0; i < CONSTANTS_N_CHARACTERS; i++) free(owned[i]);
    TKC(tk, "pack", app->cb_char, "-side", "left", "-padx", "2 8");
    tkc_bind(tk, app->cb_char, "<<ComboboxSelected>>", false, on_char_selected, app);
    tooltip_attach(app->tips, app->cb_char, tooltip_field("char"));

    TKC(tk, "pack", TKW(tk, "ttk::label", top, "label", "-text", "Palette:"), "-side", "left");
    static const char *const colors[6] = {"Color 1", "Color 2", "Color 3", "Color 4", "Color 5", "Color 6"};
    char *pal_vals = tkc_list(colors, 6);
    app->cb_pal = TKW(tk, "ttk::combobox", top, "combobox", "-textvariable", app->var_palette, "-values", pal_vals,
                      "-state", "readonly", "-width", "9");
    free(pal_vals);
    TKC(tk, app->cb_pal, "current", "0");
    TKC(tk, "pack", app->cb_pal, "-side", "left", "-padx", "2 8");
    tkc_bind(tk, app->cb_pal, "<<ComboboxSelected>>", false, on_palette_selected, app);
    tooltip_attach(app->tips, app->cb_pal, tooltip_field("palette"));

    app->frm_form = tkc_widget(tk, "ttk::frame", top, "frame", (const char *)NULL);
    TKC(tk, "pack", TKW(tk, "ttk::label", app->frm_form, "label", "-text", "Form:"), "-side", "left");
    app->cb_form = TKW(tk, "ttk::combobox", app->frm_form, "combobox", "-textvariable", app->var_form, "-values", "",
                       "-state", "readonly", "-width", "12");
    TKC(tk, "pack", app->cb_form, "-side", "left", "-padx", "2 8");
    tkc_bind(tk, app->cb_form, "<<ComboboxSelected>>", false, on_form_selected, app);
    tooltip_attach(app->tips, app->cb_form, tooltip_field("form"));

    app->btn_undo = button(app, top, "Undo", "disabled", on_undo, app);
    TKC(tk, "pack", app->btn_undo, "-side", "left", "-padx", "8 2");
    tooltip_attach(app->tips, app->btn_undo, tooltip_field("undo"));
    app->btn_redo = button(app, top, "Redo", "disabled", on_redo, app);
    TKC(tk, "pack", app->btn_redo, "-side", "left", "-padx", "2");
    tooltip_attach(app->tips, app->btn_redo, tooltip_field("redo"));
    app->btn_save = later_button(app, top, "Save", NULL);
    TKC(tk, "pack", app->btn_save, "-side", "left", "-padx", "8 2");
    app->btn_test_game = later_button(app, top, "Test in Game", NULL);
    TKC(tk, "pack", app->btn_test_game, "-side", "left", "-padx", "2");
    tooltip_attach(app->tips, app->btn_test_game, tooltip_field("test_in_game"));
}

/* _mod_version: the text of <repo>/VERSION stripped, "" when it cannot be read; malloc'ed */
static char *mod_version(const App *app)
{
    char *path = util_path_join(app->repo_root, "VERSION");
    char *text = util_read_text(path);
    free(path);
    if (!text) return util_xstrdup("");
    char *v = util_py_strip(text);
    free(text);
    return v;
}

static const char *new_var(Tkc *tk, const char *name, const char *value)
{
    const char *var = tkc_var(tk, name);
    tkc_var_set(tk, var, value);
    return var;
}

/* _build_statusbar (app.py:1206-1221) */
static void build_statusbar(App *app)
{
    Tkc *tk = app->tk;
    const char *bar = TKW(tk, "ttk::frame", ".", "frame", "-padding", "6 2");
    TKC(tk, "pack", bar, "-fill", "x", "-side", "bottom");
    app->var_sb_char = new_var(tk, "sb_char", "");
    app->var_sb_dirty = new_var(tk, "sb_dirty", "No unsaved changes");
    char *version = mod_version(app);
    app->var_sb_version = new_var(tk, "sb_version", version);
    free(version);
    const char *vars[3] = {app->var_sb_char, app->var_sb_dirty, app->var_sb_version};
    static const char *const sb_tips[3] = {"sb_char", "sb_dirty", "sb_version"};
    for (int i = 0; i < 3; i++) {
        const char *lbl = TKW(tk, "ttk::label", bar, "label", "-textvariable", vars[i], "-style", "Status.TLabel");
        TKC(tk, "pack", lbl, "-side", "left", "-padx", "0 4");
        tooltip_attach(app->tips, lbl, tooltip_field(sb_tips[i]));
    }
    app->status_lbl = TKW(tk, "ttk::label", bar, "label", "-textvariable", app->var_status, "-style", "Status.TLabel",
                          "-anchor", "w");
    TKC(tk, "pack", app->status_lbl, "-side", "left", "-fill", "x", "-expand", "1");
    tooltip_attach(app->tips, app->status_lbl, tooltip_field("status"));
    app->progress_bar = TKW(tk, "ttk::progressbar", bar, "progressbar", "-mode", "indeterminate", "-length", "120");
    tooltip_attach(app->tips, app->progress_bar,
                   "A long command (Rebuild EXE, Measure & Update Movelist) is running in the background; "
                   "the editor stays usable.");
}

/* _build_ui (app.py:1127-1160): the Move workspace is built, the other four pages are empty */
static void build_ui(App *app)
{
    Tkc *tk = app->tk;
    build_menus(app);
    build_toolbar(app);
    build_statusbar(app); /* packed at the bottom before the workspaces, so it keeps its room */

    app->workspaces = tkc_widget(tk, "ttk::notebook", ".", "notebook", (const char *)NULL);
    TKC(tk, "pack", app->workspaces, "-fill", "both", "-expand", "1", "-padx", "6", "-pady", "2 2");
    app->ws_move = tkc_widget(tk, "ttk::frame", app->workspaces, "frame", (const char *)NULL);
    app->ws_char = TKW(tk, "ttk::frame", app->workspaces, "frame", "-padding", "10");
    app->ws_assist = tkc_widget(tk, "ttk::frame", app->workspaces, "frame", (const char *)NULL);
    app->ws_movelist = TKW(tk, "ttk::frame", app->workspaces, "frame", "-padding", "6");
    app->ws_gauge = TKW(tk, "ttk::frame", app->workspaces, "frame", "-padding", "10");
    const char *pages[5] = {app->ws_move, app->ws_char, app->ws_assist, app->ws_movelist, app->ws_gauge};
    for (int i = 0; i < 5; i++) {
        TKC(tk, app->workspaces, "add", pages[i], "-text", APP_WORKSPACE_TITLES[i]);
        app->workspace_pages[i] = pages[i];
    }
    app_build_move_workspace(app, app->ws_move);
    tooltips_apply(app->tips, ".");
    key_add_hints(app);
}

static void on_close_cmd(void *ctx)
{
    app_on_close(ctx);
}

/* <Map> of the root (a child's <Map> reaches the root's binding too, with %W the child): from now on the snapshot
 * reads the window from Tk; a remembered zoomed waits for a map in the normal state. */
static bool on_root_map(void *ctx, const TkcEvent *ev)
{
    App *app = ctx;
    AppPriv *p = priv(app);
    if (strcmp(ev->widget, ".")) return false;
    p->mapped = true;
    if (p->zoom_pending && TKC_TRY(app->tk, "wm", "state", ".") && !strcmp(tkc_result(app->tk), "normal")) {
        p->zoom_pending = false;
        TKC_TRY(app->tk, "wm", "state", ".", "zoomed");
    }
    return false;
}

App *app_new(Tkc *tk, const char *repo_root)
{
    AppPriv *p = util_xcalloc(1, sizeof *p);
    smap_init(&p->menu_items);
    smap_init(&p->menu_keys);
    App *app = &p->pub;
    app->tk = tk;
    app->repo_root = util_xstrdup(repo_root);

    TKC(tk, "wm", "title", ".", "UMvSC2 Move Property & Hitbox Editor (mvc2-naomi-dc)");
    TKC(tk, "wm", "geometry", ".", "1580x940");
    TKC(tk, "wm", "minsize", ".", "1200", "740");

    app->theme = theme_new(tk, "follow", app_theme_uses_dark);
    app->state_path = NULL;
    app->state_kept = pyjson_new_object();
    app->tips = tips_new(tk);
    key_actions_init(app);

    app_vars_init(app); /* the rest of __init__ and _init_vars */

    build_ui(app);
    app_bind_shortcuts(app);
    theme_listen(app->theme, on_theme, app);
    on_theme(app, app->theme);
    tkc_bind(tk, ".", "<FocusIn>", true, on_root_focus_in, app);
    tkc_bind(tk, ".", "<Map>", true, on_root_map, app);
    set_char(app, 0); /* see the top of this file */
    calc_root_set(app->repo_root);
    app_load_char(app, 0x00, false);
    TKC(tk, "wm", "protocol", ".", "WM_DELETE_WINDOW", tkc_command(tk, ".", on_close_cmd, app));
    return app;
}

void app_free(App *app)
{
    if (!app) return;
    AppPriv *p = priv(app);
    /* the sections' free hooks, the last stage first, then the state of app_vars */
    app_dialogs_free(app);
    app_test_game_free(app);
    app_jobs_free(app);
    app_save_free(app);
    app_gauge_free(app);
    app_movelist_free(app);
    app_assists_free(app);
    app_char_panel_free(app);
    app_cancel_free(app);
    app_hit_data_free(app);
    app_inspector_free(app);
    app_dock_free(app);
    app_boxes_free(app);
    app_canvas_free(app);
    app_keys_free(app);
    app_tree_free(app);
    app_undo_free(app);
    app_nav_free(app);
    app_vars_free(app);
    size_t it = 0;
    const char *key;
    SmapVal v;
    while (smap_next(&p->menu_items, &it, &key, &v)) free(v.p);
    smap_free(&p->menu_items);
    smap_free(&p->menu_keys);
    for (size_t i = 0; i < p->acts.n; i++) {
        free(p->acts.v[i]->text);
        free(p->acts.v[i]);
    }
    VEC_FREE(&p->acts);
    mtv_matches_free(&app->goto_rows);
    tips_free(app->tips);
    pyjson_free(p->window_restored);
    theme_free(app->theme);
    pyjson_free(app->state_kept);
    free(app->repo_root);
    free(app->state_path);
    free(p);
}

/* ---- remembered state ---- */

static const char *const KEPT_KEYS[2] = {"inspector", "folded"};

static bool parse_int(const char **s, bool allow_minus, int *out)
{
    const char *p = *s;
    bool neg = false;
    if (allow_minus && *p == '-') {
        neg = true;
        p++;
    }
    if (*p < '0' || *p > '9') return false;
    long long v = 0; /* up to 2147483648, the magnitude of INT_MIN */
    bool fits = true;
    for (; *p >= '0' && *p <= '9'; p++) {
        int d = *p - '0';
        if (!fits || v > 214748364LL || (v == 214748364LL && d > 8)) fits = false;
        else v = v * 10 + d;
    }
    if (!fits || (!neg && v > INT_MAX)) return false;
    *out = (int)(neg ? -v : v);
    *s = p;
    return true;
}

bool app_parse_geometry(const char *geometry, int *w, int *h, int *x, int *y)
{
    const char *p = geometry;
    int v[4];
    if (!parse_int(&p, false, &v[0]) || *p++ != 'x') return false;
    if (!parse_int(&p, false, &v[1]) || *p++ != '+') return false;
    if (!parse_int(&p, true, &v[2]) || *p++ != '+') return false;
    if (!parse_int(&p, true, &v[3])) return false;
    *w = v[0];
    *h = v[1];
    *x = v[2];
    *y = v[3];
    return true;
}

PyJson *app_state_snapshot(App *app)
{
    Tkc *tk = app->tk;
    PyJson *st = pyjson_new_object();
    pyjson_obj_set(st, "char", pyjson_new_int(app->char_id));
    pyjson_obj_set(st, "theme", pyjson_new_cstr(theme_mode(app->theme)));
    const char *search = app->move_tree ? tkc_var_get(tk, move_tree_view_var_search(app->move_tree)) : "";
    pyjson_obj_set(st, "tree_search", pyjson_new_cstr(search));
    int w, h, x, y;
    const AppPriv *p = priv(app);
    if (!p->mapped || p->zoom_pending) { /* never shown as it was remembered: the remembered window, unchanged */
        if (p->window_restored) pyjson_obj_set(st, "window", pyjson_copy(p->window_restored));
    } else if (TKC_TRY(tk, "wm", "geometry", ".") && app_parse_geometry(tkc_result(tk), &w, &h, &x, &y)) {
        PyJson *win = pyjson_new_object();
        pyjson_obj_set(win, "w", pyjson_new_int(w));
        pyjson_obj_set(win, "h", pyjson_new_int(h));
        pyjson_obj_set(win, "x", pyjson_new_int(x));
        pyjson_obj_set(win, "y", pyjson_new_int(y));
        if (TKC_TRY(tk, "wm", "state", ".") && !strcmp(tkc_result(tk), "zoomed"))
            pyjson_obj_set(win, "zoomed", pyjson_new_bool(true));
        pyjson_obj_set(st, "window", win);
    }
    if (TKC_TRY(tk, app->workspaces, "select")) {
        char *sel = util_xstrdup(tkc_result(tk));
        if (TKC_TRY(tk, app->workspaces, "tab", sel, "-text"))
            pyjson_obj_set(st, "workspace", pyjson_new_cstr(tkc_result(tk)));
        free(sel);
    }
    const PyJson *v = pyjson_obj_get(app->state_kept, "inspector");
    if (v) pyjson_obj_set(st, "inspector", pyjson_copy(v));
    v = pyjson_obj_get(app->state_kept, "folded");
    if (v && pyjson_arr_len(v)) pyjson_obj_set(st, "folded", pyjson_copy(v));
    PyJson *sashes = pyjson_new_object();
    app_read_sashes(app, sashes);
    if (pyjson_obj_len(sashes)) pyjson_obj_set(st, "sashes", sashes);
    else pyjson_free(sashes);
    return st;
}

static jmp_buf *save_jump; /* the recovery point of the innermost app_save_state */
static void save_die(const char *msg)
{
    (void)msg;
    longjmp(*save_jump, 1);
}

bool app_save_state(App *app)
{
    if (!app->state_path) return false;
    /* app.py: "except Exception: return False", remembering must never stop the editor closing */
    void (*old_hook)(const char *) = util_die_hook;
    jmp_buf *old_jump = save_jump;
    jmp_buf here;
    volatile bool ok = false;
    save_jump = &here;
    util_die_hook = save_die;
    if (!setjmp(here)) {
        PyJson *st = app_state_snapshot(app);
        ok = session_save_state(app->state_path, st);
        pyjson_free(st);
    }
    util_die_hook = old_hook;
    save_jump = old_jump;
    return ok;
}

/* restore_state's window: the fitted geometry, then zoomed. A root that is withdrawn or iconic (the tests, a hidden
 * or minimised start) is not zoomed, since "wm state . zoomed" would show it: the zoom waits for on_root_map. */
static void restore_window(App *app, const PyJson *win)
{
    Tkc *tk = app->tk;
    AppPriv *p = priv(app);
    pyjson_free(p->window_restored);
    p->window_restored = pyjson_copy(win);
    p->zoom_pending = false;
    int64_t sw, sh;
    if (!TKC_TRY(tk, "winfo", "screenwidth", ".") || !tkc_result_int(tk, &sw)) return;
    if (!TKC_TRY(tk, "winfo", "screenheight", ".") || !tkc_result_int(tk, &sh)) return;
    char *geometry = session_fit_geometry(win, (int)sw, (int)sh);
    bool ok = TKC_TRY(tk, "wm", "geometry", ".", geometry);
    free(geometry);
    if (!ok) return;
    const PyJson *z = pyjson_obj_get(win, "zoomed");
    if (!(z && pyjson_type(z) == PYJSON_BOOL && pyjson_get_bool(z))) return;
    if (TKC_TRY(tk, "wm", "state", ".") && !strcmp(tkc_result(tk), "normal")) TKC_TRY(tk, "wm", "state", ".", "zoomed");
    else p->zoom_pending = true;
}

PyJson *app_restore_state(App *app, const PyJson *state)
{
    Tkc *tk = app->tk;
    PyJson *st = state ? session_clean_state(state) : session_load_state(app->state_path);
    if (!pyjson_obj_len(st)) return st;
    const PyJson *win = pyjson_obj_get(st, "window");
    if (win && pyjson_type(win) == PYJSON_OBJECT) restore_window(app, win);
    const PyJson *theme = pyjson_obj_get(st, "theme");
    if (theme && pyjson_type(theme) == PYJSON_STRING && pyjson_get_strlen(theme) &&
        strcmp(pyjson_get_str(theme), theme_mode(app->theme)))
        app_set_theme(app, pyjson_get_str(theme));
    const PyJson *cid = pyjson_obj_get(st, "char");
    if (cid && pyjson_type(cid) == PYJSON_INT && pyjson_get_int(cid) != app->char_id &&
        pyjson_get_int(cid) >= INT_MIN && pyjson_get_int(cid) <= INT_MAX)
        app_load_char(app, (int)pyjson_get_int(cid), false);
    const PyJson *search = pyjson_obj_get(st, "tree_search");
    if (search && pyjson_type(search) == PYJSON_STRING && app->move_tree)
        move_tree_view_set_search(app->move_tree, pyjson_get_str(search));
    for (int i = 0; i < 2; i++) { /* kept as read: see app.h */
        const PyJson *v = pyjson_obj_get(st, KEPT_KEYS[i]);
        if (v) pyjson_obj_set(app->state_kept, KEPT_KEYS[i], pyjson_copy(v));
    }
    const PyJson *ws = pyjson_obj_get(st, "workspace");
    if (ws && pyjson_type(ws) == PYJSON_STRING) {
        for (int i = 0; i < 5; i++) {
            TKC(tk, app->workspaces, "tab", app->workspace_pages[i], "-text");
            if (!strcmp(tkc_result(tk), pyjson_get_str(ws)))
                TKC(tk, app->workspaces, "select", app->workspace_pages[i]);
        }
    }
    const PyJson *sashes = pyjson_obj_get(st, "sashes");
    if (sashes && pyjson_type(sashes) == PYJSON_OBJECT) {
        smap_free(&app->saved_sashes);
        smap_init(&app->saved_sashes);
        for (size_t i = 0; i < pyjson_obj_len(sashes); i++) {
            const PyJson *v = pyjson_obj_val(sashes, i);
            if (pyjson_type(v) == PYJSON_INT)
                smap_set(&app->saved_sashes, pyjson_obj_key(sashes, i), smap_val_i(pyjson_get_int(v)));
        }
        app_apply_saved_sashes(app);
    }
    return st;
}

void app_on_close(App *app)
{
    app_save_state(app);
    tkc_destroy(app->tk, ".");
}

/* ---- the program ---- */

static bool is_dir(const char *path)
{
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static bool is_repo(const char *dir)
{
    char *data = util_path_join(dir, "data");
    char *inc = util_path_join(dir, "include");
    char *fighter = util_path_join(inc, "fighter.h");
    bool ok = is_dir(data) && util_file_exists(fighter);
    free(data);
    free(inc);
    free(fighter);
    return ok;
}

/* GetFullPathNameA of path, malloc'ed; NULL when Windows refuses it */
static char *full_path(const char *path)
{
    DWORD n = GetFullPathNameA(path, 0, NULL, NULL);
    if (!n) return NULL;
    char *out = util_xmalloc(n);
    if (!GetFullPathNameA(path, n, out, NULL)) {
        free(out);
        return NULL;
    }
    return out;
}

char *app_find_repo_root(const char *start)
{
    if (start && is_repo(start)) return util_xstrdup(start);
    char *cands[3] = {NULL, NULL, NULL};
    char exe[MAX_PATH * 2];
    DWORD n = GetModuleFileNameA(NULL, exe, sizeof exe);
    if (n && n < sizeof exe) {
        char *up = util_path_join(exe, "../../../..");
        cands[0] = full_path(up); /* the folder three above the program's folder */
        free(up);
    }
    cands[1] = full_path(".");
    if (cands[1]) cands[2] = util_path_join(cands[1], "mvc2-naomi-dc");
    char *found = NULL;
    for (int i = 0; i < 3; i++) {
        if (!found && cands[i] && is_repo(cands[i])) found = util_xstrdup(cands[i]);
        free(cands[i]);
    }
    return found;
}

void app_attach_console(FILE *stream)
{
    DWORD which = stream == stdout ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE;
    HANDLE h = GetStdHandle(which);
    if (h != NULL && h != INVALID_HANDLE_VALUE) return;
    if (!AttachConsole(ATTACH_PARENT_PROCESS) && GetLastError() != ERROR_ACCESS_DENIED) return; /* denied: attached */
    if (!freopen("CONOUT$", "w", stream)) return;
}

/* util_die prints its line after the hook returns: the line reaches the console the program was started from */
static void die_attach(const char *msg)
{
    (void)msg;
    app_attach_console(stderr);
}

/* How the parent asked the window to be shown: wShowWindow when STARTF_USESHOWWINDOW, else SW_SHOWDEFAULT */
static int startup_show(void)
{
    STARTUPINFOW si;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    GetStartupInfoW(&si);
    return (si.dwFlags & STARTF_USESHOWWINDOW) ? si.wShowWindow : SW_SHOWDEFAULT;
}

int app_run_gui(const char *repo_root, int char_id)
{
    void (*old_hook)(const char *) = util_die_hook;
    util_die_hook = die_attach; /* a callback's die goes to the Tkc's error handler instead (tkc.h) */
    char *root_path = app_find_repo_root(repo_root);
    if (!root_path) {
        app_attach_console(stderr);
        util_die_hook = old_hook;
        fprintf(stderr, "move_editor: Could not locate mvc2-naomi-dc repository root.\n");
        return 1;
    }
    session_enable_dpi_awareness(NULL); /* before the first Tk window exists, or Windows has already scaled us */
    /* The show command is read before Tk starts: theme_new's "update idletasks" inside app_new maps the window. */
    int show = startup_show();
    char *err = NULL;
    Tkc *tk = tkc_new(show == SW_HIDE, &err);
    if (!tk) {
        app_attach_console(stderr);
        fprintf(stderr, "move_editor: %s\n", err ? err : "Tk could not start");
        free(err);
        free(root_path);
        util_die_hook = old_hook;
        return 1;
    }
    if (show == SW_SHOWMINIMIZED || show == SW_MINIMIZE || show == SW_SHOWMINNOACTIVE) TKC(tk, "wm", "iconify", ".");
    TKC(tk, "tk", "scaling");
    double scaling = session_sane_scaling(tkc_result(tk));
    char num[40];
    snprintf(num, sizeof num, "%.17g", scaling);
    TKC(tk, "tk", "scaling", num);
    App *app = app_new(tk, root_path);
    double f = session_dpi_factor(scaling); /* the pixel sizes were written for 96 dpi: a scaled display gets more */
    if (f > 1.0) {
        char mw[24], mh[24];
        snprintf(mw, sizeof mw, "%d", (int)(1200 * f));
        snprintf(mh, sizeof mh, "%d", (int)(740 * f));
        TKC(tk, "wm", "minsize", ".", mw, mh);
        PyJson *win = pyjson_new_object();
        pyjson_obj_set(win, "w", pyjson_new_int((int64_t)(1580 * f)));
        pyjson_obj_set(win, "h", pyjson_new_int((int64_t)(940 * f)));
        int64_t sw = 0, sh = 0;
        TKC(tk, "winfo", "screenwidth", ".");
        tkc_result_int(tk, &sw);
        TKC(tk, "winfo", "screenheight", ".");
        tkc_result_int(tk, &sh);
        char *geometry = session_fit_geometry(win, (int)sw, (int)sh);
        TKC(tk, "wm", "geometry", ".", geometry);
        free(geometry);
        pyjson_free(win);
    }
    app->state_path = session_default_path(root_path);
    pyjson_free(app_restore_state(app, NULL));
    if (show == SW_HIDE) { /* a window never shown has nothing to remember: the user's file stays as it is */
        free(app->state_path);
        app->state_path = NULL;
    }
    /* a character named on the command line beats the remembered one */
    if (char_id != 0x00) app_load_char(app, char_id, false);
    tkc_mainloop(tk);
    app_free(app);
    tkc_free(tk);
    free(root_path);
    util_die_hook = old_hook;
    return 0;
}
