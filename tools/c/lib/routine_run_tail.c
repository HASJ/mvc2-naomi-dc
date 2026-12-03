/* routine_run_tail: the fighter's own state in the shot tail (rrx_shot_tail, routine_run_effects_walk.c), after the
 * move's end call.
 *
 * A preview shows one move alone: the fighter's first action of a round, against an opponent who stands still where the
 * round starts it, and with no input after the move: the stick and every button are released from the move's end call
 * on (routine_run_round.c, the head comment). The end call (pl_stand_ret, pl_stop_stand_ret, pl_jump_ret, pl_jump_ret2,
 * pl_sjump_ret) picks the fighter's next action, and the fighter then runs that action every frame while the shots go on.
 * The tail does not step the fighter: this file gives each fighter field of the list after_end the value the game's own
 * code gives it under those premises, frame by frame, and makes it unknown from the frame on which that value depends
 * on something the run does not hold. Frame 0 is the end call's own frame: the game moves the shots after the fighter
 * (the tail's first pass), so they read what the end call left.
 *
 * The ground end calls (rr_c_end, routine_run_engine.c, sets end_ground). pl_stop_stand_ret clears the speeds and
 * goes on into pl_stand_ret (src/pl_act.c:142-149). pl_stand_ret (src/pl_act.c:47-85) with nothing pressed:
 *   - in a flight it starts N_FLY (:54-57): not modelled, every field unknown;
 *   - pl_turn_ck (:59, :553-565) turns the fighter if it has gone past the opponent by DOT_X( 14 ): with the fighter's
 *     pos.x, its pl_dir and the still opponent's x held, a turn is not modelled (every field unknown), and no turn goes
 *     on into the rest; without them every field is unknown;
 *   - pl_guard_req_ck (:60, :800-832) starts a guard only with the stick held away from the opponent
 *     (pl_new_lvbt, :810 and :828): never with nothing pressed;
 *   - with pl_sw_new 0 the jump, crouch, walk and attack checks (:61-81) start nothing, so a crouch goes on into
 *     N_STAND_UP (:65-68) and anything else into N_STAND (:84). A stance that pl_stand_ret's own check makes STANCE_AIR
 *     (pos.y above ground_y, :50-53) leaves the crouch and so goes to N_STAND.
 * pl_act_set (src/pl_act.c:1291-1311) then sets act_st through act_st_set (:1215-1225: old_act_st the act_st before;
 * team_type 0 after N_SPECIAL, N_SUPER or N_CATCH unless it is 8; cancel_timer is not touched for N_STAND or
 * N_STAND_UP), routine_1..3 0 (:1300) and calls the action's set routine: act_stand (:1314-1345: STANCE_STAND, and
 * pl_char_set( Char_Stand, 0 ), or 1 in the heavy armour, but for Cable's three own poses and Captain Commando's and
 * Servbot's own routines) or act_stand_up (:1425-1433: STANCE_STAND, pl_char_set( Char_Crouch, 2 )). pl_char_set sets
 * char_no.b.grp and char_no.b.no (src/pl_char.c:116-121).
 *
 * A move started on the ground in a stance the run does not tell (stand or crouch, which the player's input before the
 * move decides) gives the fields both ways share, and leaves act_st and char_no unknown.
 *
 * The frames after it. Each frame pl_move_fight (src/pl_main.c:222-300) runs the character's main (TBL_MAIN, :257),
 * counts cancel_timer down while it is above 0 (:293), and pl_normal (:323-341) runs the action's per-frame routine.
 * N_STAND_UP's (act_stand_up, src/pl_main.c:637-655) starts nothing with nothing pressed (the same checks as below),
 * then pl_fall_ck, and steps the pose: on the frame its pl_char_move passes the animation's end (the character's data,
 * Char_Crouch 2) it starts N_STAND. N_STAND's (act_stand, :356-400): with nothing pressed
 * act_stand_ck (:405-418) starts nothing: pl_sjump_set and pl_dash_set need a command the player's input makes
 * (sjump_w, dash_w, src/pl_com.c:129-139,476-486), pl_cmd_atck_ck and pl_nml_atck_ck a button (src/pl_act.c:300-309,
 * 165-178), pl_guard_req_ck the stick as above, pl_jump_ck, pl_crouch_ck and pl_walk_ck the stick (src/pl_act.c:324-329,
 * 941-947,153-161); pl_turn_ck turns only if the fighter has gone past the opponent, and neither of them moves (the run
 * holds no push between the bodies, pl_push at src/pl_sub.c:589-641, for the move either); pl_stand_ck
 * (src/pl_act.c:976-981) acts only while walk_ng_flag is set, which no code sets (pl_work_init's memset clears it,
 * src/pl_sub.c:354). Then pl_fall_ck
 * (src/pl_main.c:399, src/pl_act.c:966-971) leaves the fighter standing only at pos.y == ground_y; else it falls
 * (pl_jump_ret), which is not modelled here. A hovering stance (float_flag, src/pl_main.c:385-397) is not modelled. The
 * stand animation's own end changes the pose of Rogue and Captain Commando (act_stand_end, src/pl_main.c:423-433), and
 * Captain America's shield_look sets his pose every frame (src/pl_main.c:398, src/s_pl0b.c:3379-3391): their char_no is
 * unknown on those frames. A field the character's main may write (routine_run_main_routine_writes, or a call that
 * sets an action or a pose) is unknown on those frames too. The opponent stands still and the fight goes on
 * (vs_st below VS_WIN, src/pl_main.c:361-367).
 *
 * The air end calls keep what rr_c_end_air gives (routine_1 and act_st on the end call's frame, from the next frame
 * unknown). An assist leaves the fight by itself (routine_run_effects_walk.c, rrx_shot_tail): its tail is unchanged.
 * pl_turn_ck's turn (N_TURN, N_CROUCH_TURN) changes pl_dir and disp_dir too (pl_dir_set, src/pl_act.c:570-579),
 * which are not in after_end: a turn leaves every field unknown. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "csrc.h"
#include "pyre.h"
#include "routine_run.h"
#include "routine_run_effects.h"
#include "routine_run_float.h"
#include "routine_run_priv.h"
#include "routine_run_victim.h"
#include "util.h"

/* include/pl_def.h:7-9,68-98 */
enum { ST_STAND = 0, ST_CROUCH = 1, ST_AIR = 2 };
enum { A_STAND = 0, A_STAND_UP = 7, A_SPECIAL = 21, A_SUPER = 29, A_CATCH = 30 };
enum { CHAR_STAND = 0, CHAR_CROUCH = 3 }; /* include/pl_def.h:106,109 */

