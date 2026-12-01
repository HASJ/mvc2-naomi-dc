/* routine_run_coil_jump: Ryu's own vertical jump, the airborne victim of
 * the Carbonadium Coil capture scenario (routine_run_coil.c). One call is
 * one of his pl_move_fight frames while he is free (PL_NORM): the take-off,
 * the rise and fall, the landing and the return to standing, from
 * src/pl_main.c, src/pl_act.c, src/pl_sub.c, src/pl_char.c, the row of
 * jump_spd_tbl (src/chrmove.c) and his animation rows. */
#ifndef MVC2TOOLS_ROUTINE_RUN_COIL_JUMP_H
#define MVC2TOOLS_ROUTINE_RUN_COIL_JUMP_H

#include <stdbool.h>
#include <stdint.h>

#include "frame_data.h"

/* act_st (pl_def.h) and pl_stance of the acts the jump passes through */
enum { RR_CJ_STAND = 0, RR_CJ_JUMP = 2, RR_CJ_JUMP_AIR = 3, RR_CJ_LAND = 4, RR_CJ_STANCE_STAND = 0, RR_CJ_STANCE_AIR = 2 };

typedef struct RrCoilJump {
    const FdPlDatCharData *d; /* Ryu's rows */
    int act, stance;
    int64_t cur;              /* his flat animation row; -1 while the idle loop's phase is not known */
    int ctr;                  /* cg_ctr of that row */
    float y, spd_y, acc_y;    /* pos.y - ground_y (ground_y is 0), spd.y, acc.y */
    float jump_spd, jump_acc; /* the take-off values of jump_spd_from (pl_sub.c:778-801) */
    int32_t frames;           /* frames run */
    int32_t start, land;      /* the frame (1-based) the jump started on and the one he landed on; 0 for none */
} RrCoilJump;

/* Ryu standing with his idle phase unknown. root is the source root that
 * holds src/chrmove.c. False with a static reason when the tables do not
 * describe a vertical jump this model runs. */
bool rr_coil_jump_init(RrCoilJump *j, const FdPlDatCharData *ryu, const char *root, const char **why);
/* One frame. up: the stick is held up this frame (pl_new_lvbt & KEY_UP),
 * with no other input. False with a static reason on a state the model
 * does not hold. */
bool rr_coil_jump_frame(RrCoilJump *j, bool up, const char **why);

#endif
