/* move_catalog_src: the source-loading helpers of tools/move_editor/move_catalog.py that the walker's replay and tests need
 * (`_Src`, `_load_src`, `_src_from_text`, `_Defs`, `_parse_defs`). They are the first part of the later move_catalog port.
 *
 * `_load_src` here has no cache: the Python caches by path and modification time, which only saves work. */
#ifndef MVC2TOOLS_MOVE_CATALOG_SRC_H
#define MVC2TOOLS_MOVE_CATALOG_SRC_H

#include <stdbool.h>
#include <stdint.h>

#include "csrc.h"
#include "util.h"

/* _Src: a source file read for the catalog. */
typedef struct {
    char *path;
    char *stripped;
    StrMap funcs;       /* name -> CFunc* */
    StrMap tables;      /* name -> CTable* */
    StrMap int_tables;  /* name -> CItem*: the integer tables outside any function */
} McSrc;

/* _src_from_text(raw, path): `raw` is the text as Path.read_text gives it; `path` may be NULL for "<text>". */
McSrc *move_catalog_src_from_text(const char *raw, const char *path);
/* _load_src(path) without the cache: NULL when the file does not exist. */
McSrc *move_catalog_src_load(const char *path);
void move_catalog_src_free(McSrc *src);

/* One entry of `sp_by_value` or `at_by_value`: value -> (symbol, comment). */
typedef struct {
    int64_t value;
    char *sym;
    char *cmt;
} McDefRow;
typedef VEC(McDefRow) McDefRowVec;

/* _Defs. */
typedef struct {
    StrMap values;           /* name -> SmapVal.i, in the Python dict's order */
    McDefRowVec sp_by_value; /* in the Python dict's order; a repeated value keeps its place with the later symbol */
    McDefRowVec at_by_value;
    StrMap pl_values;        /* the constants of include/pl_def.h */
} McDefs;

/* _parse_defs(root, char_id). Stops the program (as an uncaught ValueError does) on a number the Python's int(x, 0) refuses. */
McDefs *move_catalog_src_parse_defs(const char *root, int char_id);
/* Notes to the input log the files move_catalog_src_parse_defs reads, for a cache of its result that hits. */
void move_catalog_src_note_defs(const char *root, int char_id);
void move_catalog_src_defs_free(McDefs *d);
/* sp_by_value.get(value) or at_by_value.get(value): NULL when absent. */
const McDefRow *move_catalog_src_def_row(const McDefRowVec *rows, int64_t value);

#endif
