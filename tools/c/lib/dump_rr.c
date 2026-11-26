/* dump_rr: the model and expression dumps of routine_run (RR1), compared with handoff/py/rr_model_dump.py.
 *
 * A name list prints as "<label> <n>", then, when n > 0, "  " and the names sorted and joined by " ".
 *
 * model/global.txt:
 *   header pl_work.h <n>, then "  <field> <bits> s|u" per member (_header_types, in its order)
 *   engine_defs <n>, then "  <NAME> <q(text)>" per define (engine_defs, in its order)
 *
 * model/char/<cid>.txt, for the character's file src/s_pl<cid>.c:
 *   char <cid>
 *   header pl<cid>_def.h <n> ...       as above
 *   foreign, statics, tlocal           name lists: foreign_lw_writes(cid), file_statics, tlocal_statics of s_pl<cid>
 *   src missing                        (and nothing more) where the file is missing
 *   defines <n> ...                    file_defines of the stripped text, as engine_defs
 *   funcs <n>
 *   fw <func> <n> ...                  field_writes of each routine's text, a name list, in the file's order
 *   main <n> ...                       main_routine_writes(funcs, "pl<cid>_main"), a name list
 *   reach <n>                          then per name, "  <name> <n>" and its reach_of as a name list: every routine whose
 *                                      _local_tables is not empty, then every entry of those tables that is a routine of
 *                                      the file, each name once
 *   spawns <n>                         the stems of the shot files the file makes: the _IDENT_CALL_RE names that are not
 *                                      routines of the file and match _SPAWN_RE, cut to `(shl|pls)XX_YY`, sorted; per stem
 *   shot <stem> type_of <v|None>       shot_type_of(stem, [10, .., 17])
 *   writes <stem> <t|None> <n>         _shot_writes(stem, t) for t None, 0 to 7, then "  <field> <stem.c:line ...>" per
 *                                      field in its order
 *
 * expr/<stem>.txt, for one src file:
 *   file <name>
 *   texts <n>                          the distinct texts of the file's code_timing trees, in the order first seen (each
 *                                      node's text, its pieces at a top-level ";", and the last part of _split_assign of
 *                                      the text and of each piece: the texts of CT1's reader dump); per text:
 *   text <q(t)>
 *    pe <tree> | pe refused <q(why)> | pe raised ValueError <q(msg)>      parse_expr
 *    pure <0|1> <0|1>                  _pure and _pure_expr of the tree (only with a tree)
 *    fl <0|1>                          _is_float_text
 *    sc [<q>, ...]                     _split_commas
 *    decl <q(type)> <q(rest)> | decl - _DECL_RE.match
 * A tree prints as an s-expression: (num 5), (flt "1.0f"), (str), (id "x"), (mem <e> "a.b"), (idx <e> <i>),
 * (un|pre|post "<op>" <e>), (bin|assign "<op>" <l> <r>), (tern <c> <x> <y>), (cast ["w" ...] <e>), (comma [<e> ...]),
 * (addr|deref <e>), (call <f> [<arg> ...]). Every line ends with "\n". */
#include "dump_rr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "code_timing.h"
#include "code_timing_priv.h"
#include "csrc.h"
#include "dump_ct.h"
#include "move_catalog_src.h"
#include "routine_run_priv.h"