static const char *const after_end[] = {"char_no.w", "char_no.s", "char_no.b.grp", "char_no.b.no",
                                        "act_st", "old_act_st", "team_type", "cancel_timer",
                                        "routine_1", "routine_2", "routine_3", "pl_stance", "fly_flag", "team_no",
                                        "be_flag", "disp_flag"};
/* The last three entries of after_end are the assist's only (rrx_shot_tail). */
#define N_AFTER (sizeof after_end / sizeof after_end[0])

static void field_set(RrTailField *f, int32_t until, int64_t v, const char *why)
{
    f->known_until = until;
    f->val = v;
    f->why = why;
}

/* The character's main may change the field (see the top): a write the field-write scan finds, or a call of the
 * common code that sets an action or a pose. Cached for the run. */
static bool main_may_write(RrMachine *m, const char *name, bool *calls_scanned, bool *calls_act, bool *calls_char)
{
    char base[32];
    const char *dot;
    if (!m->main || m->main_failed) return true;
    if (!*calls_scanned) {
        CalcSet *reach = routine_run_reach_of(m->funcs, m->main);
        PyRe *act = pyre_cached("\\b(?:pl_act_set|act_st_set|pl_stand_ret|pl_stop_stand_ret|pl_jump_ret2?|pl_sjump_ret|"
                                "pl_fall_ck|pl_land_set|pl_catch_set|pl_\\w*_ck|pl_\\w*_set)\\s*\\(",
                                0);
        PyRe *chr = pyre_cached("\\bpl_char_set2?\\s*\\(", 0);
        size_t it = 0;
        CalcSym n;
        *calls_scanned = true;
        while (calc_set_next(reach, &it, &n)) {
            SmapVal fv;
            char *text;
            PyReMatch *z;
            if (!smap_get(m->funcs, n, &fv)) continue;
            text = csrc_func_text(fv.p);
            if ((z = pyre_search(act, text, 0, PYRE_END))) {
                *calls_act = true;
                pyre_match_free(z);
            }
            if ((z = pyre_search(chr, text, 0, PYRE_END))) {
                *calls_char = true;
                pyre_match_free(z);
            }
            free(text);
        }
        calc_set_free(reach);
    }
    if (*calls_act) return true;
    if (!strncmp(name, "char_no", 7) && *calls_char) return true;
    if (calc_set_has(m->main_writes, calc_sym(name))) return true;
    dot = strchr(name, '.');
    if (dot && (size_t)(dot - name) < sizeof base) {
        memcpy(base, name, (size_t)(dot - name));
        base[dot - name] = 0;
        if (calc_set_has(m->main_writes, calc_sym(base))) return true;
    }
    /* char_no is written as a whole or by its parts */
    if (!strncmp(name, "char_no", 7))
        for (size_t i = 0; i < 4; i++)
            if (calc_set_has(m->main_writes, calc_sym(after_end[i]))) return true;
    return false;
}

