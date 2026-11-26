/* dump_rrf: the dumps of routine_run_float part A (FL), compared with handoff/py/rrf_dump.py. */
#ifndef MVC2TOOLS_DUMP_RRF_H
#define MVC2TOOLS_DUMP_RRF_H

/* Reads <cases>/global.txt and <cases>/<cid>.txt (written by the reference script) and writes <out>/global.txt and
 * <out>/char/<cid>.txt for the character ids lo to hi (both included). Returns the exit code. */
int dump_rrf(const char *root, const char *cases, const char *out, int lo, int hi);

/* FL part B: float_tables(m, fn) of every routine of src/s_pl<cid>.c into <out>/<cid>.txt (format in dump_rrf.c). */
int dump_rrf_tables(const char *root, const char *out, int lo, int hi);

#endif
