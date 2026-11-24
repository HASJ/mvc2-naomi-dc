/*
 * frame_meter.h  Reusable frame classification, multi-row timeline, and frame-data tracker
 *
 * Shared by Part 3 Frame Meter overlay and Part 5 headless frame-data measurement.
 */

#ifndef MVC2_FRAME_METER_H
#define MVC2_FRAME_METER_H

#include <stdint.h>
#include "mvc2_training_api.h"

#define FM_HISTORY 120
#define FM_MAX_VISIBLE_ROWS 6
#define FM_ASSIST_HOLD_FRAMES 120

typedef enum FM_CLASS {
    FM_NONE         = 0,
    FM_ACTIONABLE   = 1,
    FM_STARTUP      = 2,
    FM_ACTIVE       = 3,
    FM_ACTIVE_GAP   = 4,
    FM_RECOVERY     = 5,
    FM_HITSTUN      = 6,
    FM_BLOCKSTUN    = 7,
    FM_HITSTOP      = 8,
    FM_SUPER_FREEZE = 9,
    FM_LANDING      = 10 /* N_LAND after a jump or an air attack: the landing animation, until the fighter acts */
} FM_CLASS;

typedef struct FM_SLOT {
    unsigned char cls[FM_HISTORY]; /* ring buffer indexed via head */
    int           head;            /* next write index [0..FM_HISTORY-1] */
    int           count;           /* total stored frames up to FM_HISTORY */

    int           in_move;
    unsigned char move_act_st;
    unsigned char move_atck_no;
    unsigned char move_team_type;
    unsigned char saw_active;
    unsigned char saw_proj;
    int           cur_startup;
    int           cur_active_hits;
    int           cur_active_span;
    int           cur_gap_pending;

    int           last_startup;    /* SF convention: hits on frame N (>=1) */
    int           last_active;     /* active span (includes multi-hit gaps) */
    int           last_active_hits;/* count of active hitbox frames in last move */
    int           last_recovery;   /* recovery frames after last active frame */
    int           has_move_data;   /* 1 once any active attack frame was recorded */

    int           visible_ttl;     /* >0 while an assist row stays visible after leaving screen */
    unsigned char side;
    unsigned char team_no;         /* 0 point, 1 assist 1, 2 assist 2 */
    unsigned char char_no;
    unsigned char active_slot;
} FM_SLOT;

typedef struct FM_ADV_STATE {
    int           active;
    int           att_side;
    int           count;
    int           att_finished;
    int           def_finished;
    unsigned char prev_def_stun[2];
} FM_ADV_STATE;

typedef struct FM_STATE {
    int           initialized;
    unsigned int  last_frame_counter;
    int           idle;            /* the last frame was not recorded (every fighter free): the next recorded one starts fresh */
    FM_SLOT       slots[6];        /* indexed by fixed character work_no (0..5) */
    FM_ADV_STATE  adv;
    int           last_advantage[2];
    int           has_advantage[2];
    int           cur_advantage[2];
    int           has_cur_advantage[2];
} FM_STATE;

typedef struct FM_ROW_REF {
    int           work_no;         /* 0..5 */
    unsigned char side;            /* 0 or 1 */
    unsigned char role;            /* 0 = Point, 1 = Assist 1, 2 = Assist 2 */
} FM_ROW_REF;

void fm_init(FM_STATE* fm);
void fm_reset(FM_STATE* fm);
void fm_step(FM_STATE* fm, const MVC2_TRAINING_SNAPSHOT* snap);

/* Returns up to FM_MAX_VISIBLE_ROWS rows (both point rows + up to 2 active/recent assist rows per side). */
int  fm_visible_rows(const FM_STATE* fm, const MVC2_TRAINING_SNAPSHOT* snap,
                     FM_ROW_REF* out_rows, int max_rows);

/* Reads cell index i (0 = oldest of the requested window of `window_len` frames, window_len-1 = newest). */
FM_CLASS fm_slot_cell_at(const FM_SLOT* slot, int window_len, int i);

/* Unit checks called by --display-check. Returns 0 on pass. */
int fm_run_check_cli(void);

#endif
