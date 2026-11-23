/*
 * frame_meter.c  Reusable frame classification, multi-row timeline, and SF-convention frame data
 */

#include <stdio.h>
#include <string.h>

#include "frame_meter.h"
#include "naomi_host.h"

/* N_LAND, N_FALL, etc. match include/pl_def.h */
#define FM_ACT_STAND       0
#define FM_ACT_JUMP        2
#define FM_ACT_LAND        4
#define FM_ACT_SJUMP       13
#define FM_ACT_BACK_DASH   11
#define FM_ACT_GUARD       18
#define FM_ACT_AIR_GUARD   19
#define FM_ACT_CHANGE      28

void fm_init(FM_STATE* fm) {
    if (fm != NULL) {
        memset(fm, 0, sizeof *fm);
    }
}

void fm_reset(FM_STATE* fm) {
    fm_init(fm);
}

static void slot_push_cls(FM_SLOT* slot, FM_CLASS cls) {
    slot->cls[slot->head] = (unsigned char)cls;
    slot->head = (slot->head + 1) % FM_HISTORY;
    if (slot->count < FM_HISTORY) {
        slot->count++;
    }
}

static void slot_retro_gap(FM_SLOT* slot, int count) {
    int i;
    if (count > slot->count) {
        count = slot->count;
    }
    for (i = 0; i < count; i++) {
        int idx = (slot->head - 1 - i + FM_HISTORY * 2) % FM_HISTORY;
        if (slot->cls[idx] == FM_RECOVERY) {
            slot->cls[idx] = FM_ACTIVE_GAP;
        }
    }
}

static void slot_close_move(FM_SLOT* slot) {
    if (!slot->in_move) {
        return;
    }
    if (slot->saw_active) {
        slot->last_active = slot->cur_active_span;
        slot->last_recovery = slot->cur_gap_pending;
        slot->has_move_data = 1;
    }
    slot->in_move = 0;
    slot->saw_active = 0;
    slot->saw_proj = 0;
    slot->cur_startup = 0;
    slot->cur_active_hits = 0;
    slot->cur_active_span = 0;
    slot->cur_gap_pending = 0;
}

