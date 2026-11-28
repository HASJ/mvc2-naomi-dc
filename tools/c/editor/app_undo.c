/* app_undo: _EditorSnapshot, undo and redo, Discard Action (tools/move_editor/app.py:306-330, 2105-2282).
 *
 * Every vector and owned string in EditorSnapshot is an independent deep copy (c_data_*_copy, src_stage_ops_copy,
 * pyjson_copy, plus copies of edited_whiffs' file_path strings) and freed exactly once by app_snapshot_free (on
 * eviction past 60 steps, redo clear, pop after restore, character switch, or app_vars_free).
 *
 * Where it differs from app.py, and why:
 * - EditorSnapshot is opaque outside this file; its sequences map stores heap-allocated SeqItemVecs deep-copied with
 *   c_data_seq_items_copy, and edited_whiffs copies its file_path strings while keeping non-owning pointers into
 *   char_data->whiff_gauges (cleared on character switch, as in Python);
 * - box_slot is canonicalised to the static APP_BOX_SLOT_ORDER string pointers so freeing a popped snapshot after
 *   app_restore_snapshot never leaves app->selected_box_slot dangling;
 * - if src_stage_reset fails during app_restore_snapshot, the C calls util_die (caught by tkc's error handler inside
 *   Tk callbacks), matching Python raising from SrcStage.reset;
 * - app_push_undo and app_undo clear app->box_burst when freeing a snapshot it points to, preventing a stale pointer
 *   comparison if malloc later reuses that address;
 * - app_discard_selected_action walks atck_candidates then current_atck_no in insertion order instead of CPython's set
 *   table order when re-appending baseline bounce rules; this only shows when an action's ids include two attacks that
 *   both have saved bounce rules, and because the game matches rules by pl_type and atck_no only the row order of
 *   src/pl_bounce.c after the next save differs;
 * - navigation, Stage 4 and Stage 5 refresh calls go through app.h prototypes;
 * - app_push_undo also asks for a status bar refresh at idle, so the first edit shows as unsaved at once (the user's
 *   ruling of 2026-11-28; in the Python the edit sets its dirty flag after the push's refresh, the bar lags a step). */
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "constants.h"
#include "src_patch.h"
#include "util.h"

enum { APP_UNDO_LIMIT = 60 };

struct EditorSnapshot {
    StrMap sequences; /* seq_name -> SeqItemVec * (owned) */
    FrameBoxVec frame_boxes;
    HitBoxVec hit_boxes;
    HitDataVec hit_data;
    BounceVec bounce_rules;
    CancelVec cancel_rules;
    IntVec atck_gauge_tbl;
    AppEditedWhiffs edited_whiffs;
    bool dirty_data;
    bool dirty_src_c;
    bool bounce_dirty;
    bool cancel_dirty;
    bool normal_whiff_dirty;
    bool has_action_ref;
    int64_t action_group;
    int64_t action_anim;
    int64_t frame_idx;
    int64_t atck_no;
    bool no_active_hit_data;
    const char *box_slot; /* APP_BOX_SLOT_ORDER string (static), or NULL */
    SrcStageOpVec src_ops;
    PyJson *overrides; /* owned; NULL when app->overrides was NULL */
};

static const char *canonical_box_slot(const char *slot)
{
    if (!slot) return NULL;
    for (size_t i = 0; i < 8; i++)
        if (!strcmp(slot, APP_BOX_SLOT_ORDER[i])) return APP_BOX_SLOT_ORDER[i];
    return slot;
}

static AppEditedWhiffs edited_whiffs_copy(const AppEditedWhiffs *src)
{
    AppEditedWhiffs out = {0};
    if (!src->n) return out;
    out.v = util_xmalloc(src->n * sizeof *out.v);
    out.n = out.cap = src->n;
    for (size_t i = 0; i < src->n; i++) {
        out.v[i] = src->v[i];
        out.v[i].file_path = src->v[i].file_path ? util_xstrdup(src->v[i].file_path) : NULL;
    }
    return out;
}

static void edited_whiffs_free(AppEditedWhiffs *v)
{
    for (size_t i = 0; i < v->n; i++) free(v->v[i].file_path);
    VEC_FREE(v);
}

static void forget_burst_snap(App *app, const EditorSnapshot *snap)
{
    if (app->box_burst.active && app->box_burst.snap == snap) {
        app->box_burst.active = false;
        app->box_burst.snap = NULL;
    }
}

