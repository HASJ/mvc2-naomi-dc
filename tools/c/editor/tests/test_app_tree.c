/* Suite app_tree: the Move workspace's panes, sashes and tree foot, and the move tree (editor/app_tree.c), on withdrawn
 * roots with no main loop. Ports the tree's part of tools/move_editor/test_layout_shell.py (test_picking_a_tree_item_
 * selects_that_state, test_tree_search_narrows), test_polish14.py (the version and hit rows of the tree) and
 * test_keyboard2.py (the tree_search of RememberedStateTests), with checks of what app.py builds.
 *
 * The checks that go through app_nav.c (still a stub here) are written as they must behave with the real one and marked
 * "needs app_nav". load_model fills the model the way load_char does when app_load_char does not. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "app.h"
#include "c_data.h"
#include "editor_data.h"
#include "key_actions.h"
#include "move_catalog.h"
#include "move_tree_view.h"
#include "pyjson.h"
#include "session.h"
#include "state_groups.h"
#include "test.h"
#include "tkc.h"
#include "tooltip.h"
#include "util.h"

void suite_app_tree(void);

#define R(...) (TKC(tk, __VA_ARGS__), tkc_result(tk)) /* one command, its result */

static int errors; /* dies inside callbacks: none is expected */
static void on_error(void *ctx, const char *msg)
{
    (void)ctx;
    errors++;
    fprintf(stderr, "app_tree: a callback died: %s\n", msg);
}

static bool fake_dark(void)
{
    return true;
}

static Tkc *open_tk(void)
{
    char *err = NULL;
    Tkc *tk = tkc_new(true, &err);
    if (!tk) {
        fprintf(stderr, "app_tree: Tk did not start: %s\n", err ? err : "?");
        free(err);
        return NULL;
    }
    tkc_set_error_handler(tk, on_error, NULL);
    return tk;
}

static App *open_app(Tkc *tk)
{
    app_theme_uses_dark = fake_dark;
    return app_new(tk, test_root());
}

/* one withdrawn Tkc and App, or a failed check and a return */
#define OPEN(tk, app)          \
    Tkc *tk = open_tk();       \
    if (!tk) {                 \
        CHECK(0);              \
        return;                \
    }                          \
    App *app = open_app(tk)

static void close_all(Tkc *tk, App *app)
{
    app_free(app);
    tkc_free(tk);
    CHECK_INT_EQ(errors, 0);
    errors = 0;
}

static void pump_ms(Tkc *tk, int ms)
{
    for (int e = 0; e < ms; e += 15) {
        tkc_update(tk);
        Sleep(15);
    }
    tkc_update(tk);
}

/* "pack info <w>" option, malloc'ed ("" when w is not packed or has no such option) */
static char *pack_opt(Tkc *tk, const char *w, const char *opt)
{
    if (!TKC_TRY(tk, "pack", "info", w)) return util_xstrdup("");
    StrList l = tkc_result_list(tk);
    char *v = NULL;
    for (size_t i = 0; i + 1 < l.n; i += 2)
        if (!strcmp(l.v[i], opt)) v = util_xstrdup(l.v[i + 1]);
    strlist_free(&l);
    return v ? v : util_xstrdup("");
}

#define CHECK_PACK(w, opt, want)               \
    do {                                       \
        char *got_ = pack_opt(tk, (w), (opt)); \
        CHECK_STR_EQ(got_, (want));            \
        free(got_);                            \
    } while (0)

/* "grid info <w>" option, as pack_opt */
static char *grid_opt(Tkc *tk, const char *w, const char *opt)
{
    if (!TKC_TRY(tk, "grid", "info", w)) return util_xstrdup("");
    StrList l = tkc_result_list(tk);
    char *v = NULL;
    for (size_t i = 0; i + 1 < l.n; i += 2)
        if (!strcmp(l.v[i], opt)) v = util_xstrdup(l.v[i + 1]);
    strlist_free(&l);
    return v ? v : util_xstrdup("");
}

#define CHECK_GRID(w, opt, want)               \
    do {                                       \
        char *got_ = grid_opt(tk, (w), (opt)); \
        CHECK_STR_EQ(got_, (want));            \
        free(got_);                            \
    } while (0)

/* the one widget gridded at (row, column) of foot, malloc'ed ("" when none) */
static char *grid_at(Tkc *tk, const char *foot, const char *row, const char *col)
{
    StrList l = {0};
    if (TKC_TRY(tk, "grid", "slaves", foot, "-row", row, "-column", col)) l = tkc_result_list(tk);
    char *v = util_xstrdup(l.n == 1 ? l.v[0] : "");
    strlist_free(&l);
    return v;
}

static double num(const char *s)
{
    return strtod(s, NULL);
}

