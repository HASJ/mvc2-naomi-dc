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
} MVC2_TRAINING_API;

#endif