static void clear_snapshots(App *app, AppSnapshots *s)
{
    for (size_t i = 0; i < s->n; i++) {
        forget_burst_snap(app, s->v[i]);
        app_snapshot_free(s->v[i]);
    }
    s->n = 0;
}

static void intvec_add_unique(IntVec *v, int64_t val)
{
    for (size_t i = 0; i < v->n; i++)
        if (v->v[i] == val) return;
    VEC_PUSH(v, val);
}

EditorSnapshot *app_capture_snapshot(App *app)
{
    if (!app || !app->char_data) return NULL;
    const CharSourceData *cd = app->char_data;
    EditorSnapshot *snap = util_xcalloc(1, sizeof *snap);
    smap_init(&snap->sequences);

    size_t it = 0;
    const char *key;
    SmapVal sv;
    while (smap_next(&cd->sequences, &it, &key, &sv)) {
        const CharSequence *seq = sv.p;
        SeqItemVec *items = util_xmalloc(sizeof *items);
        *items = c_data_seq_items_copy(seq->items.v, seq->items.n);
        smap_set(&snap->sequences, key, smap_val_p(items));
    }

    snap->frame_boxes = c_data_frame_boxes_copy(cd->frame_boxes.v, cd->frame_boxes.n);
    snap->hit_boxes = c_data_hit_boxes_copy(cd->hit_boxes.v, cd->hit_boxes.n);
    snap->hit_data = c_data_hit_data_copy(cd->hit_data.v, cd->hit_data.n);
    snap->bounce_rules = c_data_bounce_rules_copy(app->bounce_rules.v, app->bounce_rules.n);
    snap->cancel_rules = c_data_cancel_rules_copy(app->cancel_rules.v, app->cancel_rules.n);
    snap->atck_gauge_tbl = c_data_intvec_copy(app->atck_gauge_tbl.v, app->atck_gauge_tbl.n);
    snap->edited_whiffs = edited_whiffs_copy(&app->edited_whiffs);

    snap->dirty_data = app->dirty_data;
    snap->dirty_src_c = app->dirty_src_c;
    snap->bounce_dirty = app->bounce_dirty;
    snap->cancel_dirty = app->cancel_dirty;
    snap->normal_whiff_dirty = app->normal_whiff_dirty;

    if (app->current_action) {
        snap->has_action_ref = true;
        snap->action_group = app->current_action->group;
        snap->action_anim = app->current_action->anim_idx;
    }
    snap->frame_idx = app->current_frame_idx;
    snap->atck_no = app->current_atck_no;
    snap->no_active_hit_data = app->no_active_hit_data;
    snap->box_slot = canonical_box_slot(app->selected_box_slot);
    if (app->src_stage) snap->src_ops = src_stage_ops_copy(app->src_stage->ops.v, app->src_stage->ops.n);
    snap->overrides = app->overrides ? pyjson_copy(app->overrides) : NULL;
    return snap;
}

void app_snapshot_free(EditorSnapshot *snap)
{
    if (!snap) return;
    size_t it = 0;
    const char *key;
    SmapVal sv;
    while (smap_next(&snap->sequences, &it, &key, &sv)) {
        c_data_seq_items_free(sv.p);
        free(sv.p);
    }
    smap_free(&snap->sequences);
    VEC_FREE(&snap->frame_boxes);
    VEC_FREE(&snap->hit_boxes);
    c_data_hit_data_free(&snap->hit_data);
    c_data_bounce_rules_free(&snap->bounce_rules);
    c_data_cancel_rules_free(&snap->cancel_rules);
    VEC_FREE(&snap->atck_gauge_tbl);
    edited_whiffs_free(&snap->edited_whiffs);
    src_stage_ops_free(&snap->src_ops);
    pyjson_free(snap->overrides);
    free(snap);
}