/* The model load_char builds (app.py:2296-2330): char_data, acts_meta, the overrides, char_catalog, state_links and
 * editor_moves, read only from the repository. app_new sets the calculator root before either loader runs. */
static void load_model(App *app, int char_id)
{
    if (app_load_char(app, char_id, false) && app->char_data && app->char_id == char_id) return;
    app->current_action = NULL;
    app->current_seq = NULL;
    app->current_move = NULL;
    app->current_editor_move = NULL;
    if (app->char_data) {
        c_data_free(app->char_data);
        free(app->char_data);
        app->char_data = NULL;
    }
    move_catalog_catalog_free(app->char_catalog);
    app->char_catalog = NULL;
    state_groups_links_free(&app->state_links);
    editor_data_moves_free(&app->editor_moves);
    move_catalog_actions_free(&app->acts_meta);
    pyjson_free(app->overrides);
    pyjson_free(app->overrides_saved);

    const char *root = app->repo_root;
    char *err = NULL;
    app->char_id = char_id;
    app->char_data = util_xcalloc(1, sizeof *app->char_data);
    if (!c_data_load_character(root, char_id, app->char_data, &err))
        util_die("load_character(%02x): %s", (unsigned)char_id, err ? err : "");
    const CharSourceData *cd = app->char_data;
    for (size_t i = 0; i < cd->actions.n; i++) {
        const ActionEntry *a = &cd->actions.v[i];
        SmapVal v;
        const CharSequence *seq = smap_get(&cd->sequences, a->seq_name, &v) ? v.p : NULL;
        McAction ma = {a->group, a->anim_idx, util_xstrdup(a->seq_name), util_xstrdup(seq ? seq->comment : "")};
        VEC_PUSH(&app->acts_meta, ma);
    }
    char *odir = move_catalog_override_dir(root);
    app->overrides_saved = move_catalog_load_overrides(odir, char_id);
    app->overrides = pyjson_copy(app->overrides_saved);
    app->char_catalog = move_catalog_build_catalog(root, char_id, &app->acts_meta, true, app->overrides, odir, &err);
    if (!app->char_catalog) util_die("build_catalog(%02x): %s", (unsigned)char_id, err ? err : "");
    free(odir);
    app->state_links = state_groups_ternary_links(root, char_id, app->char_catalog);
    if (!editor_data_build_editor_moves(root, char_id, app->char_data, app->char_catalog, &app->bounce_rules,
                                        app->overrides, &app->editor_moves, &err))
        util_die("build_editor_moves(%02x): %s", (unsigned)char_id, err ? err : "");
    free(app->current_version_key);
    app->current_version_key = util_xstrdup("*");
}

/* one row of the tree, copied */
typedef struct {
    char *iid, *entry_key, *item_key;
    const char *kind;
    int64_t ref[2];
} Row;
typedef VEC(Row) Rows;

static void rows_free(Rows *r)
{
    for (size_t i = 0; i < r->n; i++) {
        free(r->v[i].iid);
        free(r->v[i].entry_key);
        free(r->v[i].item_key);
    }
    VEC_FREE(r);
}

/* the item rows of the tree of that kind ("ver", "hit", "anim"; NULL: every kind) */
static Rows tree_items(App *app, const char *kind)
{
    Rows out = {0};
    StrList iids = move_tree_view_iids(app->move_tree, "item");
    for (size_t i = 0; i < iids.n; i++) {
        const SgEntry *e = NULL;
        const SgItem *it = NULL;
        if (!move_tree_view_row(app->move_tree, iids.v[i], &e, &it) || !it) continue;
        if (kind && strcmp(it->kind, kind)) continue;
        Row r = {util_xstrdup(iids.v[i]), util_xstrdup(e->key ? e->key : ""), util_xstrdup(it->key ? it->key : ""),
                 it->kind, {it->ref[0], it->ref[1]}};
        VEC_PUSH(&out, r);
    }
    strlist_free(&iids);
    return out;
}

static size_t count_rows(App *app, const char *kind)
{
    StrList l = move_tree_view_iids(app->move_tree, kind);
    size_t n = l.n;
    strlist_free(&l);
    return n;
}

static bool has_kind(App *app, const char *kind)
{
    Rows r = tree_items(app, NULL);
    bool found = false;
    for (size_t i = 0; i < r.n && !found; i++) found = !strcmp(r.v[i].kind, kind);
    rows_free(&r);
    return found;
}

static void render_search(App *app, const char *text)
{
    tkc_var_set(app->tk, move_tree_view_var_search(app->move_tree), text);
    move_tree_view_render(app->move_tree); /* the box renders after a short delay; render now */
}

/* ---- the panes ---- */

