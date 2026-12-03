/* Suite app_projectiles: the inspector's Projectiles tab (app_projectiles.c), through its widgets, on Ryu (00) loaded by
 * the shared editor on a withdrawn root. Each test puts back the move, the inspector tab, the workspace and the status
 * line it moved. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "app_test.h"
#include "test.h"

void suite_app_projectiles(void);

#define R(...) (TKC(tk, __VA_ARGS__), tkc_result(tk))

typedef struct {
    int move_index;
    char *insp_tab, *workspace, *status;
} KeptUi;

static KeptUi keep_ui(App *app)
{
    Tkc *tk = app->tk;
    KeptUi k;
    k.move_index = choice_model_current(&app->cb_move);
    k.insp_tab = util_xstrdup(R(app->insp, "index", "current"));
    k.workspace = util_xstrdup(R(app->workspaces, "select"));
    k.status = util_xstrdup(tkc_var_get(tk, app->var_status));
    return k;
}

static void restore_ui(App *app, KeptUi *k)
{
    Tkc *tk = app->tk;
    if (k->move_index >= 0) { /* the move again, its first state too (Go to shot moves to an fx state) */
        choice_model_set_current(&app->cb_move, k->move_index);
        app_on_move_selected(app);
    }
    TKC_TRY(tk, app->insp, "select", k->insp_tab); /* gone when it was the Projectiles tab of another move */
    TKC(tk, app->workspaces, "select", k->workspace);
    app_set_status(app, k->status);
    free(k->insp_tab);
    free(k->workspace);
    free(k->status);
}

/* Picks the first editor move of the Move list with this category whose label contains `label` (NULL: any), as the
 * user does. */
static const EdMove *pick(App *app, const char *category, const char *label)
{
    for (size_t i = 0; i < app->move_dd.n; i++) {
        const AppMoveDdRow *r = &app->move_dd.v[i];
        if (strcmp(r->kind, "move") || !r->em) continue;
        const EdMove *em = r->em;
        if (strcmp(em->category ? em->category : "", category)) continue;
        if (label && !strstr(em->label ? em->label : "", label)) continue;
        choice_model_set_current(&app->cb_move, (int)i);
        app_on_move_selected(app);
        return em;
    }
    fprintf(stderr, "app_projectiles: no move %s / %s\n", category, label ? label : "*");
    CHECK(0);
    return NULL;
}

static size_t n_tabs(App *app)
{
    Tkc *tk = app->tk;
    TKC(tk, app->insp, "tabs");
    StrList tabs = tkc_result_list(tk);
    size_t n = tabs.n;
    strlist_free(&tabs);
    return n;
}

/* every widget under path, path included */
static void walk(Tkc *tk, const char *path, StrList *out)
{
    strlist_push(out, path);
    if (!TKC_TRY(tk, "winfo", "children", path)) return;
    StrList ch = tkc_result_list(tk);
    for (size_t i = 0; i < ch.n; i++) walk(tk, ch.v[i], out);
    strlist_free(&ch);
}

/* The blocks of the Projectiles tab: its TLabelframe widgets, in order. */
static StrList blocks(App *app)
{
    Tkc *tk = app->tk;
    StrList all = {0}, out = {0};
    if (app->proj_tab) walk(tk, app->proj_tab, &all);
    for (size_t i = 0; i < all.n; i++)
        if (TKC_TRY(tk, "winfo", "class", all.v[i]) && !strcmp(tkc_result(tk), "TLabelframe")) strlist_push(&out, all.v[i]);
    strlist_free(&all);
    return out;
}

/* The first widget under root of this class with this -text, malloc'ed, or NULL. */
static char *find_text(Tkc *tk, const char *root, const char *class_name, const char *text)
{
    StrList all = {0};
    walk(tk, root, &all);
    char *found = NULL;
    for (size_t i = 0; i < all.n && !found; i++)
        if (TKC_TRY(tk, "winfo", "class", all.v[i]) && !strcmp(tkc_result(tk), class_name) &&
            TKC_TRY(tk, all.v[i], "cget", "-text") && !strcmp(tkc_result(tk), text))
            found = util_xstrdup(all.v[i]);
    strlist_free(&all);
    return found;
}

