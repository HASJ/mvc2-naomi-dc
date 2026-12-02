/* move_catalog_src: see move_catalog_src.h. Ported from tools/move_editor/move_catalog.py: _Defs, _parse_defs, _Src,
 * _load_src and _src_from_text. */
#include "move_catalog_src.h"

#include <stdio.h>
#include <string.h>

#include "constants.h"
#include "input_log.h"

/* ---- _Src ---- */

McSrc *move_catalog_src_from_text(const char *raw, const char *path)
{
    McSrc *src = util_xcalloc(1, sizeof *src);
    StrList outside;
    char *joined;
    size_t it = 0;
    const char *key;
    SmapVal val;
    src->path = util_xstrdup(path ? path : "<text>");
    src->stripped = csrc_strip_comments(raw);
    src->funcs = csrc_parse_functions(src->stripped);
    /* the tables outside any function (a function's own `static` tables are read when it is walked) */
    outside = util_py_split(src->stripped, "\n");
    while (smap_next(&src->funcs, &it, &key, &val)) {
        const CFunc *fn = val.p;
        for (size_t i = 0; i < fn->lines.n; i++) {
            int64_t ln = fn->lines.v[i].line;
            if (ln < 1 || (size_t)ln > outside.n) util_die("move_catalog_src: function %s has line %lld outside its file", fn->name, (long long)ln);
            free(outside.v[ln - 1]);
            outside.v[ln - 1] = util_xstrdup("");
        }
    }
    src->tables = csrc_parse_tables(src->stripped, raw);
    joined = strlist_join(&outside, "\n");
    src->int_tables = csrc_parse_int_tables(joined);
    free(joined);
    strlist_free(&outside);
    return src;
}

McSrc *move_catalog_src_load(const char *path)
{
    char *raw;
    McSrc *src;
    if (!util_file_exists(path)) return NULL;
    raw = util_read_text(path);
    if (!raw) util_die("cannot read %s", path);
    src = move_catalog_src_from_text(raw, path);
    free(raw);
    return src;
}

void move_catalog_src_free(McSrc *src)
{
    if (!src) return;
    csrc_funcs_free(&src->funcs);
    csrc_tables_free(&src->tables);
    csrc_int_tables_free(&src->int_tables);
    free(src->stripped);
    free(src->path);
    free(src);
}

/* ---- _Defs ---- */

static void row_set(McDefRowVec *rows, int64_t value, const char *sym, const char *cmt)
{
    McDefRow r;
    for (size_t i = 0; i < rows->n; i++) {
        if (rows->v[i].value == value) {
            free(rows->v[i].sym);
            free(rows->v[i].cmt);
            rows->v[i].sym = util_xstrdup(sym);
            rows->v[i].cmt = util_xstrdup(cmt);
            return;
        }
    }
    r.value = value;
    r.sym = util_xstrdup(sym);
    r.cmt = util_xstrdup(cmt);
    VEC_PUSH(rows, r);
}

const McDefRow *move_catalog_src_def_row(const McDefRowVec *rows, int64_t value)
{
    for (size_t i = 0; i < rows->n; i++)
        if (rows->v[i].value == value) return &rows->v[i];
    return NULL;
}

static void rows_free(McDefRowVec *rows)
{
    for (size_t i = 0; i < rows->n; i++) {
        free(rows->v[i].sym);
        free(rows->v[i].cmt);
    }
    VEC_FREE(rows);
}

void move_catalog_src_defs_free(McDefs *d)
{
    if (!d) return;
    smap_free(&d->values);
    smap_free(&d->pl_values);
    rows_free(&d->sp_by_value);
    rows_free(&d->at_by_value);
    free(d);
}

/* int(text, 0) of a number the pattern matched: a ValueError the Python lets escape stops the program. */
static int64_t py_int0(const char *text, const char *where)
{
    int64_t v;
    if (!util_py_int(text, 0, &v)) util_die("%s: int(%s, 0) raises ValueError", where, text);
    return v;
}