static void test_the_move_workspace_as_app_py_builds_it(void)
{
    OPEN(tk, app);
    CHECK(app->move_vp && app->move_top && app->pane_dock && app->pane_tree && app->pane_centre && app->pane_inspector);
    CHECK(app->move_tree != NULL);
    if (!app->move_vp || !app->move_tree) {
        close_all(tk, app);
        return;
    }
    CHECK_STR_EQ(R("winfo", "parent", app->move_vp), app->ws_move);
    CHECK_STR_EQ(R("winfo", "class", app->move_vp), "TPanedwindow");
    CHECK_STR_EQ(R(app->move_vp, "cget", "-orient"), "vertical");
    CHECK_STR_EQ(R(app->move_top, "cget", "-orient"), "horizontal");
    CHECK_PACK(app->move_vp, "-fill", "both");
    CHECK_PACK(app->move_vp, "-expand", "1");
    StrList panes = (TKC(tk, app->move_vp, "panes"), tkc_result_list(tk));
    CHECK_INT_EQ(panes.n, 2);
    if (panes.n == 2) {
        CHECK_STR_EQ(panes.v[0], app->move_top);
        CHECK_STR_EQ(panes.v[1], app->pane_dock);
    }
    strlist_free(&panes);
    panes = (TKC(tk, app->move_top, "panes"), tkc_result_list(tk));
    CHECK_INT_EQ(panes.n, 3);
    if (panes.n == 3) {
        CHECK_STR_EQ(panes.v[0], app->pane_tree);
        CHECK_STR_EQ(panes.v[1], app->pane_centre);
        CHECK_STR_EQ(panes.v[2], app->pane_inspector);
    }
    strlist_free(&panes);
    CHECK_STR_EQ(R(app->move_vp, "pane", app->move_top, "-weight"), "5");
    CHECK_STR_EQ(R(app->move_vp, "pane", app->pane_dock, "-weight"), "2");
    CHECK_STR_EQ(R(app->move_top, "pane", app->pane_tree, "-weight"), "2");
    CHECK_STR_EQ(R(app->move_top, "pane", app->pane_centre, "-weight"), "5");
    CHECK_STR_EQ(R(app->move_top, "pane", app->pane_inspector, "-weight"), "4");
    CHECK_STR_EQ(R(app->pane_dock, "cget", "-padding"), "0 2 0 0");

    const char *mtv = move_tree_view_path(app->move_tree);
    CHECK_STR_EQ(R("winfo", "parent", mtv), app->pane_tree);
    CHECK_PACK(mtv, "-fill", "both");
    CHECK_PACK(mtv, "-expand", "1");
    CHECK_PACK(mtv, "-padx", "0 3");
    CHECK(tooltip_of(app->tips, move_tree_view_view(app->move_tree)) != NULL);
    CHECK(tooltip_of(app->tips, move_tree_view_status(app->move_tree)) != NULL);
    /* the text the tip was given; tooltips_apply may add a "Key:" line */
    const ToolTip *t = tooltip_of(app->tips, move_tree_view_view(app->move_tree));
    if (t && tooltip_field("move_tree")) CHECK(util_startswith(tooltip_text(t), tooltip_field("move_tree")));
    t = tooltip_of(app->tips, move_tree_view_status(app->move_tree));
    if (t && tooltip_field("tree_status")) CHECK(util_startswith(tooltip_text(t), tooltip_field("tree_status")));
    close_all(tk, app);
}

