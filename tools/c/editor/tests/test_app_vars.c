/* Suite app_vars: the state and the Tk variables of the move editor (editor/app_vars.c: app.py:149-191, 345-459,
 * 472-622) and the stub sections Task 3.4 leaves for the later tasks, on withdrawn roots with no main loop. The table
 * of variables is written from app.py's _init_vars, in its order. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "c_data.h"
#include "constants.h"
#include "pyjson.h"
#include "test.h"
#include "theme.h"
#include "tkc.h"
#include "tooltip.h"
#include "util.h"

void suite_app_vars(void);

#define R(...) (TKC(tk, __VA_ARGS__), tkc_result(tk)) /* one command, its result */

static int errors; /* dies inside callbacks: none is expected */
static void on_error(void *ctx, const char *msg)
{
    (void)ctx;
    errors++;
    fprintf(stderr, "app_vars: a callback died: %s\n", msg);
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
        fprintf(stderr, "app_vars: Tk did not start: %s\n", err ? err : "?");
        free(err);
        return NULL;
    }
    tkc_set_error_handler(tk, on_error, NULL);
    return tk;
}

/* one withdrawn Tkc and App, or a failed check and a return */
#define OPEN(tk, app)                     \
    Tkc *tk = open_tk();                  \
    if (!tk) {                            \
        CHECK(0);                         \
        return;                           \
    }                                     \
    app_theme_uses_dark = fake_dark;      \
    App *app = app_new(tk, test_root())

static void close_all(Tkc *tk, App *app)
{
    app_free(app);
    tkc_free(tk);
    CHECK_INT_EQ(errors, 0);
    errors = 0;
}

/* The variable var holds want; "(missing)" when it does not exist */
static void check_var(Tkc *tk, const char *var, const char *want)
{
    if (!var || strcmp(R("info", "exists", var), "1")) {
        CHECK_STR_EQ(var ? var : "(NULL)", "(missing)");
        return;
    }
    CHECK_STR_EQ(tkc_var_get(tk, var), want);
}

typedef struct {
    const char *field; /* the App field */
    const char *name;  /* the attribute without var_ */
    const char *value; /* the Tcl text of the Python default */
} Want;

