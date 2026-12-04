/* routine_run_effects: the C port of tools/move_editor/routine_run_effects.py (stage 4.3c, FX).
 * Walks the work lists (CHAIN_PLS, CHAIN_PLS_ST, CHAIN_SHL, CHAIN_SHL_ST), runs spawned shot/effect files on the
 * routine_run machine, tracks shot box ticks, fighter HIT_RESET calls, and anchored effect hits. */
#ifndef MVC2TOOLS_ROUTINE_RUN_EFFECTS_H
#define MVC2TOOLS_ROUTINE_RUN_EFFECTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c_data.h"
#include "calc_core.h"
#include "routine_run.h"
#include "util.h"

/* ---- constants (include/hit_work.h, src/hit.c, include/pl_work.h) ---- */

#define RRX_W_SHL 1
#define RRX_W_SHL_ST 2
#define RRX_W_PLS 3
#define RRX_W_PLS_ST 4
#define RRX_W_DM 10

#define RRX_LIST_TOP 0
#define RRX_LIST_END 1
#define RRX_LIST_BEHIND 2
#define RRX_LIST_BEFORE 3

#define RRX_BOX_MASK 0x1FFF
#define RRX_CHAR_PART_LO 0xDC
#define RRX_CHAR_PART_HI 0x19C
#define RRX_MAX_ANCHOR_OFFSET 128.0

/* ---- effect work state (completes RrxWorkFx declared in routine_run.h) ---- */

struct RrxWorkFx {
    CalcSym stem;
    int kind;
    RrWork *before;
    RrWork *behind;
    /* A lost work stays in the game's list where the run no longer holds it: the neighbour link next to it is not known
     * (work_prev / work_next read as unknown), though the run's own links skip it. */
    bool before_unknown;
    bool behind_unknown;
    bool linked;
    bool hit_zero;
    bool in_hit_list;
    RrWork *own; /* EF_WK( ew )->work */
    int32_t track;           /* its index in RrxFx.tracks (preview only), -1 without one */
    int32_t off_screen_tick; /* the last pass its screen check answered 0; 0 before one */
    /* The dummy's contact (routine_run_dummy.c): once a pass has found one, the work's hit_flag is what src/hit.c:150-152
     * and the work's own writes made it (hit_val, known unless it was written a value the run does not hold); before
     * that it reads 0 as it always did in a preview. */
    bool contacted;
    bool hit_val_known;
    int8_t hit_val;
};

typedef VEC(RrWork *) RrxWorkVec;

/* ---- cached per-file analysis (_File) ---- */

typedef struct RrxFile {
    CalcSym stem;
    const StrMap *funcs;    /* name -> const CFunc * (owned by routine_run_shot_src) */
    const CalcSet *statics; /* static names (owned by routine_run_file_statics) */
    StrMap ltypes;          /* member -> ROUTINE_RUN_WIDTH */
    StrMap ftypes;          /* a Float member (or Float array) of the file's structs that no integer member shares the name of */
    StrMap vtypes;          /* a VEC3 member (not an array) of the file's structs that no other member shares the name of */
    StrMap ptypes;          /* an integer pointer member (`Sint16 *step_p ;`) that no other member shares the name of: its
                             * pointee type as bits, negative when unsigned */
    bool attacks;
    StrMap defines;         /* name -> int64_t */
    bool anchored;
    StrMap int_tables;      /* name -> CItem * */
    StrMap int_tables_pv;   /* a preview's view of int_tables (rrx_preview_tables): flat two-dimensional tables nested, and
                             * the pointer tables whose entries name such rows or tables */
    CalcSet *lw_macros;     /* SHLxx_yy_LW / PLSxx_yy_LW macros */
    char *stripped;         /* comment-stripped src/<stem>.c text */
} RrxFile;

/* ---- per-machine effects state (_Fx) ---- */

typedef struct RrxSpawned {
    int32_t tick;
    CalcSym stem;
    bool has_shot_type;
    int64_t shot_type;
    bool exact;
} RrxSpawned;

typedef struct RrxEffectHit {
    int32_t tick;
    RrOptInt atck_no;
    CalcSym stem;
} RrxEffectHit;

