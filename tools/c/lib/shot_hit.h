/* shot_hit: tools/move_editor/shot_hit.py, what a shot's routines (src/shlXX_YY.c) say about the advantage of the hit
 * it makes: whether the hit stop reaches the shot's owner (shot_hit_owner_stop), whether the shot's first call shows a
 * box the hit check cannot see yet (shot_hit_register_lag), the shot's own attack row (shot_hit_atck_no) and a shot work
 * that re-arms itself in place (shot_hit_rearm).
 *
 * The maps are those of code_timing.h: funcs name -> CFunc* (csrc_parse_functions), tables name -> CTable* or NULL for
 * None, consts name -> SmapVal.i or NULL for None. A refusal is logged in code_timing_unknown_log as the Python logs it.
 * `_RegInterp` is code_timing's path runner with the overrides of CtInterpHooks (code_timing_priv.h). */
#ifndef MVC2TOOLS_SHOT_HIT_H
#define MVC2TOOLS_SHOT_HIT_H

#include <stdbool.h>
#include <stdint.h>

#include "code_timing.h"
#include "csrc.h"
#include "util.h"

/* ShotHit: what compute_advantage takes from a shot's routines. A field that is not there leaves the model's answer. */
typedef struct ShotHit {
    int owner_stop; /* 1 True, 0 False, -1 None */
    bool has_lag;
    int64_t lag;
    bool has_rearm_hits;
    int64_t rearm_hits;
    bool has_rearm_period;
    int64_t rearm_period;
    bool rearm_pre_dec;
} ShotHit;
extern const ShotHit SHOT_HIT_NO_SHOT; /* NO_SHOT */

/* shot_family: false for None; *out the set, sorted (free with strlist_free). */
bool shot_hit_family(const StrMap *funcs, const StrList *anchors, const StrMap *tables, StrList *out);

/* shot_owner_stop: 1 True, 0 False, -1 None. */
int shot_hit_owner_stop(const StrMap *funcs, const StrList *anchors, const StrMap *tables);

/* boxed(group, anim): 1 True, 0 False, -1 None. */
typedef int (*ShotBoxed)(void *ctx, int64_t group, int64_t anim);

/* shot_register_lag: false for None. text is the file's stripped source (NULL for ""). */
bool shot_hit_register_lag(const StrMap *funcs, const StrList *anchors, ShotBoxed boxed, void *boxed_ctx, const StrMap *tables,
                           const StrMap *consts, const char *text, int64_t *out);

/* shot_atck_no: false for None. target and level NULL for None. */
bool shot_hit_atck_no(const StrMap *funcs, const StrList *anchors, const CtAnim *target, const int64_t *level, const StrMap *tables,
                      const StrMap *consts, const char *text, int64_t *out);

/* shot_rearm's (hits, period, pre_dec). */
typedef struct ShotRearm {
    int64_t hits, period;
    bool pre_dec;
} ShotRearm;
/* shot_rearm: CT_OK with *found (false for None) and *out, or the status of what the Python lets escape (a ValueError of
 * int(.., 0), an Unsupported of _call_sites) with code_timing_err set. aux_texts NULL for (). */
CtStatus shot_hit_rearm(const StrMap *funcs, const StrList *anchors, const StrMap *tables, const StrList *aux_texts, bool *found,
                        ShotRearm *out);

#endif
