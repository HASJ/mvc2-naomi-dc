/* routine_run_victim: shared native-Ryu victim state, DAT/grip loaders, work field helpers, animation stepping,
 * wall check, camera follow, knockback/buttobi physics and capture helpers shared by the four move-preview models
 * (routine_run_grav, routine_run_bee, routine_run_maximum, routine_run_coil / routine_run_coil_jump). */
#ifndef MVC2TOOLS_ROUTINE_RUN_VICTIM_H
#define MVC2TOOLS_ROUTINE_RUN_VICTIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "frame_data.h"
#include "routine_run.h"

#define RR_VICTIM_DOT_X 1.6666666f
#define RR_VICTIM_DOT_Y 2.142857f

enum {
    RRV_PL_NORM = 0,
    RRV_PL_CATCH = 1,
    RRV_PL_CAUGHT = 2,
    RRV_PL_DAMAGE = 3
};

enum {
    RRV_ST_STAND = 0,
    RRV_ST_CROUCH = 1,
    RRV_ST_AIR = 2,
    RRV_ST_DOWN = 3
};

enum {
    RRV_WALL_RIGHT = 1,
    RRV_WALL_LEFT = 2
};

enum {
    RRV_IDLE_CONST_BOX = 1u << 0,
    RRV_IDLE_LOOP_BACK = 1u << 1,
    RRV_IDLE_ALIAS_05 = 1u << 2,
    RRV_IDLE_NO_NEG_PRM = 1u << 3,
    RRV_IDLE_CHECK_BOX_BOUNDS = 1u << 4
};

typedef struct RrVictim {
    RrWork *work;
    FdPlDatCharData *data; /* Ryu's collision/animation data, owned by m->arena */
    size_t idle_first;
    size_t idle_last;
    int64_t idle_box;
    /* Native kinematics and fighter state (used by bee & maximum, synced into work) */
    float x, y, spx, spy, acx, acy;
    int r1, r2, stance, hit_stop, pl_dir, disp_dir, dm_flag, wall_flag, vital;
    int32_t row;
    int ctr;
    bool anim_end;
    /* Knock-back / damage state (used by bee & maximum) */
    float back_x, back_y, blow_spd, blow_acc;
    int timer0, timer1, wall_hit, dm_dir, dm_lv, dm_kind, dm_type;
    int64_t pow_tbl[16], back_tbl[16], wdiff_tbl[16], weight_f, weight_r;
    /* Capture and grip table (used by grav & bee; coil passes its own grip pointer) */
    int catch_type, atck_no, grip_old;
    uint8_t grips[1024]; /* attacker's PLxx_DAT parts[3]: 128 eight-byte CATCH_POS records for Ryu */
} RrVictim;

typedef struct RrVictimGrip {
    int lo;
    float dx;        /* (float)gx * RR_VICTIM_DOT_X */
    float vx, vy;    /* victim position before wall check */
    int64_t disp_dir; /* (p[5] & 1) ^ catcher_dir */
    uint8_t char_no; /* p[4] */
} RrVictimGrip;

/* ---- Work field helpers ---- */

bool rrv_get_int(const RrWork *w, const char *name, int64_t *out);
bool rrv_get_int_dflt(const RrWork *w, const char *name, int64_t *out);
bool rrv_get_int_zero(const RrWork *w, const char *name, int64_t *out);
void rrv_put_int(RrWork *w, const char *name, int64_t v);
void rrv_put_work(RrWork *w, const char *name, RrWork *x);
bool rrv_get_work(const RrWork *w, const char *name, RrWork **out);
bool rrv_get_float(RrMachine *m, RrWork *w, const char *name, float *out);
void rrv_poison(RrWork *w, const char *name);

/* ---- Ryu DAT, idle loop, grip table and knock-back tables ---- */

/* Loads Ryu (char 0) from calc_root() into m->arena and stores it in v->data. */
RrStatus rrv_load_ryu(RrMachine *m, RrVictim *v, const char *missing);

typedef enum {
    RRV_IDLE_OK, RRV_IDLE_MISSING, RRV_IDLE_ALIAS, RRV_IDLE_COLLISION, RRV_IDLE_UNBOUNDED, RRV_IDLE_BOX
} RrVictimIdleResult;

/* Validates Ryu's standing animation 0:0 according to RRV_IDLE_* flags and populates idle_first/idle_last/idle_box/row/ctr. */
RrVictimIdleResult rrv_idle_bounds(RrVictim *v, unsigned flags);
RrStatus rrv_check_idle_loop(RrVictim *v, unsigned flags, const char *tag);

/* Loads PLxx_DAT.BIN parts[3] (128 x 8-byte grip records for Ryu) into v->grips. */
RrStatus rrv_load_grips(RrVictim *v, int char_id, const char *tag);

/* Loads dm_pow_tbl and back_spd_tbl (and optionally weight_diff_tbl / weight_tbl) from src/chrdef.c. */
RrStatus rrv_load_dm_tables(RrMachine *m, RrVictim *v, int attacker_char_id, bool with_weights, const char *tag);

/* Sets pos.x, pos.y=0, ground_y=0, scale.x=1, scale.y=1. */
RrStatus rrv_place_work(RrMachine *m, RrWork *w, float x);

/* Publishes the animation row and common integer fields to the victim work. */
void rrv_sync_fields(const RrVictim *v);

/* ---- Animation stepping (pl_char_set / pl_char_move) ---- */

typedef enum { RRV_ANIM_OK, RRV_ANIM_NO_LOOP, RRV_ANIM_OUT_OF_BOUNDS } RrVictimAnimResult;

/* Advances from a valid DAT row. Reports END on the row being left. */
RrVictimAnimResult rrv_anim_next(const FdPlDatCharData *d, int64_t row, int64_t *next, bool *ended);

/* ---- Camera (src/scr.c) ---- */

void rrv_cam_x_limit(float *goal_x);
float rrv_cam_x_normal_goal(float p1, float p2, float goal);
void rrv_cam_x_normal(float p1, float p2, float *goal_x, float *eye_x);
void rrv_cam_x_step(float goal, float spd, float *goal_x, float *eye_x);
void rrv_cam_y_follow(float top, bool has_top, float *goal_y_out, float *eye_y);

/* ---- Wall check (src/pl_sub.c:1089-1120) ---- */

void rrv_wall_ck(float eye_x, float *x, int *wall_flag);

/* ---- Damage, hit-stop shake and knock-back (src/pl_dmg.c, src/pl_dm.c, src/pl_act.c) ---- */

void rrv_hit_stop_step(RrVictim *v);
void rrv_set_hit_target(RrWork *attacker, RrWork *victim);
void rrv_set_blow_hit(RrVictim *v, const HitData *hit, float attacker_x);
void rrv_dm_spd_get(const RrVictim *v, int dir, int no, float *sx, float *sy);
void rrv_blow_spd_init(RrVictim *v, int no);
void rrv_buttobi_start(RrVictim *v);
void rrv_blow_spd_step(RrVictim *v);
void rrv_blow_move(RrVictim *v);
int rrv_dm_hit_animation(const RrVictim *v, int low_mask, bool check_crouch);

/* ---- Capture helpers (src/pl_act.c, src/pl_dm.c) ---- */

void rrv_ef_catch_set_base(RrWork *owner, RrWork *ef, RrWork *victim, bool has_no, int64_t no);
bool rrv_grip_decode(const uint8_t grips[1024], int64_t grip_raw, int64_t catcher_dir, float catcher_x, float catcher_y,
                     RrVictimGrip *out);

#endif