struct RrxFx {
    RrWork *top[RRX_W_DM + 1]; /* engine work-list indices */
    RrWork *end[RRX_W_DM + 1];
    bool hidden[RRX_W_DM + 1]; /* the list holds lost works only: the run holds none of its works, the game does */
    VEC(RrxSpawned) spawned;
    CalcSet *lost;
    /* "stem\x1fN" for each work of stem rrx_lose lost while the run held its sub_type N, "stem\x1f?" for one whose
     * sub_type it did not hold (rrx_refresh, routine_run_effects_own_index_writes) */
    CalcSet *lost_subs;
    CalcSym preview_released_line; /* sole Web Throw line has committed its terminal miss */
    bool has_lost_attack_tick;
    int32_t lost_attack_tick;
    bool has_box_tick;
    int32_t box_tick;
    bool box_in_freeze;
    RrHitRecVec resets;
    RrOptIntVec reset_attrs;
    VEC(RrxEffectHit) hits;
    bool contact;
    bool fx_stop;
    const RrxFile *cur_file;
    const CalcSet *base_foreign;
    const StrMap *base_consts;
    StrMap consts;  /* stem -> StrMap * (malloc'ed) */
    StrMap statics; /* stem -> CalcMap * (malloc'ed) */
    /* preview only: the shot tracks and the fighter's positions; rrx_result moves them into the result */
    RrShotTrackVec tracks;
    RrPosTickVec fighter_pos;
    CalcSym cur_set; /* the set routine rrx_on_spawn is running; NULL outside one */
    const struct RrTail *tail; /* rrx_shot_tail: the fighter's fields after the end call (routine_run_tail.c); NULL outside it */
    int32_t tail_k;            /* and the tail's frame */
    bool in_freeze;            /* rrx_after_fighter is stepping a hyper freeze frame (one not yet in freeze_ticks) */
    uint32_t nl_random_next;   /* rrx_preview_rand: the shots' copy of nlmath.c's nl_random_next */
    bool nl_random_lost;       /* branches joined after drawing it a different number of times */
    /* preview only, with RrRunOpts.preview_dummy (routine_run_dummy.c); rrx_result moves them into the result */
    RrDummy dummy;
    RrShotContactVec contacts;
    FdPlDatCharData *dummy_data; /* Ryu's data, loaded on the first test; owned by m->arena */
    bool dummy_data_tried;
};
typedef struct RrxFx RrxFx;

/* ---- public API (routine_run_effects.py) ---- */

/* Install FX's engine calls, pl_char_set/pl_char_set2 wrappers, and lifecycle hooks into h. */
void routine_run_effects_install(RrHooks *h);

/* _offsets(): PLAYER_WORK member -> byte offset (from include/pl_work.h comments). Cached for the process. */
const StrMap *routine_run_effects_offsets(void);
/* _hit_work_defines(): #define constants from include/hit_work.h. Cached for the process. */
const StrMap *routine_run_effects_hit_work_defines(void);
/* _file(stem): cached per-file metadata, or NULL if src/<stem>.c does not exist. */
const RrxFile *routine_run_effects_file(const char *stem);
/* anchored(text): whether a file's works stand at master->pos.x plus a bounded DOT_X offset. */
bool routine_run_effects_anchored(const char *text);
/* func_home(name): the effect file (src/shlXX_*.c or src/plsXX_*.c, XX the character of the name) that defines the
 * routine name and does not make it static, or NULL. Cached for the process. */
const RrxFile *routine_run_effects_func_home(const char *name);
/* const_writes(stem, member): unique integer constants written to `->member`, or NULL when any write is non-const
 * or stem is missing. Cached for the process. */
const IntVec *routine_run_effects_const_writes(const char *stem, const char *member);
/* own_index_writes(stem, member): every write the effect file makes to `->member` is to its element [ew->sub_type], and
 * the file sets sub_type only in its set functions and makes no work of its own kind. Cached for the process. */
bool routine_run_effects_own_index_writes(const char *stem, const char *member);
/* lw_writers(char_id, typed): fighter local-work member -> CalcSet * of writer stems. Cached for the process. With
 * typed, a write through a pointer the file declares only as another *_LOCAL_W type (shl06_01.c: SHL06_01_LOCAL_W *lw)
 * is that work's own local, not the fighter's, and does not count. */
const StrMap *routine_run_effects_lw_writers(int char_id, bool typed);

/* ---- internal helpers shared between routine_run_effects.c and routine_run_effects_walk.c ---- */

RrxFx *rrx_fx(RrMachine *m);
RrWork *rrx_work_new(RrMachine *m, CalcSym name, const RrxFile *f, int kind);
CalcVal rrx_efwk_new(RrMachine *m, RrWork *ew);
void rrx_sync_master(RrMachine *m);
void rrx_refresh(RrMachine *m, RrxFx *fx);
void rrx_lose(RrMachine *m, RrxFx *fx, RrWork *w, const char *why);
/* Closes w's open track (a no-op without one, or when it is closed already); why only for RR_SHOT_LOST. */
void rrx_track_close(RrMachine *m, RrxFx *fx, RrWork *w, RrShotEnd end, const char *why);
/* Records one pass (preview only): a tick for every linked work with an open track, and the fighter's
 * position when fighter is true. Reads no float a work does not already hold. */
