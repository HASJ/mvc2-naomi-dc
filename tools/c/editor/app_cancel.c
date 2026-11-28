
/* app_cancel: cancel overrides, whiff writes and physics readouts (tools/move_editor/app.py:4251-4456).
 *
 * Where it differs from app.py, and why:
 * - Parse and index errors print a single line and stop the local call chain, as Tk catches Python's traceback.
 * - A failure inside app_sync_whiff_special_ui stops at its void interface.
 * - app_current_frames returns a C array that the caller frees. */
#include "app.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "constants.h"
#include "pyfloat.h"

/* app.h request */
bool app_inspector_read_int(Tkc *tk, const char *var, int64_t *out);
bool app_inspector_read_bool(Tkc *tk, const char *var, bool *out);
bool app_inspector_read_choice(Tkc *tk, const char *var, int base, int64_t *out);
char *app_inspector_rule_comment(int64_t char_id, const char *label);
size_t app_inspector_whiff_index(const App *app, const WhiffGaugeEntry *entry);

typedef struct {
    int64_t kind, id;
    const char *label;
} CancelKey;

static bool current_cancel_key(App *app, CancelKey *key)
{
    const ActionEntry *act = app->current_action;
    const McMove *move = app->current_move;
    if (act && act->group == 21 && move && move->sp_types.n) {
        *key = (CancelKey){1, move->sp_types.v[0], move->name};
        return true;
    }
    const HitData *hd = app->no_active_hit_data ? NULL : app_current_hit_data(app);
    if (hd) {
        *key = (CancelKey){0, app->current_atck_no, hd->comment};
        return true;
    }
    if (move && move->sp_types.n) {
        *key = (CancelKey){1, move->sp_types.v[0], move->name};
        return true;
    }
    return false;
}

static size_t cancel_index(const App *app, const CancelKey *key)
{
    for (size_t i = 0; i < app->cancel_rules.n; i++) {
        const CancelRule *r = &app->cancel_rules.v[i];
        if (r->pl_type == app->char_id && r->act_kind == key->kind && r->move_id == key->id) return i;
    }
    return app->cancel_rules.n;
}

/* app.py:4292-4307. The normal's catalog slot can point at a state outside groups 7-12. */
static void normal_chain(StrBuf *status, const App *app, int64_t group, int64_t anim)
{
    static const char *const table_names[6][6] = {
        {"lp_tbl", "mp_tbl", "hp_tbl"},
        {"lk_tbl", "mk_tbl", "hk_tbl"},
        {"lp_tbl", "mp_tbl", "hp_tbl"},
        {"lk_tbl", "mk_tbl", "hk_tbl"},
        {"j_lp_tbl", "j_mp_tbl", "j_hp_tbl", "sj_lp_tbl", "sj_mp_tbl", "sj_hp_tbl"},
        {"j_lk_tbl", "j_mk_tbl", "j_hk_tbl", "sj_lk_tbl", "sj_mk_tbl", "sj_hk_tbl"},
    };
    if (anim < 0 || anim >= 6) return;
    const char *name = table_names[group - 7][anim];
    SmapVal table;
    if (!name || !smap_get(&app->chain_tables, name, &table)) return;
    const IntVec *values = table.p;
    if (!values->n) return;

    static const char *const buttons[] = {"LP", "HP", "LK", "HK"};
    sb_puts(status, "Normal Chain: ");
    bool any = false;
    for (size_t i = 0; i < values->n && i < sizeof buttons / sizeof buttons[0]; i++) {
        if (values->v[i] >= 0) {
            if (any) sb_puts(status, ", ");
            sb_puts(status, buttons[i]);
            any = true;
        }
    }
    if (!any) sb_puts(status, "None");
    sb_putc(status, '\n');
}

