/* The walker dump of the library: the sweep (`reader_dump --section walk`) and the printers of the walker's output (see dump_walk.c
 * for the formats). The replay of the real calls is the scratch program handoff/walk_replay.c, which calls the printers here so that
 * the replay and the sweep write one format. */
#ifndef MVC2TOOLS_DUMP_WALK_H
#define MVC2TOOLS_DUMP_WALK_H

#include "csrc.h"
#include "dump.h"
#include "util.h"

/* A string as the dump writes it: in double quotes, with \ \" \n \r \t and \xNN escapes. */
void dump_walk_put_q(StrBuf *sb, const char *s);
/* A line set as `[n n ...]`. */
void dump_walk_put_lineset(StrBuf *sb, const CLineSet *s);
/* A list of names as `["a" "b" ...]`. */
void dump_walk_put_names(StrBuf *sb, const StrList *l);
/* The state block of a walker (the lines after `final`: vers, live, disp, assigned, unread, env, stance). */
void dump_walk_put_state(StrBuf *sb, const CWalker *w);
/* One walk of fn: the `W` line, then its events or `raised <Exception>`, then the `lf` line. has_base says whether base is given. */
void dump_walk_one(StrBuf *sb, CWalker *w, const CFunc *fn, const CVer *base, size_t nbase, bool has_base);

#endif