/* The row after row cur of the flat rows: the loop target of an END row (CG_END: pl_char_move's loop_ofs,
 * src/pl_char.c:104-105), else the next one; -1 when the data has none. */
static int64_t next_row(const FdPlDatCharData *d, int64_t cur)
{
    int64_t tgt = -1;
    if (!(d->rows.v[cur].end & 0x80)) return cur + 1 < (int64_t)d->rows.n ? cur + 1 : -1;
    frame_data_map_get(&d->loop, cur, &tgt);
    return tgt >= 0 && tgt < (int64_t)d->rows.n ? tgt : -1;
}

/* The frame (1 = the first pl_char_move after pl_char_set( grp, no )) on which pl_char_move returns below 0: it
 * counts cg_ctr down and, at 0, goes on over the rows with cg_ctr 0, returning the CG_END flag of the last row it
 * left (src/pl_char.c:97-111); pl_char_set skips the rows with cg_ctr 0 the same way (:116-130). 0 when the data
 * has no such frame within the tail. */
static int32_t anim_end_frame(const FdPlDatCharData *d, int64_t grp, int64_t no)
{
    int64_t cur, ctr;
    int n = 0;
    if (!frame_data_map_get(&d->start, frame_data_ga_key(grp, no), &cur) || cur < 0 || cur >= (int64_t)d->rows.n) return 0;
    while (!(d->rows.v[cur].ctr & 255)) {
        if ((cur = next_row(d, cur)) < 0 || ++n > 512) return 0;
    }
    ctr = d->rows.v[cur].ctr & 255;
    for (int32_t k = 1; k < RRX_TAIL_LIMIT; k++) {
        bool end = false;
        if (--ctr) continue;
        n = 0;
        do {
            end = (d->rows.v[cur].end & 0x80) != 0;
            if ((cur = next_row(d, cur)) < 0 || ++n > 512) return 0;
        } while (!(d->rows.v[cur].ctr & 255));
        if (end) return k;
        ctr = d->rows.v[cur].ctr & 255;
    }
    return 0;
}

/* char_no's four views of the pose w, held on frames 0 .. until - 1, why when unknown. */
static void set_char(RrTailField *fs, int32_t until, int64_t w, const char *why)
{
    field_set(&fs[0], until, w, why);
    field_set(&fs[1], until, w >= 0x8000 ? w - 0x10000 : w, why);
    field_set(&fs[2], until, w >> 8, why);
    field_set(&fs[3], until, w & 255, why);
}

/* The pose act_stand gives (src/pl_act.c:1329-1344), with the char_no before it (hb: held, wb its value): false and
 * *why when the run does not hold it. */
