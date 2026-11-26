/* routine_run_priv: the private names of routine_run that another file of the module reads (Part 8, rule 3). The dump
 * (lib/dump_rr.c) reads some of them too, as lib/dump_ct.c reads code_timing_priv.h. */
#ifndef MVC2TOOLS_ROUTINE_RUN_PRIV_H
#define MVC2TOOLS_ROUTINE_RUN_PRIV_H

#include "csrc.h"
#include "pyre.h"
#include "routine_run.h"

/* ---- routine_run_fields.c ---- */

/* _header_types(name): member name -> ROUTINE_RUN_WIDTH of include/<name>, cached for the process ({} for a missing
 * file). */
const StrMap *rr_header_types(const char *name);
PyRe *rr_member_re(void);
PyRe *rr_ident_call_re(void); /* _IDENT_CALL_RE */
/* _reach(funcs, name, memo): memo is name -> CalcSet * (owned by the memo; free them with rr_reach_memo_free). */
const CalcSet *rr_reach(const StrMap *funcs, const char *name, StrMap *memo);
void rr_reach_memo_free(StrMap *memo);
/* _line_guards(fn, ln, text) and _on_hit(guards). */
CGuards rr_line_guards(const CFunc *fn, int64_t ln, const char *text);
bool rr_on_hit(const CGuards *guards);
/* _pure(node). */
bool rr_pure(const RrExpr *n);

/* ---- routine_run_expr.c ---- */

PyRe *rr_local_w_re(void);
PyRe *rr_lw_macro_re(void);
PyRe *rr_spawn_re(void);
PyRe *rr_decl_re(void);
/* _pure_expr(n). Unlike _pure it does not look into the items of a comma or the arguments of a call (a list is not a
 * tuple in the Python). */
bool rr_pure_expr(const RrExpr *n);

#endif
