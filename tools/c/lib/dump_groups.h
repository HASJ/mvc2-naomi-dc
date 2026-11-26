/* The dump of state_groups (`reader_dump --section groups`) and the printers of its tree, which the scratch replay of the recorded
 * builder calls (handoff/groups_replay.c) shares. See dump_groups.c for the formats. Every printer appends whole lines, each ending in a
 * newline. */
#ifndef MVC2TOOLS_DUMP_GROUPS_H
#define MVC2TOOLS_DUMP_GROUPS_H

#include "dump.h"
#include "state_groups.h"
#include "util.h"

void dump_groups_put_item(StrBuf *sb, const char *indent, const SgItem *it); /* NULL prints `none` */
void dump_groups_put_entry(StrBuf *sb, const char *indent, const SgEntry *e);
void dump_groups_put_tree(StrBuf *sb, const SgTree *t);
/* `acts0` is the first action of the list the rows point into: a row's action prints as its index there. */
void dump_groups_put_row(StrBuf *sb, const SgActionRow *r, const ActionEntry *acts0);

#endif