void app_sync_cancel_to_ui(App *app)
{
    Tkc *tk = app->tk;
    CancelKey key;
    size_t index = current_cancel_key(app, &key) ? cancel_index(app, &key) : app->cancel_rules.n;
    int64_t flags = index < app->cancel_rules.n ? app->cancel_rules.v[index].flags : 0;
    app->suppress_callbacks = true;
    tkc_var_set_int(tk, app->var_cancel_jump, !!(flags & 1));
    tkc_var_set_int(tk, app->var_cancel_special, !!(flags & 2));
    tkc_var_set_int(tk, app->var_cancel_hyper, !!(flags & 4));
    app->suppress_callbacks = false;

    const ActionEntry *act = app->current_action;
    size_t n_frames;
    CGFrame **frames = app_current_frames(app, &n_frames);
    bool has_atk = false, all_ng = n_frames != 0;
    for (size_t i = 0; i < n_frames; i++) {
        int64_t atck = frames[i]->atck;
        if ((atck & CONST_ATK) && !(atck & (CONST_ATE | CONST_CG_ATCK_NG))) has_atk = true;
        if (!(atck & CONST_CG_ATCK_NG)) all_ng = false;
    }
    free(frames);

    int64_t group = act ? act->group : -1, anim = act ? act->anim_idx : -1;
    if (act) {
        for (size_t i = 0; i < app->plain_redirect.n; i++) {
            const AppPlainRedirect *redirect = &app->plain_redirect.v[i];
            if (redirect->group == group && redirect->anim == anim) {
                group = redirect->fgrp;
                anim = redirect->level;
                break;
            }
        }
    }

    const HitData *hd = app->no_active_hit_data ? NULL : app_current_hit_data(app);
    bool launcher = hd && (hd->hit_flag & CONST_BLACK_COMBO);
    bool jump = (flags & 1) != 0;
    bool special = !all_ng || (flags & 2);
    bool hyper = !all_ng || (flags & 4);
    StrBuf status;
    sb_init(&status);
    if (act && group >= 7 && group <= 12) {
        normal_chain(&status, app, group, anim);
        const char *sj = launcher ? "Launcher (BLACK_COMBO)" : jump ? "Custom Override" : "No";
        sb_printf(&status, "Special: %s | Hyper: %s | Super Jump: %s",
                  special ? "Yes" : "No (CG_ATCK_NG)", hyper ? "Yes" : "No (CG_ATCK_NG)", sj);
    } else if (act && act->group == 21) {
        const char *hyper_status;
        if (flags & 4) hyper_status = "Yes (Custom Override)";
        else if (has_atk && !all_ng) hyper_status = "Yes (on ATK frames)";
        else if (all_ng) hyper_status = "No (CG_ATCK_NG)";
        else hyper_status = "No (needs ATK frame or Override)";
        /* U+2014 */
        sb_printf(&status, "Special Move \xE2\x80\x94 Jump: %s | Special: %s | Hyper: %s",
                  jump ? "Yes (Override)" : "No", flags & 2 ? "Yes (Override)" : "No", hyper_status);
    } else if (act && act->group == 22) {
        /* U+2014 */
        sb_puts(&status, "Hyper Combo \xE2\x80\x94 DHC (Delayed Hyper Combo) into partner if meter >= 1;"
                         " Jump/Special/Hyper: No");
    } else {
        sb_printf(&status, "Jump: %s | Special: %s | Hyper: %s",
                  jump || launcher ? "Yes" : "No", special ? "Yes" : "No", hyper ? "Yes" : "No");
    }
    tkc_var_set(tk, app->var_cancel_status, status.s);
    sb_free(&status);
}

void app_on_cancel_changed(App *app)
{
    if (app->suppress_callbacks || !app->char_data) return;
    CancelKey key;
    if (!current_cancel_key(app, &key)) return;
    app_push_undo(app);

    Tkc *tk = app->tk;
    bool jump, special, hyper;
    if (!app_inspector_read_bool(tk, app->var_cancel_jump, &jump) ||
        !app_inspector_read_bool(tk, app->var_cancel_special, &special) ||
        !app_inspector_read_bool(tk, app->var_cancel_hyper, &hyper))
        return;
    int flags = (jump ? 1 : 0) | (special ? 2 : 0) | (hyper ? 4 : 0);
    CancelVec *rules = &app->cancel_rules;
    size_t index = cancel_index(app, &key);
    if (!flags) {
        if (index < rules->n) {
            free(rules->v[index].comment);
            memmove(&rules->v[index], &rules->v[index + 1], (rules->n - index - 1) * sizeof *rules->v);
            rules->n--;
        }
    } else {
        char fallback[32];
        const char *label = key.label ? key.label : "";
        if (key.kind == 0 && !*label) {
            snprintf(fallback, sizeof fallback, "0x%02" PRIx64, (uint64_t)key.id);
            label = fallback;
        }
        CancelRule rule = {app->char_id, key.kind, key.id, flags, app_inspector_rule_comment(app->char_id, label)};
        if (index < rules->n) {
            free(rules->v[index].comment);
            rules->v[index] = rule;
        } else {
            VEC_PUSH(rules, rule);
        }
    }
    app->cancel_dirty = true;
    app->dirty_src_c = true;
    app_sync_cancel_to_ui(app);
}