void move_catalog_src_note_defs(const char *root, int char_id)
{
    char name[64];
    snprintf(name, sizeof name, "include/pl%02x_def.h", char_id);
    input_log_note_join(root, name);
    input_log_note_join(root, "include/pl_def.h");
}

McDefs *move_catalog_src_parse_defs(const char *root, int char_id)
{
    McDefs *d = util_xcalloc(1, sizeof *d);
    char name[64];
    char *inc, *p, *q;
    smap_init(&d->values);
    smap_init(&d->pl_values);
    for (size_t i = 0; i < CONSTANTS_N_STANDARD_ATCK; i++)
        smap_set(&d->values, constants_standard_atck_names[i].name, smap_val_i(constants_standard_atck_names[i].id));
    for (size_t i = 0; i < CONSTANTS_N_ANIM_GROUPS; i++)
        smap_set(&d->values, constants_anim_groups[i].name, smap_val_i(constants_anim_groups[i].id));
    inc = util_path_join(root, "include");
    snprintf(name, sizeof name, "pl%02x_def.h", char_id);
    p = util_path_join(inc, name);
    if (util_file_exists(p)) {
        char *text = util_read_text(p);
        StrList lines;
        PyRe *re = pyre_cached("^\\s*#\\s*define\\s+(\\w+)\\s+(0x[0-9a-fA-F]+|\\d+)\\s*(?:/\\*(.*?)\\*/)?", 0);
        if (!text) util_die("cannot read %s", p);
        lines = util_py_splitlines(text, false);
        for (size_t i = 0; i < lines.n; i++) {
            PyReMatch *m = pyre_match(re, lines.v[i], 0, PYRE_END);
            char *sym, *num, *cmt_raw, *cmt;
            int64_t val;
            if (!m) continue;
            sym = pyre_m_group(m, 1);
            num = pyre_m_group(m, 2);
            cmt_raw = pyre_m_group(m, 3);
            cmt = util_py_strip(cmt_raw ? cmt_raw : "");
            val = py_int0(num, p);
            smap_set(&d->values, sym, smap_val_i(val));
            if (strstr(sym, "_sp_")) row_set(&d->sp_by_value, val, sym, cmt);
            else if (strstr(sym, "_at_")) row_set(&d->at_by_value, val, sym, cmt);
            free(sym);
            free(num);
            free(cmt_raw);
            free(cmt);
            pyre_match_free(m);
        }
        strlist_free(&lines);
        free(text);
    }
    /* keys / flags used by command arrays */
    smap_set(&d->values, "KEY_UP", smap_val_i(0x2000));
    smap_set(&d->values, "KEY_DOWN", smap_val_i(0x1000));
    smap_set(&d->values, "KEY_FORWARD", smap_val_i(0x0800));
    smap_set(&d->values, "KEY_BACK", smap_val_i(0x0400));
    q = util_path_join(inc, "pl_def.h");
    if (util_file_exists(q)) {
        char *text = util_read_text(q);
        StrList lines;
        PyRe *re = pyre_cached("^\\s*#\\s*define\\s+(\\w+)\\s+(0x[0-9a-fA-F]+|\\d+)\\b", 0);
        if (!text) util_die("cannot read %s", q);
        lines = util_py_splitlines(text, false);
        for (size_t i = 0; i < lines.n; i++) {
            PyReMatch *m = pyre_match(re, lines.v[i], 0, PYRE_END);
            char *sym, *num;
            if (!m) continue;
            sym = pyre_m_group(m, 1);
            num = pyre_m_group(m, 2);
            smap_set(&d->pl_values, sym, smap_val_i(py_int0(num, q)));
            free(sym);
            free(num);
            pyre_match_free(m);
        }
        strlist_free(&lines);
        free(text);
    }
    free(q);
    free(p);
    free(inc);
    return d;
}