static bool stand_pose(RrMachine *m, RrWork *f, int id, bool hb, int64_t wb, int64_t *w, const char **why)
{
    int64_t armor;
    (void)m;
    if (id == 0x38 || id == 0x3a) {
        *why = "act_stand runs Captain Commando's and Servbot's own stand routine (src/pl_act.c:1334-1339)";
        return false;
    }
    if (id == 0x17) {
        if (!hb) {
            *why = "act_stand keeps Cable's own poses: his char_no before it is unknown (src/pl_act.c:1330-1333)";
            return false;
        }
        *w = wb == 0x702 || wb == 0x703 || wb == 0xf01 ? wb : CHAR_STAND << 8;
        return true;
    }
    if (!rrv_get_int(f, "armor_flag", &armor)) {
        /* Not held: pl_work_init's memset clears it at round start (src/pl_sub.c:354, armor_flag at 0x202,
         * include/pl_work.h:223), the common code writes only 0 (src/pl_dmg.c:2371, src/pl_sub.c:1816), and of the
         * characters only these six write it (src/s_pl01.c:3798-3799, src/s_pl0a.c:3410-3580, src/s_pl14.c:379-383,
         * src/s_pl2f.c:379-1695, src/s_pl32.c:277-1024, src/s_pl3a.c): for the others it is 0. */
        if (calc_set_has(f->poisoned, calc_sym("armor_flag")) || id == 0x01 || id == 0x0a || id == 0x14 || id == 0x2f ||
            id == 0x32) {
            *why = "act_stand's pose depends on armor_flag, which is unknown (src/pl_act.c:1340-1342)";
            return false;
        }
        armor = 0;
    }
    *w = (CHAR_STAND << 8) | ((armor & 0x80) ? 1 : 0); /* ARMOR_HEAVY, include/pl_work.h:597 */
    return true;
}

