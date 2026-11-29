/* dump_sh: the text dump of shot_hit, compared with the reference script handoff/py/sh_sweep.py. The line format is in
 * the header comment of lib/dump_sh.c. The result printers are public so that handoff/sh_replay.c and
 * tests/test_shot_hit.c print the same lines. */
#ifndef MVC2TOOLS_DUMP_SH_H
#define MVC2TOOLS_DUMP_SH_H

#include <stdbool.h>
#include <stdint.h>

#include "shot_hit.h"
#include "util.h"

/* "= none" or "= <q(a,b,..)>" (shot_family, sorted). */
void dump_sh_family(StrBuf *sb, bool found, const StrList *family);
/* "= T", "= F" or "= none" (shot_owner_stop). */
void dump_sh_tri(StrBuf *sb, int v);
/* "= <n>" or "= none" (shot_register_lag, shot_atck_no). */
void dump_sh_int(StrBuf *sb, bool found, int64_t v);
/* "= <hits> <period> T|F", "= none", or "= raised ..." as dump_ct_spawn prints it (clears code_timing_err). */
void dump_sh_rearm(StrBuf *sb, CtStatus st, bool found, const ShotRearm *r);

/* The dump of one src/<name>.c (a shl or pls file) at path. calc_root_set must have been called. */
void dump_sh_file(StrBuf *sb, const char *root, const char *name, const char *path);
/* sh_dump: writes <out>/sweep/<stem>.txt for the src/shl*.c and pls*.c files from index lo to hi of their sorted list
 * (hi excluded; a negative hi is the end). Returns the exit status. */
int dump_sh_sweep(const char *root, const char *out, long lo, long hi);

#endif