/* The text of the tab as its widgets hold it: each block's title, then its lines and buttons. Malloc'ed. */
static char *tab_text(App *app)
{
    Tkc *tk = app->tk;
    StrBuf sb;
    sb_init(&sb);
    StrList all = {0};
    if (app->proj_tab) walk(tk, app->proj_tab, &all);
    for (size_t i = 0; i < all.n; i++) {
        if (!TKC_TRY(tk, "winfo", "class", all.v[i])) continue;
        const char *cls = tkc_result(tk);
        const char *fmt = !strcmp(cls, "TLabelframe") ? "== %s ==\n"
                          : !strcmp(cls, "TLabel")    ? "%s\n"
                          : !strcmp(cls, "TButton")   ? "[%s]\n"
                                                      : NULL;
        if (!fmt) continue;
        bool disabled = !strcmp(cls, "TButton") && TKC_TRY(tk, all.v[i], "instate", "disabled") &&
                        !strcmp(tkc_result(tk), "1");
        TKC(tk, all.v[i], "cget", "-text");
        sb_printf(&sb, fmt, tkc_result(tk));
        if (disabled) sb_puts(&sb, "  (disabled)\n");
    }
    strlist_free(&all);
    return sb_take(&sb);
}

/* The first block's button with this text, malloc'ed, or NULL. */
static char *block_button(App *app, const char *text)
{
    StrList b = blocks(app);
    char *found = b.n ? find_text(app->tk, b.v[0], "TButton", text) : NULL;
    strlist_free(&b);
    return found;
}

static void test_the_tab_follows_the_shots_of_the_selected_move(void)
{
    App *app = app_test_shared_get(0x00);
    CHECK(app != NULL);
    if (!app) return;
    Tkc *tk = app->tk;
    KeptUi kept = keep_ui(app);

    /* a normal spawns no shot: the three tabs of today */
    CHECK(pick(app, "Normals", NULL) != NULL);
    CHECK_INT_EQ(n_tabs(app), 3);
    CHECK(app->proj_tab == NULL);

    /* Shinkuu Hadouken spawns its shots: a fourth tab, Projectiles, with a block named after shl00_ */
    CHECK(pick(app, "Hypers", "Shinkuu") != NULL);
    CHECK_INT_EQ(n_tabs(app), 4);
    CHECK(app->proj_tab != NULL);
    if (n_tabs(app) == 4) CHECK_STR_EQ(R(app->insp, "tab", "3", "-text"), "Projectiles");
    StrList b = blocks(app);
    CHECK(b.n >= 1);
    bool named = false;
    for (size_t i = 0; i < b.n; i++) named = named || strstr(R(b.v[i], "cget", "-text"), "shl00_") != NULL;
    CHECK(named);
    strlist_free(&b);

    /* back to the normal while the fourth tab is selected: three tabs, and a valid one selected (the first) */
    TKC(tk, app->insp, "select", "3");
    CHECK(pick(app, "Normals", NULL) != NULL);
    CHECK_INT_EQ(n_tabs(app), 3);
    CHECK(app->proj_tab == NULL);
    CHECK_STR_EQ(R(app->insp, "index", "current"), "0");

    restore_ui(app, &kept);
    app_test_shared_end();
}

static void test_go_to_shot_selects_an_fx_row(void)
{
    App *app = app_test_shared_get(0x00);
    CHECK(app != NULL);
    if (!app) return;
    KeptUi kept = keep_ui(app);
    CHECK(pick(app, "Hypers", "Shinkuu") != NULL);
    char *go = block_button(app, "Go to shot");
    CHECK(go != NULL);
    if (go) {
        TKC(app->tk, go, "invoke");
        free(go);
        const SgEntry *e = NULL;
        const SgItem *it = NULL;
        CHECK(move_tree_view_selected(app->move_tree, &e, &it));
        CHECK(it != NULL && !strcmp(it->kind, "anim") && it->effect);
        if (it) CHECK(app->current_action && app->current_action->group == it->ref[0] &&
                      app->current_action->anim_idx == it->ref[1]);
        CHECK(app->proj_tab != NULL); /* the shot's state is the move's: the tab stays */
    }
    restore_ui(app, &kept);
    app_test_shared_end();
}

