/* The throw_states dump of the library: the sweep (`reader_dump --section throw`) and the printers of the results (see
 * dump_throw.c for the formats). The replay of the real calls is the scratch program handoff/throw_replay.c, which calls the
 * printers here so that the replay and the sweep write one format. */
#ifndef MVC2TOOLS_DUMP_THROW_H
#define MVC2TOOLS_DUMP_THROW_H

#include "dump.h"
#include "throw_states.h"
#include "util.h"

/* The result of one extract_throw_specs call: `specs N`, then a `spec` line and a `view` line for each. */
void dump_throw_put_specs(StrBuf *sb, const ThrowSpecVec *specs);
/* The result of one extract_chain_states call: one `chain` line. */
void dump_throw_put_chain(StrBuf *sb, const char *func, int64_t case_no, int64_t group, const ThrowAnimVec *res);

#endif