void app_restore_snapshot(App *app, const EditorSnapshot *snap)
{
    if (!app || !app->char_data || !snap) return;
    CharSourceData *cd = app->char_data;
    app_stop_play(app);

    size_t it = 0;
    const char *key;
    SmapVal sv;
    while (smap_next(&snap->sequences, &it, &key, &sv)) {
        SmapVal dst_v;
        if (smap_get(&cd->sequences, key, &dst_v)) {
            CharSequence *seq = dst_v.p;
            const SeqItemVec *src_items = sv.p;
            SeqItemVec copy = c_data_seq_items_copy(src_items->v, src_items->n);
            c_data_seq_items_free(&seq->items);
            seq->items = copy;
        }
    }

    FrameBoxVec fb_copy = c_data_frame_boxes_copy(snap->frame_boxes.v, snap->frame_boxes.n);
    VEC_FREE(&cd->frame_boxes);
    cd->frame_boxes = fb_copy;

    HitBoxVec hb_copy = c_data_hit_boxes_copy(snap->hit_boxes.v, snap->hit_boxes.n);
    VEC_FREE(&cd->hit_boxes);
    cd->hit_boxes = hb_copy;

    HitDataVec hd_copy = c_data_hit_data_copy(snap->hit_data.v, snap->hit_data.n);
    c_data_hit_data_free(&cd->hit_data);
    cd->hit_data = hd_copy;

    BounceVec br_copy = c_data_bounce_rules_copy(snap->bounce_rules.v, snap->bounce_rules.n);
    c_data_bounce_rules_free(&app->bounce_rules);
    app->bounce_rules = br_copy;

    CancelVec cr_copy = c_data_cancel_rules_copy(snap->cancel_rules.v, snap->cancel_rules.n);
    c_data_cancel_rules_free(&app->cancel_rules);
    app->cancel_rules = cr_copy;

    IntVec tbl_copy = c_data_intvec_copy(snap->atck_gauge_tbl.v, snap->atck_gauge_tbl.n);
    VEC_FREE(&app->atck_gauge_tbl);
    app->atck_gauge_tbl = tbl_copy;

    AppEditedWhiffs ew_copy = edited_whiffs_copy(&snap->edited_whiffs);
    edited_whiffs_free(&app->edited_whiffs);
    app->edited_whiffs = ew_copy;

    app->dirty_data = snap->dirty_data;
    app->dirty_src_c = snap->dirty_src_c;
    app->bounce_dirty = snap->bounce_dirty;
    app->cancel_dirty = snap->cancel_dirty;
    app->normal_whiff_dirty = snap->normal_whiff_dirty;
    app->selected_box_slot = canonical_box_slot(snap->box_slot);

    if (app->src_stage && !src_stage_ops_equal(app->src_stage->ops.v, app->src_stage->ops.n, snap->src_ops.v,
                                               snap->src_ops.n)) {
        size_t n = snap->src_ops.n;
        SrcOp *ops = n ? util_xmalloc(n * sizeof *ops) : NULL;
        for (size_t i = 0; i < n; i++) ops[i] = snap->src_ops.v[i].op;
        SrcPatchErr err = {0};
        bool ok = src_stage_reset(app->src_stage, ops, n, &err);
        free(ops);
        if (!ok) {
            char msg[512];
            snprintf(msg, sizeof msg, "%s: %s", err.type ? err.type : "SrcPatchError",
                     err.msg ? err.msg : "src_stage_reset failed");
            src_patch_err_free(&err);
            util_die("%s", msg);
        }
        src_patch_err_free(&err);
        app_refresh_src_panels(app, false);
    }

    if (snap->overrides && (!app->overrides || !pyjson_equal(snap->overrides, app->overrides))) {
        PyJson *ov_copy = pyjson_copy(snap->overrides);
        pyjson_free(app->overrides);
        app->overrides = ov_copy;
        app_apply_overrides_to_page(app);
    }

    if (snap->has_action_ref) {
        app_jump_to_state(app, snap->action_group, snap->action_anim, false);
        /* the jump shows frame 0 first, which may move selected_box_slot: put it back before syncing the real frame */
        app->selected_box_slot = canonical_box_slot(snap->box_slot);
    }

    size_t n_frames = 0;
    CGFrame **frs = app_current_frames(app, &n_frames);
    free(frs);
    if (n_frames) {
        int64_t last = (int64_t)n_frames - 1;
        app->current_frame_idx = snap->frame_idx < last ? snap->frame_idx : last;
    } else {
        app->current_frame_idx = snap->frame_idx;
    }
    app->current_tick_in_frame = 0;
    app->no_active_hit_data = snap->no_active_hit_data;
    app->current_atck_no = snap->atck_no;

    app_refresh_atck_dropdown(app);
    app_sync_frame_to_ui(app);
    app_sync_hit_data_to_ui(app);
    app_refresh_timeline(app);
    app_refresh_move_timeline(app);
    app_redraw_canvas(app);
    app_update_undo_buttons(app);
}