static int cmp_str(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

static void names_block(StrBuf *sb, const char *label, const CalcSet *s)
{
    size_t it = 0, n = 0;
    CalcSym k;
    const char **v = util_xmalloc((calc_set_len(s) + 1) * sizeof *v);
    while (calc_set_next(s, &it, &k)) v[n++] = k;
    qsort(v, n, sizeof *v, cmp_str);
    sb_printf(sb, "%s %zu\n", label, n);
    if (n) {
        sb_puts(sb, " ");
        for (size_t i = 0; i < n; i++) sb_printf(sb, " %s", v[i]);
        sb_putc(sb, '\n');
    }
    free(v);
}

static void types_block(StrBuf *sb, const char *name)
{
    const StrMap *t = rr_header_types(name);
    size_t it = 0;
    const char *k;
    SmapVal v;
    sb_printf(sb, "header %s %zu\n", name, smap_len(t));
    while (smap_next(t, &it, &k, &v))
        sb_printf(sb, "  %s %d %s\n", k, routine_run_width_bits(v.i), routine_run_width_signed(v.i) ? "s" : "u");
}

static void defines_block(StrBuf *sb, const char *label, const StrMap *d)
{
    size_t it = 0;
    const char *k;
    SmapVal v;
    sb_printf(sb, "%s %zu\n", label, smap_len(d));
    while (smap_next(d, &it, &k, &v)) {
        sb_printf(sb, "  %s ", k);
        dump_ct_q(sb, v.p);
        sb_putc(sb, '\n');
    }
}

static void writes_block(StrBuf *sb, const char *stem, bool has_type, int64_t t)
{
    const StrMap *w = routine_run_shot_writes(stem, has_type, t);
    size_t it = 0;
    const char *k;
    SmapVal v;
    if (has_type) sb_printf(sb, "writes %s %lld %zu\n", stem, (long long)t, smap_len(w));
    else sb_printf(sb, "writes %s None %zu\n", stem, smap_len(w));
    while (smap_next(w, &it, &k, &v)) {
        const StrList *l = v.p;
        sb_printf(sb, "  %s", k);
        for (size_t i = 0; i < l->n; i++) sb_printf(sb, " %s", l->v[i]);
        sb_putc(sb, '\n');
    }
}

static void model_char(StrBuf *sb, const char *root, int cid)
{
    char stem[16], name[32], buf[64];
    char *dir, *path;
    McSrc *src;
    const StrMap *funcs;
    size_t it = 0;
    const char *fname;
    SmapVal fv;
    StrMap order, stems;
    CalcSet *s;
    snprintf(stem, sizeof stem, "s_pl%02x", cid);
    sb_printf(sb, "char %02x\n", cid);
    snprintf(name, sizeof name, "pl%02x_def.h", cid);
    types_block(sb, name);
    names_block(sb, "foreign", routine_run_foreign_lw_writes(cid));
    names_block(sb, "statics", routine_run_file_statics(stem));
    s = routine_run_tlocal_statics(stem);
    names_block(sb, "tlocal", s);
    calc_set_free(s);
    dir = util_path_join(root, "src");
    snprintf(name, sizeof name, "%s.c", stem);
    path = util_path_join(dir, name);
    src = move_catalog_src_load(path);
    free(path);
    free(dir);
    if (!src) {
        sb_puts(sb, "src missing\n");
        return;
    }
    {
        StrMap d = routine_run_file_defines(src->stripped);
        defines_block(sb, "defines", &d);
        routine_run_defines_free(&d);
    }
    funcs = &src->funcs;
    sb_printf(sb, "funcs %zu\n", smap_len(funcs));
    while (smap_next(funcs, &it, &fname, &fv)) {
        char *text = csrc_func_text(fv.p);
        StrBuf label;
        s = routine_run_field_writes(text);
        sb_init(&label);
        sb_printf(&label, "fw %s", fname);
        names_block(sb, label.s, s);
        sb_free(&label);
        calc_set_free(s);
        free(text);
    }
    snprintf(buf, sizeof buf, "pl%02x_main", cid);
    s = routine_run_main_routine_writes(funcs, buf);
    names_block(sb, "main", s);
    calc_set_free(s);
    /* reach_of: the dispatchers, then the entries of their tables */
    smap_init(&order);
    {
        StrList entries = {0};
        it = 0;
        while (smap_next(funcs, &it, &fname, &fv)) {
            const StrMap *tabs;
            size_t ti = 0;
            const char *tname;
            SmapVal tv;
            if (code_timing_local_tables(fv.p, &tabs) != CT_OK) {
                code_timing_err_clear();
                continue;
            }
            if (!smap_len(tabs)) continue;
            if (!smap_get(&order, fname, NULL)) smap_set(&order, fname, smap_val_i(0));
            while (smap_next(tabs, &ti, &tname, &tv)) {
                const StrList *rows = tv.p;
                for (size_t i = 0; i < rows->n; i++)
                    if (smap_get(funcs, rows->v[i], NULL)) strlist_push(&entries, rows->v[i]);
            }
        }
        for (size_t i = 0; i < entries.n; i++)
            if (!smap_get(&order, entries.v[i], NULL)) smap_set(&order, entries.v[i], smap_val_i(0));
        strlist_free(&entries);
    }
    sb_printf(sb, "reach %zu\n", smap_len(&order));
    it = 0;
    while (smap_next(&order, &it, &fname, &fv)) {
        StrBuf label;
        s = routine_run_reach_of(funcs, fname);
        sb_init(&label);
        sb_printf(&label, "  %s", fname);
        names_block(sb, label.s, s);
        sb_free(&label);
        calc_set_free(s);
    }
    smap_free(&order);
    /* the shot files */
    smap_init(&stems);
    {
        PyReFindall calls = pyre_findall(rr_ident_call_re(), src->stripped, 0, PYRE_END);
        for (size_t i = 0; i < calls.n; i++) {
            const char *c = calls.v[i];
            PyReMatch *m;
            if (smap_get(funcs, c, NULL) || !(m = pyre_match(rr_spawn_re(), c, 0, PYRE_END))) continue;
            pyre_match_free(m);
            m = pyre_match(pyre_cached("^((?:shl|pls)[0-9a-f]{2}_[0-9a-f]{2})", 0), c, 0, PYRE_END);
            if (m) {
                char *g = pyre_m_group(m, 1);
                if (!smap_get(&stems, g, NULL)) smap_set(&stems, g, smap_val_i(0));
                free(g);
                pyre_match_free(m);
            }
        }
        pyre_findall_free(&calls);
    }
    {
        size_t n = 0;
        const char **v = util_xmalloc((smap_len(&stems) + 1) * sizeof *v);
        it = 0;
        while (smap_next(&stems, &it, &fname, &fv)) v[n++] = fname;
        qsort(v, n, sizeof *v, cmp_str);
        sb_printf(sb, "spawns %zu\n", n);
        for (size_t i = 0; i < n; i++) {
            CalcVal args[8];
            int64_t t;
            for (int j = 0; j < 8; j++) args[j] = calc_int(10 + j);
            if (routine_run_shot_type_of(v[i], args, 8, &t)) sb_printf(sb, "shot %s type_of %lld\n", v[i], (long long)t);
            else sb_printf(sb, "shot %s type_of None\n", v[i]);
            writes_block(sb, v[i], false, 0);
            for (int j = 0; j < 8; j++) writes_block(sb, v[i], true, j);
        }
        free(v);
    }
    smap_free(&stems);
    code_timing_reader_caches_clear(); /* before the CFuncs go */
    move_catalog_src_free(src);
}

static void write_file(const char *out, const char *sub, const char *name, const StrBuf *sb)
{
    char *dir = util_path_join(out, sub), *path = util_path_join(dir, name);
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    if (!util_write_bytes(path, sb->s ? sb->s : "", sb->len)) util_die("cannot write %s", path);
    free(path);
    free(dir);
}

int dump_rr_model(const char *root, const char *out, int lo, int hi)
{
    StrBuf sb;
    char name[16];
    sb_init(&sb);
    types_block(&sb, "pl_work.h");
    defines_block(&sb, "engine_defs", routine_run_engine_defs());
    write_file(out, "model", "global.txt", &sb);
    for (int cid = lo; cid <= hi; cid++) {
        sb_clear(&sb);
        model_char(&sb, root, cid);
        snprintf(name, sizeof name, "%02x.txt", cid);
        write_file(out, "model/char", name, &sb);
    }
    printf("chars %d\n", hi - lo + 1);
    sb_free(&sb);
    return 0;
}

/* ---- expr ---- */

static struct {
    size_t files, texts, trees, refused, raised;
} counts;

static void put_items(StrBuf *sb, const RrExpr *const *items, size_t n)
{
    sb_putc(sb, '[');
    for (size_t i = 0; i < n; i++) {
        if (i) sb_putc(sb, ' ');
        dump_rr_tree(sb, items[i]);
    }
    sb_putc(sb, ']');
}

void dump_rr_tree(StrBuf *sb, const RrExpr *e)
{
    const char *k = routine_run_expr_kind_name(e->kind);
    sb_printf(sb, "(%s", k);
    switch (e->kind) {
    case RX_NUM: sb_printf(sb, " %lld", (long long)e->num); break;
    case RX_FLT:
    case RX_ID:
        sb_putc(sb, ' ');
        dump_ct_q(sb, e->s);
        break;
    case RX_STR: break;
    case RX_MEM:
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        sb_putc(sb, ' ');
        dump_ct_q(sb, e->s);
        break;
    case RX_IDX:
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->b);
        break;
    case RX_UN:
    case RX_PRE:
    case RX_POST:
        sb_putc(sb, ' ');
        dump_ct_q(sb, e->s);
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        break;
    case RX_BIN:
    case RX_ASSIGN:
        sb_putc(sb, ' ');
        dump_ct_q(sb, e->s);
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->b);
        break;
    case RX_TERN:
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->b);
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->c);
        break;
    case RX_CAST:
        sb_puts(sb, " [");
        for (size_t i = 0; i < e->nwords; i++) {
            if (i) sb_putc(sb, ' ');
            dump_ct_q(sb, e->words[i]);
        }
        sb_puts(sb, "] ");
        dump_rr_tree(sb, e->a);
        break;
    case RX_COMMA:
        sb_putc(sb, ' ');
        put_items(sb, e->items, e->n);
        break;
    case RX_ADDR:
    case RX_DEREF:
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        break;
    case RX_CALL:
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        sb_putc(sb, ' ');
        put_items(sb, e->items, e->n);
        break;
    default: util_die("dump_rr_tree: kind %d", e->kind);
    }
    sb_putc(sb, ')');
}

