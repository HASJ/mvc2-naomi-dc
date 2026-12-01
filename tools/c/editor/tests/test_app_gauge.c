/* The Gauge tables workspace (app_gauge.c) and the Apply Normals button (app_cancel.c's app_apply_normal_whiff_table).
 * The Python has no test of it. */
#include "app_test.h"

void suite_app_gauge(void);

#define OPEN(id)                        \
    App *app = app_test_shared_get(id); \
    CHECK(app != NULL);                 \
    if (!app) return;                   \
    Tkc *tk = app->tk;

#define REQUIRE(cond)              \
    do {                           \
        bool ok_ = (cond);         \
        CHECK(ok_);                \
        if (!ok_) {                \
            app_test_shared_end(); \
            return;                \
        }                          \
    } while (0)

static void check_tip(App *app, const char *widget, const char *key)
{
    const ToolTip *t = tooltip_of(app->tips, widget);
    const char *want = tooltip_field(key);
    CHECK(t != NULL);
    CHECK(want != NULL);
    if (t && want) CHECK_STR_EQ(tooltip_text(t), want);
}

static void set_vars(App *app, const int64_t *v)
{
    for (size_t i = 0; i < app->n_whiff_normal; i++) tkc_var_set_int(app->tk, app->var_whiff_normal[i], v[i]);
}

static void check_table(App *app, const int64_t *v, size_t n)
{
    CHECK_INT_EQ(app->atck_gauge_tbl.n, n);
    for (size_t i = 0; i < n && i < app->atck_gauge_tbl.n; i++) CHECK_INT_EQ(app->atck_gauge_tbl.v[i], v[i]);
}

static void test_gauge_workspace_initial_values_and_tooltips(void)
{
    OPEN(0x00);
    IntVec disk = {0};
    c_data_parse_atck_gauge_tbl(test_root(), &disk);
    REQUIRE(disk.n >= 4);
    CHECK_INT_EQ(app->n_whiff_normal, 4);
    for (size_t i = 0; i < 4; i++) {
        REQUIRE(app->gauge_spins[i] != NULL);
        TKC(tk, app->gauge_spins[i], "get");
        int64_t v = -1;
        CHECK(tkc_result_int(tk, &v));
        CHECK_INT_EQ(v, disk.v[i]);
        TKC(tk, app->gauge_spins[i], "cget", "-to");
        CHECK_STR_EQ(tkc_result(tk), "144");
        check_tip(app, app->gauge_spins[i], "whiff_normal");
    }
    VEC_FREE(&disk);
    TKC(tk, app->gauge_frame, "cget", "-text");
    CHECK_STR_EQ(tkc_result(tk), "On-whiff gauge of normals (atck_gauge_tbl in src/pl_act.c) [144 = 1 Bar]");
    /* the labels: the note, "On Whiff (Normals ...)", then L: M: H: Ex: */
    TKC(tk, "winfo", "children", app->gauge_frame);
    StrList outer = tkc_result_list(tk);
    REQUIRE(outer.n == 2);
    check_tip(app, outer.v[0], "gauge_note");
    TKC(tk, "winfo", "children", outer.v[1]);
    StrList row = tkc_result_list(tk);
    strlist_free(&outer);
    static const char *const want[] = {"On Whiff (Normals - src/pl_act.c):", "L:", NULL, "M:", NULL, "H:", NULL,
                                       "Ex:", NULL, "Apply Normals"};
    static const char *const tips[] = {"whiff_normal", "whiff_L", "whiff_normal", "whiff_M", "whiff_normal",
                                       "whiff_H", "whiff_normal", "whiff_Ex", "whiff_normal", "btn_apply_normals"};
    CHECK_INT_EQ(row.n, 10);
    for (size_t i = 0; i < row.n && i < 10; i++) {
        if (want[i]) {
            TKC(tk, row.v[i], "cget", "-text");
            CHECK_STR_EQ(tkc_result(tk), want[i]);
        }
        check_tip(app, row.v[i], tips[i]);
    }
    if (row.n == 10) CHECK_STR_EQ(row.v[9], app->btn_apply_normals);
    strlist_free(&row);
    app_test_shared_end();
}