static void slot_step(FM_SLOT* slot, const MVC2_TRAINING_SNAPSHOT* snap, const MVC2_TR_FIGHTER* f,
                      int* out_new_move) {
    FM_CLASS cls = FM_NONE;
    int freeze, opp_side;
    int move_started = 0;

    if (out_new_move != NULL) {
        *out_new_move = 0;
    }

    slot->side = f->side & 1;
    slot->team_no = f->team_no;
    slot->char_no = f->char_no;
    slot->active_slot = f->active_slot;

    if (!f->active_slot || f->vital <= 0) {
        slot_close_move(slot);
        if (slot->visible_ttl > 0) {
            slot->visible_ttl--;
        }
        slot_push_cls(slot, FM_NONE);
        return;
    }

    if (f->team_no != 0) {
        slot->visible_ttl = FM_ASSIST_HOLD_FRAMES;
    } else {
        slot->visible_ttl = 0;
    }

    opp_side = slot->side ^ 1;
    freeze = snap->hyper_stop || (snap->game_stop & (1u << opp_side));
    if (freeze) {
        slot_push_cls(slot, FM_SUPER_FREEZE);
        return;
    }

    if (f->in_hitstop) {
        slot_push_cls(slot, FM_HITSTOP);
        return;
    }

    if (f->in_hitstun) {
        slot_close_move(slot);
        slot_push_cls(slot, FM_HITSTUN);
        return;
    }

    if (f->in_blockstun) {
        slot_close_move(slot);
        slot_push_cls(slot, FM_BLOCKSTUN);
        return;
    }

    if (f->is_attacking) {
        if (!slot->in_move || f->act_st != slot->move_act_st || f->atck_no != slot->move_atck_no ||
            f->team_type != slot->move_team_type) {
            slot_close_move(slot);
            slot->in_move = 1;
            slot->move_act_st = f->act_st;
            slot->move_atck_no = f->atck_no;
            slot->move_team_type = f->team_type;
            slot->saw_active = 0;
            slot->saw_proj = 0;
            slot->cur_startup = 0;
            slot->cur_active_hits = 0;
            slot->cur_active_span = 0;
            slot->cur_gap_pending = 0;
            move_started = 1;
            if (out_new_move != NULL) {
                *out_new_move = 1;
            }
        }

        if (f->has_atck_box) {
            cls = FM_ACTIVE;
            if (!slot->saw_active) {
                slot->saw_active = 1;
                slot->last_startup = slot->cur_startup + 1;
                slot->last_active_hits = 0;
            } else if (slot->cur_gap_pending > 0) {
                slot_retro_gap(slot, slot->cur_gap_pending);
                slot->cur_active_span += slot->cur_gap_pending;
                slot->cur_gap_pending = 0;
            }
            slot->cur_active_hits++;
            slot->cur_active_span++;
            slot->last_active = slot->cur_active_span;
            slot->last_active_hits = slot->cur_active_hits;
            slot->last_recovery = 0;
            slot->has_move_data = 1;
            if (move_started && f->has_proj_box) {
                slot->saw_proj = 1;
            }
        } else if (!slot->saw_active) {
            if (f->has_proj_box && !slot->saw_proj) {
                slot->saw_proj = 1;
                slot->saw_active = 1;
                slot->last_startup = slot->cur_startup + 1;
                slot->cur_active_hits = 1;
                slot->cur_active_span = 1;
                slot->last_active = 1;
                slot->last_active_hits = 1;
                slot->last_recovery = 0;
                slot->has_move_data = 1;
                cls = FM_ACTIVE;
            } else {
                cls = FM_STARTUP;
                slot->cur_startup++;
            }
        } else {
            cls = FM_RECOVERY;
            slot->cur_gap_pending++;
            slot->last_recovery = slot->cur_gap_pending;
        }
        slot_push_cls(slot, cls);
        return;
    }

    if (slot->in_move) {
        if (!f->actionable && f->team_no == 0 && f->act_st != FM_ACT_JUMP && f->act_st != FM_ACT_SJUMP) {
            if (slot->saw_active) {
                slot->cur_gap_pending++;
                slot->last_recovery = slot->cur_gap_pending;
                slot_push_cls(slot, FM_RECOVERY);
                return;
            }
        }
        slot_close_move(slot);
    }

    cls = f->actionable ? FM_ACTIONABLE : FM_RECOVERY;
    slot_push_cls(slot, cls);
}

static void step_advantage(FM_STATE* fm, const MVC2_TRAINING_SNAPSHOT* snap, const int new_move[2]) {
    FM_ADV_STATE* adv = &fm->adv;
    int s, stunned[2], point_wn[2];
    const MVC2_TR_FIGHTER* pt[2];

    for (s = 0; s < 2; s++) {
        point_wn[s] = snap->sides[s].point_work_no < 6 ? snap->sides[s].point_work_no : s;
        pt[s] = &snap->fighters[point_wn[s]];
        stunned[s] = pt[s]->active_slot && (pt[s]->in_hitstun || pt[s]->in_blockstun || pt[s]->in_hitstop);
    }

    /* Detect fresh entry into hitstun/blockstun to start or refresh tracking for the attacking side */
    for (s = 0; s < 2; s++) {
        int just_stunned = (pt[s]->active_slot && (pt[s]->in_hitstun || pt[s]->in_blockstun) && !adv->prev_def_stun[s]);
        if (just_stunned) {
            int att = s ^ 1;
            adv->active = 1;
            adv->att_side = att;
            adv->count = 0;
            adv->att_finished = 0;
            adv->def_finished = 0;
            fm->has_cur_advantage[0] = fm->has_cur_advantage[1] = 0;
        }
        adv->prev_def_stun[s] = (unsigned char)(pt[s]->active_slot && (pt[s]->in_hitstun || pt[s]->in_blockstun));
    }

    if (!adv->active) {
        return;
    }

    /* If attacker canceled/started a new move before advantage resolved, re-zero counter for the last hit */
    if (new_move[adv->att_side] && !adv->def_finished) {
        adv->count = 0;
        adv->att_finished = 0;
    }

    {
        int a = adv->att_side;
        int d = a ^ 1;
        const MVC2_TR_FIGHTER* att = pt[a];
        const MVC2_TR_FIGHTER* def = pt[d];
        const FM_SLOT* att_slot = &fm->slots[point_wn[a]];

        /* Attacker was counter-hit before resolving */
        if (att->in_hitstun) {
            adv->active = 0;
            fm->has_cur_advantage[0] = fm->has_cur_advantage[1] = 0;
            return;
        }

        if (snap->hyper_stop || (att->in_hitstop && def->in_hitstop)) {
            return;
        }

        if (!adv->att_finished && (att->actionable || (!att_slot->in_move && !att->in_hitstop && !att->is_attacking))) {
            adv->att_finished = 1;
        }
        if (!adv->def_finished && !stunned[d]) {
            adv->def_finished = 1;
        }

        if (adv->att_finished && !adv->def_finished) {
            adv->count++;
            fm->cur_advantage[a] = adv->count;
            fm->cur_advantage[d] = -adv->count;
            fm->has_cur_advantage[0] = fm->has_cur_advantage[1] = 1;
        } else if (!adv->att_finished && adv->def_finished) {
            adv->count--;
            fm->cur_advantage[a] = adv->count;
            fm->cur_advantage[d] = -adv->count;
            fm->has_cur_advantage[0] = fm->has_cur_advantage[1] = 1;
        } else if (adv->att_finished && adv->def_finished) {
            fm->last_advantage[a] = adv->count;
            fm->last_advantage[d] = -adv->count;
            fm->has_advantage[a] = 1;
            fm->has_advantage[d] = 1;
            fm->has_cur_advantage[0] = fm->has_cur_advantage[1] = 0;
            adv->active = 0;
        }
    }
}