static bool update_physics_readouts(App *app);

void app_apply_normal_whiff_table(App *app)
{
    app_push_undo(app);
    int64_t values[sizeof app->var_whiff_normal / sizeof app->var_whiff_normal[0]];
    for (size_t i = 0; i < app->n_whiff_normal; i++)
        if (!app_inspector_read_int(app->tk, app->var_whiff_normal[i], &values[i])) return;

    IntVec next = {0};
    for (size_t i = 0; i < app->n_whiff_normal; i++) VEC_PUSH(&next, values[i]);
    VEC_FREE(&app->atck_gauge_tbl);
    app->atck_gauge_tbl = next;
    app->normal_whiff_dirty = true;
    app->dirty_src_c = true;
    app_sync_whiff_special_ui(app);
    if (!update_physics_readouts(app)) return;
    app_set_status(app, "Updated atck_gauge_tbl in memory (Save & Rebuild EXE to apply in game).");
}

void app_apply_special_whiff(App *app)
{
    const ActionEntry *act = app->current_action;
    if (!act || !act->whiff_entries.n) {
        tkc_msg_info(app->tk, ".", "Special Whiff Meter",
                     "No pl_gauge_add(pl_w, N) call was matched directly to this animation.");
        return;
    }
    app_push_undo(app);
    int64_t amount;
    if (!app_inspector_read_int(app->tk, app->var_whiff_sp_amt, &amount)) return;
    for (size_t i = 0; i < act->whiff_entries.n; i++) {
        WhiffGaugeEntry *entry = act->whiff_entries.v[i];
        size_t index = app_inspector_whiff_index(app, entry);
        if (index < app->edited_whiffs.n) {
            app->edited_whiffs.v[index].entry = entry;
            app->edited_whiffs.v[index].amount = amount;
        } else {
            AppEditedWhiff edit = {util_xstrdup(entry->file_path), entry->line_no, entry, amount};
            VEC_PUSH(&app->edited_whiffs, edit);
        }
    }
    app->dirty_src_c = true;
    if (!update_physics_readouts(app)) return;
    StrBuf status;
    sb_init(&status);
    sb_printf(&status, "Staged special whiff meter = %" PRId64 " for %s (Save & Rebuild EXE to apply).",
              amount, act->whiff_entries.v[0]->func_name);
    app_set_status(app, status.s);
    sb_free(&status);
}

static void set_physics_detail(App *app, const ConstMovePhysics *p, int power)
{
    StrBuf text;
    sb_init(&text);
    sb_puts(&text, "Angle: ");
    pyfloat_format_sb(&text, p->launch_angle_deg, "6.2f");
    sb_puts(&text, " deg | Speed: (");
    pyfloat_format_sb(&text, p->launch_vx_dots, "+.2f");
    sb_puts(&text, ", ");
    pyfloat_format_sb(&text, p->launch_vy_dots, "+.2f");
    sb_printf(&text, ") dots/f | dm_pow=%d\nLaunch Peak Height: ", constants_dm_pow_tbl[power]);
    pyfloat_format_sb(&text, p->launch_peak_height_dots, "5.1f");
    sb_puts(&text, " dots | Hang Time: ");
    pyfloat_format_sb(&text, p->launch_air_time_frames, "4.1f");
    sb_puts(&text, "F | Horiz Dist: ");
    pyfloat_format_sb(&text, p->launch_horiz_distance_dots, "5.1f");
    sb_puts(&text, " dots\nOn-Hit Ground Slide: ");
    pyfloat_format_sb(&text, constants_back_spd_tbl[power] / 256.0, "+.2f");
    sb_puts(&text, " dots/f (~");
    pyfloat_format_sb(&text, p->ground_pushback_total_dots, ".1f");
    sb_printf(&text, " dots) | On-Block Pushback: %" PRId64 " dots (Tier %" PRId64 ")",
              p->block_pushback_dots, p->block_pushback_tier);
    tkc_var_set(app->tk, app->var_hd_physics_detail, text.s);
    sb_free(&text);
}

