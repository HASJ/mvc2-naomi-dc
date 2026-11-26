/* rearm: the C port of tools/move_editor/rearm.py. It reads a move's re-armed hits and their advantage.
 *
 * rearm.c holds the reader (`Rearm`, the sites, `_ShortCircuit` and `_Watch` as CtInterpHooks on code_timing's path
 * runner, `rearms_in`, `normal_rearm`, `normal_prm_clear`); rearm_hit.c holds `last_hit`, `advantage` and the three
 * notation helpers. rearm_run.c holds the routine-run hits, movement, guard push and advantage.
 *
 * The module keeps its own unknown_log (`rearm.unknown_log`), apart from code_timing's. A Python None is a false
 * return. */
#ifndef MVC2TOOLS_REARM_H
#define MVC2TOOLS_REARM_H

#include <stdbool.h>
#include <stdint.h>

#include "c_data.h"
#include "code_timing.h"
#include "frame_data.h"
#include "routine_run.h"
#include "shot_hit.h"
#include "util.h"

/* ---- unknown_log ---- */

extern CtLog rearm_unknown_log; /* (routine, why) of every answer that was None */
void rearm_log(const char *name, const char *text); /* append copies */
void rearm_log_clear(void);                        /* the tests' unknown_log.clear() */

/* ---- Rearm ---- */

typedef enum RearmSignal { REARM_TYPE, REARM_FLAG1, REARM_PRM, REARM_RIVAL } RearmSignal;
const char *rearm_signal_name(RearmSignal s); /* "type", "flag1", "prm", "rival" */

typedef enum RearmAtckKind {
    REARM_ATCK_NONE,  /* None: it leaves atck_no */
    REARM_ATCK_NO,    /* the int in atck */
    REARM_ATCK_SIGNAL /* "signal": atck_no = field */
} RearmAtckKind;

typedef struct Rearm {
    RearmSignal signal;
    int64_t mask;
    RearmAtckKind atck_kind;
    int64_t atck;
    int64_t late;
    int64_t line;
    const char *func; /* interned (calc_sym) */
    bool has_values;  /* false: values is None */
    size_t n_values;
    int64_t *values; /* malloc'ed, owned by the Rearm */
} Rearm;
typedef VEC(Rearm) RearmList;

void rearm_copy(Rearm *dst, const Rearm *src); /* a deep copy */
void rearm_free(Rearm *r);
void rearm_list_free(RearmList *l);

/* field_value(frame, signal) and Rearm.fires(frame). */
int64_t rearm_field_value(const CGFrame *fr, RearmSignal signal);
bool rearm_fires(const Rearm *r, const CGFrame *fr);

/* ---- NML_GROUPS, STANCE, KEYS ---- */

/* NML_GROUPS[group]: false when the group is not a key. */
bool rearm_nml_group(int64_t group, int64_t *stance, int64_t *pk, int64_t *atck_type);

/* ---- the reader ---- */

/* rearms_in(funcs, tables, consts, set_entry, move_entry, nml_group, nml_no, lever, prm_clears): funcs is name -> CFunc*,
 * tables name -> CTable* or NULL, consts name -> SmapVal.i or NULL. True with *out (sorted by func and line, [] when
 * none), false for None (rearm_unknown_log says why). The CFuncs must outlive code_timing's tree cache. */
bool rearm_rearms_in(const StrMap *funcs, const StrMap *tables, const StrMap *consts, const char *set_entry,
                     const char *move_entry, int64_t nml_group, int64_t nml_no, int64_t lever, bool prm_clears,
                     RearmList *out);
/* normal_rearm: root NULL is code_timing_source_root(). The source and its constants are cached by root and char_id
 * for the life of the program. */
bool rearm_normal_rearm(int64_t char_id, int64_t nml_group, int64_t nml_no, int64_t lever, const char *root,
                        bool prm_clears, RearmList *out);
/* A test override (the Python test's mock.patch of normal_rearm): NULL, the default, runs the real reader.
 * A test sets it and restores NULL; no program sets one. */
typedef bool (*RearmNormalRearmFn)(int64_t char_id, int64_t nml_group, int64_t nml_no, int64_t lever, const char *root,
                                   bool prm_clears, RearmList *out);
void rearm_set_normal_rearm_override(RearmNormalRearmFn fn);
/* The test normal_prm_clear makes on what normal_rearm(..., prm_clears=True) gave when it was not None (the tests mock
 * normal_rearm to reach it). */