void app_push_undo(App *app)
{
    if (!app) return;
    app_schedule_live_readout(app);
    EditorSnapshot *snap = app_capture_snapshot(app);
    if (!snap) return;
    VEC_PUSH(&app->undo_stack, snap);
    while (app->undo_stack.n > APP_UNDO_LIMIT) {
        EditorSnapshot *oldest = app->undo_stack.v[0];
        forget_burst_snap(app, oldest);
        app_snapshot_free(oldest);
        memmove(app->undo_stack.v, app->undo_stack.v + 1, (app->undo_stack.n - 1) * sizeof *app->undo_stack.v);
        app->undo_stack.n--;
    }
    clear_snapshots(app, &app->redo_stack);
    app_update_undo_buttons(app);
    app_refresh_statusbar_at_idle(app);
}

void app_update_undo_buttons(App *app)
{
    if (!app) return;
    bool has_undo = app->undo_stack.n > 0;
    bool has_redo = app->redo_stack.n > 0;
    if (app->btn_undo) TKC(app->tk, app->btn_undo, "configure", "-state", has_undo ? "normal" : "disabled");
    if (app->btn_redo) TKC(app->tk, app->btn_redo, "configure", "-state", has_redo ? "normal" : "disabled");
    app_menu_state(app, "undo", has_undo);
    app_menu_state(app, "redo", has_redo);
    app_refresh_statusbar(app);
}

void app_undo(App *app)
{
    if (!app || !app->undo_stack.n || !app->char_data) return;
    EditorSnapshot *cur = app_capture_snapshot(app);
    if (cur) VEC_PUSH(&app->redo_stack, cur);
    EditorSnapshot *snap = app->undo_stack.v[--app->undo_stack.n];
    forget_burst_snap(app, snap);
    app_restore_snapshot(app, snap);
    app_snapshot_free(snap);
    app_set_status(app, "Undid last change.");
}

void app_redo(App *app)
{
    if (!app || !app->redo_stack.n || !app->char_data) return;
    EditorSnapshot *cur = app_capture_snapshot(app);
    if (cur) VEC_PUSH(&app->undo_stack, cur);
    EditorSnapshot *snap = app->redo_stack.v[--app->redo_stack.n];
    app_restore_snapshot(app, snap);
    app_snapshot_free(snap);
    app_set_status(app, "Redid change.");
}