void dump_rr_text(StrBuf *sb, const char *t)
{
    const RrExpr *tree = NULL;
    RrStatus st = routine_run_parse_expr(t, &tree);
    StrList sc;
    PyReMatch *m;
    counts.texts++;
    sb_puts(sb, "text ");
    dump_ct_q(sb, t);
    sb_putc(sb, '\n');
    if (st == RS_OK) {
        counts.trees++;
        sb_puts(sb, " pe ");
        dump_rr_tree(sb, tree);
        sb_printf(sb, "\n pure %d %d\n", rr_pure(tree) ? 1 : 0, rr_pure_expr(tree) ? 1 : 0);
    } else {
        if (st == RS_UNKNOWN) {
            counts.refused++;
            sb_puts(sb, " pe refused ");
        } else {
            counts.raised++;
            sb_printf(sb, " pe raised %s ", routine_run_err.cls ? routine_run_err.cls : "?");
        }
        dump_ct_q(sb, routine_run_err.why ? routine_run_err.why : "");
        sb_putc(sb, '\n');
        routine_run_err_clear();
    }
    sb_printf(sb, " fl %d\n sc [", routine_run_is_float_text(t) ? 1 : 0);
    sc = routine_run_split_commas(t);
    for (size_t i = 0; i < sc.n; i++) {
        if (i) sb_puts(sb, ", ");
        dump_ct_q(sb, sc.v[i]);
    }
    strlist_free(&sc);
    sb_puts(sb, "]\n");
    m = pyre_match(rr_decl_re(), t, 0, PYRE_END);
    if (m) {
        char *ty = pyre_m_named(m, "type"), *rest = pyre_m_named(m, "rest");
        sb_puts(sb, " decl ");
        dump_ct_q(sb, ty);
        sb_putc(sb, ' ');
        dump_ct_q(sb, rest);
        sb_putc(sb, '\n');
        free(ty);
        free(rest);
        pyre_match_free(m);
    } else {
        sb_puts(sb, " decl -\n");
    }
}