static void test_the_tree_foot_as_app_py_builds_it(void)
{
    OPEN(tk, app);
    CHECK(app->sp_hit_row != NULL && app->btn_discard_action != NULL);
    if (!app->sp_hit_row || !app->btn_discard_action || !app->move_tree) {
        close_all(tk, app);
        return;
    }
    char *foot = util_xstrdup(R("winfo", "parent", app->sp_hit_row));
    CHECK_STR_EQ(R("winfo", "parent", foot), app->pane_tree);
    CHECK_PACK(foot, "-side", "bottom");
    CHECK_PACK(foot, "-fill", "x");
    CHECK_PACK(foot, "-padx", "0 3");
    CHECK_PACK(foot, "-pady", "4 0");
    StrList packed = (TKC(tk, "pack", "slaves", app->pane_tree), tkc_result_list(tk));
    CHECK_INT_EQ(packed.n, 2); /* the foot is packed before the tree */
    if (packed.n == 2) {
        CHECK_STR_EQ(packed.v[0], foot);
        CHECK_STR_EQ(packed.v[1], move_tree_view_path(app->move_tree));
    }
    strlist_free(&packed);
    CHECK_STR_EQ(R("grid", "columnconfigure", foot, "1", "-weight"), "1");

    char *w = grid_at(tk, foot, "0", "0");
    CHECK_STR_EQ(R(w, "cget", "-text"), "Version:");
    free(w);
    char *ver = grid_at(tk, foot, "0", "1");
    CHECK_STR_EQ(R(ver, "cget", "-textvariable"), app->var_version);
    CHECK_STR_EQ(R(ver, "cget", "-style"), "Info.TLabel");
    CHECK_STR_EQ(R(ver, "cget", "-wraplength"), "220");
    CHECK_STR_EQ(R(ver, "cget", "-justify"), "left");
    CHECK_GRID(ver, "-columnspan", "2");
    CHECK_GRID(ver, "-sticky", "ew");
    CHECK_GRID(ver, "-padx", "4 0");
    TKC(tk, "event", "generate", ver, "<Configure>", "-width", "300");
    CHECK_STR_EQ(R(ver, "cget", "-wraplength"), "296");
    TKC(tk, "event", "generate", ver, "<Configure>", "-width", "50");
    CHECK_STR_EQ(R(ver, "cget", "-wraplength"), "80");
    const ToolTip *t = tooltip_of(app->tips, ver);
    CHECK(t != NULL);
    if (t && tooltip_field("version")) CHECK(util_startswith(tooltip_text(t), tooltip_field("version")));
    free(ver);

    w = grid_at(tk, foot, "1", "0");
    CHECK_STR_EQ(R(w, "cget", "-text"), "Hit row:");
    free(w);
    const char *sp = app->sp_hit_row;
    CHECK_STR_EQ(R("winfo", "class", sp), "TSpinbox");
    CHECK(num(R(sp, "cget", "-from")) == 0.0);
    CHECK(app->char_data != NULL);
    if (app->char_data) CHECK(num(R(sp, "cget", "-to")) == (double)app->char_data->hit_data.n - 1.0);
    CHECK_STR_EQ(R(sp, "cget", "-width"), "5");
    CHECK_STR_EQ(R(sp, "cget", "-textvariable"), app->var_hit_row);
    CHECK(strlen(R(sp, "cget", "-command")) > 0);
    CHECK_GRID(sp, "-row", "1");
    CHECK_GRID(sp, "-column", "1");
    CHECK_GRID(sp, "-sticky", "w");
    t = tooltip_of(app->tips, sp);
    CHECK(t != NULL);
    if (t && tooltip_field("atck")) CHECK(util_startswith(tooltip_text(t), tooltip_field("atck")));

    char *hit = grid_at(tk, foot, "2", "0");
    CHECK_STR_EQ(R(hit, "cget", "-textvariable"), app->var_atck);
    CHECK_GRID(hit, "-columnspan", "3");
    CHECK(tooltip_of(app->tips, hit) != NULL);
    free(hit);

    char *chk = grid_at(tk, foot, "3", "0");
    CHECK_STR_EQ(R(chk, "cget", "-text"), "Sync Action <-> Hit Data");
    CHECK_STR_EQ(R(chk, "cget", "-variable"), app->var_sync_action_hit);
    CHECK(tooltip_of(app->tips, chk) != NULL);
    bool was = tkc_var_get_bool(tk, app->var_sync_action_hit);
    TKC(tk, chk, "invoke");
    CHECK(tkc_var_get_bool(tk, app->var_sync_action_hit) != was);
    TKC(tk, chk, "invoke");
    CHECK(tkc_var_get_bool(tk, app->var_sync_action_hit) == was);
    free(chk);

    char *btns = grid_at(tk, foot, "4", "0");
    StrList b = (TKC(tk, "pack", "slaves", btns), tkc_result_list(tk));
    CHECK_INT_EQ(b.n, 2);
    if (b.n == 2) {
        CHECK_STR_EQ(b.v[0], app->btn_discard_action);
        CHECK_STR_EQ(R(b.v[0], "cget", "-text"), "Discard Action");
        CHECK_STR_EQ(R(b.v[1], "cget", "-text"), "+ New Attack");
        CHECK(tooltip_of(app->tips, b.v[0]) != NULL);
    }
    strlist_free(&b);
    free(btns);
    free(foot);
    close_all(tk, app);
}

/* ---- the sashes ---- */

/* Settle the withdrawn layout before servicing the sash timer. The first live readout changes the dock's
 * geometry request (app.py:2738-2779), so Tk would redistribute the pane sizes after the sash was set. */
static void settle_sash_fixture(Tkc *tk, App *app)
{
    TKC(tk, "update", "idletasks");
    app_flush_live_readout(app);
    TKC(tk, "update", "idletasks");
}