/* The ground end call (see the top). */
static void ground_end(RrMachine *m, RrTailField *fs)
{
    RrWork *f = m->fighter;
    int64_t fly, stance, dir, act, tt, ct, flt, hs, stand_w = 0;
    float x, y, gy;
    bool air, either = false, scanned = false, calls_act = false, calls_char = false;
    int64_t next_act;
    bool has_tt, has_ct, has_char;
    int32_t d = 0, all = RRX_TAIL_LIMIT;
    const char *later_why = NULL, *char_why = NULL;
    static const char either_why[] = "pl_stand_ret goes to N_STAND or N_STAND_UP as the fighter stood or crouched "
                                     "before the move, which the player's input decides (src/pl_act.c:65-68,84)";
    int id = m->data->char_id;

    /* src/pl_act.c:54-57: a flight's N_FLY is not modelled. */
    if (!rrv_get_int(f, "fly_flag", &fly) || fly) {
        for (size_t i = 0; i < N_AFTER; i++)
            field_set(&fs[i], 0, 0, fly ? "pl_stand_ret starts the flight's N_FLY (src/pl_act.c:54-57), not modelled"
                                         : "pl_stand_ret's fly_flag is unknown (src/pl_act.c:54)");
        return;
    }
    fs[12].known_until = RRX_TAIL_LIMIT; /* fly_flag 0 stays */
    fs[12].val = 0;
    /* src/pl_act.c:59, :553-565: pl_turn_ck against the still opponent. */
    if (!rrv_get_int(f, "pl_dir", &dir) || !rrv_get_float(m, f, "pos.x", &x) || !m->preview_cam_x_ok) {
        for (size_t i = 0; i < N_AFTER; i++)
            if (i != 12)
                field_set(&fs[i], 0, 0, "pl_stand_ret's pl_turn_ck needs the fighter's pos.x and pl_dir (src/pl_act.c:59,553-565)");
        return;
    }
    {
        float ofs = dir ? 14.0f * 1.6666666f : -(14.0f * 1.6666666f);
        float tx = m->preview_cam_rival_x + ofs;
        if (!((x <= tx && dir) || (x > tx && !dir))) {
            for (size_t i = 0; i < N_AFTER; i++)
                if (i != 12)
                    field_set(&fs[i], 0, 0, "pl_stand_ret's pl_turn_ck turns the fighter (src/pl_act.c:59,553-565), not modelled");
            return;
        }
    }
    /* A move started on the ground keeps the stance it started in, stand or crouch (routine_run_machine.c: GROUND):
     * which one is the player's input before the move. pl_stand_ret then goes to N_STAND_UP or N_STAND
     * (src/pl_act.c:65-68,84): act_st and char_no differ, the other fields are the same in both. */
    if (routine_run_work_get(f, calc_sym("pl_stance")).kind == CV_GROUND) {
        either = true;
        stance = ST_CROUCH;
    } else if (!rrv_get_int(f, "pl_stance", &stance) || stance < ST_STAND || stance > ST_AIR) {
        for (size_t i = 0; i < N_AFTER; i++)
            if (i != 12) field_set(&fs[i], 0, 0, "pl_stand_ret's pl_stance is unknown (src/pl_act.c:50,65)");
        return;
    }
    air = stance == ST_AIR;
    if (!air) {
        if (!rrv_get_float(m, f, "pos.y", &y) || !rrv_get_float(m, f, "ground_y", &gy)) {
            if (stance == ST_CROUCH) {
                for (size_t i = 0; i < N_AFTER; i++)
                    if (i != 12)
                        field_set(&fs[i], 0, 0, "pl_stand_ret's crouch needs pos.y and ground_y (src/pl_act.c:50-53,65)");
                return;
            }
        } else if (y > gy) air = true;
    }
    if (air) either = false; /* above the ground both go to N_STAND (src/pl_act.c:50-53) */
    next_act = !air && stance == ST_CROUCH ? A_STAND_UP : A_STAND;

    /* pl_act_set (src/pl_act.c:1299-1300): act_st and routine_1..3. */
    field_set(&fs[4], 1, next_act, NULL);
    field_set(&fs[8], 1, 0, NULL);
    field_set(&fs[9], 1, 0, NULL);
    field_set(&fs[10], 1, 0, NULL);
    /* act_stand and act_stand_up both stand (src/pl_act.c:1326,1427). */
    field_set(&fs[11], 1, ST_STAND, NULL);
    /* act_st_set (src/pl_act.c:1219-1225) */
    if (!rrv_get_int(f, "act_st", &act)) {
        field_set(&fs[5], 0, 0, "the act_st before pl_stand_ret is unknown (act_st_set, src/pl_act.c:1219)");
        field_set(&fs[6], 0, 0, "the act_st before pl_stand_ret is unknown (act_st_set, src/pl_act.c:1222-1224)");
        has_tt = false;
    } else {
        field_set(&fs[5], 1, act, NULL);
        has_tt = rrv_get_int(f, "team_type", &tt);
        if (act == A_SPECIAL || act == A_SUPER || act == A_CATCH) {
            if (has_tt) field_set(&fs[6], 1, tt == 8 ? 8 : 0, NULL);
            else field_set(&fs[6], 0, 0, "team_type before pl_stand_ret is unknown (act_st_set, src/pl_act.c:1222-1224)");
        } else if (has_tt) field_set(&fs[6], 1, tt, NULL);
        else field_set(&fs[6], 0, 0, "team_type is unknown");
    }
    has_ct = rrv_get_int(f, "cancel_timer", &ct);
    if (has_ct) field_set(&fs[7], 1, ct, NULL);
    else field_set(&fs[7], 0, 0, "cancel_timer is unknown");
    /* char_no: act_stand (src/pl_act.c:1329-1344) for N_STAND, act_stand_up (:1432) for N_STAND_UP. N_STAND_UP's end
     * starts N_STAND (src/pl_main.c:654), whose act_stand then reads Cable's char_no Char_Crouch 2. */
    {
        int64_t wb = 0, g, nn;
        bool hb = rrv_get_int(f, "char_no.w", &wb) ||
                  (rrv_get_int(f, "char_no.b.grp", &g) && rrv_get_int(f, "char_no.b.no", &nn) && (wb = (g << 8) | nn, true));
        if (next_act == A_STAND_UP) {
            hb = true;
            wb = (CHAR_CROUCH << 8) | 2;
        }
        has_char = stand_pose(m, f, id, hb, wb, &stand_w, &char_why);
    }
    if (next_act == A_STAND_UP) set_char(fs, 1, (CHAR_CROUCH << 8) | 2, NULL);
    else set_char(fs, has_char ? 1 : 0, stand_w, char_why);
    if (either) {
        field_set(&fs[4], 0, 0, either_why);
        set_char(fs, 0, 0, either_why);
    }

    /* The frames after (see the top). pl_fall_ck runs in both actions (act_stand_up, src/pl_main.c:647; act_stand,
     * :399). */
    if (next_act == A_STAND_UP || either) d = anim_end_frame(m->data, CHAR_CROUCH, 2);
    /* float_flag, when not held: only pl_work_init writes it, 1 for Storm and Magneto (FLOAT_CK, include/pl_def.h:56;
     * src/pl_sub.c:404-407; PL_STORM 0x2a, PL_MAGNETO 0x2c, include/fighter.h:47,49). */
    if (!rrv_get_int(f, "float_flag", &flt)) flt = id == 0x2a || id == 0x2c;
    if (air || !rrv_get_float(m, f, "pos.y", &y) || !rrv_get_float(m, f, "ground_y", &gy) || y != gy) {
        all = 1;
        later_why = "pl_fall_ck needs pos.y equal to ground_y (src/pl_main.c:399,647, src/pl_act.c:966-971)";
    } else if (flt && (next_act == A_STAND || either)) {
        all = 1;
        later_why = "a hovering stand (float_flag, src/pl_main.c:385-397) is not modelled";
    } else if (next_act == A_STAND_UP && !d) {
        all = 1;
        later_why = "N_STAND_UP's animation (Char_Crouch 2) has no end within the tail in the character's data "
                    "(src/pl_main.c:654)";
    } else if (flt) {
        all = d + 1;
        later_why = "a hovering stand (float_flag, src/pl_main.c:385-397) is not modelled";
    }
    /* walk_ng_flag is cleared at round start (pl_work_init's memset, src/pl_sub.c:354, walk_ng_flag at 0x29d,
     * include/pl_work.h:308) and nothing writes it (src/pl_act.c:978 only reads it): pl_stand_ck never acts. */
    for (size_t i = 0; i < 12; i++) {
        if (fs[i].known_until < 1) continue;
        fs[i].known_until = all;
        fs[i].later_why = later_why;
    }
    if (all <= 1) return;
    /* N_STAND_UP's end on frame d: pl_act_set( N_STAND ) (src/pl_main.c:654): act_st N_STAND, old_act_st
     * N_STAND_UP, team_type kept (act_st_set, src/pl_act.c:1219-1225), routine_1..3 0, act_stand's pose. */
    if (next_act == A_STAND_UP && !either) {
        fs[4].switch_k = d;
        fs[4].val_switch = A_STAND;
        if (fs[5].known_until > 0) {
            fs[5].switch_k = d;
            fs[5].val_switch = A_STAND_UP;
        }
        for (size_t i = 0; i < 4; i++) {
            if (!has_char) {
                if (fs[i].known_until > d) fs[i].known_until = d;
                fs[i].later_why = char_why;
                continue;
            }
            fs[i].switch_k = d;
        }
        if (has_char) {
            fs[0].val_switch = stand_w;
            fs[1].val_switch = stand_w >= 0x8000 ? stand_w - 0x10000 : stand_w;
            fs[2].val_switch = stand_w >> 8;
            fs[3].val_switch = stand_w & 255;
        }
    } else if (either && fs[5].known_until > d) {
        fs[5].known_until = d; /* the crouch's N_STAND_UP ends on frame d and makes it N_STAND_UP */
        fs[5].later_why = either_why;
    }
    /* cancel_timer counts down while above 0 (src/pl_main.c:293); a frame in hit stop skips it (:259-268). */
    if (fs[7].known_until > 0 && (int8_t)fs[7].val > 0) {
        if (!rrv_get_int(f, "hit_stop", &hs) || hs) {
            fs[7].known_until = 1;
            fs[7].later_why = "cancel_timer counts down outside hit stop, and hit_stop is not held at 0 (src/pl_main.c:259,293)";
        } else
            fs[7].count_down = true;
    }
    /* The pose of Rogue, Captain America and Captain Commando changes in the per-frame act_stand, which runs from the
     * frame after N_STAND starts. */
    if (id == 0x0a || id == 0x38 || id == 0x0b) {
        int32_t until = next_act == A_STAND_UP && !either ? d + 1 : 1;
        for (size_t i = 0; i < 4; i++)
            if (fs[i].known_until > until) {
                fs[i].known_until = until;
                fs[i].later_why = id == 0x0b ? "Captain America's shield_look sets his pose every frame (src/pl_main.c:398, src/s_pl0b.c:3379-3391)"
                                             : "the stand animation's end runs the character's own act_stand_end (src/pl_main.c:390,423-433)";
            }
    }
    for (size_t i = 0; i < 12; i++)
        if (fs[i].known_until > 1 && main_may_write(m, after_end[i], &scanned, &calls_act, &calls_char)) {
            fs[i].known_until = 1;
            fs[i].later_why = "the character's main may change it every frame (TBL_MAIN, src/pl_main.c:257)";
        }
}