static void test_every_variable_has_its_python_default(void)
{
    OPEN(tk, app);
    char bounce[200];
    snprintf(bounce, sizeof bounce, "0: %s (%s)", constants_bounce_props[0].name, constants_bounce_props[0].desc);
    const Want want[] = {
        /* "" in _init_vars; the start's _load_char sets it (app.py:2298), the shell's set_char(app, 0) here */
        {app->var_char, "char", "00: Ryu"},
        /* "Color 1 (LP)" in _init_vars; the toolbar's cb_pal.current(0) sets it (app.py:1181) */
        {app->var_palette, "palette", "Color 1"},
        {app->var_form, "form", ""},
        {app->var_category, "category", "All Categories"},
        {app->var_action, "action", ""},
        {app->var_move, "move", "(All / None)"},
        {app->var_version, "version", "All versions"},
        {app->var_sync_action_hit, "sync_action_hit", "1"},
        {app->var_update_ml, "update_ml", "0"},
        {app->var_atck, "atck", ""},
        {app->var_hit_row, "hit_row", "0"},
        {app->var_move_timing, "move_timing", "Select a Move to see chained states and code timers."},
        {app->var_move_notes, "move_notes", ""},
        {app->var_live_props, "live_props", ""},
        {app->var_live_measured, "live_measured", ""},
        {app->var_live_recipe, "live_recipe", ""},
        {app->var_zoom, "zoom", "3"},
        {app->var_aspect_43, "aspect_43", "1"},
        {app->var_face_right, "face_right", "1"},
        {app->var_show_traj, "show_traj", "1"},
        {app->var_show_range, "show_range", "0"},
        {app->var_clone_shared, "clone_shared", "1"},
        {app->var_loop, "loop", "1"},
        {app->var_speed, "speed", "1.0"},
        {app->var_frame_status, "frame_status", "Frame 0/0 | Tick 0/0"},
        {app->var_timing_summary, "timing_summary", "Startup: - | Active: - | Recovery: - | Total: -"},
        {app->var_fr_ctr, "fr_ctr", "1"},
        {app->var_fr_spr, "fr_spr", "0"},
        {app->var_fr_box, "fr_box", "0"},
        {app->var_fr_atk, "fr_atk", "0"},
        {app->var_fr_ate, "fr_ate", "0"},
        {app->var_fr_ng, "fr_ng", "0"},
        {app->var_fr_flag1, "fr_flag1", "0"},
        {app->var_fr_se, "fr_se", "0"},
        {app->var_fr_zoom, "fr_zoom", "0"},
        {app->var_fr_prio, "fr_prio", "0"},
        {app->var_fr_shadow, "fr_shadow", "0"},
        {app->var_fr_prm, "fr_prm", "0"},
        {app->var_fr_type, "fr_type", "0"},
        {app->var_fr_spawn, "fr_spawn", "0"},
        {app->var_flag1_text, "flag1_text", "flag1 \xe2\x86\x92 atck"}, /* U+2192 */
        {app->var_fr_flag2, "fr_flag2", "0"},
        {app->var_fr_rival, "fr_rival", "0"},
        {app->var_hb_slot, "hb_slot", "atck_box"},
        {app->var_hb_slot_disp, "hb_slot_disp", "atck_box"},
        {app->var_hb_slot_note, "hb_slot_note", ""},
        {app->var_hb_id, "hb_id", "0"},
        {app->var_hb_x, "hb_x", "0"},
        {app->var_hb_w, "hb_w", "0"},
        {app->var_hb_y, "hb_y", "0"},
        {app->var_hb_h, "hb_h", "0"},
        {app->var_hb_throw_bit, "hb_throw_bit", "0"},
        {app->var_hb_body3_type, "hb_body3_type", "0x0000 (Type 4)"},
        {app->var_hb_lift_on, "hb_lift_on", "0"},
        {app->var_hb_lift, "hb_lift", "0"},
        {app->var_hb_lift_note, "hb_lift_note", ""},
        {app->var_hb_push_stance, "hb_push_stance", "0: Stand (252)"},
        {app->var_hb_share_info, "hb_share_info", ""},
        {app->var_hd_comment, "hd_comment", ""},
        {app->var_hd_summary, "hd_summary", ""},
        {app->var_hd_damage, "hd_damage", "0"},
        {app->var_hd_chip_info, "hd_chip_info", "Chip: 0"},
        {app->var_hd_special, "hd_special", "0"},
        {app->var_hd_hyper, "hd_hyper", "0"},
        {app->var_hd_cls40, "hd_cls40", "0"},
        {app->var_hd_cls80, "hd_cls80", "0"},
        {app->var_hd_no_chip, "hd_no_chip", "0"},
        {app->var_hd_no_weight, "hd_no_weight", "0"},
        {app->var_hd_no_scale, "hd_no_scale", "0"},
        {app->var_hd_no_combo, "hd_no_combo", "0"},
        {app->var_hd_no_ko, "hd_no_ko", "0"},
        {app->var_hd_black_combo, "hd_black_combo", "0"},
        {app->var_hd_aerial_fin, "hd_aerial_fin", "0"},
        {app->var_hd_shc, "hd_shc", "0"},
        {app->var_hd_shc_nogauge, "hd_shc_nogauge", "0"},
        {app->var_hd_meter_info, "hd_meter_info", ""},
        {app->var_whiff_sp_amt, "whiff_sp_amt", "0"},
        {app->var_whiff_sp_label, "whiff_sp_label", "No special whiff call matched"},
        {app->var_hd_guard, "hd_guard", constants_guard_type_name(0)},
        {app->var_hd_strength, "hd_strength", constants_strength_level_name(0x10)},
        {app->var_hd_k_low, "hd_k_low", "0"},
        {app->var_hd_k_back_max, "hd_k_back_max", "0"},
        {app->var_hd_element, "hd_element", constants_element_name(0)},
        {app->var_hd_hit_stop, "hd_hit_stop", "0"},
        {app->var_hd_guard_time, "hd_guard_time", "0"},
        {app->var_hd_guard_time_eff, "hd_guard_time_eff", ""},
        {app->var_hd_sandbag_time, "hd_sandbag_time", "0"},
        {app->var_hd_sleep_time, "hd_sleep_time", "0"},
        {app->var_hd_catch_ng, "hd_catch_ng", "0"},
        {app->var_hd_piyo, "hd_piyo", "0"},
        {app->var_hd_hit_cnt, "hd_hit_cnt", "0"},
        {app->var_hd_jug, "hd_jug", "0"},
        {app->var_hd_abyss_jug, "hd_abyss_jug", "0"},
        {app->var_hd_kd_preset, "hd_kd_preset", "Select preset to apply..."},
        {app->var_hd_dm_no, "hd_dm_no", constants_dm_type(0)->name},
        {app->var_hd_dm_desc, "hd_dm_desc", ""},
        {app->var_hd_fly_screen, "hd_fly_screen", "0"},
        {app->var_hd_no_vec, "hd_no_vec", "0"},
        {app->var_hd_no_zu, "hd_no_zu", "0"},
        {app->var_hd_power, "hd_power", "0"},
        {app->var_hd_vector, "hd_vector", "0"},
        {app->var_hd_physics_detail, "hd_physics_detail", ""},
        {app->var_bounce_prop, "bounce_prop", bounce},
        {app->var_bounce_need_air, "bounce_need_air", "1"},
        {app->var_bounce_no_fly, "bounce_no_fly", "1"},
        {app->var_bounce_height, "bounce_height", "0.0"},
        {app->var_cancel_status, "cancel_status", "Cancel Options: -"},
        {app->var_cancel_jump, "cancel_jump", "0"},
        {app->var_cancel_special, "cancel_special", "0"},
        {app->var_cancel_hyper, "cancel_hyper", "0"},
        {app->var_hd_mark, "hd_mark", "0"},
        {app->var_hd_se, "hd_se", "0"},
        {app->var_hd_score, "hd_score", "4"},
        {app->var_hd_range, "hd_range", "96"}, /* 0x60 */
        {app->var_hd_cpu_ans, "hd_cpu_ans", "0"},
        {app->var_hd_rbox1, "hd_rbox1", "0"},
        {app->var_hd_rbox2, "hd_rbox2", "0"},
        {app->var_hd_unk13, "hd_unk13", "0"},
        {app->var_hd_unk15, "hd_unk15", "0"},
        {app->var_hd_unk1a0, "hd_unk1a0", "0"},
        {app->var_hd_unk1a1, "hd_unk1a1", "0"},
        {app->var_status, "status", "Ready."},
        {app->var_theme, "theme", "follow"}, /* theme_new(tk, "follow", ...) */
    };
    size_t n = sizeof want / sizeof want[0];
    CHECK_INT_EQ(n, 123); /* the scalar variables of _init_vars: 125 assignments less the dict and the list */
    char full[64];
    for (size_t i = 0; i < n; i++) {
        snprintf(full, sizeof full, "::mv::%s", want[i].name);
        CHECK_STR_EQ(want[i].field, full);
        check_var(tk, want[i].field, want[i].value);
    }
    CHECK_STR_EQ(constants_guard_type_name(0), tkc_var_get(tk, "::mv::hd_guard"));
    CHECK(strlen(tkc_var_get(tk, "::mv::hd_strength")) > 0);

    /* var_show_layer: {slot: BooleanVar(True) for slot in BOX_SLOT_ORDER} */
    for (size_t i = 0; i < 8; i++) {
        snprintf(full, sizeof full, "::mv::show_layer_%s", APP_BOX_SLOT_ORDER[i]);
        CHECK_STR_EQ(app->var_show_layer[i], full);
        check_var(tk, app->var_show_layer[i], "1");
    }
    close_all(tk, app);
}

