/* dump_fc: the text dump of flash_call, compared with handoff/py/fc_dump.py (the sweep) and with the replay of the
 * generator's calls. The line format is in the header comment of lib/dump_fc.c. */
#ifndef MVC2TOOLS_DUMP_FC_H
#define MVC2TOOLS_DUMP_FC_H

#include "flash_call.h"
#include "util.h"

/* The result line of one call: "= flash ..." for f, "= none why=<q>" (flash_call_why_none) for NULL. */
void dump_fc_result(StrBuf *sb, const FcCall *f);
/* The sweep dump of one src/s_pl*.c at path. calc_root_set must have been called. */
void dump_fc_file(StrBuf *sb, const char *root, const char *name, const char *path);
/* fc_dump: writes <out>/sweep/<stem>.txt for the src/s_pl*.c files from index lo to hi of their sorted list (hi
 * excluded; a negative hi is the end). Returns the exit status. */
int dump_fc_sweep(const char *root, const char *out, long lo, long hi);

#endif
