/* dump_rrx: text dumps of routine_run_effects (FX), compared with handoff/py/rrx_dump.py and
 * handoff/py/calc_record.py --stage fx. */
#ifndef MVC2TOOLS_DUMP_RRX_H
#define MVC2TOOLS_DUMP_RRX_H

/* rrx_dump --section sweep: writes <out>/global.txt and <out>/char<cid>.txt for ids lo..hi.
 * calc_root_set must have been called. Returns exit status. */
int dump_rrx_sweep(const char *root, const char *out, int lo, int hi);

/* rrx_dump --section replay: replays <log_dir>/log_<cid>.txt for ids lo..hi under stage
 * ("fx", "core", "float", or "full") and writes <out_dir>/char<cid>.txt. */
int dump_rrx_replay(const char *root, const char *stage, const char *log_dir, const char *out_dir, int lo, int hi);

#endif
