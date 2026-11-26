/* The part-2 dump of move_catalog: the whole catalog of each character (`reader_dump --section catalog2`) and the printers of a
 * catalog and of its parts, which the scratch replay of the recorded part-2 calls (handoff/catalog2_replay.c) shares. See
 * dump_catalog2.c for the formats. Every printer appends whole lines, each ending in a newline. */
#ifndef MVC2TOOLS_DUMP_CATALOG2_H
#define MVC2TOOLS_DUMP_CATALOG2_H

#include "dump.h"
#include "move_catalog.h"
#include "util.h"

void dump_catalog2_put_state(StrBuf *sb, const char *indent, const McState *s);
void dump_catalog2_put_hit(StrBuf *sb, const char *indent, const McHit *h);
void dump_catalog2_put_move(StrBuf *sb, const McMove *m);
void dump_catalog2_put_forms(StrBuf *sb, const McForms *f);
void dump_catalog2_put_catalog(StrBuf *sb, const McCatalog *c);

#endif