static void test_apply_normal_whiff_table_updates_memory_dirty_and_undo(void)
{
    OPEN(0x00);
    int64_t before[4];
    for (size_t i = 0; i < 4; i++) before[i] = app->atck_gauge_tbl.v[i];
    CHECK(!app->normal_whiff_dirty);
    size_t depth = app->undo_stack.n;
    const int64_t next[4] = {3, 7, 9, 12};
    set_vars(app, next);
    TKC(tk, app->btn_apply_normals, "invoke");
    check_table(app, next, 4);
    CHECK(app->normal_whiff_dirty);
    CHECK(app->dirty_src_c);
    CHECK_INT_EQ(app->undo_stack.n, depth + 1);
    CHECK(strstr(tkc_var_get(tk, app->var_sb_dirty), "gauge") != NULL);
    CHECK_STR_EQ(tkc_var_get(tk, app->var_status),
                 "Updated atck_gauge_tbl in memory (Save & Rebuild EXE to apply in game).");
    app_undo(app);
    check_table(app, before, 4);
    CHECK(!app->normal_whiff_dirty);
    int64_t v = -1;
    CHECK(tkc_var_get_int(tk, app->var_whiff_normal[0], &v));
    CHECK_INT_EQ(v, before[0]);
    app_redo(app);
    check_table(app, next, 4);
    CHECK(app->normal_whiff_dirty);
    app_test_shared_end();
}

static void test_apply_accepts_out_of_spinbox_range_integer(void)
{
    OPEN(0x00);
    int64_t next[4];
    for (size_t i = 0; i < 4; i++) next[i] = app->atck_gauge_tbl.v[i];
    next[2] = 200; /* above the spinbox's -to 144: no clamp, as in the Python */
    set_vars(app, next);
    TKC(tk, app->btn_apply_normals, "invoke");
    check_table(app, next, 4);
    CHECK(app->normal_whiff_dirty);
    app_test_shared_end();
}

static void test_apply_bad_integer_triggers_error_and_leaves_table_intact(void)
{
    OPEN(0x00);
    int64_t before[4];
    for (size_t i = 0; i < 4; i++) before[i] = app->atck_gauge_tbl.v[i];
    size_t depth = app->undo_stack.n;
    char *status = util_xstrdup(tkc_var_get(tk, app->var_status));
    tkc_var_set(tk, app->var_whiff_normal[1], "abc");
    TKC(tk, app->btn_apply_normals, "invoke");
    check_table(app, before, 4);
    CHECK(!app->normal_whiff_dirty);
    CHECK(!app->dirty_src_c);
    CHECK_INT_EQ(app->undo_stack.n, depth); /* invalid candidates must not consume undo history */
    CHECK_STR_EQ(tkc_var_get(tk, app->var_status), status);
    CHECK_STR_EQ(tkc_var_get(tk, app->var_whiff_normal[1]), "abc");
    tkc_var_set_int(tk, app->var_whiff_normal[1], 32768);
    TKC(tk, app->btn_apply_normals, "invoke");
    check_table(app, before, 4);
    CHECK_INT_EQ(app->undo_stack.n, depth);
    set_vars(app, before); /* the typed 32768 stays in the spinbox; the next test reads those variables */
    CHECK(!app->normal_whiff_dirty && !app->dirty_src_c);
    free(status);
    app_test_shared_end();
}

static void test_load_char_clears_normal_whiff_dirty(void)
{
    OPEN(0x00);
    int64_t before[4], next[4];
    for (size_t i = 0; i < 4; i++) {
        before[i] = app->atck_gauge_tbl.v[i];
        next[i] = before[i] + 1;
    }
    set_vars(app, next);
    TKC(tk, app->btn_apply_normals, "invoke");
    REQUIRE(app->normal_whiff_dirty);
    tkc_var_set_int(tk, app->var_whiff_normal[0], next[0] + 10); /* typed, never applied */
    CHECK(app_load_char(app, 0x01, false));
    CHECK_INT_EQ(app->char_id, 0x01);
    /* Explicit discard reloads the shared table; an unsaved edit must not survive as clean. */
    check_table(app, before, 4);
    CHECK(!app->normal_whiff_dirty);
    CHECK(!app->dirty_src_c);
    CHECK_INT_EQ(app->undo_stack.n, 0);
    for (size_t i = 0; i < 4; i++) {
        int64_t v = -1;
        CHECK(tkc_var_get_int(tk, app->var_whiff_normal[i], &v));
        CHECK_INT_EQ(v, before[i]);
    }
    app_test_shared_end();
}

void suite_app_gauge(void)
{
    /* one editor for the suite (app_test.h): the tests that leave an edit make the next one reload Ryu; the one that
     * loads another character goes last */
    test_gauge_workspace_initial_values_and_tooltips();
    test_apply_bad_integer_triggers_error_and_leaves_table_intact();
    test_apply_normal_whiff_table_updates_memory_dirty_and_undo();
    test_apply_accepts_out_of_spinbox_range_integer();
    test_load_char_clears_normal_whiff_dirty();
    app_test_shared_close();
}