void app_discard_selected_action(App *app)
{
    if (!app || !app->char_data || !app->current_action || !app->saved_baseline) return;
    CharSourceData *cd = app->char_data;
    const ActionEntry *act = app->current_action;
    const EditorSnapshot *base = app->saved_baseline;
    app_push_undo(app);

    /* Revert sequence frames */
    CharSequence *cur_seq = NULL;
    SmapVal cur_v;
    if (act->seq_name && smap_get(&cd->sequences, act->seq_name, &cur_v)) {
        cur_seq = cur_v.p;
        SmapVal base_v;
        if (smap_get(&base->sequences, act->seq_name, &base_v)) {
            const SeqItemVec *base_items = base_v.p;
            SeqItemVec copy = c_data_seq_items_copy(base_items->v, base_items->n);
            c_data_seq_items_free(&cur_seq->items);
            cur_seq->items = copy;
        }
    }

    /* Revert FrameBoxes & HitBoxes referenced by the restored (and current) sequence */
    IntVec fb_indices = {0};
    if (cur_seq) {
        for (size_t i = 0; i < cur_seq->items.n; i++) {
            if (cur_seq->items.v[i].kind == SEQ_ITEM_FRAME)
                intvec_add_unique(&fb_indices, cur_seq->items.v[i].frame.box);
        }
    }
    IntVec hb_indices = {0};
    for (size_t i = 0; i < fb_indices.n; i++) {
        int64_t fb_idx = fb_indices.v[i];
        if (fb_idx >= 0 && (size_t)fb_idx < base->frame_boxes.n && (size_t)fb_idx < cd->frame_boxes.n) {
            cd->frame_boxes.v[fb_idx] = base->frame_boxes.v[fb_idx];
            const FrameBox *fb = &cd->frame_boxes.v[fb_idx];
            int64_t slots[8] = {fb->atck_box,  fb->atck_box2, fb->body_box0, fb->body_box1,
                                fb->body_box2, fb->body_box3, fb->catch_box, 0};
            size_t n_slots = 7;
            if (fb->catch_box2 > 0 && fb->catch_box2 < 0x8000) slots[n_slots++] = fb->catch_box2;
            for (size_t j = 0; j < n_slots; j++) {
                int64_t hi = slots[j] & CONST_BOX_MASK;
                if (hi > 0) intvec_add_unique(&hb_indices, hi);
            }
        }
    }
    for (size_t i = 0; i < hb_indices.n; i++) {
        int64_t hb_idx = hb_indices.v[i];
        if (hb_idx >= 0 && (size_t)hb_idx < base->hit_boxes.n && (size_t)hb_idx < cd->hit_boxes.n)
            cd->hit_boxes.v[hb_idx] = base->hit_boxes.v[hb_idx];
    }
    VEC_FREE(&fb_indices);
    VEC_FREE(&hb_indices);

    /* Revert linked HitData and bounce rules */
    IntVec atck_ids = {0};
    for (size_t i = 0; i < act->atck_candidates.n; i++) intvec_add_unique(&atck_ids, act->atck_candidates.v[i]);
    if (!app->no_active_hit_data && app->current_atck_no >= 0 && (size_t)app->current_atck_no < cd->hit_data.n)
        intvec_add_unique(&atck_ids, app->current_atck_no);
    for (size_t i = 0; i < atck_ids.n; i++) {
        int64_t aid = atck_ids.v[i];
        if (aid >= 0 && (size_t)aid < base->hit_data.n && (size_t)aid < cd->hit_data.n) {
            HitData *dst = &cd->hit_data.v[aid];
            const HitData *src = &base->hit_data.v[aid];
            char *cmt = src->comment ? util_xstrdup(src->comment) : NULL;
            free(dst->comment);
            *dst = *src;
            dst->comment = cmt;
        }
        size_t w = 0;
        for (size_t j = 0; j < app->bounce_rules.n; j++) {
            BounceRule *r = &app->bounce_rules.v[j];
            if (r->pl_type == app->char_id && r->atck_no == aid) free(r->comment);
            else app->bounce_rules.v[w++] = *r;
        }
        app->bounce_rules.n = w;
        for (size_t j = 0; j < base->bounce_rules.n; j++) {
            const BounceRule *br = &base->bounce_rules.v[j];
            if (br->pl_type == app->char_id && br->atck_no == aid) {
                BounceRule copy = *br;
                copy.comment = br->comment ? util_xstrdup(br->comment) : NULL;
                VEC_PUSH(&app->bounce_rules, copy);
            }
        }
    }
    VEC_FREE(&atck_ids);

    /* Revert whiff edits tied to this action */
    for (size_t i = 0; i < act->whiff_entries.n; i++) {
        const WhiffGaugeEntry *we = act->whiff_entries.v[i];
        if (!we || !we->file_path) continue;
        size_t w = 0;
        for (size_t j = 0; j < app->edited_whiffs.n; j++) {
            AppEditedWhiff *ew = &app->edited_whiffs.v[j];
            if (ew->file_path && !strcmp(ew->file_path, we->file_path) && ew->line_no == we->line_no)
                free(ew->file_path);
            else app->edited_whiffs.v[w++] = *ew;
        }
        app->edited_whiffs.n = w;
    }

    app->current_frame_idx = 0;
    app->current_tick_in_frame = 0;
    app_refresh_atck_dropdown(app);
    app_sync_frame_to_ui(app);
    app_sync_hit_data_to_ui(app);
    app_refresh_timeline(app);
    app_refresh_move_timeline(app);
    app_redraw_canvas(app);

    StrBuf msg;
    sb_init(&msg);
    sb_printf(&msg, "Discarded unsaved changes for [%02lld:%02lld] %s (Ctrl+Z to undo).", (long long)act->group,
              (long long)act->anim_idx, act->seq_name ? act->seq_name : "");
    app_set_status(app, msg.s);
    sb_free(&msg);
}

void app_undo_free(App *app)
{
    (void)app; /* the stacks and the baseline are app_vars_free's */
}
