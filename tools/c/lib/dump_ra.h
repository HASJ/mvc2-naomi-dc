/* dump_ra: the text lines ra_dump, the replay of the generator's calls and the tests print for rearm (the same lines
 * handoff/py/ra_dump.py and handoff/py/ra_record.py print from the Python).
 *
 * A re-arm is `<signal> <mask> <atck> <late> <line> <func> <values>`, atck `-` for None, `signal`, or the number, values
 * `-` for None or the numbers joined by `,`. A list is `[` the re-arms joined by `; ` `]`, or `None`. */
#ifndef MVC2TOOLS_DUMP_RA_H
#define MVC2TOOLS_DUMP_RA_H

#include <stdbool.h>
#include <stddef.h>

#include "rearm.h"
#include "util.h"

void dump_ra_rearm(StrBuf *sb, const Rearm *r);
void dump_ra_rearms(StrBuf *sb, bool ok, const RearmList *l); /* ok false: None */
/* `adv <blockstun> <hitstun> <on_block> <on_hit> <reaction>` with None for a missing value, or `None` */
void dump_ra_advantage(StrBuf *sb, bool ok, const FdAdvantage *a);
/* `hit <tick> <row> <atck> <atcks joined by ,>`, or `None` */
void dump_ra_last_hit(StrBuf *sb, bool ok, const RearmLastHit *h);
/* The lines rearm_unknown_log and code_timing_unknown_log got since the counts given, each `log <name>\t<text>` and
 * `ctlog <name>\t<text>` with a final newline. */
void dump_ra_logs(StrBuf *sb, size_t from_rearm, size_t from_ct);
/* The sweep of one character: normal_rearm and normal_prm_clear on every normal group (7 to 12), number (0 to 2) and
 * lever (lever_of on each subset of the four keys, the distinct values in order), written to <out>/<cid as %02x>.txt.
 * Returns the number of calls. */
size_t dump_ra_sweep(const char *root, const char *out_dir, int64_t char_id);

#endif