static void test_nothing_in_the_tab_is_editable_and_every_part_has_a_tooltip(void)
{
    App *app = app_test_shared_get(0x00);
    CHECK(app != NULL);
    if (!app) return;
    Tkc *tk = app->tk;
    KeptUi kept = keep_ui(app);
    CHECK(pick(app, "Hypers", "Shinkuu") != NULL);
    StrList all = {0};
    if (app->proj_tab) walk(tk, app->proj_tab, &all);
    static const char *const inputs[] = {"TEntry", "TSpinbox", "TCombobox", "TScale", "Entry", "Spinbox", "Scale",
                                         "Text", "Listbox", "TCheckbutton", "TRadiobutton"};
    size_t n_lines = 0, n_buttons = 0;
    for (size_t i = 0; i < all.n; i++) {
        const char *cls = R("winfo", "class", all.v[i]);
        bool input = false;
        for (size_t k = 0; k < sizeof inputs / sizeof inputs[0]; k++) input = input || !strcmp(cls, inputs[k]);
        char expr[256];
        snprintf(expr, sizeof expr, "%s (%s) is not an input", all.v[i], cls);
        test_check(__FILE__, __LINE__, !input, expr);
        bool part = !strcmp(cls, "TLabel") || !strcmp(cls, "TButton") || !strcmp(cls, "TLabelframe");
        n_lines += !strcmp(cls, "TLabel");
        n_buttons += !strcmp(cls, "TButton");
        snprintf(expr, sizeof expr, "%s (%s) has a tooltip", all.v[i], cls);
        if (part) test_check(__FILE__, __LINE__, tooltip_has(app->tips, all.v[i]), expr);
    }
    CHECK(n_lines >= 4);
    CHECK(n_buttons >= 2);
    strlist_free(&all);
    restore_ui(app, &kept);
    app_test_shared_end();
}

/* "Show with the move" opens the preview of the move (withdrawn with the root); the tab then shows the spawn ticks
 * from it. The text of the tab before and with the preview is written to test_tmp()/app_projectiles_shinkuu.txt. */
static void test_show_with_the_move_opens_the_preview_and_gives_the_spawn_ticks(void)
{
    App *app = app_test_shared_get(0x00);
    CHECK(app != NULL);
    if (!app) return;
    Tkc *tk = app->tk;
    KeptUi kept = keep_ui(app);
    CHECK(pick(app, "Hypers", "Shinkuu") != NULL);
    char *before = tab_text(app);
    CHECK(strstr(before, "Spawn tick: open Preview whole move") != NULL);
    char *show = block_button(app, "Show with the move");
    CHECK(show != NULL);
    char *with = NULL;
    if (show) {
        TKC(tk, show, "invoke");
        free(show);
        CHECK(app_move_preview_total(app) > 0);
        /* the preview's toplevel stays withdrawn, as the root is */
        StrList top = {0};
        TKC(tk, "winfo", "children", ".");
        StrList ch = tkc_result_list(tk);
        for (size_t i = 0; i < ch.n; i++)
            if (TKC_TRY(tk, "winfo", "class", ch.v[i]) && !strcmp(tkc_result(tk), "Toplevel")) strlist_push(&top, ch.v[i]);
        strlist_free(&ch);
        for (size_t i = 0; i < top.n; i++) CHECK_STR_EQ(R("wm", "state", top.v[i]), "withdrawn");
        strlist_free(&top);
        with = tab_text(app);
        CHECK(strstr(with, "Spawn tick: open Preview whole move") == NULL);
        CHECK(strstr(with, "[preview ticks, 1 = the move's first]") != NULL);
        app_close_move_preview(app);
        CHECK_INT_EQ(app_move_preview_total(app), 0);
    }
    char path[1024];
    snprintf(path, sizeof path, "%s/app_projectiles_shinkuu.txt", test_tmp());
    FILE *f = fopen(path, "wb");
    if (f) {
        fprintf(f, "---- Shinkuu Hadouken, no preview open ----\n%s\n---- with Preview whole move open ----\n%s",
                before, with ? with : "(not opened)\n");
        fclose(f);
    }
    free(before);
    free(with);
    restore_ui(app, &kept);
    app_test_shared_end();
}

void suite_app_projectiles(void)
{
    test_the_tab_follows_the_shots_of_the_selected_move();
    test_go_to_shot_selects_an_fx_row();
    test_nothing_in_the_tab_is_editable_and_every_part_has_a_tooltip();
    test_show_with_the_move_opens_the_preview_and_gives_the_spawn_ticks();
    app_test_shared_close();
}