static void test_whiff_normal_is_the_gauge_table(void)
{
    OPEN(tk, app);
    IntVec tbl = {0};
    c_data_parse_atck_gauge_tbl(test_root(), &tbl);
    CHECK_INT_EQ(app->atck_gauge_tbl.n, tbl.n);
    for (size_t i = 0; i < tbl.n && i < app->atck_gauge_tbl.n; i++) CHECK_INT_EQ(app->atck_gauge_tbl.v[i], tbl.v[i]);
    CHECK_INT_EQ(tbl.n, 4); /* static Sint16 atck_gauge_tbl[4] */
    CHECK_INT_EQ(app->n_whiff_normal, tbl.n < 4 ? tbl.n : 4);
    char full[64], val[32];
    for (size_t i = 0; i < app->n_whiff_normal; i++) {
        snprintf(full, sizeof full, "::mv::whiff_normal_%d", (int)i);
        CHECK_STR_EQ(app->var_whiff_normal[i], full);
        snprintf(val, sizeof val, "%lld", (long long)app->atck_gauge_tbl.v[i]);
        check_var(tk, app->var_whiff_normal[i], val);
    }
    VEC_FREE(&tbl);
    close_all(tk, app);
}

static void test_the_rules_are_parsed(void)
{
    OPEN(tk, app);
    BounceVec b = {0};
    CancelVec c = {0};
    c_data_parse_bounce_rules(test_root(), &b);
    c_data_parse_cancel_rules(test_root(), &c);
    CHECK(app->bounce_rules.n > 0);
    CHECK(app->cancel_rules.n > 0);
    CHECK_INT_EQ(app->bounce_rules.n, b.n);
    CHECK_INT_EQ(app->cancel_rules.n, c.n);
    c_data_bounce_rules_free(&b);
    c_data_cancel_rules_free(&c);
    close_all(tk, app);
}