void fm_step(FM_STATE* fm, const MVC2_TRAINING_SNAPSHOT* snap) {
    int i, pt_wn[2], new_move[2] = { 0, 0 };

    if (fm == NULL || snap == NULL || snap->vs_st != 4) {
        return;
    }
    if (snap->paused) {
        return;
    }
    if (fm->initialized) {
        if (snap->frame_counter == fm->last_frame_counter) {
            return;
        }
        /* Handle reset / loadstate jumping backwards in frame_counter */
        if (snap->frame_counter < fm->last_frame_counter &&
            (fm->last_frame_counter - snap->frame_counter) > 1u) {
            fm_reset(fm);
        }
    }
    fm->initialized = 1;
    fm->last_frame_counter = snap->frame_counter;

    pt_wn[0] = snap->sides[0].point_work_no < 6 ? snap->sides[0].point_work_no : 0;
    pt_wn[1] = snap->sides[1].point_work_no < 6 ? snap->sides[1].point_work_no : 1;

    for (i = 0; i < 6; i++) {
        int nm = 0;
        slot_step(&fm->slots[i], snap, &snap->fighters[i], &nm);
        if (i == pt_wn[0]) {
            new_move[0] = nm;
        } else if (i == pt_wn[1]) {
            new_move[1] = nm;
        }
    }
    step_advantage(fm, snap, new_move);
}

int fm_visible_rows(const FM_STATE* fm, const MVC2_TRAINING_SNAPSHOT* snap,
                    FM_ROW_REF* out_rows, int max_rows) {
    int s, n = 0;
    if (fm == NULL || snap == NULL || out_rows == NULL || max_rows <= 0) {
        return 0;
    }
    for (s = 0; s < 2 && n < max_rows; s++) {
        unsigned char wn[3];
        int r;
        wn[0] = snap->sides[s].point_work_no;
        wn[1] = snap->sides[s].assist1_work_no;
        wn[2] = snap->sides[s].assist2_work_no;
        for (r = 0; r < 3 && n < max_rows; r++) {
            int w = wn[r];
            if (w < 6 && (r == 0 || fm->slots[w].active_slot || fm->slots[w].visible_ttl > 0)) {
                out_rows[n].work_no = w;
                out_rows[n].side = (unsigned char)s;
                out_rows[n].role = (unsigned char)r;
                n++;
            }
        }
    }
    return n;
}