static void test_the_sashes_are_placed_once_the_window_has_a_size(void)
{
    OPEN(tk, app);
    CHECK(app->sash_after != NULL); /* _place_sashes in 80 ms */
    CHECK_INT_EQ(app->sash_tries, 0);
    settle_sash_fixture(tk, app);
    pump_ms(tk, 400);
    CHECK(app->sash_after == NULL);
    CHECK_INT_EQ(app->sash_tries, 0);
    int64_t w = 0, h = 0;
    CHECK(tkc_result_int((TKC(tk, "winfo", "width", app->move_top), tk), &w) && w >= 500);
    CHECK(tkc_result_int((TKC(tk, "winfo", "height", app->move_vp), tk), &h) && h >= 300);
    char want[32];
    CHECK_STR_EQ(R(app->move_top, "sashpos", "0"), "300");
    snprintf(want, sizeof want, "%lld", (long long)(w - 560 > 700 ? w - 560 : 700));
    CHECK_STR_EQ(R(app->move_top, "sashpos", "1"), want);
    snprintf(want, sizeof want, "%lld", (long long)(h - 300 > 300 ? h - 300 : 300));
    CHECK_STR_EQ(R(app->move_vp, "sashpos", "0"), want);
    close_all(tk, app);
}

static void test_a_pending_place_is_cancelled_by_app_free(void)
{
    OPEN(tk, app);
    CHECK(app->sash_after != NULL);
    close_all(tk, app); /* app_free cancels the pending one: nothing runs on the freed App */
}

static void test_the_saved_sashes_are_placed_once_the_window_has_a_size(void)
{
    OPEN(tk, app);
    /* Leave room for the loaded Hit row label so Tk can keep the requested positions after relayout. */
    smap_set(&app->saved_sashes, "tree", smap_val_i(450));
    smap_set(&app->saved_sashes, "inspector", smap_val_i(800));
    smap_set(&app->saved_sashes, "dock", smap_val_i(400));
    settle_sash_fixture(tk, app);
    pump_ms(tk, 400);
    CHECK(app->sash_after == NULL);
    CHECK_INT_EQ(app->sash_tries, 0);
    CHECK_STR_EQ(R(app->move_top, "sashpos", "0"), "450");
    CHECK_STR_EQ(R(app->move_top, "sashpos", "1"), "800");
    CHECK_STR_EQ(R(app->move_vp, "sashpos", "0"), "400");
    close_all(tk, app);
}

static void test_destroying_the_workspace_cancels_the_sashes_and_drops_the_tree(void)
{
    OPEN(tk, app);
    CHECK(app->sash_after != NULL);
    TKC(tk, "destroy", app->move_vp);
    CHECK(app->sash_after == NULL);
    CHECK(app->move_tree == NULL);
    pump_ms(tk, 200); /* nothing left to run */
    app_sync_tree_highlight(app); /* no tree: nothing */
    close_all(tk, app);
}

static void test_saved_sashes_are_applied_and_read_back(void)
{
    OPEN(tk, app);
    smap_free(&app->saved_sashes);
    smap_init(&app->saved_sashes);
    CHECK(!app_apply_saved_sashes(app)); /* none saved */
    pump_ms(tk, 400); /* laid out, the first sashes placed */
    smap_set(&app->saved_sashes, "tree", smap_val_i(450));
    smap_set(&app->saved_sashes, "inspector", smap_val_i(800));
    smap_set(&app->saved_sashes, "dock", smap_val_i(400));
    CHECK(app_apply_saved_sashes(app));
    TKC(tk, "update", "idletasks");
    PyJson *got = pyjson_new_object();
    app_read_sashes(app, got);
    PyJson *want = pyjson_new_object();
    pyjson_obj_set(want, "tree", pyjson_new_int(450));
    pyjson_obj_set(want, "inspector", pyjson_new_int(800));
    pyjson_obj_set(want, "dock", pyjson_new_int(400));
    CHECK(pyjson_equal(got, want));
    pyjson_free(got);
    pyjson_free(want);
    PyJson *snap = app_state_snapshot(app);
    const PyJson *sh = pyjson_obj_get(snap, "sashes");
    CHECK(sh && pyjson_obj_len(sh) == 3);
    pyjson_free(snap);
    close_all(tk, app);
}

/* ---- the tree ---- */

static void test_the_tree_shows_the_loaded_character(void)
{
    OPEN(tk, app);
    CharSourceData *keep = app->char_data;
    app->char_data = NULL; /* no character: no tree */
    app_populate_move_tree(app);
    CHECK(app->sg_tree == NULL);
    CHECK(app->move_tree && move_tree_view_tree(app->move_tree) == NULL);
    app->char_data = keep;
    load_model(app, 0x00);
    app_populate_move_tree(app);
    CHECK(app->sg_tree != NULL);
    if (!app->sg_tree || !app->move_tree) {
        close_all(tk, app);
        return;
    }
    CHECK(move_tree_view_tree(app->move_tree) == app->sg_tree);
    CHECK(count_rows(app, "entry") > 0);
    CHECK(count_rows(app, "item") > 0);
    CHECK(smap_len(&app->em_by_key) > 0 && smap_len(&app->em_by_key) <= app->editor_moves.n);
    CHECK(smap_len(&app->cat_by_key) > 0 && smap_len(&app->cat_by_key) <= app->char_catalog->moves.n);
    app_populate_move_tree(app); /* again: the old tree is freed, the view shows the new one */
    CHECK(move_tree_view_tree(app->move_tree) == app->sg_tree);
    close_all(tk, app);
}