static void test_the_choice_models(void)
{
    OPEN(tk, app);
    CHECK_INT_EQ(choice_model_count(&app->cb_cat), 28);
    CHECK_INT_EQ(1 + CONSTANTS_N_ANIM_GROUPS, 28);
    CHECK_STR_EQ(choice_model_at(&app->cb_cat, 0), "All Categories");
    char want[200];
    for (size_t i = 0; i < CONSTANTS_N_ANIM_GROUPS; i++) {
        const ConstIdNameDesc *g = &constants_anim_groups[i];
        snprintf(want, sizeof want, "%02d: %s (%s)", g->id, g->name, g->desc);
        CHECK_STR_EQ(choice_model_at(&app->cb_cat, 1 + i), want);
    }
    CHECK_STR_EQ(choice_model_at(&app->cb_cat, 1), "00: Char_Stand (Standing & Walking)"); /* constants.py:84 */
    CHECK_INT_EQ(choice_model_current(&app->cb_cat), 0);
    CHECK_STR_EQ(tkc_var_get(tk, app->var_category), "All Categories");
    CHECK_STR_EQ(app->cb_cat.var, app->var_category);
    CHECK_STR_EQ(app->cb_action.var, app->var_action);
    CHECK_STR_EQ(app->cb_move.var, app->var_move);
    CHECK_STR_EQ(app->cb_version.var, app->var_version);
    CHECK_STR_EQ(app->cb_atck.var, app->var_atck);
    CHECK_INT_EQ(choice_model_count(&app->cb_action), 0);
    CHECK_INT_EQ(choice_model_count(&app->cb_move), 0);
    CHECK_INT_EQ(choice_model_count(&app->cb_version), 0);
    CHECK_INT_EQ(choice_model_count(&app->cb_atck), 0);
    CHECK_INT_EQ(choice_model_current(&app->cb_action), -1);
    close_all(tk, app);
}

/* tkc_var gives "<name>.2" to a name in use: app_new makes each variable once */
static void test_no_variable_name_has_a_number_after_a_dot(void)
{
    OPEN(tk, app);
    TKC(tk, "info", "vars", "::mv::*");
    StrList names = tkc_result_list(tk);
    CHECK(names.n >= 123 + 8 + 4 + 3); /* _init_vars and the status bar's three */
    int numbered = 0;
    for (size_t i = 0; i < names.n; i++) {
        const char *dot = strrchr(names.v[i], '.');
        if (!dot || !dot[1]) continue;
        bool digits = true;
        for (const char *p = dot + 1; *p; p++)
            if (*p < '0' || *p > '9') digits = false;
        if (digits) {
            numbered++;
            printf("app_vars: a numbered variable: %s\n", names.v[i]);
        }
    }
    CHECK_INT_EQ(numbered, 0);
    strlist_free(&names);
    close_all(tk, app);
}