FM_CLASS fm_slot_cell_at(const FM_SLOT* slot, int window_len, int i) {
    int age, idx;
    if (slot == NULL || window_len <= 0 || i < 0 || i >= window_len) {
        return FM_NONE;
    }
    age = window_len - 1 - i;
    if (age >= slot->count) {
        return FM_NONE;
    }
    idx = (slot->head - 1 - age + FM_HISTORY * 2) % FM_HISTORY;
    return (FM_CLASS)slot->cls[idx];
}

/* ---- synthetic unit tests ---- */

static void test_init_snap(MVC2_TRAINING_SNAPSHOT* snap, unsigned int f) {
    int i;
    memset(snap, 0, sizeof *snap);
    snap->frame_counter = f;
    snap->vs_st = 4;
    snap->sides[0].point_work_no = 0;
    snap->sides[0].assist1_work_no = 2;
    snap->sides[0].assist2_work_no = 4;
    snap->sides[1].point_work_no = 1;
    snap->sides[1].assist1_work_no = 3;
    snap->sides[1].assist2_work_no = 5;
    for (i = 0; i < 6; i++) {
        snap->fighters[i].work_no = (unsigned char)i;
        snap->fighters[i].side = (unsigned char)(i & 1);
        snap->fighters[i].team_no = (unsigned char)(i / 2);
        snap->fighters[i].vital = 144;
        snap->fighters[i].active_slot = (i < 2) ? 1 : 0;
        snap->fighters[i].actionable = (i < 2) ? 1 : 0;
    }
}

