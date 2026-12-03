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
 * The air end calls of the fighter's own code (rr_c_end_jump, rr_c_end_air and rr_c_end_sjump, routine_run_engine.c,
 * set end_air_call; see air_end). pl_jump_ret runs pl_dir_set first (src/pl_act.c:90-94): a turn is not modelled.
 * pl_jump_ret2 (:99-109) starts N_FLY in a flight (not modelled) and goes on into pl_sjump_ret with sjump_flag; else
 * N_JUMP_AIR, routine_2 1 and jump_ret_set (:126-137): STANCE_AIR, acc.y -DOT_Y( 0.375f ), routine_1 PL_NORM and the
 * pose Char_Jump 9, 10 or 11 by jump_dir. The fighter then falls (act_jump_air, src/pl_main.c:548-567: pl_jump_move,
 * src/pl_sub.c:889-920) and lands on the first frame its pos.y is at most ground_y (pl_land_ck and pl_land_set,
 * src/pl_act.c:1043-1064,1100-1121: N_LAND, routine_2 2, the pose Char_Jump 3), which pos.y, spd.y, acc.y and ground_y
 * at the end call decide; act_land (src/pl_main.c:569-583) then starts N_STAND when Char_Jump 3 ends, unless
 * pl_turn_ck turns the fighter. The fall moves pos.y, spd.y and acc.y in the tail (the camera reads them), with Storm's
 * EX0 (pl2a_float, src/pl_main.c:556, src/s_pl2a.c:1617-1640) before pl_jump_move when nothing is held (fall_one).
 * pos.x and spd.x follow pl_jump_move's sideways step to the landing (jump_limit_tbl's bounds, src/pl_sub.c:898-918),
 * then pl_wall_ck against the camera's eye.x (src/pl_sub.c:1089-1120); pl_push against the still opponent is checked
 * (src/pl_sub.c:589-641) and pos.x is unknown from a frame it may act on (x_setup, x_step). After the landing spd.x is 0
 * and pos.x goes on past a turn, a hovering stand and a landing pose with no end (air_end). Anything else is unknown
 * from the frame it depends on: a super jump's fall (act_sjump_air, :764-780), hit stop, a fall the character's main
 * may change, a wall or speed timer not held at 0.
 * After a shot's pl_jump_ret the tail keeps what rr_c_end_air gives (routine_1 and act_st on the end call's frame, from
 * the next frame unknown). An assist leaves the fight by itself (routine_run_effects_walk.c, rrx_shot_tail): its tail
 * is unchanged.
 * pl_turn_ck's turn (N_TURN, N_CROUCH_TURN) changes pl_dir and disp_dir too (pl_dir_set, src/pl_act.c:570-579),
 * which are not in after_end: a turn leaves every field unknown. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_data.h"
#include "char_props.h"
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
enum { A_STAND = 0, A_JUMP_AIR = 3, A_LAND = 4, A_STAND_UP = 7, A_SJUMP_AIR = 14, A_SPECIAL = 21, A_SUPER = 29, A_CATCH = 30 };
enum { CHAR_STAND = 0, CHAR_JUMP = 1, CHAR_CROUCH = 3 }; /* include/pl_def.h:106-109 */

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

/* The character's main writes the float or its base: routine_run_main_routine_writes scans the field writes of every
 * routine the main reaches, the common code's included (routine_run_fields.c:331-345), as the move's own run does
 * (routine_run_float_eval.c:289-290). A call that sets an action is no write of the fall's floats by itself. */
static bool main_writes_float(RrMachine *m, const char *name)
{
    char base[32];
    const char *dot = strchr(name, '.');
    if (!m->main || m->main_failed) return true;
    if (calc_set_has(m->main_writes, calc_sym(name))) return true;
    if (dot && (size_t)(dot - name) < sizeof base) {
        memcpy(base, name, (size_t)(dot - name));
        base[dot - name] = 0;
        if (calc_set_has(m->main_writes, calc_sym(base))) return true;
    }
    return false;
}

/* main_writes_float less the writes made only in hit stop: a line of a routine the main reaches that writes p->name
 * (or p->base) under a guard p->hit_stop on the same pointer writes nothing in the tail, where the fighter's hit_stop
 * is 0 (air_end stops when it is not held at 0; the fall runs outside hit stop, src/pl_main.c:259-268). Met on Mega
 * Man's and Roll's shake in hit stop (src/s_pl1c.c:706-709, src/s_pl1d.c:706-709). A write the line scan does not
 * find keeps main_writes_float's answer. */