static void test_the_state_of_init(void)
{
    OPEN(tk, app);
    CHECK(app->char_data == NULL);
    CHECK(app->char_catalog == NULL);
    CHECK(app->pl_archive == NULL);
    CHECK_INT_EQ(app->palette_idx, 0);
    CHECK_INT_EQ(app->form_idx, 0);
    CHECK_INT_EQ(smap_len(&app->chain_tables), 0);
    CHECK_INT_EQ(app->plain_redirect.n, 0);
    CHECK(app->current_action == NULL && app->current_seq == NULL && app->current_move == NULL);
    CHECK(app->live_after_id == NULL);
    CHECK(app->src_stage == NULL);
    CHECK(app->overrides && pyjson_type(app->overrides) == PYJSON_OBJECT && pyjson_obj_len(app->overrides) == 0);
    CHECK(app->overrides_saved && pyjson_type(app->overrides_saved) == PYJSON_OBJECT);
    CHECK_INT_EQ(pyjson_obj_len(app->overrides_saved), 0);
    CHECK(app->overrides != app->overrides_saved);
    CHECK(!app->ov_loading);
    CHECK(app->live_c == NULL && app->live_m == NULL);
    for (int i = 0; i < 5; i++) CHECK(!app->live_diff[i]);
    CHECK(app->current_editor_move == NULL);
    CHECK_STR_EQ(app->current_version_key, "*");
    CHECK_INT_EQ(app->current_frame_idx, 0);
    CHECK_INT_EQ(app->current_tick_in_frame, 0);
    CHECK_INT_EQ(app->current_atck_no, 0);
    CHECK(!app->no_active_hit_data);
    CHECK(!app->dirty_data && !app->dirty_src_c && !app->bounce_dirty && !app->cancel_dirty);
    CHECK(!app->normal_whiff_dirty);
    CHECK_INT_EQ(app->edited_whiffs.n, 0);
    CHECK_INT_EQ(app->undo_stack.n + app->redo_stack.n, 0);
    CHECK(app->saved_baseline == NULL && app->drag_pre_snapshot == NULL && !app->drag_moved);
    CHECK(app->test_proc == NULL && app->test_backup == NULL && app->test_ml_backup == NULL);
    CHECK(app->measure_thread == NULL && !app->measure_pending);
    CHECK_INT_EQ(app->measure_char, 0);
    CHECK(!app->is_playing && app->play_after_id == NULL);
    CHECK(app->tick_accum == 0.0 && app->last_play_time == 0.0);
    CHECK(app->origin_px_x == 280.0);
    CHECK(app->origin_px_y == 380.0);
    CHECK_STR_EQ(app->selected_box_slot, "atck_box");
    CHECK_INT_EQ(app->selected_push_stance, 0);
    CHECK_INT_EQ(app->box_screen_rects.n, 0);
    CHECK(app->drag_mode == NULL && !app->drag_cloned_done);
    CHECK_STR_EQ(app->key_ctx_keysym, "");
    CHECK_INT_EQ(app->key_ctx_state, 0);
    CHECK(!app->box_burst.active);
    CHECK_INT_EQ(smap_len(&app->saved_sashes), 0);
    CHECK(!app->refreshing_hit_row);
    CHECK(app->rebuild_thread == NULL && !app->rebuild_pending);
    CHECK(app->tree_prefer == NULL);
    CHECK_STR_EQ(app->live_default_bg, theme_c(app->theme, "field_bg"));
    CHECK(app->backup_mgr.repo_root != NULL);
    CHECK(!app->suppress_callbacks);
    CHECK(app->sg_tree == NULL && app->sash_after == NULL);
    CHECK(app->canvas == NULL && app->insp == NULL && app->timeline == NULL);
    CHECK_INT_EQ(app->acts_meta.n, 0);
    close_all(tk, app);
}

static void test_the_shared_constants(void)
{
    static const char *const want[8][3] = {
        {"atck_box", "#ff3b30", "Attack Box 1"},      {"atck_box2", "#ff9500", "Attack Box 2 / Throw"},
        {"body_box0", "#3898ff", "Hurtbox 0 (Head)"}, {"body_box1", "#00c7be", "Hurtbox 1 (Torso)"},
        {"body_box2", "#2b6cb0", "Hurtbox 2 (Legs)"}, {"body_box3", "#5ac8fa", "Hurtbox 3 (Extra)"},
        {"catch_box", "#34c759", "Throw Hurtbox"},    {"push_box", "#ffd60a", "Pushbox"},
    };
    for (int i = 0; i < 8; i++) {
        CHECK_STR_EQ(APP_BOX_COLORS[i].slot, want[i][0]);
        CHECK_STR_EQ(APP_BOX_COLORS[i].color, want[i][1]);
        CHECK_STR_EQ(APP_BOX_COLORS[i].label, want[i][2]);
        CHECK_STR_EQ(APP_BOX_SLOT_ORDER[i], want[i][0]);
    }
    static const char *const cols[5] = {"st", "act", "rec", "hit", "blk"};
    for (int i = 0; i < 5; i++) CHECK_STR_EQ(APP_LIVE_COLS[i], cols[i]);
    CHECK_INT_EQ(APP_LIVE_DEBOUNCE_MS, 150);
    CHECK_STR_EQ(APP_LIVE_DIFF_BG, "#ffb3b3");
}

/* Python's dict and list of variables have no attribute name a tooltip could find, nor do these names */
static void test_the_layer_and_whiff_variables_get_no_tooltip(void)
{
    OPEN(tk, app);
    char key[48];
    for (int i = 0; i < 8; i++) {
        snprintf(key, sizeof key, "show_layer_%s", APP_BOX_SLOT_ORDER[i]);
        CHECK(tooltip_field(key) == NULL);
    }
    for (int i = 0; i < 4; i++) {
        snprintf(key, sizeof key, "whiff_normal_%d", i);
        CHECK(tooltip_field(key) == NULL);
    }
    const char *frm = tkc_widget(tk, "ttk::frame", ".", "frame", (const char *)NULL);
    TKW(tk, "ttk::checkbutton", frm, "checkbutton", "-variable", app->var_show_layer[0]);
    if (app->n_whiff_normal) TKW(tk, "ttk::spinbox", frm, "spinbox", "-textvariable", app->var_whiff_normal[0]);
    CHECK_INT_EQ(tooltips_apply(app->tips, frm), 0);
    /* a variable of a named attribute finds its tooltip as Python's _apply_tooltips does */
    const char *frm2 = tkc_widget(tk, "ttk::frame", ".", "frame", (const char *)NULL);
    TKW(tk, "ttk::checkbutton", frm2, "checkbutton", "-variable", app->var_hd_no_chip);
    CHECK(tooltip_field("hd_no_chip") != NULL);
    CHECK_INT_EQ(tooltips_apply(app->tips, frm2), 1);
    close_all(tk, app);
}