int fm_run_check_cli(void) {
    FM_STATE fm;
    MVC2_TRAINING_SNAPSHOT snap;
    FM_ROW_REF rows[FM_MAX_VISIBLE_ROWS];
    int f, rc, n;

    /* 1. Simple normal: 3 startup, 2 active, 8 recovery; defender in 11 blockstun (+1 advantage!) */
    fm_init(&fm);
    for (f = 1; f <= 20; f++) {
        test_init_snap(&snap, (unsigned int)f);
        if (f >= 2 && f <= 14) {
            snap.fighters[0].is_attacking = 1;
            snap.fighters[0].actionable = 0;
            snap.fighters[0].act_st = 20;
            snap.fighters[0].atck_no = 1;
            if (f >= 5 && f <= 6) {
                snap.fighters[0].has_atck_box = 1;
            }
        }
        /* Hit connects on f=5; shared hitstop f=5..6 (actually keep simple without hitstop overlap first: f=5..15 blockstun -> ends f=16, p1 ends f=15!) */
        if (f >= 5 && f <= 15) {
            snap.fighters[1].in_blockstun = 1;
            snap.fighters[1].actionable = 0;
        }
        fm_step(&fm, &snap);
    }
    if (!fm.slots[0].has_move_data || fm.slots[0].last_startup != 4 || fm.slots[0].last_active != 2 ||
        fm.slots[0].last_recovery != 8) {
        host_log("DISPLAY_CHECK FAIL fm_normal: S=%d A=%d R=%d (want 4/2/8)",
                 fm.slots[0].last_startup, fm.slots[0].last_active, fm.slots[0].last_recovery);
        return 1;
    }
    if (!fm.has_advantage[0] || fm.last_advantage[0] != 1) {
        host_log("DISPLAY_CHECK FAIL fm_normal: adv=%d has=%d (want +1)",
                 fm.last_advantage[0], fm.has_advantage[0]);
        return 1;
    }

    /* 2. Multi-hit with gap & shared hitstop: 2 startup, 2 active, 2f hitstop, 3f gap, 2 active, 4 recovery; minus on block (-3) */
    fm_init(&fm);
    for (f = 1; f <= 25; f++) {
        test_init_snap(&snap, (unsigned int)f);
        if (f >= 2 && f <= 16) {
            snap.fighters[0].is_attacking = 1;
            snap.fighters[0].actionable = 0;
            snap.fighters[0].act_st = 21;
            snap.fighters[0].atck_no = 5;
            if (f == 4 || f == 5 || f == 6 || f == 7 || f == 11 || f == 12) {
                snap.fighters[0].has_atck_box = 1;
            }
            if (f == 6 || f == 7) {
                snap.fighters[0].in_hitstop = 1;
                snap.fighters[1].in_hitstop = 1;
            }
        }
        if (f >= 6 && f <= 13) {
            snap.fighters[1].in_blockstun = 1;
            snap.fighters[1].actionable = 0;
        }
        fm_step(&fm, &snap);
    }
    /* Non-hitstop move timeline: f2,3 startup (2 -> S=3); f4,5 active (2); f8,9,10 gap (3); f11,12 active (2); f13..16 recovery (4). Total active span=7 */
    if (fm.slots[0].last_startup != 3 || fm.slots[0].last_active != 7 || fm.slots[0].last_recovery != 4 ||
        !fm.has_advantage[0] || fm.last_advantage[0] != -3) {
        host_log("DISPLAY_CHECK FAIL fm_multihit: S=%d A=%d R=%d Adv=%d (want 3/7/4/-3)",
                 fm.slots[0].last_startup, fm.slots[0].last_active, fm.slots[0].last_recovery, fm.last_advantage[0]);
        return 1;
    }
    /* Verify timeline retroactive gap classification: tail f=17..25 is 9 actionable frames; before that 4 rec, 2 act, 3 gap */
    {
        int gap_cnt = 0;
        int i;
        for (i = 0; i < 30; i++) {
            if (fm_slot_cell_at(&fm.slots[0], 30, i) == FM_ACTIVE_GAP) {
                gap_cnt++;
            }
        }
        if (gap_cnt != 3) {
            host_log("DISPLAY_CHECK FAIL fm_multihit_gap: gap_cnt=%d (want 3)", gap_cnt);
            return 1;
        }
    }

    /* A second hit after a stun gap starts a new advantage window. */
    fm_init(&fm);
    for (f = 1; f <= 18; f++) {
        test_init_snap(&snap, (unsigned int)f);
        if (f >= 2 && f <= 14) {
            snap.fighters[0].is_attacking = 1;
            snap.fighters[0].actionable = 0;
            snap.fighters[0].act_st = 20;
            snap.fighters[0].atck_no = 1;
            snap.fighters[0].has_atck_box = (f == 4 || f == 8);
        }
        if ((f >= 4 && f <= 5) || (f >= 8 && f <= 12)) {
            snap.fighters[1].in_blockstun = 1;
            snap.fighters[1].actionable = 0;
        }
        fm_step(&fm, &snap);
    }
    if (!fm.has_advantage[0] || fm.last_advantage[0] != -2) {
        host_log("DISPLAY_CHECK FAIL fm_stun_gap: adv=%d has=%d (want -2)",
                 fm.last_advantage[0], fm.has_advantage[0]);
        return 1;
    }

    /* 3. Simultaneous both assists on P1 side (work_no 2 and 4 both active alongside point 0 & 1) */
    fm_init(&fm);
    for (f = 1; f <= 10; f++) {
        test_init_snap(&snap, (unsigned int)f);
        if (f >= 2 && f <= 8) {
            snap.fighters[2].active_slot = 1;
            snap.fighters[2].is_attacking = 1;
            snap.fighters[2].act_st = 28;
            snap.fighters[2].team_type = 8;
            if (f >= 4 && f <= 5) snap.fighters[2].has_atck_box = 1;

            snap.fighters[4].active_slot = 1;
            snap.fighters[4].is_attacking = 1;
            snap.fighters[4].act_st = 28;
            snap.fighters[4].team_type = 8;
            if (f >= 5 && f <= 6) snap.fighters[4].has_atck_box = 1;
        }
        fm_step(&fm, &snap);
    }
    n = fm_visible_rows(&fm, &snap, rows, FM_MAX_VISIBLE_ROWS);
    if (n != 4 || fm.slots[2].last_startup != 3 || fm.slots[4].last_startup != 4) {
        host_log("DISPLAY_CHECK FAIL fm_double_assists: rows=%d a1_s=%d a2_s=%d",
                 n, fm.slots[2].last_startup, fm.slots[4].last_startup);
        return 1;
    }
    rc = 0;
    host_log("DISPLAY_CHECK PASS frame_meter (normal, multihit_gap, hitstop, adv, double_assists)");
    return rc;
}
