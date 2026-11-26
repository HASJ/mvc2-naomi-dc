/* dump_fd: the text dumps of frame_data (fd_dump). The line format is in the header comment of dump_fd.c. */
#ifndef MVC2TOOLS_DUMP_FD_H
#define MVC2TOOLS_DUMP_FD_H

#include "constants.h"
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

/* The fd1 section (Task FD1): <out_dir>/fd1/charXX.txt for each character (chars as for dump_fd_load). Returns 0 on
 * success. The line printers below write the parts of its lines (no line end); handoff/fd1_replay.c uses them too. */
int dump_fd1(const char *root, const char *out_dir, const char *chars);
/* The fd4 section (Task FD4): <out_dir>/fd4/charXX.txt, compute_move_timing on the sequences of fd1 (chars as for
 * dump_fd_load). Returns 0 on success. */
int dump_fd4(const char *root, const char *out_dir, const char *chars);
void dump_fd1_timing(StrBuf *o, const FdTiming *t);
void dump_fd1_adv(StrBuf *o, const FdAdvantage *a);
void dump_fd1_physics(StrBuf *o, const ConstMovePhysics *p);
void dump_fd1_assist(StrBuf *o, const FdAssistInfo *a);
void dump_fd1_timer(StrBuf *o, const FdTimerDuration *t);
void dump_fd1_site(StrBuf *o, const FdPersonalSite *s);
void dump_fd1_spans(StrBuf *o, const FdSpanVec *s);
void dump_fd1_list(StrBuf *o, const StrList *l); /* the items escaped, joined with | */
void dump_fd1_esc(StrBuf *o, const char *s);     /* the text escaped */

#endif