bool rearm_prm_clear_of(const RearmList *got);
/* normal_prm_clear. */
bool rearm_normal_prm_clear(int64_t char_id, int64_t nml_group, int64_t nml_no, int64_t lever, const char *root);
/* _jatk_defines: name -> SmapVal.i; *out is initialised here (empty when the header cannot be read). */
void rearm_jatk_defines(const char *root, StrMap *out);
/* The tests' `mock.patch.object(rearm, "_jatk_defines", return_value={})` and `_SRC_CACHE.clear()`. */
void rearm_set_no_jatk(bool on);
void rearm_src_cache_clear(void);

/* ---- the last hit ---- */

typedef struct RearmLastHit {
    int64_t tick, row, atck;
    size_t n_atcks;
    int64_t *atcks; /* malloc'ed */
} RearmLastHit;
void rearm_last_hit_free(RearmLastHit *h);

/* last_hit: the four arrays hold n_frames, n_attacks, n_starts and n_ticks entries. False for None. */
bool rearm_last_hit(const CGFrame *frames, size_t n_frames, const bool *attacks, size_t n_attacks, const int64_t *starts,
                    size_t n_starts, const int64_t *ticks, size_t n_ticks, const Rearm *rearms, size_t n_rearms,
                    int64_t first_atck, RearmLastHit *out);

/* (nml_group, nml_no, lever) */
typedef struct RearmNml {
    int64_t group, no, lever;
} RearmNml;

/* advantage(data, states, timing, atck_no, ref_damage, nml): has_atck false is atck_no None, nml NULL is None. False for
 * None. */
bool rearm_advantage(const FdPlDatCharData *data, const FdState *states, size_t n_states, const FdTiming *timing,
                     bool has_atck, int64_t atck_no, const FdI64Map *ref_damage, const RearmNml *nml, FdAdvantage *out);

/* ---- the routine-run hits and advantage ---- */

/* False for None. Free the result vector with VEC_FREE. */
bool rearm_run_fighter_hits(const RrIntVec *active, const RrHitRecVec *resets, RrOptInt first_atck,
                            RrHitRecVec *out);
/* A test override (the Python test's mock.patch of run_fighter_hits): NULL, the default, runs the real reader.
 * A test sets it and restores NULL; no program sets one. */
typedef bool (*RearmRunFighterHitsFn)(const RrIntVec *active, const RrHitRecVec *resets, RrOptInt first_atck,
                                      RrHitRecVec *out);
void rearm_set_run_fighter_hits_override(RearmRunFighterHitsFn fn);
bool rearm_run_moves(const RrMovedVec *moved, int32_t first, int32_t last);
bool rearm_run_pushes_by_place(const RrHitRecVec *hits, const RrHitRecVec *resets, const RrOptIntVec *attrs);

/* run/timing/shot NULL and an unknown atck_no denote Python None. */
bool rearm_run_advantage(const FdPlDatCharData *data, const RrRoutineRun *run, const FdTiming *timing,
                         RrOptInt atck_no, const FdI64Map *ref_damage, const ShotHit *shot, FdAdvantage *out);
/* The vector owns its storage (VEC_FREE). Its hit rows are borrowed from data. */
typedef VEC(const HitData *) RearmHitRows;
RearmHitRows rearm_run_other_hits(const FdPlDatCharData *data, const RrRoutineRun *run, const FdTiming *timing,
                                 RrOptInt atck_no);
/* Test overrides (the Python test's mock.patch of run_advantage and run_other_hits): NULL, the default, runs the real
 * reader.
 * A test sets them and restores NULL; no program sets one. */
typedef bool (*RearmRunAdvantageFn)(const FdPlDatCharData *data, const RrRoutineRun *run, const FdTiming *timing,
                                    RrOptInt atck_no, const FdI64Map *ref_damage, const ShotHit *shot,
                                    FdAdvantage *out);
typedef RearmHitRows (*RearmRunOtherHitsFn)(const FdPlDatCharData *data, const RrRoutineRun *run,
                                            const FdTiming *timing, RrOptInt atck_no);
void rearm_set_run_advantage_override(RearmRunAdvantageFn fn);
void rearm_set_run_other_hits_override(RearmRunOtherHitsFn fn);

/* ---- the notation helpers ---- */

/* lever_of(nml_group, keys): keys holds KEY_* names (NULL is ()). */
int64_t rearm_lever_of(int64_t nml_group, const StrList *keys);
/* command_group(stance, pk): false for None. */
bool rearm_command_group(const char *stance, int64_t pk, int64_t *out);
/* command_nml(command): false for None. */
bool rearm_command_nml(const char *command, RearmNml *out);

#endif
