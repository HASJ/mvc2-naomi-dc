/* The part-1 dump of move_catalog: the sweep (`reader_dump --section catalog1`) and the printers of the results of the part-1
 * functions (see dump_catalog1.c for the formats). The replay of the real calls is the scratch program handoff/catalog1_replay.c,
 * which calls the printers here so that the replay and the sweep write one format.
 *
 * Every printer appends the lines of one result (each ends in a newline). A printer for a function that can raise has a variant
 * for the raised case: dump_catalog1_put_raised. */
#ifndef MVC2TOOLS_DUMP_CATALOG1_H
#define MVC2TOOLS_DUMP_CATALOG1_H

#include "dump.h"
#include "move_catalog.h"
#include "util.h"

void dump_catalog1_put_str(StrBuf *sb, const char *s);                  /* = "s" */
void dump_catalog1_put_bool(StrBuf *sb, bool b);                       /* = T | F */
void dump_catalog1_put_optint(StrBuf *sb, bool has, int64_t v);        /* = none | n */
void dump_catalog1_put_names(StrBuf *sb, const StrList *l);            /* = ["a" ...] */
void dump_catalog1_put_raised(StrBuf *sb, const char *exc);            /* = raised Name */
void dump_catalog1_put_forms(StrBuf *sb, const McForms *f);            /* parse_forms */
void dump_catalog1_put_version_set(StrBuf *sb, const McVersionSet *s); /* _version_set */
void dump_catalog1_put_sp_table(StrBuf *sb, const McSpTable *t);       /* _parse_sp_table */
void dump_catalog1_put_command_infos(StrBuf *sb, const McCommandInfoVec *v);
void dump_catalog1_put_commands(StrBuf *sb, const McCommandMap *m, const McAlts *alts); /* alts NULL: none */
void dump_catalog1_put_twin(StrBuf *sb, const McCommand *c, const StrList *alts);
void dump_catalog1_put_entry_type(StrBuf *sb, bool has_type, int64_t type, const McLevelMap *lv);
void dump_catalog1_put_level_map(StrBuf *sb, const McLevelMap *lv);
void dump_catalog1_put_assist_start(StrBuf *sb, bool some, const McAssistStart *a);
void dump_catalog1_put_assist_air(StrBuf *sb, int air); /* MC_NONE, 0, 1 */
void dump_catalog1_put_start_routine_2(StrBuf *sb, const McOptMap *m);
void dump_catalog1_put_collected(StrBuf *sb, const McCollected *c);

#endif