/* the status line after a call, put back to "Ready." */
static void check_status(Tkc *tk, App *app, const char *want)
{
    CHECK_STR_EQ(tkc_var_get(tk, app->var_status), want);
    tkc_var_set(tk, app->var_status, "Ready.");
}

static int children(Tkc *tk, const char *w)
{
    TKC(tk, "winfo", "children", w);
    StrList l = tkc_result_list(tk);
    int n = (int)l.n;
    strlist_free(&l);
    return n;
}

/* What a load or a refresh calls: nothing happens and the status line stays "Ready." */
static void test_the_silent_stubs_do_nothing(void)
{
    OPEN(tk, app);
    CHECK_STR_EQ(tkc_var_get(tk, app->var_status), "Ready.");
    /* app_nav */
    CHECK(!app_load_char(app, 0x01, true));
    CHECK_INT_EQ(app->char_id, 0);
    app_set_form(app, 1);
    app_refresh_action_list(app, true);
    CHECK(!app_jump_to_state(app, 0, 0, true));
    app_refresh_move_dropdown(app);
    app_refresh_version_dropdown(app);
    app_pick_editor_move(app, NULL);
    app_select_catalog_move(app, NULL);
    app_set_version(app, "*");
    app_sync_hit_from_action(app, NULL);
    app_select_action(app, NULL, true);
    app_refresh_atck_dropdown(app);
    app_select_atck_no(app, 0, false);
    app_add_hit_data_entry(app);
    StrList areas = app_unsaved_areas(app);
    CHECK_INT_EQ(areas.n, 0);
    strlist_free(&areas);
    CHECK(!app_overrides_dirty(app));
    app_on_char_selected(app);
    app_on_palette_selected(app);
    app_on_form_selected(app);
    app_on_hit_row_spin(app);
    /* app_undo */
    CHECK(app_capture_snapshot(app) == NULL);
    app_snapshot_free(NULL);
    app_push_undo(app);
    CHECK_INT_EQ(app->undo_stack.n, 0);
    app_update_undo_buttons(app);
    app_undo(app);
    app_redo(app);
    app_discard_selected_action(app);
    /* app_tree and app_keys */
    app_build_move_workspace(app, app->ws_move);
    app_populate_move_tree(app);
    app_sync_tree_highlight(app);
    CHECK(!app_apply_saved_sashes(app));
    PyJson *sashes = pyjson_new_object();
    app_read_sashes(app, sashes);
    pyjson_free(sashes);
    app_bind_shortcuts(app);
    CHECK(!app_press_key(app, "Control-s", NULL, 0));
    app_cycle_pane(app, 1);
    app_step_state(app, -1);
    /* stage 4 */
    app_build_centre(app, app->ws_move);
    app_build_dock(app, app->ws_move);
    app_build_inspector(app, app->ws_move);
    app_redraw_canvas(app);
    app_center_canvas(app);
    app_clear_sprite_cache(app);
    app_schedule_live_readout(app);
    CHECK(app->live_after_id == NULL);
    app_refresh_move_timeline(app);
    app_sync_frame_to_ui(app);
    app_refresh_timeline(app);
    app_stop_play(app);
    app_sync_whiff_special_ui(app);
    app_sync_hit_data_to_ui(app);
    app_sync_cancel_to_ui(app);
    app_update_physics_readouts(app);
    /* stage 5 */
    app_build_character_workspace(app, app->ws_char);
    app_refresh_src_panels(app, true);
    app_build_assist_workspace(app, app->ws_assist);
    app_build_movelist_workspace(app, app->ws_movelist);
    app_refresh_override_panel(app);
    app_apply_overrides_to_page(app);
    app_build_gauge_workspace(app, app->ws_gauge);
    for (int i = 0; i < 5; i++) CHECK_INT_EQ(children(tk, app->workspace_pages[i]), 0);
    CHECK_STR_EQ(tkc_var_get(tk, app->var_status), "Ready.");
    close_all(tk, app);
}

