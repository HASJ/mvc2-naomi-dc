/*
 * training_dummy_rec.h  Part 4 Milestone 3: dummy recordings (8 slots), facing-normalized playback, triggers
 * with frame-1 reversal pre-buffering, and .mvc2d export / import.
 *
 * It plugs into training_dummy.c through TrainingDummyHook (registered by training_dummy_rec_init). The hook runs
 * once per live stepped fight frame, right before the frame's inputs are logged and the frame runs, so the P1 -> P2
 * controller swap of a recording and a playback's inputs reach the game on the very frame they are decided on.
 */

#ifndef MVC2_TRAINING_DUMMY_REC_H
#define MVC2_TRAINING_DUMMY_REC_H

#include <stddef.h>
#include <stdint.h>

#define TDREC_SLOTS        8       /* user-facing Slot 1..8 are 0..7 here */
#define TDREC_MAX_FRAMES   3600    /* 60 s at 60 fps */
#define TDREC_MAX_WEIGHT   10
#define TDREC_DIR          "recordings"
#define TDREC_EXT          ".mvc2d"

typedef enum TDRecState {
    TDREC_IDLE = 0,
    TDREC_RECORDING,
    TDREC_PLAYING
} TDRecState;

typedef enum TDRecMode {
    TDREC_MODE_ONCE = 0,    /* the active slot, one pass */
    TDREC_MODE_LOOP,        /* the active slot, again and again until stopped */
    TDREC_MODE_RANDOM,      /* uniform among the non-empty slots with weight > 0 (all non-empty if none has) */
    TDREC_MODE_WEIGHTED,    /* among the non-empty slots, in proportion to slot_weight[] */
    TDREC_MODE_COUNT
} TDRecMode;

typedef enum TDRecTiming {
    TDREC_TIMING_AS_RECORDED = 0,   /* every frame as recorded, the lead-in included */
    TDREC_TIMING_INSTANT,           /* the lead-in of neutral frames dropped; the gaps after the first input stay */
    TDREC_TIMING_COUNT
} TDRecTiming;

typedef enum TDRecTrigger {
    TDREC_TRIG_MANUAL = 0,
    TDREC_TRIG_ON_BLOCK,    /* the dummy's recovery from blockstun */
    TDREC_TRIG_ON_HIT,      /* from hitstun */
    TDREC_TRIG_ON_WAKEUP,   /* from knockdown (down and getting up) */
    TDREC_TRIG_ON_TECH,     /* from an air tech or a ground tech (roll) */
    TDREC_TRIG_COUNT
} TDRecTrigger;

typedef enum TDRecOpt {
    TDREC_OPT_SLOT = 0,
    TDREC_OPT_MODE,
    TDREC_OPT_TIMING,
    TDREC_OPT_TRIGGER,
    TDREC_OPT_COUNT
} TDRecOpt;

typedef struct TDRecConfig {
    int active_slot;                    /* 0..TDREC_SLOTS-1 */
    int game_status;                      /* TDRecMode */
    int timing;                         /* TDRecTiming */
    int trigger;                        /* TDRecTrigger */
    int slot_weight[TDREC_SLOTS];       /* 0..TDREC_MAX_WEIGHT, 1 by default */
} TDRecConfig;

extern TDRecConfig tdrec_cfg;

/* training_dummy_init / _shutdown call these: init loads the persisted config and registers the hook */
void training_dummy_rec_init(void);
void training_dummy_rec_shutdown(void);
/* drops a recording (kept as far as it went) and a playback; the hook's reset calls it too */
void training_dummy_rec_cancel(void);

/* ---- recording and playback ---- */
TDRecState training_dummy_rec_state(void);          /* IDLE after a session that isolates the dummy began */
int  training_dummy_rec_start(void);                /* record into the active slot (cleared): 1 when it began */
void training_dummy_rec_stop(void);                 /* ends a recording, or a playback */
int  training_dummy_rec_toggle_record(void);        /* start or stop; returns the new state */
int  training_dummy_rec_play(void);                 /* MANUAL playback by game_status: 1 when it began */
int  training_dummy_rec_toggle_play(void);          /* play, or stop a playback; returns the new state */
int  training_dummy_rec_playing_slot(void);         /* the slot being played or recorded, -1 when idle */
int  training_dummy_rec_cursor(void);               /* the frame index in the current pass or recording */
int  training_dummy_rec_play_len(void);             /* total frames in current playback pass, 0 when not playing */
int  training_dummy_rec_trigger_pending(void);      /* a trigger armed on a stun, its reversal not started yet */

/* ---- slots ---- */
int  training_dummy_rec_slot_frames(int slot);      /* 0 when empty or out of range */
int  training_dummy_rec_slot_empty(int slot);
void training_dummy_rec_slot_clear(int slot);
/* the normalized (facing right) frame of a slot, 0 outside it */
uint32_t training_dummy_rec_slot_frame(int slot, int index);
/* a slot filled from frames (normalized: JVS_RIGHT is forward); 1 on success, bounds and bits are checked */
int  training_dummy_rec_slot_set(int slot, const uint32_t* frames, int count);

/* ---- config ---- */
int         training_dummy_rec_get_opt(TDRecOpt opt);
void        training_dummy_rec_set_opt(TDRecOpt opt, int val);
void        training_dummy_rec_cycle_opt(TDRecOpt opt, int delta);
int         training_dummy_rec_opt_count(TDRecOpt opt);
const char* training_dummy_rec_opt_name(TDRecOpt opt);
const char* training_dummy_rec_opt_value_label(TDRecOpt opt, int val);
int         training_dummy_rec_get_weight(int slot);
void        training_dummy_rec_set_weight(int slot, int weight);
void        training_dummy_rec_cycle_weight(int slot, int delta);   /* wraps within 0..TDREC_MAX_WEIGHT */
const char* training_dummy_rec_slot_label(int slot);                /* "SLOT 1".."SLOT 8" */

/* ---- export / import (.mvc2d: magic, version, count, frames, checksum) ---- */
/* the path of a slot's file under dir (NULL: TDREC_DIR): dir/slot_1.mvc2d .. dir/slot_8.mvc2d; 1 when it fits */
int  training_dummy_rec_slot_path(int slot, const char* dir, char* out, size_t cap);
int  training_dummy_rec_export(int slot);                                   /* recordings/slot_N.mvc2d */
int  training_dummy_rec_import(int slot);
int  training_dummy_rec_export_to(int slot, const char* path);              /* an explicit file; its folder must exist */
int  training_dummy_rec_import_from(int slot, const char* path);            /* leaves the slot as it was on any error */

/* part of --dummy-check: the recordings, modes, facing, files and reversal timing, headless */
int training_dummy_rec_run_check_cli(void);

#endif
