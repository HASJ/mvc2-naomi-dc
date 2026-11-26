/* dump_rr: the text dumps of routine_run's model and expression reader (RR1), compared with handoff/py/rr_model_dump.py.
 * The line format is in the header comment of lib/dump_rr.c. The printers of one tree and one text are public so that
 * tests/test_routine_run_expr.c checks its cases with the same lines. */
#ifndef MVC2TOOLS_DUMP_RR_H
#define MVC2TOOLS_DUMP_RR_H

#include "routine_run.h"
#include "util.h"

/* The s-expression of one parse_expr tree. */
void dump_rr_tree(StrBuf *sb, const RrExpr *e);
/* The lines of one expression text ("text ..." and the lines under it). Clears routine_run_err. */
void dump_rr_text(StrBuf *sb, const char *t);
/* rr_dump --section model: <out>/model/global.txt and <out>/model/char/<cid>.txt for the ids lo to hi (both included).
 * calc_root_set must have been called. Returns the exit status. */
int dump_rr_model(const char *root, const char *out, int lo, int hi);
/* rr_dump --section expr: <out>/expr/<stem>.txt for the C files of src/ from index lo to hi of their sorted list (hi
 * excluded; a negative hi is the end). Returns the exit status. */
int dump_rr_expr(const char *root, const char *out, long lo, long hi);

/* ---- RR2: result printers and call-log replay (Part 9) ---- */

void dump_rr_q(StrBuf *sb, const char *s); /* json.dumps(s, ensure_ascii=True), or "none" for NULL */
void dump_rr_run(StrBuf *sb, bool ok, const RrRoutineRun *r);
void dump_rr_opt_str(StrBuf *sb, const char *s);
void dump_rr_reach(StrBuf *sb, const CalcSet *s);
void dump_rr_logs(StrBuf *sb, size_t from);
/* rr_dump --section replay: replays <root>/handoff/calc/<stage>/log_<cid>.txt for ids lo..hi and writes
 * <out>/char<cid>.txt (default out: <root>/handoff/out/calc/<stage>). */
int dump_rr_replay(const char *root, const char *stage, const char *log_dir, const char *out_dir, int lo, int hi);

#endif
