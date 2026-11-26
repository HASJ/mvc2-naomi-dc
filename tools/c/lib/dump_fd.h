/* dump_fd: the text dumps of frame_data (fd_dump). The line format is in the header comment of dump_fd.c. */
#ifndef MVC2TOOLS_DUMP_FD_H
#define MVC2TOOLS_DUMP_FD_H

#include "frame_data.h"
#include "util.h"

/* The lines of one PlDatCharData (the block put_data writes in handoff/py/fd_load_dump.py). root is the folder the
 * path line is written relative to. */
void dump_fd_data(StrBuf *o, const FdPlDatCharData *d, const char *root);
/* The load section: <out_dir>/load/charXX.txt for each character (all 59 when chars is NULL, else a comma list of hex
 * ids). Returns 0 on success. */
int dump_fd_load(const char *root, const char *out_dir, const char *chars);
/* The fail section: <out_dir>/fail/cases.txt, the failure cases read from the scratch root that
 * handoff/fd_fail_setup.sh makes. Returns 0 on success. */
int dump_fd_fail(const char *root, const char *out_dir);

#endif