static void test_go_to_and_tree_search_survive_repopulation(void)
{
    OPEN(tk, app);
    load_model(app, 0x00);
    app_populate_move_tree(app);
    CHECK(app->move_tree && app->sg_tree);
    if (!app->move_tree || !app->sg_tree) {
        close_all(tk, app);
        return;
    }

    key_goto(app);
    CHECK(app->goto_win != NULL);
    if (app->goto_win) {
        const char *query = "standing";
        tkc_var_set(tk, app->goto_var, query);
        CHECK(app->goto_rows.n > 0);
        load_model(app, 0x01);
        app_populate_move_tree(app);
        CHECK(app->goto_win != NULL);
        if (app->goto_win) CHECK_STR_EQ(tkc_var_get(tk, app->goto_var), query);
        MtvMatches fresh = key_goto_results(app, query);
        CHECK(fresh.n > 0);
        CHECK_INT_EQ(app->goto_rows.n, fresh.n);
        bool rows_are_current = app->goto_rows.n == fresh.n;
        for (size_t i = 0; i < app->goto_rows.n && i < fresh.n; i++) {
            rows_are_current &= app->goto_rows.v[i].entry == fresh.v[i].entry &&
                                app->goto_rows.v[i].item == fresh.v[i].item;
        }
        CHECK(rows_are_current);
        if (rows_are_current && fresh.n > 0) {
            const MtvMatch *first = &fresh.v[0];
            StrBuf want;
            sb_init(&want);
            sb_printf(&want, "Went to %s", first->entry->name);
            if (first->item) sb_printf(&want, " / %s", first->item->name);
            sb_putc(&want, '.');
            key_goto_choose(app, -1);
            CHECK(app->goto_win == NULL);
            CHECK_STR_EQ(tkc_var_get(tk, app->var_status), want.s);
            sb_free(&want);
        }
        mtv_matches_free(&fresh);
        key_goto_close(app);
    }

    size_t all_entries = count_rows(app, "entry");
    render_search(app, "standing");
    StrList rows = move_tree_view_iids(app->move_tree, "entry");
    size_t items = count_rows(app, "item");
    const char *view = move_tree_view_view(app->move_tree);
    StrList labels = {0};
    for (size_t i = 0; i < rows.n; i++) strlist_push(&labels, R(view, "item", rows.v[i], "-text"));
    CHECK(rows.n > 0 && rows.n < all_entries && items > 0);
    app_populate_move_tree(app);
    CHECK_STR_EQ(tkc_var_get(tk, move_tree_view_var_search(app->move_tree)), "standing");
    StrList rebuilt = move_tree_view_iids(app->move_tree, "entry");
    CHECK_INT_EQ(rebuilt.n, labels.n);
    for (size_t i = 0; i < rebuilt.n && i < labels.n; i++) {
        CHECK_STR_EQ(R(view, "item", rebuilt.v[i], "-text"), labels.v[i]);
    }
    CHECK_INT_EQ(count_rows(app, "item"), items);
    strlist_free(&rebuilt);
    strlist_free(&labels);
    strlist_free(&rows);
    close_all(tk, app);
}

static void test_tree_search_narrows(void)
{
    OPEN(tk, app);
    load_model(app, 0x00);
    app_populate_move_tree(app);
    if (!app->move_tree) {
        CHECK(0);
        close_all(tk, app);
        return;
    }
    size_t before = count_rows(app, "entry");
    CHECK(before > 0);
    render_search(app, "zzzz-no-such-move");
    CHECK(count_rows(app, "entry") < before);
    render_search(app, "");
    CHECK_INT_EQ(count_rows(app, "entry"), before);
    close_all(tk, app);
}

static void test_search_matches_version_and_hit_rows(void)
{
    OPEN(tk, app);
    load_model(app, 0x00);
    app_populate_move_tree(app);
    if (!app->move_tree) {
        CHECK(0);
        close_all(tk, app);
        return;
    }
    render_search(app, "version HP");
    CHECK(has_kind(app, "ver"));
    render_search(app, "hit row");
    CHECK(has_kind(app, "hit"));
    render_search(app, "");
    close_all(tk, app);
}

