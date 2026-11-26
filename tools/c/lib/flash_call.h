/* flash_call: the C port of tools/move_editor/flash_call.py, the routine call that starts a hyper's super freeze, read
 * from src/s_plXX.c (see the Python's module docstring for the three triggers and the shapes it refuses).
 *
 * It stands on code_timing (the statement trees, the path runner with a mark, init_step, handover_by_end) and csrc. A
 * refusal of the reader (an Unsupported, or a built-in error of code_timing's _REFUSALS) is logged in
 * code_timing_unknown_log under "flash_call", as the Python's `ct._refused("flash_call", e)` logs it, and gives None. */
#ifndef MVC2TOOLS_FLASH_CALL_H
#define MVC2TOOLS_FLASH_CALL_H

#include <stdbool.h>
#include <stdint.h>

#include "code_timing.h"
#include "csrc.h"
#include "util.h"

/* FLASH_ROUTINES: the routines that reach hyper_stop_set. */
#define FLASH_CALL_N_ROUTINES 6
extern const char *const FLASH_CALL_ROUTINES[FLASH_CALL_N_ROUTINES];

/* FlashCall. */
typedef struct FcCall {
    char *func;          /* the routine whose statement calls the flash routine */
    int64_t line;        /* that statement's file line */
    const char *trigger; /* "type", "end_same" or "end_next" (static strings) */
    CtAnim state;        /* the animation whose frame code or end triggers it */
    const char *flag;    /* "type": "type" or "prm"; "" otherwise (static strings) */
    int64_t mask;        /* "type": the bits the test reads; 0 for the field itself */
    bool has_value;      /* false: value None */
    int64_t value;       /* "type": the value of a `field == value` test */
} FcCall;
/* FlashCall.cite: "func:line", malloc'ed. */
char *flash_call_cite(const FcCall *f);
void flash_call_free(FcCall *f); /* NULL is accepted */

/* One entry of state_funcs: a state of the move (in the order the move plays them) and the routines that set it. */
typedef struct FcStateFuncs {
    CtAnim state;
    StrList funcs;
} FcStateFuncs;

/* why_none: the reason of the last None flash_call_find gave (the Python's one-element list); NULL while the list is
 * empty. Owned by the module. */
extern char *flash_call_why_none;
/* Empty why_none (the tests and the replays set the list back between runs). */
void flash_call_why_none_clear(void);

/* flash_call(funcs, state_funcs, tables, consts): funcs is name -> CFunc*, tables name -> CTable* or NULL for None,
 * consts name -> SmapVal.i or NULL. The states must be distinct (they are the keys of the Python's dict). NULL for None,
 * and flash_call_why_none is then the reason. A caller sets calc_root_set before (code_timing's answers read the repo
 * under it) and clears code_timing's caches before it frees the CFuncs. */
FcCall *flash_call_find(const StrMap *funcs, const FcStateFuncs *state_funcs, size_t n_states, const StrMap *tables,
                        const StrMap *consts);

#endif