/* The status bar keeps the shell's text: the character and nothing unsaved */
static void test_refresh_statusbar_is_the_shells(void)
{
    OPEN(tk, app);
    tkc_var_set(tk, app->var_sb_char, "x");
    tkc_var_set(tk, app->var_sb_dirty, "y");
    app_refresh_statusbar(app);
    char *label = app_char_label(0);
    CHECK_STR_EQ(tkc_var_get(tk, app->var_sb_char), label);
    free(label);
    CHECK_STR_EQ(tkc_var_get(tk, app->var_sb_dirty), "No unsaved changes");
    app_set_status(app, "Hello.");
    CHECK_STR_EQ(tkc_var_get(tk, app->var_status), "Hello.");
    close_all(tk, app);
}

/* What the user reaches says "Not built yet: <its menu label>." */
static void test_the_reachable_stubs_say_not_built(void)
{
    OPEN(tk, app);
    app_save_all(app);
    check_status(tk, app, "Not built yet: Save (C + BIN + backup).");
    app_test_in_game(app);
    check_status(tk, app, "Not built yet: Test in Game.");
    app_measure_movelist(app);
    check_status(tk, app, "Not built yet: Measure & Update Movelist.");
    app_on_rebuild_exe(app);
    check_status(tk, app, "Not built yet: Rebuild EXE.");
    app_open_backup_dialog(app);
    check_status(tk, app, "Not built yet: Backups / Restore....");
    app_open_git_dialog(app);
    check_status(tk, app, "Not built yet: Git Commit....");
    app_duplicate_current_frame(app);
    check_status(tk, app, "Not built yet: Duplicate Frame.");
    app_delete_current_frame(app);
    check_status(tk, app, "Not built yet: Delete Frame.");
    app_first_frame(app);
    check_status(tk, app, "Not built yet: First frame.");
    app_last_frame(app);
    check_status(tk, app, "Not built yet: Last frame.");
    app_prev_frame(app);
    check_status(tk, app, "Not built yet: Frame back.");
    app_next_frame(app);
    check_status(tk, app, "Not built yet: Frame forward.");
    app_toggle_play(app);
    check_status(tk, app, "Not built yet: Play / Pause.");
    app_key_inspector_next(app);
    check_status(tk, app, "Not built yet: Next tab.");
    app_key_inspector_prev(app);
    check_status(tk, app, "Not built yet: Previous tab.");
    app_key_inspector(app, 2);
    check_status(tk, app, "Not built yet: Next tab.");
    app_key_box_next(app);
    check_status(tk, app, "Not built yet: Next Box.");
    app_key_box_prev(app);
    check_status(tk, app, "Not built yet: Previous Box.");
    app_key_box_add(app);
    check_status(tk, app, "Not built yet: Add Box.");
    app_key_box_delete(app);
    check_status(tk, app, "Not built yet: Remove Box.");
    app_key_zoom_in(app);
    check_status(tk, app, "Not built yet: Zoom In.");
    app_key_zoom_out(app);
    check_status(tk, app, "Not built yet: Zoom Out.");

    static const char *const arrows[4][3] = {{"Left", "Move left", "Narrow"},
                                             {"Right", "Move right", "Widen"},
                                             {"Up", "Move up", "Shorten"},
                                             {"Down", "Move down", "Heighten"}};
    char want[64];
    for (int i = 0; i < 4; i++) {
        app->key_ctx_keysym = arrows[i][0];
        app_key_box_move(app);
        snprintf(want, sizeof want, "Not built yet: %s.", arrows[i][1]);
        check_status(tk, app, want);
        app_key_box_resize(app);
        snprintf(want, sizeof want, "Not built yet: %s.", arrows[i][2]);
        check_status(tk, app, want);
    }
    app->key_ctx_keysym = "a"; /* ARROW_DELTA.get("a") is None */
    app_key_box_move(app);
    app_key_box_resize(app);
    check_status(tk, app, "Ready.");

    for (int n = 1; n <= 8; n++) {
        app_toggle_layer(app, n);
        snprintf(want, sizeof want, "Not built yet: %s.", APP_BOX_SLOT_ORDER[n - 1]);
        check_status(tk, app, want);
    }
    app_toggle_layer(app, 0);
    app_toggle_layer(app, 9);
    check_status(tk, app, "Ready.");
    app->key_ctx_keysym = "3";
    app_key_layer(app);
    check_status(tk, app, "Not built yet: body_box0.");
    static const char *const no_layer[] = {"", "x", "9", "0", "12", "1a", "KP_1"};
    for (size_t i = 0; i < sizeof no_layer / sizeof no_layer[0]; i++) {
        app->key_ctx_keysym = no_layer[i];
        app_key_layer(app);
        check_status(tk, app, "Ready.");
    }
    app->key_ctx_keysym = "";
    close_all(tk, app);
}