static void test_picking_a_tree_item_selects_that_state(void)
{
    OPEN(tk, app);
    load_model(app, 0x00);
    app_populate_move_tree(app);
    Rows anims = app->move_tree ? tree_items(app, "anim") : (Rows){0};
    CHECK(anims.n > 0); /* the tree has an animation item */
    if (anims.n) {
        int64_t ref[2] = {anims.v[0].ref[0], anims.v[0].ref[1]};
        move_tree_view_pick(app->move_tree, anims.v[0].iid);
        tkc_update(tk);
        CHECK(app->current_action != NULL); /* needs app_nav */
        if (app->current_action) {
            CHECK_INT_EQ(app->current_action->group, ref[0]);
            CHECK_INT_EQ(app->current_action->anim_idx, ref[1]);
        }
    }
    rows_free(&anims);
    close_all(tk, app);
}

static void test_a_move_with_versions_has_version_rows_that_select_them(void)
{
    OPEN(tk, app);
    load_model(app, 0x00);
    app_populate_move_tree(app);
    Rows all = app->move_tree ? tree_items(app, "ver") : (Rows){0};
    Rows vers = {0};
    for (size_t i = 0; i < all.n; i++) {
        if (!util_startswith(all.v[i].entry_key, "sp_hadou@")) continue;
        Row r = {util_xstrdup(all.v[i].iid), util_xstrdup(all.v[i].entry_key), util_xstrdup(all.v[i].item_key),
                 all.v[i].kind, {all.v[i].ref[0], all.v[i].ref[1]}};
        VEC_PUSH(&vers, r);
    }
    rows_free(&all);
    CHECK_INT_EQ(vers.n, 2);
    if (vers.n == 2) {
        CHECK_STR_EQ(vers.v[0].item_key, "LP");
        CHECK_STR_EQ(vers.v[1].item_key, "HP");
        move_tree_view_pick(app->move_tree, vers.v[1].iid);
        tkc_update(tk);
        CHECK(app->current_move != NULL);
        if (app->current_move) CHECK_STR_EQ(app->current_move->key, "sp_hadou");
        CHECK_STR_EQ(app->current_version_key, "HP");                                 /* needs app_nav */
        CHECK(strstr(tkc_var_get(tk, app->var_version), "Heavy Punch") != NULL);      /* needs app_nav */
        if (app->move_tree) {
            Rows again = tree_items(app, "ver"); /* a pick may render the tree again: its iids are read anew */
            for (size_t i = 0; i < again.n; i++) {
                if (!util_startswith(again.v[i].entry_key, "sp_hadou@") || strcmp(again.v[i].item_key, "LP")) continue;
                move_tree_view_pick(app->move_tree, again.v[i].iid);
                break;
            }
            rows_free(&again);
            tkc_update(tk);
        }
        CHECK_STR_EQ(app->current_version_key, "LP");
    }
    rows_free(&vers);
    close_all(tk, app);
}

static void test_a_hit_row_of_the_tree_selects_that_row(void)
{
    OPEN(tk, app);
    load_model(app, 0x00);
    app_populate_move_tree(app);
    Rows hits = app->move_tree ? tree_items(app, "hit") : (Rows){0};
    CHECK(hits.n > 0);
    const Row *h = NULL;
    for (size_t i = 0; i < hits.n && !h; i++)
        if (hits.v[i].ref[0] != app->current_atck_no) h = &hits.v[i];
    CHECK(h != NULL);
    if (h) {
        int64_t row = h->ref[0];
        move_tree_view_pick(app->move_tree, h->iid);
        tkc_update(tk);
        CHECK_INT_EQ(app->current_atck_no, row); /* needs app_nav */
        char want[32];
        snprintf(want, sizeof want, "%lld", (long long)row);
        CHECK_STR_EQ(tkc_var_get(tk, app->var_hit_row), want); /* needs app_nav */
    }
    rows_free(&hits);
    close_all(tk, app);
}

static void test_the_hit_row_box_reaches_a_row_the_tree_does_not_list(void)
{
    OPEN(tk, app);
    load_model(app, 0x00);
    app_populate_move_tree(app);
    int64_t last = (int64_t)app->char_data->hit_data.n - 1;
    Rows hits = app->move_tree ? tree_items(app, "hit") : (Rows){0};
    int64_t target = -1;
    for (int64_t n = last; n >= 0 && target < 0; n--) {
        bool listed = false;
        for (size_t i = 0; i < hits.n && !listed; i++) listed = hits.v[i].ref[0] == n;
        if (!listed) target = n;
    }
    rows_free(&hits);
    if (target < 0) target = last;
    char s[32];
    snprintf(s, sizeof s, "%lld", (long long)target);
    tkc_var_set(tk, app->var_hit_row, s);
    app_on_hit_row_spin(app);
    CHECK_INT_EQ(app->current_atck_no, target); /* needs app_nav */
    char out[32];
    snprintf(out, sizeof out, "%lld", (long long)(last + 50));
    tkc_var_set(tk, app->var_hit_row, out); /* out of range: refused, the box goes back */
    app_on_hit_row_spin(app);
    CHECK_INT_EQ(app->current_atck_no, target);             /* needs app_nav */
    CHECK_STR_EQ(tkc_var_get(tk, app->var_hit_row), s);     /* needs app_nav */
    close_all(tk, app);
}