static void seen_add(StrMap *seen, const char *t)
{
    if (!smap_get(seen, t, NULL)) smap_set(seen, t, smap_val_i(1));
}

static void collect_texts(const CtNode *n, StrMap *seen)
{
    StrList pieces = ct_split_top(n->text, ';');
    seen_add(seen, n->text);
    for (size_t i = 0; i < pieces.n; i++) seen_add(seen, pieces.v[i]);
    for (size_t i = 0; i <= pieces.n; i++) {
        CtAssign sa = ct_split_assign(i == 0 ? n->text : pieces.v[i - 1]);
        seen_add(seen, sa.rhs);
        ct_assign_free(&sa);
    }
    strlist_free(&pieces);
    if (n->a) collect_texts(n->a, seen);
    if (n->b) collect_texts(n->b, seen);
    for (size_t i = 0; i < n->items.n; i++) collect_texts(n->items.v[i], seen);
}

static bool ends_c(const char *s)
{
    size_t n = strlen(s);
    return n >= 2 && s[n - 2] == '.' && (s[n - 1] == 'c' || s[n - 1] == 'C');
}

int dump_rr_expr(const char *root, const char *out, long lo, long hi)
{
    char *srcdir = util_path_join(root, "src");
    StrList all = util_list_dir(srcdir, "*.c"), names = {0};
    StrBuf sb;
    sb_init(&sb);
    for (size_t i = 0; i < all.n; i++)
        if (ends_c(all.v[i])) strlist_push(&names, all.v[i]);
    for (size_t i = 0; i < names.n; i++) {
        char *path, *raw, *stripped, *stem;
        StrMap funcs, seen;
        size_t it = 0;
        const char *k;
        SmapVal v;
        if ((long)i < lo || (hi >= 0 && (long)i >= hi)) continue;
        path = util_path_join(srcdir, names.v[i]);
        raw = util_read_text(path);
        if (!raw) util_die("cannot read %s", path);
        stripped = csrc_strip_comments(raw);
        funcs = csrc_parse_functions(stripped);
        smap_init(&seen);
        while (smap_next(&funcs, &it, &k, &v)) {
            const CtNode *tree;
            if (code_timing_tree(v.p, &tree) == CT_OK) collect_texts(tree, &seen);
            else code_timing_err_clear();
        }
        sb_clear(&sb);
        sb_printf(&sb, "file %s\ntexts %zu\n", names.v[i], smap_len(&seen));
        it = 0;
        while (smap_next(&seen, &it, &k, &v)) dump_rr_text(&sb, k);
        counts.files++;
        stem = util_xstrndup(names.v[i], strlen(names.v[i]) - 2);
        {
            StrBuf fname;
            sb_init(&fname);
            sb_printf(&fname, "%s.txt", stem);
            write_file(out, "expr", fname.s, &sb);
            sb_free(&fname);
        }
        free(stem);
        code_timing_reader_caches_clear(); /* before the CFuncs go */
        smap_free(&seen);
        csrc_funcs_free(&funcs);
        free(stripped);
        free(raw);
        free(path);
    }
    printf("files %zu texts %zu trees %zu refused %zu raised %zu\n", counts.files, counts.texts, counts.trees, counts.refused,
           counts.raised);
    sb_free(&sb);
    strlist_free(&all);
    strlist_free(&names);
    free(srcdir);
    return 0;
}