void rr_tail_begin(RrMachine *m, RrTail *t)
{
    RrWork *f = m->fighter;
    size_t n = N_AFTER - (m->preview_assist ? 0 : 3);
    memset(t, 0, sizeof *t);
    t->n = n;
    for (size_t i = 0; i < n; i++) {
        RrTailField *fs = &t->f[i];
        fs->s = calc_sym(after_end[i]);
        fs->had = calc_map_get(f->fields, fs->s, &fs->old);
        fs->was_poisoned = calc_set_has(f->poisoned, fs->s);
        fs->known_until = 0;
        fs->why = NULL;
    }
    if (m->end_ground && !m->preview_assist) {
        ground_end(m, t->f);
    } else {
        /* An air end call (rr_c_end_air, routine_run_engine.c) leaves routine_1 PL_NORM and, but for a flight, a known
         * act_st whatever the player does, and starts nothing else: the shots of the end tick, which the game moves
         * after the fighter (the tail's first frame), read those and the move's own values. From the next frame they
         * are unknown. */
        if (!m->preview_assist)
            for (size_t i = 0; i < n; i++)
                t->f[i].why = m->end_air ? "after pl_jump_ret, pl_jump_ret2 or pl_sjump_ret the fighter's air action "
                                           "(src/pl_act.c:88-137) is not modelled"
                                         : "the move did not end in a ground or air end call of the fighter's own code";
        if (m->end_air) {
            field_set(&t->f[8], 1, 0, NULL);
            t->f[8].later_why = t->f[0].why;
            if (m->end_act_held) {
                field_set(&t->f[4], 1, m->end_act, NULL);
                t->f[4].later_why = t->f[0].why;
            }
        }
        /* fly_flag 0 stays: only a flight's own routine sets it (s_pl2e.c:1829), and the fighter is not stepped. */
        {
            CalcVal v = routine_run_work_get(f, t->f[12].s);
            if (!t->f[12].was_poisoned && v.kind == CV_INT && v.u.i == 0) t->f[12].keep = true;
        }
    }
    /* A field already unknown in the move, that the end call does not set, stays unknown: only a modelled value
     * replaces it. A field kept as it is (keep) is not touched. */
}