/* _sync_tree_highlight: the action's row under the entry the last pick named, and the name is used once */
static void test_the_selected_action_is_highlighted_under_the_picked_entry(void)
{
    OPEN(tk, app);
    load_model(app, 0x00);
    app_populate_move_tree(app);
    Rows anims = app->move_tree ? tree_items(app, "anim") : (Rows){0};
    const ActionEntry *act = NULL;
    const Row *row = NULL;
    for (size_t i = anims.n; i-- > 0 && !act;) { /* the last listed state that is an action */
        for (size_t a = 0; a < app->char_data->actions.n && !act; a++) {
            const ActionEntry *e = &app->char_data->actions.v[a];
            if (e->group == anims.v[i].ref[0] && e->anim_idx == anims.v[i].ref[1]) {
                act = e;
                row = &anims.v[i];
            }
        }
    }
    CHECK(act != NULL);
    if (act) {
        app->current_action = act;
        free(app->tree_prefer);
        app->tree_prefer = util_xstrdup(row->entry_key);
        app_sync_tree_highlight(app);
        CHECK(app->tree_prefer == NULL);
        SgEntry want = {0};
        want.key = row->entry_key;
        const char *iid = move_tree_view_find(app->move_tree, NULL, "anim", row->ref, &want);
        CHECK(iid != NULL);
        StrList sel = (TKC(tk, move_tree_view_view(app->move_tree), "selection"), tkc_result_list(tk));
        CHECK_INT_EQ(sel.n, 1);
        if (sel.n == 1 && iid) CHECK_STR_EQ(sel.v[0], iid);
        strlist_free(&sel);
        app_sync_tree_highlight(app); /* no name: the current move's (none here), or the first row of the state */
        CHECK(app->tree_prefer == NULL);
    }
    rows_free(&anims);
    close_all(tk, app);
}

/* RememberedStateTests: the tree's search box is remembered */
static void test_the_tree_search_is_remembered(void)
{
    OPEN(tk, app);
    if (!app->move_tree) {
        CHECK(0);
        close_all(tk, app);
        return;
    }
    move_tree_view_set_search(app->move_tree, "jump");
    PyJson *snap = app_state_snapshot(app);
    const PyJson *ts = pyjson_obj_get(snap, "tree_search");
    CHECK(ts && pyjson_type(ts) == PYJSON_STRING && !strcmp(pyjson_get_str(ts), "jump"));
    move_tree_view_set_search(app->move_tree, "");
    PyJson *clean = session_clean_state(snap);
    pyjson_free(app_restore_state(app, clean));
    CHECK_STR_EQ(tkc_var_get(tk, move_tree_view_var_search(app->move_tree)), "jump");
    pyjson_free(clean);
    pyjson_free(snap);
    move_tree_view_set_search(app->move_tree, "");
    snap = app_state_snapshot(app);
    ts = pyjson_obj_get(snap, "tree_search");
    CHECK(!ts || (pyjson_type(ts) == PYJSON_STRING && !*pyjson_get_str(ts)));
    pyjson_free(snap);
    close_all(tk, app);
}

void suite_app_tree(void)
{
    test_the_move_workspace_as_app_py_builds_it();
    test_the_tree_foot_as_app_py_builds_it();
    test_the_sashes_are_placed_once_the_window_has_a_size();
    test_a_pending_place_is_cancelled_by_app_free();
    test_the_saved_sashes_are_placed_once_the_window_has_a_size();
    test_destroying_the_workspace_cancels_the_sashes_and_drops_the_tree();
    test_saved_sashes_are_applied_and_read_back();
    test_the_tree_shows_the_loaded_character();
    test_go_to_and_tree_search_survive_repopulation();
    test_tree_search_narrows();
    test_search_matches_version_and_hit_rows();
    test_picking_a_tree_item_selects_that_state();
    test_a_move_with_versions_has_version_rows_that_select_them();
    test_a_hit_row_of_the_tree_selects_that_row();
    test_the_hit_row_box_reaches_a_row_the_tree_does_not_list();
    test_the_selected_action_is_highlighted_under_the_picked_entry();
    test_the_tree_search_is_remembered();
}
