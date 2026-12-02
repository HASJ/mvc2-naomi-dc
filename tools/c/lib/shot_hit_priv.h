/* shot_hit_priv.h: the helpers of shot_hit.c that shot_hit_reg.c (the `_RegInterp` half) uses. */
#ifndef MVC2TOOLS_SHOT_HIT_PRIV_H
#define MVC2TOOLS_SHOT_HIT_PRIV_H

#include "code_timing_priv.h"
#include "shot_hit.h"

/* The file's routines and tables, with each routine's text joined once. tables NULL is the Python's {}. */
typedef struct ShFuncs {
    const StrMap *funcs;
    const StrMap *tables;
    StrMap texts; /* name -> malloc'ed CFunc.text */
} ShFuncs;
void sh_funcs_init(ShFuncs *f, const StrMap *funcs, const StrMap *tables);
void sh_funcs_free(ShFuncs *f);
/* funcs[name].text; the name must be in funcs. */
const char *sh_text(ShFuncs *f, const char *name);

/* Sets of names: a StrMap whose values are 1. */
/* Whether a routine reachable from name through the calls of its definitions in idx names hit_work_set (no cache). */
bool sh_hit_work_set_search(const CtRepoIndex *idx, const char *name);
void sh_set_add(StrMap *s, const char *name);
bool sh_set_has(const StrMap *s, const char *name);
/* sorted(s), malloc'ed copies. */
StrList sh_set_sorted(const StrMap *s);

/* re.sub(r"\s+", "", s), malloc'ed. */
char *sh_norm(const char *s);

/* _family: false for None (a refusal of _work_entries is logged as "shot_family"); *family the set, *roots in order. */
bool sh_family(ShFuncs *f, const StrList *anchors, StrMap *family, StrList *roots);

/* _shot_names: name -> StrMap* (a set); free with sh_bound_free, also after a refusal. */
CtStatus sh_shot_names(ShFuncs *f, const StrMap *family, const StrList *roots, StrMap *bound);
void sh_bound_free(StrMap *bound);

/* _hit_defines(): name -> SmapVal.i, cached by code_timing_source_root(). */
const StrMap *sh_hit_defines(void);

/* A test's stand-ins for the Python tests' mocks. sh_test_set_readers_none(true): shot_hit_owner_stop and
 * shot_hit_register_lag give None, as with shot_owner_stop and shot_register_lag mocked to None. */
void sh_test_set_readers_none(bool on);
bool sh_test_readers_none(void);
/* sh_test_set_runs_hit_work_set(1): _RegInterp.runs_hit_work_set answers True for every routine, as mocked; 0 False;
 * -1 (the default) reads the index. */
void sh_test_set_runs_hit_work_set(int answer);

#endif