void rrx_record_pass(RrMachine *m, RrxFx *fx, bool fighter);
RrStatus rrx_link(RrxFx *fx, RrWork *w, RrWork *base, int64_t mode);
void rrx_unlink(RrxFx *fx, RrWork *w);
void rrx_mark_lost_neighbours(RrxFx *fx, RrWork *w);
void rrx_alive(const RrxFx *fx, RrxWorkVec *out);
bool rrx_stopped(const RrMachine *m);
/* The shot tail (rrx_shot_tail) is running: the move's end call has passed and the fighter is not stepped. */
bool rrx_in_tail(const RrMachine *m);
/* Sys->game_timer0 as a preview's shot code reads it (src/sys_task.c:239-243 counts it once each frame of the game):
 * 0 on the move's first frame, plus every frame the game has run since (the passes, the hyper freeze frames the run
 * keeps in freeze_ticks, and the tail). The preview's chosen version (user ruling, 2026-12-03), not the only one. */
int64_t rrx_preview_clock(const RrMachine *m);
/* nlRand (fraction false) or nlRandom (true) as a preview's shot code draws it (routine_run_effects.c). */
RrStatus rrx_preview_rand(RrMachine *m, bool fraction, CalcVal *out);
RrStatus rrx_in_file_call(RrMachine *m, RrxFx *fx, const RrxFile *f, RrWork *work, CalcSym fn_name, const CalcVal *args,
                          size_t n, CalcVal *out);

RrStatus rrx_c_work_get(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out);
RrStatus rrx_c_work_free(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out);
RrStatus rrx_c_ef_wk(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out);
RrStatus rrx_c_char_part_copy(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out);
RrStatus rrx_c_char_anim_copy(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out);
RrStatus rrx_c_hit_work_set(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out);
RrStatus rrx_c_hit_reset(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out);
RrStatus rrx_preview_scr_in_ck(RrMachine *m, RrWork *work, CalcVal *out);
/* pls1c_05_box_ck( ew, pl ) (src/pls1c_05.c:405-425) from the fighter's frame data (routine_run_effects.c). */
RrStatus rrx_item_catch_ck(RrMachine *m, RrWork *ew, RrWork *pl, CalcVal *out);
RrStatus rrx_c_scr_in_x_ck(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out);
RrStatus rrx_c_scr_in_y_ck(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out);
/* get_2d_pos (src/o_sub1.c:63-92, src/scr.c:316-392): projects w->pos to the 640x480 screen when the preview holds the
 * camera and work position; returns false with *why_out naming what is missing otherwise. */
bool rrx_preview_project_2d(RrMachine *m, RrWork *w, bool need_x, bool need_y, float *sx_out, float *sy_out,
                            const char **why_out);
RrStatus rrx_wrap_set(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out);

RrStatus rrx_on_start(RrMachine *m);
RrStatus rrx_on_spawn(RrMachine *m, CalcSym name, const CalcVal *args, size_t n);
RrStatus rrx_after_fighter(RrMachine *m, int tick);
RrStatus rr_lunch_no_contact(RrMachine *m, RrWork *w);
RrStatus rr_camera_no_contact(RrMachine *m, RrWork *w);
void rrx_result(RrMachine *m, RrRoutineRun *res);

/* The tail (preview only): the passes after the fighter's move ended on which a shot is still alive. */
#define RRX_TAIL_LIMIT 600
/* Steps the shot works alone after the fighter's move ended at call t (calls t, t + 1, ... up to RRX_TAIL_LIMIT
 * passes), recording each pass in the shot tracks; a track still open after the last pass ends RR_SHOT_CUT. Does
 * nothing for a move with its own tail (Hyper Grav, Killer Bee Assault, Maximum Spider, the coil, Heal) or a throw or
 * combo model. Never fails the run, and leaves every other field of the run's result as it was. */
void rrx_shot_tail(RrMachine *m, int32_t t);

/* routine_run_dummy.c (preview only, RrRunOpts.preview_dummy) */
/* After the setup and the anchor: places the dummy in front of the fighter's start (RrxFx.dummy). */
void rrx_dummy_place(RrMachine *m, const RrRunOpts *opts);
/* One pass's hit check of the shot work w against the dummy; on a contact records it and tells the work (RrxFx.contacts). */
void rrx_dummy_test(RrMachine *m, RrxFx *fx, RrWork *w);
/* HIT_RESET on an effect work, and a write of its hit_flag, after a contact. */
void rrx_dummy_hit_reset(RrWork *w);
void rrx_dummy_hit_write(RrWork *w, CalcVal v);
/* Moves the dummy and the contacts into the run's result. */
void rrx_dummy_result(RrMachine *m, RrRoutineRun *res);

#endif
