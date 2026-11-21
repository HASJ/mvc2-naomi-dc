/*
 * mvc2_training_api.h  Training mode bridge between Dreamcast game module and host
 */

#ifndef MVC2_TRAINING_API_H
#define MVC2_TRAINING_API_H

#define MVC2_TRAINING_OFF   0   /* not training mode's play scene */
#define MVC2_TRAINING_MODE  1   /* training mode: select, loading, intro, native pause */
#define MVC2_TRAINING_FIGHT 2   /* training fight live: tools may act */

#define MVC2_TRAINING_PLACE_CENTER 0
#define MVC2_TRAINING_PLACE_LEFT   1
#define MVC2_TRAINING_PLACE_RIGHT  2

#define MVC2_TR_MAX_BOXES 160

typedef enum MVC2_TR_BOX_KIND {
    MVC2_TR_BOX_HURT      = 0,  /* body_box0..3 */
    MVC2_TR_BOX_ATCK      = 1,  /* atck_box, positive atck_box2 */
    MVC2_TR_BOX_THROW     = 2,  /* negative atck_box2 (& BOX_MASK) */
    MVC2_TR_BOX_CATCH     = 3,  /* catch_box, positive catch_box2 */
    MVC2_TR_BOX_PUSH      = 4,  /* PUSH_BOX + pl_stance */
    MVC2_TR_BOX_PROJ_ATCK = 5,  /* W_SHL / W_SHL_ST / W_PLS / W_PLS_ST attack box */
    MVC2_TR_BOX_PROJ_HURT = 6   /* W_SHL / W_SHL_ST / W_PLS / W_PLS_ST body box */
} MVC2_TR_BOX_KIND;

typedef struct MVC2_TR_BOX {
    float x0, y0, x1, y1;    /* projected virtual 640x480 screen coordinates (extends into 16:9 wings) */
    unsigned char kind;      /* MVC2_TR_BOX_KIND */
    unsigned char side;      /* 0 = P1, 1 = P2 */
    unsigned char work_no;   /* 0..5 for fighters or projectile owner, 255 if unowned */
    unsigned char active;    /* non-zero if box is currently live in collision checks */
    unsigned short flags;    /* upper box type bits / metadata */
    unsigned short reserved;
} MVC2_TR_BOX;

typedef struct MVC2_TR_FIGHTER {
    unsigned char active_slot;       /* be_flag != 0 */
    unsigned char side;              /* 0 or 1 */
    unsigned char work_no;           /* 0..5 */
    unsigned char team_no;           /* 0 = point, 1 = assist 1, 2 = assist 2 */
    unsigned char char_no;           /* pl_type character id */
    signed char   dir;               /* pl_dir (1 = right, 0 = left) */
    unsigned char routine_0;
    unsigned char routine_1;
    unsigned char act_st;            /* N_* act state */
    unsigned char team_type;         /* N_CHANGE team move kind (8 = assist/tag) */
    unsigned char atck_no;
    unsigned char actionable;        /* point character can act freely right now */
    unsigned char in_hitstop;        /* hit_stop != 0 */
    unsigned char in_hitstun;        /* routine_1 == PL_DAMAGE || PL_CAUGHT */
    unsigned char in_blockstun;      /* N_GUARD / N_AIR_GUARD with guard_timer > 0 */
    unsigned char is_attacking;      /* in an attack / throw / assist-attack state */
    unsigned char has_atck_box;      /* active attack or throw box on fighter this frame */
    unsigned char has_proj_box;      /* active projectile/effect attack box owned by work_no */
    unsigned char gb_used;           /* ground bounce used in current combo (v0.5) */
    unsigned char wb_used;           /* wall bounce used in current combo (v0.5) */
    unsigned char active_tag_lockout;/* active-tag re-tag lockout active */
    unsigned char counter_tag_used;  /* counter-tag already spent this match */
    unsigned char cg_atck_flag;
    unsigned char dm_flag;
    short         vital;
    short         vital_red;
    short         vital_red_wait;    /* >0 while assist/partner cooldown runs */
    float         x, y;              /* stage coordinates */
} MVC2_TR_FIGHTER;

typedef struct MVC2_TR_SIDE {
    unsigned char point_work_no;     /* team_w[side][0]->work_no */
    unsigned char assist1_work_no;   /* team_w[side][1]->work_no */
    unsigned char assist2_work_no;   /* team_w[side][2]->work_no */
    unsigned char counter_tags_left; /* living partners with !counter_tag_used */
    unsigned char active_tag_pending;/* active-tag transition pending */
    unsigned char hyper_chain_cnt;
    unsigned char last_hit_chip;     /* 1 if last_hit_damage was chip */
    unsigned char reserved;
    short         combo_count;       /* vs_sys_work.combo_total[side] */
    short         combo_damage;      /* accumulated actual damage in current/last combo */
    short         last_hit_damage;   /* last single hit damage dealt */
    short         damage_scale_pct;  /* next-hit normal combo scaling % on opponent */
    short         gauge;             /* 0..144 within level */
    short         gauge_level;       /* 0..5 */
} MVC2_TR_SIDE;

typedef struct MVC2_TRAINING_SNAPSHOT {
    unsigned int  frame_counter;     /* Sys->game_timer0 */
    unsigned char vs_st;             /* vs_sys_work.vs_st (VS_FIGHT = 4) */
    unsigned char game_stop;         /* vs_sys_work.game_stop */
    unsigned char hyper_stop;        /* any fighter hyper_stop_flag or super freeze */
    unsigned char paused;            /* pause_work.pause_flag != 0 */
    MVC2_TR_SIDE  sides[2];
    MVC2_TR_FIGHTER fighters[6];     /* indexed by work_no (0..5) */
    int           box_count;
    MVC2_TR_BOX   boxes[MVC2_TR_MAX_BOXES];
} MVC2_TRAINING_SNAPSHOT;

typedef struct MVC2_TRAINING_POINTS {
    float x[2], y[2];               /* point character of side 0 and side 1 */
    float stage_left, stage_right;  /* scr_work.stage_left / stage_right */
    signed char dir[2];             /* each point character's pl_dir (1 = right) */
} MVC2_TRAINING_POINTS;

typedef struct MVC2_TRAINING_API {
    int  (*state)(void);                            /* MVC2_TRAINING_* */
    void (*get_points)(MVC2_TRAINING_POINTS* out);  /* zeros unless state() == FIGHT */
    void (*request_reset)(int place, int swap);     /* Task 2 */
    int  (*reset_pending)(void);                    /* Task 2 */
    int  (*music_stat)(void);                       /* the music stream's ADXT_STAT_* (3 = playing), -1 without one */
    unsigned (*music_starts)(void);                 /* songs started since boot: a reset must not add one */
    int  (*side_idle)(int side);                    /* the side's point character is free, on the ground, not attacking */
    /* the settings a canonical boot would lose (the options with the button config, and the training menu's when the
       game is in training mode), kept through it; get returns the bytes written (0 if cap is short), and set takes
       them back at the training select. Absent from a patch built before them: call only through a new program */
    int  (*get_settings)(unsigned char* out, int cap);
    void (*set_settings)(const unsigned char* in, int len);
    /* Read-only snapshot for training displays & replays (ABI 4). Returns 1 while a fight is live (vs_st == 4). */
    int  (*get_snapshot)(MVC2_TRAINING_SNAPSHOT* out);
} MVC2_TRAINING_API;

#endif