static bool main_writes_float_out_of_hit_stop(RrMachine *m, const char *name)
{
    char base[32] = "";
    const char *dot = strchr(name, '.');
    PyRe *acc = pyre_cached("(\\w+)\\s*->\\s*([A-Za-z_][\\w.]*)", 0);
    CalcSet *reach;
    size_t it = 0;
    CalcSym n;
    bool found = false, placed = false;
    if (!m->main || m->main_failed) return true;
    if (!main_writes_float(m, name)) return false;
    if (dot && (size_t)(dot - name) < sizeof base) memcpy(base, name, (size_t)(dot - name)), base[dot - name] = 0;
    reach = routine_run_reach_of(m->funcs, m->main);
    while (!found && calc_set_next(reach, &it, &n)) {
        SmapVal fv;
        const CFunc *fn;
        if (!smap_get(m->funcs, n, &fv)) continue;
        fn = fv.p;
        for (size_t i = 0; i < fn->lines.n && !found; i++) {
            const char *text = fn->lines.v[i].text;
            CalcSet *w = routine_run_field_writes(text);
            bool wr = calc_set_has(w, calc_sym(name)) || (base[0] && calc_set_has(w, calc_sym(base)));
            char ptr[64] = "";
            bool guarded = false;
            size_t from = 0;
            PyReMatch *z;
            CGuards g;
            calc_set_free(w);
            if (!wr) continue;
            placed = true;
            /* the written pointer: the one before ->name or ->base on the line */
            while (!ptr[0] && (z = pyre_search(acc, text, from, PYRE_END))) {
                char *mem = pyre_m_group(z, 2);
                if (!strcmp(mem, name) || (base[0] && !strcmp(mem, base))) {
                    char *p = pyre_m_group(z, 1);
                    snprintf(ptr, sizeof ptr, "%s", p);
                    free(p);
                }
                free(mem);
                from = (size_t)pyre_m_end(z, 0);
                pyre_match_free(z);
            }
            g = rr_line_guards(fn, fn->lines.v[i].line, text);
            for (size_t j = 0; ptr[0] && j < g.n && !guarded; j++) {
                char pat[128];
                snprintf(pat, sizeof pat, "\\(*\\s*%s\\s*->\\s*hit_stop\\s*\\)*", ptr);
                guarded = g.v[j].truth && csrc_re_fullmatch(pat, 0, g.v[j].cond);
            }
            csrc_guards_free(&g);
            if (!guarded) found = true;
        }
    }
    calc_set_free(reach);
    return found || !placed;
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

/* fly_flag or sjump_flag at the end call into *v. A preview's move is the fighter's first action of the round, made on
 * the ground or in the air from a normal jump (routine_run_round.c, the head comment): round start clears both
 * (pl_work_init's memset of 0x238 bytes from act_st at 0x1d0, src/pl_sub.c:354; sjump_flag at 0x1fc and fly_flag at
 * 0x201, include/pl_work.h:217,222), act_jump clears sjump_flag again (src/pl_act.c:1373) and its fall (act_jump_air,
 * src/pl_main.c:548-567) writes neither. sjump_flag is set by a super jump (act_sjump, src/pl_act.c:1543), a recovery
 * or a tag (src/pl_act.c:1585, src/pl_main.c:1449,1865) and a hit (src/pl_main.c:2012,2376), fly_flag only by a
 * flight's own routine (src/s_pl0f.c:2076, src/s_pl1c.c:3211, src/s_pl1d.c:3113, src/s_pl25.c:2265,
 * src/s_pl26.c:2655, src/s_pl2a.c:1156, src/s_pl2e.c:1829, src/s_pl33.c:1668): none of them comes before such a
 * move. So a flag the move's own run did not write (the run holds no value and has not made it unknown) is 0 at the end
 * call. Only for the tail: the move's run itself is left as it is. Not for an assist, which comes in by its own action
 * (act_change_assist, src/pl_main.c:1652-1696), or Strider's wall action, which starts from his wall cling. */
static bool start_flag(const RrMachine *m, const RrWork *f, const char *name, int64_t *v)
{
    CalcSym s = calc_sym(name);
    if (rrv_get_int(f, name, v)) return true;
    if (m->preview_assist || m->preview_wall_action || calc_set_has(f->poisoned, s) || calc_map_get(f->fields, s, NULL))
        return false;
    *v = 0;
    return true;
}

/* The same premise for the timers the fall's pos.x reads, which the same memset clears (wall_ng_timer at 0x1f4,
 * wall_wide_timer at 0x324, speed_up_timer at 0x3ea, speed_plus_timer at 0x3ec, include/pl_work.h:210,315,356-357).
 * Of the common code only a tag, a change or an assist (src/pl_main.c:1365-1824, src/pl_team.c:489-759) and a hit
 * (src/pl_dm.c:621,756, src/pl_bounce.c:411) write the wall timers, and only pl_dmg.c the speed timers (its clears at
 * src/pl_dmg.c:2571,2585 and speed_up_set, :2607-2615, which nothing calls; routine_run_round.c); the rest are a
 * character's own moves, which the run holds. */
static bool start_timer(const RrMachine *m, const RrWork *f, const char *name, int64_t *v)
{
    return start_flag(m, f, name, v);
}

/* scale.x or scale.y at the end call into *v: the value the run holds, else, under start_flag's premise, the 1.0f
 * pl_work_init gives it at round start (src/pl_sub.c:386-387). */
static bool start_scale(RrMachine *m, RrWork *f, const char *name, float *v)
{
    CalcSym s = calc_sym(name);
    if (rrv_get_float(m, f, name, v)) return true;
    if (m->preview_assist || m->preview_wall_action || calc_set_has(f->poisoned, s) ||
        calc_map_get(rrf_floats(m, f), s, NULL))
        return false;
    *v = 1.0f;
    return true;
}

/* size_bottom at the end call into *v: the value the run holds, else, under start_flag's premise, the one pl_work_init
 * gives it at round start, pl_size_tbl[pl_type][1] (src/pl_sub.c:378, src/chrdef.c; pl_type is the character's id,
 * src/pl_sub.c:365). */
static bool start_size_bottom(RrMachine *m, RrWork *f, int64_t *v)
{
    CalcSym s = calc_sym("size_bottom");
    CharPropsInts body = {0};
    SrcPatchErr err = {0};
    const char *root = m->preview_source_root ? m->preview_source_root : calc_root();
    size_t i = (size_t)m->data->char_id * 4 + 1;
    bool ok;
    if (rrv_get_int(f, "size_bottom", v)) return true;
    if (m->preview_assist || m->preview_wall_action || calc_set_has(f->poisoned, s) || calc_map_get(f->fields, s, NULL))
        return false;
    ok = char_props_table_values(root, "src/chrdef.c", "pl_size_tbl", &body, &err) && body.n > i;
    if (ok) *v = (uint8_t)body.v[i];
    VEC_FREE(&body);
    src_patch_err_free(&err);
    return ok;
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
    if (!start_flag(m, f, "fly_flag", &fly) || fly) {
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

/* The fighter has gone past the still opponent by DOT_X( 14 ): pl_turn_ck turns it and pl_dir_set flips pl_dir
 * (src/pl_act.c:553-565,570-579; the opponent's x is the round start's, routine_run_round.c). */
static bool past_rival(const RrMachine *m, float x, int64_t dir)
{
    float ofs = dir ? 14.0f * 1.6666666f : -(14.0f * 1.6666666f);
    float tx = m->preview_cam_rival_x + ofs;
    return !((x <= tx && dir) || (x > tx && !dir));
}

/* The still opponent's push box (pl_push, src/pl_sub.c:603-615): its character is not held, so every character's
 * (data/hit_XX.c, ids 0 .. 0x3a: jump_limit_tbl has a row for each, src/chrmove.c:257), at box PUSH_BOX + STANCE_STAND
 * (include/pl_data.h:12; round start's STANCE_STAND, src/pl_sub.c:468) with scale 1 (src/pl_sub.c:386-387). NULL when
 * one could not be read. */
typedef struct {
    int16_t x, w, y, h;
} TailBox;
enum { TAIL_RIVALS = 0x3b, PUSH_BOX = 0x7e0 / 8 };
static const TailBox *rival_boxes(void)
{
    static TailBox boxes[TAIL_RIVALS];
    static bool loaded, ok;
    if (!loaded) {
        loaded = ok = true;
        for (int id = 0; id < TAIL_RIVALS && ok; id++) {
            char rel[32], *err = NULL, *path;
            HitBoxVec v = {0};
            snprintf(rel, sizeof rel, "data/hit_%02x.c", id);
            path = util_path_join(calc_root(), rel);
            ok = c_data_parse_hit_c(path, &v, &err) && v.n > PUSH_BOX;
            if (ok) {
                const HitBox *b = &v.v[PUSH_BOX];
                boxes[id] = (TailBox){(int16_t)routine_run_wrap(b->x, 16, true), (int16_t)routine_run_wrap(b->w, 16, true),
                                      (int16_t)routine_run_wrap(b->y, 16, true), (int16_t)routine_run_wrap(b->h, 16, true)};
            }
            VEC_FREE(&v);
            free(err);
            free(path);
        }
    }
    return ok ? boxes : NULL;
}

/* pl_push (src/pl_sub.c:589-641) after frame k's move: whether the fighter's push box (at stance st, its pos.x x and
 * pos.y y when has_y, else any height) meets one of the still opponent's (rival_boxes, at preview_cam_rival_x, pos.y 0,
 * either facing), the float steps as the game's (src/pl_sub.c:604-615). A meeting box pushes the fighter (push_one or
 * push_both, :624-640), which is not modelled. */
static bool push_may(const RrMachine *m, const RrTailX *xs, int st, float x, bool has_y, float y)
{
    const TailBox *rb = rival_boxes();
    const HitBox *b = &m->data->hit_boxes.v[PUSH_BOX + st];
    int16_t px = (int16_t)routine_run_wrap(b->x, 16, true), pw = (int16_t)routine_run_wrap(b->w, 16, true);
    int16_t py = (int16_t)routine_run_wrap(b->y, 16, true), ph = (int16_t)routine_run_wrap(b->h, 16, true);
    for (int d = 0; d < 2; d++) {
        volatile float x0, x1, x2, x3, ov;
        if (xs->dir >= 0 && d != xs->dir) continue;
        x0 = (float)px * xs->scx * 1.6666666f;
        if (d) x0 = -x0;
        x0 = x0 + x;
        for (int id = 0; id < TAIL_RIVALS; id++)
            for (int ed = 0; ed < 2; ed++) {
                x1 = (float)rb[id].x * 1.0f * 1.6666666f;
                if (ed) x1 = -x1;
                x1 = x1 + m->preview_cam_rival_x;
                x2 = x0 - x1;
                if (x2 < 0.0f) x2 = -x2;
                x3 = (float)pw * 1.6666666f + (float)rb[id].w * 1.6666666f;
                ov = x3 - x2;
                if (ov < 0.0f) continue;
                if (has_y) {
                    x2 = (float)py * xs->scy * 2.142857f + y;
                    x2 = x2 - ((float)rb[id].y * 2.142857f + 0.0f) * 1.0f;
                    if (x2 < 0.0f) x2 = -x2;
                    x3 = (float)ph * xs->scy * 2.142857f + (float)rb[id].h * 1.0f * 2.142857f;
                    if (x3 < x2) continue;
                }
                return true;
            }
    }
    return false;
}

/* pl_jump_move's bounds of spd.x for the fighter in a normal jump (src/pl_sub.c:898-917): jump_limit_tbl's row
 * pl_type * 2 (pl_type is the character's id: pl_work_init's load_type, src/pl_sub.c:365, include/fighter.h), without
 * sjump_flag and speed_up_flag; -hi and -lo when pl_dir is set. */
static bool jump_bounds(const RrMachine *m, int64_t dir, float *lo, float *hi)
{
    CharPropsInts limits = {0};
    SrcPatchErr err = {0};
    size_t row = (size_t)m->data->char_id * 2;
    const char *root = m->preview_source_root ? m->preview_source_root : calc_root();
    bool ok = char_props_table_values(root, "src/chrmove.c", "jump_limit_tbl", &limits, &err) && limits.n >= row + 2;
    if (ok) {
        volatile float l = (float)limits.v[row] * 1.6666666f / 256.0f, h = (float)limits.v[row + 1] * 1.6666666f / 256.0f, t;
        if (dir) {
            t = l;
            l = -h;
            h = -t;
        }
        *lo = l;
        *hi = h;
    }
    VEC_FREE(&limits);
    src_patch_err_free(&err);
    return ok;
}

/* A field unknown on the tail's first frames that is val from frame k on: its why stays. */
static void known_from(RrTailField *f, int32_t k, int64_t val)
{
    f->known_from = k;
    f->known_until = 1; /* raised with the others below */
    f->val = val;
}

/* Fall float i (pos.y, spd.y, acc.y, pos.x, spd.x): set on frames set_from .. set_until - 1, unknown from lose_from
 * on. */
static void fall_plan(RrTailFall *fl, size_t i, int32_t set_from, int32_t set_until, int32_t lose_from, const char *why)
{
    fl->f[i].set_from = set_from;
    fl->f[i].set_until = set_until;
    fl->f[i].lose_from = lose_from;
    fl->f[i].why = why;
}

/* pos.x and spd.x after an air end call. Each frame of the fall pl_jump_move keeps spd.x within the jump's bounds and
 * adds it to pos.x (src/pl_sub.c:898-918), the landing frame's included (pl_land_ck comes after it,
 * src/pl_main.c:561-565), and pl_land_set clears spd.x (src/pl_act.c:1102). After each frame's move pl_wall_ck or
 * pl_wall_wide_ck clamps pos.x to the camera (src/pl_main.c:294-299, src/pl_sub.c:1089-1150), and after every
 * player's move pl_push_ck may push the bodies apart (src/pl_team.c:223, src/pl_sub.c:564-641). Nothing else
 * moves it with nothing pressed: pl_sjump_ctrl steers a super jump only with the stick held (src/pl_sub.c:1046),
 * pl_hop_ck and pl_sjump_top_ck change spd.y and acc.y only (:997-1018,1066-1072), Storm's EX0 moves her only with
 * the stick held (pl2a_float, src/s_pl2a.c:1622-1627), a turn (pl_dir_set) does not move the fighter, a frame in hit
 * stop moves nothing (src/pl_main.c:259-268), and act_land, N_TURN and N_STAND do not move it. In a super jump
 * (act_sjump_air, :764-780) and in a fall this file does not model, spd.x 0 stays 0: every row of jump_limit_tbl,
 * sjump_limit_tbl, hop_limit_tbl and their _up_ tables has a low bound at most 0 and a high one at least 0
 * (src/chrmove.c:257-275,339-358,508-527). A flight's N_FLY (pl_jump_ret2, src/pl_act.c:102; pl_sjump_ret does not look
 * at fly_flag, :114-120) is not modelled, and the character's main may write either one.
 * modelled: the fall's pos.y and landing frame are modelled (air_end); else stop names why they are not, and then
 * spd.x is given only at 0, the fighter may have either stance, either facing (a turn) and any height. */
static const char fly_why[] = "pl_jump_ret2 may start the flight's N_FLY, which is not modelled (src/pl_act.c:102)";
#define TURN_LAND_NEEDS "act_land's pl_turn_ck needs the fighter's pos.x after the fall (src/pl_main.c:576, src/pl_act.c:553-565)"
#define TURN_LAND "act_land's pl_turn_ck turns the fighter (src/pl_main.c:576, src/pl_act.c:553-565), not modelled"
#define TURN_STAND_NEEDS "act_stand's pl_turn_ck needs the fighter's pos.x (src/pl_main.c:412, src/pl_act.c:553-565)"
#define TURN_STAND "act_stand's pl_turn_ck turns the fighter (src/pl_main.c:412, src/pl_act.c:553-565), not modelled"
static void x_setup(RrMachine *m, RrTail *t, bool modelled, const char *stop)
{
    RrTailFall *fl = &t->fall;
    RrTailX *xs = &fl->xs;
    RrWork *f = m->fighter;
    int64_t fly, d, up, plus, ng, wide, hs;
    /* the main's writes in hit stop count only while hit_stop is not held at 0 (main_writes_float_out_of_hit_stop) */
    bool hs0 = rrv_get_int(f, "hit_stop", &hs) && !hs;
    bool fly_may = m->end_air_call != RR_END_SJUMP_RET && !(start_flag(m, f, "fly_flag", &fly) && !fly);
    xs->dir = modelled && rrv_get_int(f, "pl_dir", &d) && (d == 0 || d == 1) ? d : -1;
    xs->has_sx = rrv_get_float(m, f, "spd.x", &xs->sx);
    xs->has_x = rrv_get_float(m, f, "pos.x", &xs->x);
    xs->stances = modelled ? 0 : (1u << ST_STAND) | (1u << ST_AIR);
    if (fly_may) xs->sx_why = fly_why;
    else if (hs0 ? main_writes_float_out_of_hit_stop(m, "spd.x") : main_writes_float(m, "spd.x"))
        xs->sx_why = "the character's main may change spd.x every frame (TBL_MAIN, src/pl_main.c:257)";
    else if (!xs->has_sx) xs->sx_why = "pl_jump_move moves pos.x by spd.x, which is unknown at the end call (src/pl_sub.c:916-917)";
    else if (xs->sx != 0.0f) {
        if (!modelled) xs->sx_why = stop;
        else if (xs->dir < 0)
            xs->sx_why = "pl_jump_move's bounds of spd.x follow pl_dir, which is unknown (src/pl_sub.c:911-915)";
        else if (!start_timer(m, f, "speed_up_timer", &up) || !start_timer(m, f, "speed_plus_timer", &plus) || up > 0 ||
                 plus > 0)
            /* speed_up_flag is made each frame from the timers, which count down (src/pl_main.c:285-288) */
            xs->sx_why = "pl_jump_move's bounds of spd.x follow speed_up_flag, and speed_up_timer and speed_plus_timer "
                         "are not held at 0 (src/pl_main.c:285-288, src/pl_sub.c:899-901)";
        else if (!jump_bounds(m, xs->dir, &xs->lo, &xs->hi))
            xs->sx_why = "pl_jump_move's bounds (jump_limit_tbl, src/chrmove.c:257) could not be read";
        else xs->drift = true;
    }
    xs->sx_on = !xs->sx_why;
    if (!xs->has_x) xs->why = NULL;
    else if (fly_may) xs->why = fly_why;
    else if (hs0 ? main_writes_float_out_of_hit_stop(m, "pos.x") : main_writes_float(m, "pos.x"))
        xs->why = "the character's main may change pos.x every frame (TBL_MAIN, src/pl_main.c:257)";
    else if (!xs->sx_on) xs->why = xs->sx_why;
    else if (!start_timer(m, f, "wall_ng_timer", &ng) || !start_timer(m, f, "wall_wide_timer", &wide) || ng || wide)
        xs->why = "pl_wall_ck and pl_wall_wide_ck follow wall_ng_timer and wall_wide_timer, which are not held at 0 "
                  "(src/pl_main.c:293-299, src/pl_sub.c:1089-1150)";
    else if (!start_scale(m, f, "scale.x", &xs->scx) || !start_scale(m, f, "scale.y", &xs->scy))
        xs->why = "pl_push scales the fighter's push box by scale.x and scale.y, which are unknown (src/pl_sub.c:604-615)";
    else if (m->preview_cam_throw)
        xs->why = "pl_push against the thrown opponent (src/pl_sub.c:589-641) is not modelled";
    else if (m->data->hit_boxes.n <= PUSH_BOX + ST_AIR || !rival_boxes())
        xs->why = "pl_push's push boxes (data/hit_XX.c) could not be read (src/pl_sub.c:603-604)";
    xs->on = xs->has_x && !xs->why;
}

/* pos.x's and spd.x's plans: given to frame lim - 1 (see x_step), unknown from lim on for why. N_FLY's set routine may
 * change spd.x on the end call's own frame, as spd.y (air_end). */
static void x_plans(RrTailFall *fl, int32_t lim, const char *why)
{
    RrTailX *xs = &fl->xs;
    if (xs->sx_on) fall_plan(fl, 4, 0, lim, lim, why);
    else if (xs->has_sx) fall_plan(fl, 4, 0, 0, xs->sx_why == fly_why ? 0 : 1, xs->sx_why);
    else fall_plan(fl, 4, 0, 0, RRX_TAIL_LIMIT, NULL);
    if (xs->on) fall_plan(fl, 3, 0, lim, lim, why);
    else fall_plan(fl, 3, 0, 0, xs->has_x ? 1 : RRX_TAIL_LIMIT, xs->has_x ? xs->why : NULL);
}

/* Storm's EX0 in the fall: act_jump_air calls pl_tbl[TBL_EX0] for PL_STORM before pl_jump_move (src/pl_main.c:556; her
 * table's entry 24, TBL_EX0 at include/pl_work.h:517, is pl2a_float, src/s_pl2a.c:102-106). With nothing pressed
 * pl2a_float (src/s_pl2a.c:1617-1640) does not drift her (pl_new_lvbt 0, :1622-1627) and does nothing while spd.y > 0
 * or in a flight (fly_flag 0: air_end); else, when ground_ck (src/o_sub1.c:171-178) finds pos.y + h above the stage's
 * top (h = -DOT_Y( 16 ) + size_bottom * scale.y * 2.142857f), it sets spd.y -DOT_Y( 4.0f ) and acc.y
 * -DOT_Y( 0.375f ), the acc.y jump_ret_set gave already (fall_one). Below the top only a release of up
 * (~pl_new_lvbt & pl_last_lvbt & KEY_UP, :1636) does that; pl_last_lvbt is the frame before's input: nothing from the
 * tail's frame 2 on, and on frame 1 the end call's frame, which the run holds as nothing pressed only when the command
 * was released (has_held_switch with no held_switch and no presses, routine_run_run.c:525-533) and the end call comes
 * after the command's hold window (ROUTINE_RUN_HOLD_TICKS). NULL, or why her fall is not modelled. */
static const char *storm_setup(RrMachine *m, RrWork *f, RrTailFall *fl)
{
    int64_t sb;
    float sy;
    if (m->presses || !m->has_held_switch || m->held_switch || m->tick <= ROUTINE_RUN_HOLD_TICKS + 2)
        return "Storm's EX0 reads a release of up on the end call's frame (pl2a_float, src/s_pl2a.c:1636), which the run "
               "does not hold";
    if (!start_size_bottom(m, f, &sb) || !start_scale(m, f, "scale.y", &sy))
        return "Storm's EX0's ground_ck needs size_bottom and scale.y, which are unknown (src/s_pl2a.c:1629, "
               "src/o_sub1.c:171-178)";
    {
        volatile float h = -(16.0f * 2.142857f), top = 900.0f;
        h = h + (float)(uint8_t)sb * sy * 2.142857f;
        top = top + 98.4f;
        top = top + 240.0f; /* scr_work.stage_top, src/scr.c:364 */
        fl->storm_h = h;
        fl->storm_top = top;
    }
    fl->storm = true;
    return NULL;
}

/* One frame of the fall before the landing: Storm's EX0 (storm_setup), then pl_jump_move's pos.y += spd.y and
 * spd.y += acc.y (src/pl_sub.c:896-897). */
static void fall_one(const RrTailFall *fl, volatile float *y, volatile float *v)
{
    if (fl->storm && !(*v > 0.0f)) {
        volatile float t = *y + fl->storm_h;
        if (t > fl->storm_top) *v = -(4.0f * 2.142857f);
    }
    *y = *y + *v;
    *v = *v + fl->a;
}

/* The air end call the fighter's own code made (see the top). */
static void air_end(RrMachine *m, RrTail *t)
{
    RrTailField *fs = t->f;
    RrTailFall *fl = &t->fall;
    RrWork *f = m->fighter;
    int call = m->end_air_call, id = m->data->char_id;
    int64_t fly, sj, dir = 0, act = 0, tt, ct, r3, jd, hs, flt, stand_w = 0;
    float x = 0.0f, y = 0.0f, v = 0.0f, gy = 0.0f;
    bool sjump = call == RR_END_SJUMP_RET, has_act, has_jd, has_r3, has_char = false;
    bool scanned = false, calls_act = false, calls_char = false, x_needed = false;
    int32_t land = 0, d = 0, all = RRX_TAIL_LIMIT;
    const char *stop = NULL, *later_why = NULL, *char_why = NULL;
    volatile float a = 0.375f;

    a = -(a * 2.142857f); /* jump_ret_set's acc.y, -DOT_Y( 0.375f ) (src/pl_act.c:129, include/player.h:54) */
    /* pl_jump_ret2 (src/pl_act.c:99-109): a flight's N_FLY is not modelled; with sjump_flag it goes on into
     * pl_sjump_ret. */
    if (!sjump) {
        if (!start_flag(m, f, "fly_flag", &fly)) stop = "pl_jump_ret2's fly_flag is unknown (src/pl_act.c:102)";
        else if (fly) stop = "pl_jump_ret2 starts the flight's N_FLY (src/pl_act.c:102), not modelled";
        else if (!start_flag(m, f, "sjump_flag", &sj)) stop = "pl_jump_ret2's sjump_flag is unknown (src/pl_act.c:103)";
        else sjump = sj != 0;
    }
    /* pl_jump_ret's pl_dir_set (src/pl_act.c:92, :570-579) against the still opponent: a turn is not modelled. */
    if (!stop && call == RR_END_JUMP_RET) {
        if (!rrv_get_int(f, "pl_dir", &dir) || !rrv_get_float(m, f, "pos.x", &x) || !m->preview_cam_x_ok)
            stop = "pl_jump_ret's pl_dir_set needs the fighter's pos.x and pl_dir (src/pl_act.c:92,570-579)";
        else if (past_rival(m, x, dir))
            stop = "pl_jump_ret's pl_dir_set turns the fighter (src/pl_act.c:92,570-579), not modelled";
    }
    /* fly_flag 0 at the end call stays: no air end call, fall, landing or stand sets it (src/pl_act.c:88-137,
     * 1100-1121,1314-1345, src/pl_main.c:548-583), only a flight's own routine (start_flag), unless the main may. */
    if (start_flag(m, f, "fly_flag", &fly) && !fly && !main_may_write(m, "fly_flag", &scanned, &calls_act, &calls_char))
        field_set(&fs[12], RRX_TAIL_LIMIT, 0, NULL);
    fl->on = true;
    fl->a = a;
    if (stop) {
        /* The fighter's speeds may change on the end call's own frame (N_FLY's set routine), and it moves after. Every
         * way leaves routine_1 PL_NORM on that frame, and act_st as rr_c_end_air found (routine_run_engine.c). */
        for (size_t i = 0; i < 12; i++) field_set(&fs[i], 0, 0, stop);
        field_set(&fs[8], 1, 0, stop);
        fs[8].later_why = stop;
        if (m->end_act_held) {
            field_set(&fs[4], 1, m->end_act, stop);
            fs[4].later_why = stop;
        }
        fall_plan(fl, 0, 0, 0, 1, stop);
        fall_plan(fl, 1, 0, 0, 0, stop);
        fall_plan(fl, 2, 0, 0, 0, stop);
        x_setup(m, t, false, stop);
        x_plans(fl, RRX_TAIL_LIMIT, NULL);
        return;
    }

    /* Frame 0: act_st_set (src/pl_act.c:1219-1225) with N_JUMP_AIR (:105) or N_SJUMP_AIR (:116), routine_2 1
     * (:106,117), and jump_ret_set (:126-137): STANCE_AIR, routine_1 PL_NORM, the pose Char_Jump 9, 10 or 11 by
     * jump_dir, then jump_dir -1. Its guard check after an N_AIR_DASH (:136) needs the stick (pl_guard_req_ck,
     * :810,828). routine_3 is the move's. */
    field_set(&fs[4], 1, sjump ? A_SJUMP_AIR : A_JUMP_AIR, NULL);
    has_act = rrv_get_int(f, "act_st", &act);
    if (has_act) {
        field_set(&fs[5], 1, act, NULL);
        if (rrv_get_int(f, "team_type", &tt))
            field_set(&fs[6], 1, (act == A_SPECIAL || act == A_SUPER || act == A_CATCH) && tt != 8 ? 0 : tt, NULL);
        else field_set(&fs[6], 0, 0, "team_type is unknown");
    } else {
        field_set(&fs[5], 0, 0, "the act_st before the air end call is unknown (act_st_set, src/pl_act.c:1219)");
        field_set(&fs[6], 0, 0, "the act_st before the air end call is unknown (act_st_set, src/pl_act.c:1222-1224)");
    }
    if (rrv_get_int(f, "cancel_timer", &ct)) field_set(&fs[7], 1, ct, NULL);
    else field_set(&fs[7], 0, 0, "cancel_timer is unknown");
    field_set(&fs[8], 1, 0, NULL);
    field_set(&fs[9], 1, 1, NULL);
    has_r3 = rrv_get_int(f, "routine_3", &r3);
    if (has_r3) field_set(&fs[10], 1, r3, NULL);
    else field_set(&fs[10], 0, 0, "routine_3 is unknown");
    field_set(&fs[11], 1, ST_AIR, NULL);
    has_jd = rrv_get_int(f, "jump_dir", &jd);
    if (has_jd) set_char(fs, 1, (CHAR_JUMP << 8) | (jd < 0 ? 9 : jd == 1 ? 11 : 10), NULL);
    else set_char(fs, 0, 0, "jump_ret_set's pose depends on jump_dir, which is unknown (src/pl_act.c:131-133)");

    /* The fall: each frame act_jump_air (src/pl_main.c:548-567) with nothing pressed starts no attack, guard, wall
     * jump or air jump (pl_nml_atck_ck, pl_guard_req_ck, pl_wall_jump_ck and pl_air_jump_ck need a button or the
     * stick: src/pl_act.c:165-178,810,828,335-351,382-388), keeps the pose (pl_char_move, src/pl_char.c:97-111),
     * pl_hop_ck does nothing without sjump_flag, and pl_jump_move (src/pl_sub.c:889-920) moves it: pos.y += spd.y,
     * then spd.y += acc.y. pl_land_ck (src/pl_act.c:1043-1064) lands it on the first frame pos.y is at most ground_y
     * (N_JUMP_AIR has no N_NML_ATCK offset): pos.y ground_y, STANCE_STAND; pl_guard_req_ck needs the stick, the
     * player is no CPU (cpu_flag's pl_dir_set, src/pl_main.c:563), so pl_land_set (src/pl_act.c:1100-1121): speeds
     * and accelerations 0, act_st_set( N_LAND ), routine_1 PL_NORM, routine_2 2, the pose Char_Jump 3 (jump_dir is
     * -1). */
    if (sjump) stop = "act_sjump_air (src/pl_main.c:764-780) steers the super jump's fall, not modelled";
    else if (id == 0x2a) stop = storm_setup(m, f, fl); /* PL_STORM, include/fighter.h:47 */
    if (stop) {
    } else if (!rrv_get_int(f, "hit_stop", &hs) || hs)
        stop = "the fall runs outside hit stop, and hit_stop is not held at 0 (src/pl_main.c:259-268)";
    else if (!rrv_get_float(m, f, "pos.y", &y) || !rrv_get_float(m, f, "spd.y", &v) ||
             !rrv_get_float(m, f, "ground_y", &gy))
        stop = "the landing frame needs pos.y, spd.y and ground_y (pl_jump_move and pl_land_ck, src/pl_sub.c:896-897, "
               "src/pl_act.c:1043-1064)";
    else if (main_writes_float(m, "pos.y") ||
             main_writes_float(m, "spd.y") ||
             main_writes_float(m, "acc.y") ||
             main_writes_float(m, "ground_y"))
        stop = "the character's main may change the fall every frame (TBL_MAIN, src/pl_main.c:257)";
    if (stop) {
        for (size_t i = 0; i < 12; i++) fs[i].later_why = stop;
        fall_plan(fl, 0, 0, 0, 1, stop);
        fall_plan(fl, 1, 0, 0, 1, stop);
        fall_plan(fl, 2, 0, 1, 1, stop);
        x_setup(m, t, false, stop);
        x_plans(fl, RRX_TAIL_LIMIT, NULL);
        return;
    }
    {
        volatile float yy = y, vv = v;
        for (int32_t k = 1; k < RRX_TAIL_LIMIT && !land; k++) {
            fall_one(fl, &yy, &vv);
            if (yy <= gy) land = k;
        }
    }
    fl->y = y;
    fl->v = v;
    fl->gy = gy;
    fl->land_k = land;
    x_setup(m, t, true, NULL);
    if (land) {
        /* pl_land_set on frame land; act_st_set( N_LAND ) keeps team_type and cancel_timer (src/pl_act.c:1222-1225).
         * A field unknown on frame 0 that the landing sets is known from then on (known_from). */
        fs[4].switch_k = land, fs[4].val_switch = A_LAND;
        if (has_act) fs[5].switch_k = land, fs[5].val_switch = A_JUMP_AIR;
        else known_from(&fs[5], land, A_JUMP_AIR);
        fs[9].switch_k = land, fs[9].val_switch = 2;
        fs[11].switch_k = land, fs[11].val_switch = ST_STAND;
        for (size_t i = 0; i < 4; i++) {
            int64_t w = (CHAR_JUMP << 8) | 3, vi = i == 2 ? CHAR_JUMP : i == 3 ? 3 : w;
            if (has_jd) fs[i].switch_k = land, fs[i].val_switch = vi;
            else known_from(&fs[i], land, vi);
        }

        /* From the next frame act_land (src/pl_main.c:569-583) with nothing pressed starts nothing (the checks of the
         * top) but for pl_turn_ck (:576), which turns the fighter if it has gone past the opponent, and on the frame
         * its pl_char_move passes the end of Char_Jump 3 it starts N_STAND: act_st_set (old_act_st N_LAND), routine_1..3
         * 0, act_stand's pose (src/pl_act.c:1291-1345). N_STAND then goes on as after a ground end call. pl_turn_ck
         * reads pos.x as the frame before left it, which x_step gives: it checks the turn on each frame from land + 1
         * (turn_from; act_stand's pl_turn_ck from stand_k, src/pl_main.c:412). */
        if (!fl->xs.on || fl->xs.dir < 0 || !m->preview_cam_x_ok) {
            all = land + 1;
            later_why = TURN_LAND_NEEDS;
            x_needed = true;
        } else if (!(d = anim_end_frame(m->data, CHAR_JUMP, 3))) {
            all = land + 1;
            later_why = "N_LAND's animation (Char_Jump 3) has no end within the tail in the character's data "
                        "(src/pl_main.c:582)";
        } else {
            int32_t s = land + d;
            fl->xs.turn_from = land + 1;
            fl->xs.stand_k = s + 1;
            if (!rrv_get_int(f, "float_flag", &flt)) flt = id == 0x2a || id == 0x2c; /* see ground_end */
            if (flt) {
                all = s + 1;
                later_why = "a hovering stand (float_flag, src/pl_main.c:385-397) is not modelled";
            }
            has_char = stand_pose(m, f, id, true, (CHAR_JUMP << 8) | 3, &stand_w, &char_why);
            fs[4].switch2_k = s, fs[4].val_switch2 = A_STAND;
            fs[5].switch2_k = s, fs[5].val_switch2 = A_LAND;
            for (size_t i = 8; i <= 11; i++) fs[i].switch2_k = s, fs[i].val_switch2 = 0;
            if (!has_r3) known_from(&fs[10], s, 0);
            if (has_char) {
                for (size_t i = 0; i < 4; i++) fs[i].switch2_k = s;
                fs[0].val_switch2 = stand_w;
                fs[1].val_switch2 = stand_w >= 0x8000 ? stand_w - 0x10000 : stand_w;
                fs[2].val_switch2 = stand_w >> 8;
                fs[3].val_switch2 = stand_w & 255;
            }
        }
    }
    for (size_t i = 0; i < 12; i++) {
        if (fs[i].known_until < 1) continue;
        fs[i].known_until = all;
        fs[i].later_why = later_why;
    }
    /* The fall's floats: pos.y and spd.y from frame 1 (frame 0 keeps the move's), acc.y from frame 0 (jump_ret_set);
     * pos.x and spd.x by x_step. */
    fall_plan(fl, 0, 1, all, all, later_why);
    fall_plan(fl, 1, 1, all, all, later_why);
    fall_plan(fl, 2, 0, all, all, later_why);
    /* After the landing spd.x is 0 (pl_land_set), and with nothing pressed no action the fighter can then take moves
     * pos.x: act_land, act_stand and its hovering stand (stand_bob and pl_fall_ck change pos.y only, src/pl_main.c:356-400,
     * 452-462, and a fall from it keeps spd.x 0), act_turn and act_crouch_turn (src/pl_main.c:658-678), and the
     * walk and crouch actions move it by spd.x only (:504,603,625). So pos.x and spd.x go on past the turn, the hovering
     * stand and a landing animation with no end, with either facing and any stance (x_step), unless the character's main
     * may set an action: a write of act_st in a routine it reaches (main_writes_float; act_st_set writes it,
     * src/pl_act.c:1219-1220). pos.x and spd.x written by the main stop them already (x_setup). */
    fl->xs.loose_ok = fl->xs.on && land && !x_needed && !main_writes_float(m, "act_st");
    if (fl->xs.loose_ok) {
        fl->xs.loose_from = all < RRX_TAIL_LIMIT ? all : 0;
        x_plans(fl, RRX_TAIL_LIMIT, NULL);
    } else x_plans(fl, all, later_why);
    if (land && d && !has_char)
        for (size_t i = 0; i < 4; i++)
            if (fs[i].known_until > land + d) fs[i].known_until = land + d, fs[i].later_why = char_why;
    /* The pose of Rogue, Captain America and Captain Commando changes in the per-frame act_stand (see ground_end). */
    if (land && d && (id == 0x0a || id == 0x38 || id == 0x0b))
        for (size_t i = 0; i < 4; i++)
            if (fs[i].known_until > land + d + 1) {
                fs[i].known_until = land + d + 1;
                fs[i].later_why = id == 0x0b ? "Captain America's shield_look sets his pose every frame (src/pl_main.c:398, src/s_pl0b.c:3379-3391)"
                                             : "the stand animation's end runs the character's own act_stand_end (src/pl_main.c:390,423-433)";
            }
    /* cancel_timer counts down while above 0 (src/pl_main.c:293); hit_stop is 0 here. */
    if (fs[7].known_until > 0 && (int8_t)fs[7].val > 0) fs[7].count_down = true;
    for (size_t i = 0; i < 12; i++)
        if (fs[i].known_until > 1 && main_may_write(m, after_end[i], &scanned, &calls_act, &calls_char)) {
            fs[i].known_until = fs[i].known_from > 0 ? fs[i].known_from : 1;
            fs[i].later_why = "the character's main may change it every frame (TBL_MAIN, src/pl_main.c:257)";
        }
}

void rr_tail_begin(RrMachine *m, RrTail *t)
{
    RrWork *f = m->fighter;
    size_t n = N_AFTER - (m->preview_assist ? 0 : 3);
    static const char *const fall_names[] = {"pos.y", "spd.y", "acc.y", "pos.x", "spd.x"};
    memset(t, 0, sizeof *t);
    m->preview_cam_x_lost_pos = false; /* a camera x lost before the end call is not the tail's */
    t->n = n;
    for (size_t i = 0; i < n; i++) {
        RrTailField *fs = &t->f[i];
        fs->s = calc_sym(after_end[i]);
        fs->had = calc_map_get(f->fields, fs->s, &fs->old);
        fs->was_poisoned = calc_set_has(f->poisoned, fs->s);
        fs->known_until = 0;
        fs->why = NULL;
    }
    for (size_t i = 0; i < 5; i++) {
        t->fall.f[i].s = calc_sym(fall_names[i]);
        t->fall.f[i].had = calc_map_get(rrf_floats(m, f), t->fall.f[i].s, &t->fall.f[i].old);
        t->fall.f[i].was_poisoned = calc_set_has(f->poisoned, t->fall.f[i].s);
    }
    if (m->end_ground && !m->preview_assist) {
        ground_end(m, t->f);
        return;
    }
    if (m->end_air_call && !m->preview_assist) air_end(m, t);
    else {
        /* An air end call of a shot's code (rr_c_end_air, routine_run_engine.c) leaves routine_1 PL_NORM and, but for
         * a flight, a known act_st whatever the player does, and starts nothing else: the shots of the end tick,
         * which the game moves after the fighter (the tail's first frame), read those and the move's own values. From
         * the next frame they are unknown. */
        if (!m->preview_assist)
            for (size_t i = 0; i < n; i++)
                t->f[i].why = m->end_air ? "after a shot's pl_jump_ret, pl_jump_ret2 or pl_sjump_ret the fighter's air "
                                           "action (src/pl_act.c:88-137) is not modelled"
                                         : "the move did not end in a ground or air end call of the fighter's own code";
        if (m->end_air) {
            field_set(&t->f[8], 1, 0, NULL);
            t->f[8].later_why = t->f[0].why;
            if (m->end_act_held) {
                field_set(&t->f[4], 1, m->end_act, NULL);
                t->f[4].later_why = t->f[0].why;
            }
        }
    }
    /* fly_flag 0 stays: only a flight's own routine sets it (s_pl2e.c:1829), and the fighter is not stepped. */
    {
        CalcVal v = routine_run_work_get(f, t->f[12].s);
        if (!t->f[12].was_poisoned && v.kind == CV_INT && v.u.i == 0) t->f[12].keep = true;
    }
    /* A field already unknown in the move, that the end call does not set, stays unknown: only a modelled value
     * replaces it. A field kept as it is (keep) is not touched. */
}

/* The fall's pos.y, spd.y and acc.y on frame k (k at least cur_k: the tail's frames come in order). */
static void fall_step(RrTailFall *fl, int32_t k)
{
    volatile float y = fl->cy, v = fl->cv;
    if (k == 0) {
        fl->cy = fl->y, fl->cv = fl->v, fl->ca = fl->a, fl->cur_k = 0;
        return;
    }
    while (fl->cur_k < k) {
        fl->cur_k++;
        if (!fl->land_k || fl->cur_k < fl->land_k) {
            fall_one(fl, &y, &v);
        } else if (fl->cur_k == fl->land_k) {
            y = fl->gy;
            v = 0.0f;
            fl->ca = 0.0f;
        }
    }
    fl->cy = y;
    fl->cv = v;
}

/* Before the tail's pass k: the fall's floats of the fighter (see RrTailFall). Frame 0 keeps the move's pos and
 * speeds and gets jump_ret_set's acc.y. A float a shot wrote since the last frame is unknown from then on. */
static void fall_frame(RrMachine *m, RrTailFall *fl, int32_t k)
{
    RrWork *f = m->fighter;
    if (!fl->on) return;
    for (size_t i = 0; i < 5; i++) {
        CalcSym s = fl->f[i].s;
        bool set = k >= fl->f[i].set_from && k < fl->f[i].set_until, lose = k >= fl->f[i].lose_from;
        if (fl->f[i].set_last) {
            CalcVal cur = rrf_fget(m, f, s);
            if (cur.kind == CV_NONE || !routine_run_val_eq(cur, fl->f[i].last)) {
                fall_plan(fl, i, 0, 0, k, "a shot wrote it in the tail");
                set = false, lose = true;
            }
        }
        if (set) {
            float v = i == 0 ? fl->cy : i == 1 ? fl->cv : i == 2 ? fl->ca : i == 3 ? fl->xs.cx : fl->xs.csx;
            fl->f[i].last = calc_f32(v);
            fl->f[i].set_last = true;
            calc_map_set(rrf_floats(m, f), s, fl->f[i].last);
            calc_set_discard(f->poisoned, s);
        } else {
            fl->f[i].set_last = false;
            if (lose) calc_set_add(f->poisoned, s);
        }
    }
}

/* Fall float i was set on the last frame and a shot wrote it since: unknown from frame k on (fall_frame does the same
 * for the others). */
static bool shot_wrote(RrMachine *m, RrTailFall *fl, size_t i, int32_t k)
{
    CalcVal cur;
    if (!fl->f[i].set_last) return false;
    cur = rrf_fget(m, m->fighter, fl->f[i].s);
    if (cur.kind != CV_NONE && routine_run_val_eq(cur, fl->f[i].last)) return false;
    fall_plan(fl, i, 0, 0, k, "a shot wrote it in the tail");
    fl->f[i].set_last = false;
    return true;
}

/* pos.x is unknown from frame k on. */
static void x_lose(RrTailFall *fl, int32_t k, const char *why)
{
    fl->xs.lost = true;
    if (fl->f[3].lose_from > k) fall_plan(fl, 3, 0, 0, k, why);
}

/* A turn on frame k (pl_turn_ck): every field the tail gives is unknown from then on (see the top). */
static void tail_cut(RrTail *t, int32_t k, const char *why)
{
    for (size_t i = 0; i < 12 && i < t->n; i++)
        if (t->f[i].known_until > k) t->f[i].known_until = k, t->f[i].later_why = why;
    for (size_t i = 0; i < (t->fall.xs.loose_ok ? 3 : 5); i++) {
        if (t->fall.f[i].set_until > k) t->fall.f[i].set_until = k;
        if (t->fall.f[i].lose_from > k) t->fall.f[i].lose_from = k, t->fall.f[i].why = why;
    }
    if (t->fall.xs.loose_ok) {
        if (!t->fall.xs.loose_from || t->fall.xs.loose_from > k) t->fall.xs.loose_from = k;
    } else t->fall.xs.lost = true;
}

/* Frame k's pos.x and spd.x after an air end call (x_setup), after fall_step( k ). In the game's frame the fighter
 * moves (pl_move_fight, src/pl_main.c:222-300: act_land's or act_stand's pl_turn_ck with the pos.x the frame before
 * left, pl_jump_move, then pl_wall_ck), every player's pl_push follows (src/pl_team.c:223), then the shots and the
 * camera (src/all_move.c:21-34): so pl_wall_ck reads the camera's eye.x of frame k - 1, which preview_cam_eye_x holds
 * here (rrx_preview_cam_step comes after the shots of frame k - 1). */
static void x_step(RrMachine *m, RrTail *t, int32_t k)
{
    RrTailFall *fl = &t->fall;
    RrTailX *xs = &fl->xs;
    bool air = !fl->land_k || k <= fl->land_k;
    if (k == 0) {
        xs->cx = xs->x, xs->csx = xs->sx, xs->cur_k = 0, xs->lost = !xs->on;
        return;
    }
    if (k != xs->cur_k + 1) {
        /* the tail's frames come one by one (rrx_shot_tail) */
        x_lose(fl, k, "the tail skipped a frame");
        xs->sx_on = false;
        fall_plan(fl, 4, 0, 0, k, "the tail skipped a frame");
    }
    xs->cur_k = k;
    if (xs->sx_on && (shot_wrote(m, fl, 4, k) || k >= fl->f[4].lose_from)) xs->sx_on = false;
    if (!xs->lost && (shot_wrote(m, fl, 3, k) || k >= fl->f[3].lose_from)) xs->lost = true;
    if (xs->turn_from && k >= xs->turn_from) {
        bool stand = xs->stand_k && k >= xs->stand_k;
        const char *why = xs->lost ? (stand ? TURN_STAND_NEEDS : TURN_LAND_NEEDS)
                          : past_rival(m, xs->cx, xs->dir) ? (stand ? TURN_STAND : TURN_LAND) : NULL;
        if (why) {
            tail_cut(t, k, why);
            xs->turn_from = 0;
            if (!xs->loose_ok) return;
        }
    }
    /* pl_jump_move (src/pl_sub.c:910-918) and pl_land_set's spd.x 0 on the landing frame (src/pl_act.c:1102). */
    if (xs->drift && air) {
        if (!xs->sx_on) {
            x_lose(fl, k, fl->f[4].why);
        } else {
            volatile float s = xs->csx, x = xs->cx;
            if (xs->lo > s) s = xs->lo;
            if (s > xs->hi) s = xs->hi;
            x = x + s;
            xs->csx = fl->land_k && k == fl->land_k ? 0.0f : s;
            if (!xs->lost) xs->cx = x;
        }
    }
    if (xs->lost) return;
    /* pl_wall_ck (src/pl_main.c:298, src/pl_sub.c:1089-1120); wall_ng_timer and wall_wide_timer are 0 (x_setup), so
     * pl_wall_wide_ck does nothing (:1127-1128). */
    if (!m->preview_cam_x_ok) {
        x_lose(fl, k, "pl_wall_ck keeps the fighter within 285 of the camera's eye.x, and the camera's x is lost "
                      "(src/pl_main.c:298, src/pl_sub.c:1089-1120)");
        return;
    }
    {
        float x = xs->cx;
        int flag;
        rrv_wall_ck(m->preview_cam_eye_x, &x, &flag);
        xs->cx = x;
    }
    /* From loose_from on (a turn, the hovering stand or a landing pose with no end; air_end) the fighter's facing and
     * stance are not given: pl_turn_ck writes pl_dir (src/pl_act.c:553-565), and the stand or a crouch picks the
     * stance (src/pl_main.c:356-400). */
    if (xs->loose_from && k >= xs->loose_from) {
        xs->dir = -1;
        xs->stances = (1u << ST_STAND) | (1u << ST_CROUCH) | (1u << ST_AIR);
    }
    /* pl_push (src/pl_sub.c:589-641): the fall's stance and height (pl_land_ck sets STANCE_STAND on the landing frame,
     * src/pl_act.c:1061), or any. */
    {
        bool hit = false;
        if (xs->stances) {
            for (int st = 0; st <= ST_AIR && !hit; st++)
                if (xs->stances & (1u << st)) hit = push_may(m, xs, st, xs->cx, false, 0.0f);
        } else {
            bool has_y = k >= fl->f[0].set_from && k < fl->f[0].set_until && !shot_wrote(m, fl, 0, k);
            hit = push_may(m, xs, fl->land_k && k >= fl->land_k ? ST_STAND : ST_AIR, xs->cx, has_y, fl->cy);
        }
        if (hit)
            x_lose(fl, k, "pl_push may move the fighter: its push box meets the still opponent's (src/pl_sub.c:589-641), "
                          "not modelled");
    }
}

/* Before the tail's pass k: each field gets its value on that frame or is made unknown. A field a shot wrote since
 * the last frame (an effect that writes the fighter) is unknown from then on: the fighter's own code would react. */
void rr_tail_frame(RrMachine *m, RrTail *t, int32_t k)
{
    RrWork *f = m->fighter;
    if (t->fall.on) {
        fall_step(&t->fall, k);
        x_step(m, t, k);
    }
    for (size_t i = 0; i < t->n; i++) {
        RrTailField *fs = &t->f[i];
        if (fs->keep) continue;
        if (k > 0 && k <= fs->known_until && fs->set_last) {
            CalcVal cur;
            if (calc_set_has(f->poisoned, fs->s) || !calc_map_get(f->fields, fs->s, &cur) ||
                !routine_run_val_eq(cur, fs->last)) {
                fs->known_until = k;
                fs->why = fs->later_why = "a shot wrote it in the tail";
            }
        }
        if (k >= fs->known_from && k < fs->known_until) {
            int64_t v = fs->val;
            if (fs->switch_k > 0 && k >= fs->switch_k) v = fs->val_switch;
            if (fs->switch2_k > 0 && k >= fs->switch2_k) v = fs->val_switch2;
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
    fall_frame(m, &t->fall, k);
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
    if (!t->fall.on) return;
    for (size_t i = 0; i < 5; i++) {
        CalcSym s = t->fall.f[i].s;
        if (t->fall.f[i].had) calc_map_set(rrf_floats(m, f), s, t->fall.f[i].old);
        else calc_map_del(rrf_floats(m, f), s);
        if (t->fall.f[i].was_poisoned) calc_set_add(f->poisoned, s);
        else calc_set_discard(f->poisoned, s);
    }
}

/* The fighter fields the tail gives values: name i, or NULL past the last. */
const char *rr_tail_name(const RrTail *t, size_t i)
{
    if (i < t->n) return t->f[i].s;
    i -= t->n;
    return t->fall.on && i < 5 ? t->fall.f[i].s : NULL;
}

/* Why the fighter's field name is unknown on the tail's frame k, or NULL. */
const char *rr_tail_why(const RrTail *t, const char *name, int32_t k)
{
    for (size_t i = 0; i < t->n; i++) {
        const RrTailField *fs = &t->f[i];
        if (fs->keep || strcmp(fs->s, name) || (k >= fs->known_from && k < fs->known_until)) continue;
        if (k < fs->known_from) return fs->why;
        return k > 0 && fs->known_until > 0 && fs->later_why ? fs->later_why : fs->why;
    }
    for (size_t i = 0; t->fall.on && i < 5; i++)
        if (!strcmp(t->fall.f[i].s, name) && k >= t->fall.f[i].lose_from) return t->fall.f[i].why;
    return NULL;
}