static bool set_summary(App *app, const HitData *hd, const ConstMovePhysics *p, bool has_whiff, int64_t whiff)
{
    int64_t prop;
    if (!app_inspector_read_choice(app->tk, app->var_bounce_prop, 10, &prop)) return false;
    if (prop >= CONSTANTS_N_BOUNCE_PROPS) {
        fputs("error: list index out of range\n", stderr);
        return false;
    }
    const char *bounce = prop > 0 ? constants_bounce_props[prop].desc : "No Bounce";
    const char *guard = constants_guard_type_name(hd->atck_kind & CONST_A_GUARD_MASK);
    char whiff_disp[32] = "N/A";
    if (has_whiff) snprintf(whiff_disp, sizeof whiff_disp, "+%" PRId64, whiff);

    StrBuf text;
    sb_init(&text);
    sb_printf(&text, "Hit 0x%02" PRIX64 ": Dmg %" PRId64 " (Chip %" PRId64 ") | Guard: %s\n"
                     "On Hit: %s | Bounce: %s\n"
                     "On Block: %" PRId64 "F stun, %" PRId64 " dots push | "
                     "Meter (Hit/Whiff/Blk): +%" PRId64 " (def +%" PRId64 ") / %s / +0",
              (uint64_t)app->current_atck_no, p->raw_damage, p->chip_damage, guard ? guard : "Mid",
              p->knockdown_label, bounce, p->blockstun_frames, p->block_pushback_dots,
              p->hit_meter_attacker, p->hit_meter_defender, whiff_disp);
    tkc_var_set(app->tk, app->var_hd_summary, text.s);
    sb_free(&text);
    return true;
}

static bool update_physics_readouts(App *app)
{
    Tkc *tk = app->tk;
    const ActionEntry *act = app->current_action;
    if (app->no_active_hit_data) {
        char *label = act ? app_action_dropdown_label(app, act) : NULL;
        StrBuf text;
        sb_init(&text);
        sb_printf(&text, "No Attack Hitbox on %s (movement / teleport / visual clone).\n"
                         "Move Hit Data is N/A. Select an attacking state or uncheck 'Sync Action <-> Hit Data'"
                         " to inspect a HIT_DATA entry.", label ? label : "this state");
        tkc_var_set(tk, app->var_hd_summary, text.s);
        sb_free(&text);
        free(label);
        return true;
    }
    const HitData *hd = app_current_hit_data(app);
    if (!hd) {
        tkc_var_set(tk, app->var_hd_summary, "No HIT_DATA selected.");
        return true;
    }

    bool has_whiff = false;
    int64_t whiff = 0, row = app->current_atck_no;
    if (row < 0x12 && constants_standard_atck_name(row)) {
        size_t level = (size_t)(row % 3);
        if (level >= app->atck_gauge_tbl.n) {
            fputs("error: list index out of range\n", stderr);
            return false;
        }
        has_whiff = true;
        whiff = app->atck_gauge_tbl.v[level];
    } else if (act && act->whiff_entries.n) {
        const WhiffGaugeEntry *entry = act->whiff_entries.v[0];
        size_t index = app_inspector_whiff_index(app, entry);
        has_whiff = true;
        whiff = index < app->edited_whiffs.n ? app->edited_whiffs.v[index].amount : entry->amount;
    }

    ConstMovePhysics p;
    constants_compute_move_physics(hd->damage, hd->damage_type, hd->atck_kind, hd->damage_kind, hd->vector, hd->power,
                                    hd->guard_time, hd->shc, hd->hit_flag, has_whiff, whiff, &p);
    StrBuf text;
    sb_init(&text);
    sb_printf(&text, "Chip: %s", p.chip_reason);
    tkc_var_set(tk, app->var_hd_chip_info, text.s);
    sb_free(&text);
    char effective[64];
    snprintf(effective, sizeof effective, "Effective: %" PRId64 "F (%s)",
             p.blockstun_frames, p.blockstun_is_default ? "default" : "custom");
    tkc_var_set(tk, app->var_hd_guard_time_eff, effective);
    tkc_var_set(tk, app->var_hd_meter_info, p.hit_meter_note);
    set_physics_detail(app, &p, (int)(hd->power & 15));
    bool ok = set_summary(app, hd, &p, has_whiff, whiff);
    constants_move_physics_free(&p);
    return ok;
}

void app_update_physics_readouts(App *app)
{
    update_physics_readouts(app);
}

void app_cancel_free(App *app)
{
    (void)app;
}