/* Before the tail's pass k: each field gets its value on that frame or is made unknown. A field a shot wrote since
 * the last frame (an effect that writes the fighter) is unknown from then on: the fighter's own code would react. */
void rr_tail_frame(RrMachine *m, RrTail *t, int32_t k)
{
    RrWork *f = m->fighter;
    for (size_t i = 0; i < t->n; i++) {
        RrTailField *fs = &t->f[i];
        if (fs->keep) continue;
        if (k > 0 && k <= fs->known_until && fs->set_last) {
            CalcVal cur;
            if (calc_set_has(f->poisoned, fs->s) || !calc_map_get(f->fields, fs->s, &cur) ||
                !routine_run_val_eq(cur, fs->last)) {
                fs->known_until = k;
                fs->why = "a shot wrote it in the tail";
            }
        }
        if (k < fs->known_until) {
            int64_t v = (k > 0 && fs->has_val_later) ? fs->val_later : fs->val;
            if (fs->switch_k > 0 && k >= fs->switch_k) v = fs->val_switch;
            if (fs->count_down) v = v - k > 0 ? v - k : 0;
            fs->last = calc_int(v);
            fs->set_last = true;
            calc_map_set(f->fields, fs->s, fs->last);
            calc_set_discard(f->poisoned, fs->s);
        } else {
            fs->set_last = false;
            calc_set_add(f->poisoned, fs->s);
        }
    }
}

/* Puts back what the fighter held before the tail. */
void rr_tail_end(RrMachine *m, RrTail *t)
{
    RrWork *f = m->fighter;
    for (size_t i = 0; i < t->n; i++) {
        RrTailField *fs = &t->f[i];
        if (fs->keep) continue;
        if (fs->had) calc_map_set(f->fields, fs->s, fs->old);
        else calc_map_del(f->fields, fs->s);
        if (fs->was_poisoned) calc_set_add(f->poisoned, fs->s);
        else calc_set_discard(f->poisoned, fs->s);
    }
}

/* Why the fighter's field name is unknown on the tail's frame k, or NULL. */
const char *rr_tail_why(const RrTail *t, const char *name, int32_t k)
{
    for (size_t i = 0; i < t->n; i++) {
        const RrTailField *fs = &t->f[i];
        if (fs->keep || strcmp(fs->s, name) || k < fs->known_until) continue;
        return k > 0 && fs->known_until > 0 && fs->later_why ? fs->later_why : fs->why;
    }
    return NULL;
}
