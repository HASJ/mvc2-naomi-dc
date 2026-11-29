/* dump_ct: the text dumps of code_timing, compared with the reference scripts in handoff/py/.
 *
 * The reader section (CT1) prints, for every src/<name>.c, what handoff/py/ct_reader_fmt.py prints; the line format is in the
 * header comment of lib/dump_ct.c. The formatters are public so that tests/test_code_timing_reader.c checks small inputs
 * with the same printer. */
#ifndef MVC2TOOLS_DUMP_CT_H
#define MVC2TOOLS_DUMP_CT_H

#include <stddef.h>

#include "code_timing.h"
#include "csrc.h"
#include "util.h"

/* What a reader dump went through (the reference script counts the same). */
typedef struct DumpCtCounts {
    size_t files, funcs, trees, refused, texts, evals;
} DumpCtCounts;
extern DumpCtCounts dump_ct_counts;

/* q(): a string in double quotes with \\ \" \n \t escaped and any other byte outside 0x20-0x7e as \xHH. */
void dump_ct_q(StrBuf *sb, const char *s);
/* The helper lines of one expression text ("text ..." and the lines under it), with the file's defines (SmapVal.i). */
void dump_ct_text(StrBuf *sb, const char *t, const StrMap *defs);
/* One routine as a file's dump prints it (from "fn" to "tables"), then "texts <n>" and the helper lines of its own
 * texts with defs. The caller clears code_timing's caches (code_timing_reader_caches_clear) before it frees fn. */
void dump_ct_func(StrBuf *sb, const CFunc *fn, const StrMap *defs);
/* The whole dump of one source file; raw is its text as Path.read_text gives it. */
void dump_ct_reader_file(StrBuf *sb, const char *name, const char *raw);
/* The defines of one header: "file", "defines raw", "defines stripped". */
void dump_ct_header_file(StrBuf *sb, const char *name, const char *raw);

/* ct_dump --section reader: writes <out>/reader/<stem>.txt for the src/<name>.c files from index lo to hi (hi excluded; a
 * negative hi is the end), and <out>/include/<stem>.txt for every include/<name>.h when headers is true. Returns the exit
 * status. */
int dump_ct_reader(const char *root, const char *out, long lo, long hi, int headers);

/* ---- the answers (CT2): the line format is in lib/dump_ct.c ---- */

/* The result lines ("= ...\n") of the five answers, shared by ct_dump, handoff/ct_replay.c and the tests. */
void dump_ct_init_step(StrBuf *sb, const CtInitStep *s);           /* init_step and effect_init_step */
void dump_ct_handover(StrBuf *sb, const char *kind);               /* handover_by_end */
void dump_ct_bumps(StrBuf *sb, int v);                             /* bumps_on_end */
void dump_ct_spawn(StrBuf *sb, CtStatus st, const CtSpawnFlag *f); /* spawn_flag; clears code_timing_err */
/* "log <q(name)> <q(text)>\n" for each unknown_log entry from index `from`. */
void dump_ct_log(StrBuf *sb, size_t from);
/* The answers dump of one src/<name>.c (an s_pl, shl or pls file) at path. calc_root_set must have been called. */
void dump_ct_answers_file(StrBuf *sb, const char *root, const char *name, const char *path);
/* ct_dump --section answers: writes <out>/answers/<stem>.txt for the s_pl*, shl* and pls* files of src/ from index lo
 * to hi of their sorted list (hi excluded; a negative hi is the end). Returns the exit status. */
int dump_ct_answers(const char *root, const char *out, long lo, long hi);

#endif