/* _get_frame_box, _current_frames and _current_frame are real: they read char_data and current_seq */
static void test_the_frame_readers(void)
{
    OPEN(tk, app);
    FrameBox *fb = app_get_frame_box(app, 0);
    FrameBox zero = {0};
    CHECK(fb != NULL);
    CHECK_MEM_EQ(fb, &zero, sizeof zero);
    fb->atck_box = 7; /* the next call clears it */
    CHECK_MEM_EQ(app_get_frame_box(app, 0), &zero, sizeof zero);
    size_t n = 99;
    CHECK(app_current_frames(app, &n) == NULL);
    CHECK_INT_EQ(n, 0);
    CHECK(app_current_frame(app) == NULL);

    app->char_data = util_xcalloc(1, sizeof *app->char_data); /* app_vars_free frees it */
    FrameBox a = {0}, b = {0};
    a.atck_box = 1;
    b.atck_box = 2;
    VEC_PUSH(&app->char_data->frame_boxes, a);
    VEC_PUSH(&app->char_data->frame_boxes, b);
    CHECK(app_get_frame_box(app, 1) == &app->char_data->frame_boxes.v[1]);
    CHECK_INT_EQ(app_get_frame_box(app, 0)->atck_box, 1);
    CHECK_MEM_EQ(app_get_frame_box(app, 2), &zero, sizeof zero);
    CHECK_MEM_EQ(app_get_frame_box(app, -1), &zero, sizeof zero);

    CharSequence seq = {0};
    SeqItem it = {0};
    it.kind = SEQ_ITEM_FRAME;
    it.frame.spr = 10;
    VEC_PUSH(&seq.items, it);
    SeqItem next = {0};
    next.kind = SEQ_ITEM_NEXT;
    VEC_PUSH(&seq.items, next);
    it.frame.spr = 11;
    VEC_PUSH(&seq.items, it);
    app->current_seq = &seq;
    CGFrame **frs = app_current_frames(app, &n);
    CHECK_INT_EQ(n, 2);
    if (n == 2) {
        CHECK(frs[0] == &seq.items.v[0].frame);
        CHECK(frs[1] == &seq.items.v[2].frame);
    }
    free(frs);
    app->current_frame_idx = 5; /* past the end: the last frame */
    CHECK(app_current_frame(app) == &seq.items.v[2].frame);
    CHECK_INT_EQ(app->current_frame_idx, 1);
    app->current_frame_idx = -3;
    CHECK(app_current_frame(app) == &seq.items.v[0].frame);
    CHECK_INT_EQ(app->current_frame_idx, 0);
    app->current_seq = NULL;
    VEC_FREE(&seq.items);
    close_all(tk, app);
}

static int fired;
static void count_fire(void *ctx)
{
    (void)ctx;
    fired++;
}

/* app_free cancels the App's timers when it runs before tkc_free; after it, they are gone already */
static void test_app_free_before_and_after_tkc_free(void)
{
    fired = 0;
    {
        OPEN(tk, app);
        tkc_after(tk, &app->live_after_id, 0, count_fire, NULL);
        tkc_after(tk, &app->play_after_id, 0, count_fire, NULL);
        tkc_after(tk, &app->sash_after, 0, count_fire, NULL);
        close_all(tk, app);
    }
    {
        OPEN(tk, app);
        tkc_after(tk, &app->live_after_id, 100000, count_fire, NULL);
        tkc_after(tk, &app->play_after_id, 100000, count_fire, NULL);
        tkc_after(tk, &app->sash_after, 100000, count_fire, NULL);
        tkc_free(tk);
        CHECK(app->live_after_id == NULL && app->play_after_id == NULL && app->sash_after == NULL);
        app_free(app);
        CHECK_INT_EQ(errors, 0);
        errors = 0;
    }
    {
        /* the tree's hook cancels its timer on a live Tk: the update after it runs nothing */
        OPEN(tk, app);
        tkc_after(tk, &app->sash_after, 0, count_fire, NULL);
        app_tree_free(app);
        CHECK(app->sash_after == NULL);
        tkc_update(tk);
        close_all(tk, app);
    }
    CHECK_INT_EQ(fired, 0);
    app_free(NULL);
}

void suite_app_vars(void)
{
    test_every_variable_has_its_python_default();
    test_whiff_normal_is_the_gauge_table();
    test_the_rules_are_parsed();
    test_the_choice_models();
    test_no_variable_name_has_a_number_after_a_dot();
    test_the_state_of_init();
    test_the_shared_constants();
    test_the_layer_and_whiff_variables_get_no_tooltip();
    test_the_silent_stubs_do_nothing();
    test_refresh_statusbar_is_the_shells();
    test_the_reachable_stubs_say_not_built();
    test_the_frame_readers();
    test_app_free_before_and_after_tkc_free();
}
