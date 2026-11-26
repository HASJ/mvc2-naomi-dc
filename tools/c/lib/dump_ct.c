/* dump_ct: the reader dump of code_timing (CT1), compared with handoff/py/ct_reader_dump.py.
 *
 * A file's dump is:
 *   file <name>
 *   defines raw <n>            parse_defines of the text as read, then one "  NAME VALUE" line per define
 *   defines stripped <n>       parse_defines of strip_comments(text)
 *   funcs <n>                  csrc's functions of the stripped text, in order
 *   then per function:
 *   fn <name> line <line_start> lines <number of lines>
 *   head <q(head)>
 *   pre refused <q(msg)>  |  pre <n>, then "  <ln> <q(text)>" per line _preprocess keeps
 *   tree refused <q(msg)> |  tree <count>, then per node in pre-order
 *       "  <depth> <role> <kind> <line> <q(text)> items=<n> leaves=<0|1>" (role r for the root, a, b, i for an item)
 *   params [<q>, ...]          _params(fn)
 *   pnames [<q>, ...]          _param_names(fn.head)
 *   tables <n>, then "  <name>: [<q>, ...]" per table (_local_tables)
 *   texts <n>                  the distinct expression texts of the file's trees, in the order first seen: each node's
 *                              text, its pieces at a top-level ";", and the last part of _split_assign of the text and of
 *                              each piece; per text:
 *   text <q(t)>
 *    ev <v1> <v2>              evaluate with the file's raw defines; then with them and len(name) % 7 - 2 for any other name
 *    st, [..]  st; [..]        _split_top with "," and ";"
 *    mc <i> <k> | mc <i> refused <q> | mc -     _match_close at the first opening bracket
 *    up <q> | up refused <q>   _unparen
 *    sp <q> | sp refused <q>   _strip_ptr_cast
 *    ps [..]                   _paren_segments
 *    ra <r0> <r1>              _refuse_alias(t, name == "pl_w", deep false / true): ok or refused <q>
 *    ea None | ea <q> | ea refused <q>      _end_arg
 *    ti <?> <:> <,> <=>        _top_index
 *    co <k> | co -             _colon_of at the top "?"
 *    so <&&> <||> <?> <,>      _split_op, each a list
 *    sa [(<q>, <q>), ...] <q>  _split_assign
 *    tk noeval | tk [..]       _tokens
 *    nb <tok>=<v> ...          _number of each token that starts with a digit (ValueError for a bad octal)
 * A list prints as [<q>, <q>]. An int prints in full, None as None. Every line ends with "\n". */
#include "dump_ct.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "code_timing.h"
#include "code_timing_priv.h"
#include "csrc.h"
#include "move_catalog_src.h"
#include "util.h"

DumpCtCounts dump_ct_counts;

void dump_ct_q(StrBuf *sb, const char *s)
{
    sb_putc(sb, '"');
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p == '\\') sb_puts(sb, "\\\\");
        else if (*p == '"') sb_puts(sb, "\\\"");
        else if (*p == '\n') sb_puts(sb, "\\n");
        else if (*p == '\t') sb_puts(sb, "\\t");
        else if (*p < 0x20 || *p >= 0x7f) sb_printf(sb, "\\x%02x", *p);
        else sb_putc(sb, (char)*p);
    }
    sb_putc(sb, '"');
}

static void put_list(StrBuf *sb, const StrList *l)
{
    sb_putc(sb, '[');
    for (size_t i = 0; i < l->n; i++) {
        if (i) sb_puts(sb, ", ");
        dump_ct_q(sb, l->v[i]);
    }
    sb_putc(sb, ']');
}

static void put_refused(StrBuf *sb)
{
    sb_puts(sb, "refused ");
    dump_ct_q(sb, code_timing_err.text ? code_timing_err.text : "");
    code_timing_err_clear();
}

static void put_defines(StrBuf *sb, const char *label, const StrMap *d)
{
    size_t it = 0;
    const char *k;
    SmapVal v;
    sb_printf(sb, "defines %s %zu\n", label, smap_len(d));
    while (smap_next(d, &it, &k, &v)) sb_printf(sb, "  %s %lld\n", k, (long long)v.i);
}

static size_t count_nodes(const CtNode *n)
{
    size_t c = 1;
    if (n->a) c += count_nodes(n->a);
    if (n->b) c += count_nodes(n->b);
    for (size_t i = 0; i < n->items.n; i++) c += count_nodes(n->items.v[i]);
    return c;
}

static void tree_lines(StrBuf *sb, const CtNode *n, int depth, char role)
{
    sb_printf(sb, "  %d %c %s %lld ", depth, role, code_timing_kind_name(n->kind), (long long)n->line);
    dump_ct_q(sb, n->text);
    sb_printf(sb, " items=%zu leaves=%d\n", n->items.n, ct_leaves(n) ? 1 : 0);
    if (n->a) tree_lines(sb, n->a, depth + 1, 'a');
    if (n->b) tree_lines(sb, n->b, depth + 1, 'b');
    for (size_t i = 0; i < n->items.n; i++) tree_lines(sb, n->items.v[i], depth + 1, 'i');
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

static void dump_func(StrBuf *sb, const CFunc *fn, StrMap *seen)
{
    CtPLineVec pre;
    const CtNode *tree;
    StrList l;
    const StrMap *tabs;
    dump_ct_counts.funcs++;
    sb_printf(sb, "fn %s line %lld lines %zu\nhead ", fn->name, (long long)fn->line_start, fn->lines.n);
    dump_ct_q(sb, fn->head ? fn->head : "");
    sb_putc(sb, '\n');
    if (ct_preprocess(&fn->lines, &pre) == CT_OK) {
        sb_printf(sb, "pre %zu\n", pre.n);
        for (size_t i = 0; i < pre.n; i++) {
            sb_printf(sb, "  %lld ", (long long)pre.v[i].line);
            dump_ct_q(sb, pre.v[i].text);
            sb_putc(sb, '\n');
        }
        VEC_FREE(&pre);
    } else {
        sb_puts(sb, "pre ");
        put_refused(sb);
        sb_putc(sb, '\n');
    }
    if (code_timing_tree(fn, &tree) == CT_OK) {
        dump_ct_counts.trees++;
        sb_printf(sb, "tree %zu\n", count_nodes(tree));
        tree_lines(sb, tree, 0, 'r');
        collect_texts(tree, seen);
    } else {
        dump_ct_counts.refused++;
        sb_puts(sb, "tree ");
        put_refused(sb);
        sb_putc(sb, '\n');
    }
    l = code_timing_params(fn);
    sb_puts(sb, "params ");
    put_list(sb, &l);
    strlist_free(&l);
    l = ct_param_names(fn->head ? fn->head : "");
    sb_puts(sb, "\npnames ");
    put_list(sb, &l);
    strlist_free(&l);
    sb_putc(sb, '\n');
    if (code_timing_local_tables(fn, &tabs) == CT_OK) {
        size_t it = 0;
        const char *k;
        SmapVal v;
        sb_printf(sb, "tables %zu\n", smap_len(tabs));
        while (smap_next(tabs, &it, &k, &v)) {
            sb_printf(sb, "  %s: ", k);
            put_list(sb, v.p);
            sb_putc(sb, '\n');
        }
    } else {
        sb_puts(sb, "tables error\n");
    }
}

static bool lookup1(void *ctx, const char *name, int64_t *out)
{
    SmapVal v;
    if (!smap_get(ctx, name, &v)) return false;
    *out = v.i;
    return true;
}

static bool lookup2(void *ctx, const char *name, int64_t *out)
{
    SmapVal v;
    if (smap_get(ctx, name, &v)) *out = v.i;
    else *out = (int64_t)(strlen(name) % 7) - 2;
    return true;
}

static bool is_pl_w(void *ctx, const char *name)
{
    (void)ctx;
    return strcmp(name, "pl_w") == 0;
}

static void put_opt(StrBuf *sb, bool known, int64_t v)
{
    if (known) sb_printf(sb, "%lld", (long long)v);
    else sb_puts(sb, "None");
}

void dump_ct_text(StrBuf *sb, const char *t, const StrMap *defs)
{
    int64_t v1 = 0, v2 = 0, k;
    bool k1, k2;
    StrList l, toks;
    char *s;
    const char *opener;
    int64_t ti[4];
    static const char *const OPS[4] = {"&&", "||", "?", ","};
    CtAssign sa;
    dump_ct_counts.texts++;
    sb_puts(sb, "text ");
    dump_ct_q(sb, t);
    k1 = code_timing_evaluate(t, lookup1, (void *)defs, &v1);
    k2 = code_timing_evaluate(t, lookup2, (void *)defs, &v2);
    dump_ct_counts.evals += 2;
    sb_puts(sb, "\n ev ");
    put_opt(sb, k1, v1);
    sb_putc(sb, ' ');
    put_opt(sb, k2, v2);
    l = ct_split_top(t, ',');
    sb_puts(sb, "\n st, ");
    put_list(sb, &l);
    strlist_free(&l);
    l = ct_split_top(t, ';');
    sb_puts(sb, "\n st; ");
    put_list(sb, &l);
    strlist_free(&l);
    opener = strpbrk(t, "([{");
    if (!opener) {
        sb_puts(sb, "\n mc -");
    } else {
        int64_t i = (int64_t)(opener - t);
        sb_printf(sb, "\n mc %lld ", (long long)i);
        if (ct_match_close(t, i, &k) == CT_OK) sb_printf(sb, "%lld", (long long)k);
        else put_refused(sb);
    }
    sb_puts(sb, "\n up ");
    if (ct_unparen(t, &s) == CT_OK) {
        dump_ct_q(sb, s);
        free(s);
    } else {
        put_refused(sb);
    }
    sb_puts(sb, "\n sp ");
    if (ct_strip_ptr_cast(t, &s) == CT_OK) {
        dump_ct_q(sb, s);
        free(s);
    } else {
        put_refused(sb);
    }
    l = ct_paren_segments(t);
    sb_puts(sb, "\n ps ");
    put_list(sb, &l);
    strlist_free(&l);
    sb_puts(sb, "\n ra");
    for (int deep = 0; deep < 2; deep++) {
        sb_putc(sb, ' ');
        if (ct_refuse_alias(t, is_pl_w, NULL, deep != 0) == CT_OK) sb_puts(sb, "ok");
        else put_refused(sb);
    }
    sb_puts(sb, "\n ea ");
    if (ct_end_arg(t, &s) == CT_OK) {
        if (s) dump_ct_q(sb, s);
        else sb_puts(sb, "None");
        free(s);
    } else {
        put_refused(sb);
    }
    ti[0] = ct_top_index(t, '?');
    ti[1] = ct_top_index(t, ':');
    ti[2] = ct_top_index(t, ',');
    ti[3] = ct_top_index(t, '=');
    sb_printf(sb, "\n ti %lld %lld %lld %lld", (long long)ti[0], (long long)ti[1], (long long)ti[2], (long long)ti[3]);
    if (ti[0] >= 0) sb_printf(sb, "\n co %lld", (long long)ct_colon_of(t, ti[0]));
    else sb_puts(sb, "\n co -");
    sb_puts(sb, "\n so");
    for (int i = 0; i < 4; i++) {
        l = ct_split_op(t, OPS[i]);
        sb_putc(sb, ' ');
        put_list(sb, &l);
        strlist_free(&l);
    }
    sa = ct_split_assign(t);
    sb_puts(sb, "\n sa [");
    for (size_t i = 0; i < sa.lvs.n; i++) {
        if (i) sb_puts(sb, ", ");
        sb_putc(sb, '(');
        dump_ct_q(sb, sa.lvs.v[i].lv);
        sb_puts(sb, ", ");
        dump_ct_q(sb, sa.lvs.v[i].op);
        sb_putc(sb, ')');
    }
    sb_puts(sb, "] ");
    dump_ct_q(sb, sa.rhs);
    ct_assign_free(&sa);
    if (!ct_tokens(t, &toks)) {
        sb_puts(sb, "\n tk noeval\n");
        return;
    }
    sb_puts(sb, "\n tk ");
    put_list(sb, &toks);
    sb_puts(sb, "\n nb ");
    {
        bool first = true;
        for (size_t i = 0; i < toks.n; i++) {
            int64_t v;
            const char *tok = toks.v[i];
            if (!(tok[0] >= '0' && tok[0] <= '9')) continue;
            if (!first) sb_putc(sb, ' ');
            first = false;
            if (code_timing_number(tok, &v)) sb_printf(sb, "%s=%lld", tok, (long long)v);
            else sb_printf(sb, "%s=ValueError", tok);
        }
    }
    sb_putc(sb, '\n');
    strlist_free(&toks);
}

void dump_ct_func(StrBuf *sb, const CFunc *fn, const StrMap *defs)
{
    StrMap seen;
    size_t it = 0;
    const char *k;
    SmapVal v;
    smap_init(&seen);
    dump_func(sb, fn, &seen);
    sb_printf(sb, "texts %zu\n", smap_len(&seen));
    while (smap_next(&seen, &it, &k, &v)) dump_ct_text(sb, k, defs);
    smap_free(&seen);
}

void dump_ct_reader_file(StrBuf *sb, const char *name, const char *raw)
{
    char *stripped = csrc_strip_comments(raw);
    StrMap defs = code_timing_parse_defines(raw), sdefs = code_timing_parse_defines(stripped);
    StrMap funcs = csrc_parse_functions(stripped), seen;
    size_t it = 0;
    const char *k;
    SmapVal v;
    dump_ct_counts.files++;
    sb_printf(sb, "file %s\n", name);
    put_defines(sb, "raw", &defs);
    put_defines(sb, "stripped", &sdefs);
    sb_printf(sb, "funcs %zu\n", smap_len(&funcs));
    smap_init(&seen);
    while (smap_next(&funcs, &it, &k, &v)) dump_func(sb, v.p, &seen);
    sb_printf(sb, "texts %zu\n", smap_len(&seen));
    it = 0;
    while (smap_next(&seen, &it, &k, &v)) dump_ct_text(sb, k, &defs);
    code_timing_reader_caches_clear(); /* before the CFuncs go */
    smap_free(&seen);
    csrc_funcs_free(&funcs);
    smap_free(&defs);
    smap_free(&sdefs);
    free(stripped);
}

void dump_ct_header_file(StrBuf *sb, const char *name, const char *raw)
{
    char *stripped = csrc_strip_comments(raw);
    StrMap defs = code_timing_parse_defines(raw), sdefs = code_timing_parse_defines(stripped);
    sb_printf(sb, "file %s\n", name);
    put_defines(sb, "raw", &defs);
    put_defines(sb, "stripped", &sdefs);
    smap_free(&defs);
    smap_free(&sdefs);
    free(stripped);
}

static bool ends_ci(const char *s, const char *ext)
{
    size_t n = strlen(s), e = strlen(ext);
    if (n < e) return false;
    for (size_t i = 0; i < e; i++) {
        char c = s[n - e + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != ext[i]) return false;
    }
    return true;
}

static void write_dump(const char *out, const char *sub, const char *name, const StrBuf *sb)
{
    char *dir = util_path_join(out, sub), *file, *stem = util_xstrdup(name), *path;
    char *dot = strrchr(stem, '.');
    if (dot) *dot = '\0';
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    file = util_xstrdup(stem);
    {
        StrBuf p;
        sb_init(&p);
        sb_printf(&p, "%s.txt", file);
        path = util_path_join(dir, p.s);
        sb_free(&p);
    }
    if (!util_write_bytes(path, sb->s, sb->len)) util_die("cannot write %s", path);
    free(path);
    free(file);
    free(stem);
    free(dir);
}

int dump_ct_reader(const char *root, const char *out, long lo, long hi, int headers)
{
    char *srcdir = util_path_join(root, "src"), *incdir = util_path_join(root, "include");
    StrList all = util_list_dir(srcdir, "*.c"), names = {0};
    StrBuf sb;
    sb_init(&sb);
    for (size_t i = 0; i < all.n; i++)
        if (ends_ci(all.v[i], ".c")) strlist_push(&names, all.v[i]);
    for (size_t i = 0; i < names.n; i++) {
        char *path, *raw;
        if ((long)i < lo || (hi >= 0 && (long)i >= hi)) continue;
        path = util_path_join(srcdir, names.v[i]);
        raw = util_read_text(path);
        if (!raw) util_die("cannot read %s", path);
        sb_clear(&sb);
        dump_ct_reader_file(&sb, names.v[i], raw);
        write_dump(out, "reader", names.v[i], &sb);
        free(raw);
        free(path);
    }
    if (headers) {
        StrList hs = util_list_dir(incdir, "*.h");
        for (size_t i = 0; i < hs.n; i++) {
            char *path, *raw;
            if (!ends_ci(hs.v[i], ".h")) continue;
            path = util_path_join(incdir, hs.v[i]);
            raw = util_read_text(path);
            if (!raw) util_die("cannot read %s", path);
            sb_clear(&sb);
            dump_ct_header_file(&sb, hs.v[i], raw);
            write_dump(out, "include", hs.v[i], &sb);
            free(raw);
            free(path);
        }
        strlist_free(&hs);
    }
    printf("files %zu funcs %zu trees %zu refused %zu texts %zu evals %zu\n", dump_ct_counts.files, dump_ct_counts.funcs,
           dump_ct_counts.trees, dump_ct_counts.refused, dump_ct_counts.texts, dump_ct_counts.evals);
    sb_free(&sb);
    strlist_free(&all);
    strlist_free(&names);
    free(srcdir);
    free(incdir);
    return 0;
}

/* ---- the answers (CT2) ----
 *
 * A file's answers dump (handoff/py/ct_answers_dump.py prints the same):
 *   file <name>
 *   then per function of the file, in order, with S the (group, anim) of the first `pl_char_set( .. ) ;` in its text
 *   whose second and third arguments evaluate with the file's consts (none when there is no such call):
 *   call init_step <fn> none          init_step(funcs, fn, None, tables, consts)
 *   call init_step <fn> <g> <a>       the same with S, when there is one
 *   call handover <fn> <g> <a>        handover_by_end with S, or (21, 0) when there is none
 *   call bumps <fn>                   bumps_on_end
 *   call spawn <fn>                   spawn_flag(funcs, fn, tables, consts)
 *   then for the file:
 *   call effect - none                effect_init_step with None, then once per distinct S in the order first seen
 * Each call line is followed by one result line ("= ..." as dump_ct_init_step and the others print it) and a
 * "log <q(name)> <q(text)>" line per entry unknown_log gained in the call (the log is cleared before each call). */

void dump_ct_init_step(StrBuf *sb, const CtInitStep *s)
{
    if (!s) {
        sb_puts(sb, "= none\n");
        return;
    }
    sb_printf(sb, "= init steps=%s line=%lld func=", s->steps ? "T" : "F", (long long)s->line);
    dump_ct_q(sb, s->func);
    sb_puts(sb, " why=");
    dump_ct_q(sb, s->why);
    sb_putc(sb, '\n');
}

void dump_ct_handover(StrBuf *sb, const char *kind)
{
    if (!kind) {
        sb_puts(sb, "= none\n");
        return;
    }
    sb_puts(sb, "= ");
    dump_ct_q(sb, kind);
    sb_putc(sb, '\n');
}

void dump_ct_bumps(StrBuf *sb, int v)
{
    sb_puts(sb, v > 0 ? "= T\n" : v == 0 ? "= F\n" : "= none\n");
}

void dump_ct_spawn(StrBuf *sb, CtStatus st, const CtSpawnFlag *f)
{
    if (st != CT_OK) {
        if (st == CT_UNSUPPORTED) {
            sb_puts(sb, "= raised Unsupported ");
            dump_ct_q(sb, code_timing_err.text ? code_timing_err.text : "");
        } else {
            sb_printf(sb, "= raised %s ", code_timing_err.cls ? code_timing_err.cls : "_NoEval");
            dump_ct_q(sb, code_timing_err.repr ? code_timing_err.repr : "_NoEval()");
        }
        sb_putc(sb, '\n');
        code_timing_err_clear();
        return;
    }
    if (!f) {
        sb_puts(sb, "= none\n");
        return;
    }
    sb_puts(sb, "= spawn kind=");
    dump_ct_q(sb, f->kind);
    sb_printf(sb, " mask=%lld late=%s line=%lld func=", (long long)f->mask, f->late ? "T" : "F", (long long)f->line);
    dump_ct_q(sb, f->func);
    if (f->has_value) sb_printf(sb, " value=%lld", (long long)f->value);
    else sb_puts(sb, " value=none");
    sb_puts(sb, " prior=[");
    for (size_t i = 0; i < f->prior.n; i++) {
        if (i) sb_putc(sb, ',');
        sb_printf(sb, "%lld:", (long long)f->prior.v[i].mask);
        if (f->prior.v[i].has_value) sb_printf(sb, "%lld", (long long)f->prior.v[i].value);
        else sb_puts(sb, "none");
    }
    sb_printf(sb, "] same_anim=%s\n", f->same_anim ? "T" : "F");
}

void dump_ct_log(StrBuf *sb, size_t from)
{
    for (size_t i = from; i < code_timing_unknown_log.n; i++) {
        sb_puts(sb, "log ");
        dump_ct_q(sb, code_timing_unknown_log.v[i].name);
        sb_putc(sb, ' ');
        dump_ct_q(sb, code_timing_unknown_log.v[i].text);
        sb_putc(sb, '\n');
    }
}

static bool consts_lookup(void *ctx, const char *name, int64_t *out)
{
    SmapVal v;
    if (!smap_get(ctx, name, &v)) return false;
    *out = v.i;
    return true;
}

typedef VEC(CtAnim) AnimVec;

/* S of a function: false when there is none */
static bool first_set(const CFunc *fn, const StrMap *consts, CtAnim *out)
{
    char *text = csrc_func_text(fn);
    PyReIter *iter = pyre_finditer(pyre_cached("\\bpl_char_set2?\\s*\\(([^;]*)\\)\\s*;", 0), text, 0, PYRE_END);
    PyReMatch *m;
    bool found = false;
    while (!found && (m = pyre_iter_next(iter))) {
        char *g = pyre_m_group(m, 1);
        StrList args = ct_split_top(g, ',');
        if (args.n >= 3) {
            char *a1 = util_py_strip(args.v[1]), *a2 = util_py_strip(args.v[2]);
            if (code_timing_evaluate(a1, consts_lookup, (void *)consts, &out->group) &&
                code_timing_evaluate(a2, consts_lookup, (void *)consts, &out->anim))
                found = true;
            free(a1);
            free(a2);
        }
        strlist_free(&args);
        free(g);
        pyre_match_free(m);
    }
    pyre_iter_free(iter);
    free(text);
    return found;
}

static void put_state(StrBuf *sb, const CtAnim *s)
{
    if (s) sb_printf(sb, " %lld %lld\n", (long long)s->group, (long long)s->anim);
    else sb_puts(sb, " none\n");
}

static bool is_lower_hex(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

/* The character id of s_plXX.c, shlXX_YY.c, plsXX_YY.c; 0 for s_play.c and s_play_ef0.c, which belong to none. */
static int char_id_of(const char *name)
{
    char hex[3];
    size_t at = util_startswith(name, "s_pl") ? 4 : 3;
    hex[0] = name[at];
    hex[1] = hex[0] ? name[at + 1] : 0;
    hex[2] = 0;
    if (!is_lower_hex(hex[0]) || !is_lower_hex(hex[1])) return 0;
    return (int)strtol(hex, NULL, 16);
}

void dump_ct_answers_file(StrBuf *sb, const char *root, const char *name, const char *path)
{
    McSrc *src = move_catalog_src_load(path);
    McDefs *defs = move_catalog_src_parse_defs(root, char_id_of(name));
    StrMap consts, own;
    AnimVec seen = {0};
    size_t i = 0;
    const char *k;
    SmapVal v;
    CtAnim none_state = {21, 0};
    if (!src) util_die("cannot read %s", path);
    smap_copy(&consts, &defs->values);
    own = code_timing_parse_defines(src->stripped);
    while (smap_next(&own, &i, &k, &v)) smap_set(&consts, k, v);
    smap_free(&own);
    sb_printf(sb, "file %s\n", name);
    i = 0;
    while (smap_next(&src->funcs, &i, &k, &v)) {
        CtAnim s;
        bool has = first_set(v.p, &consts, &s), dup = false;
        CtInitStep *is;
        CtSpawnFlag *f;
        CtStatus st;
        if (has) {
            for (size_t j = 0; j < seen.n; j++)
                if (seen.v[j].group == s.group && seen.v[j].anim == s.anim) dup = true;
            if (!dup) VEC_PUSH(&seen, s);
        }
        code_timing_log_clear();
        sb_printf(sb, "call init_step %s none\n", k);
        is = code_timing_init_step(&src->funcs, k, NULL, &src->tables, &consts);
        dump_ct_init_step(sb, is);
        code_timing_init_step_free(is);
        dump_ct_log(sb, 0);
        if (has) {
            code_timing_log_clear();
            sb_printf(sb, "call init_step %s", k);
            put_state(sb, &s);
            is = code_timing_init_step(&src->funcs, k, &s, &src->tables, &consts);
            dump_ct_init_step(sb, is);
            code_timing_init_step_free(is);
            dump_ct_log(sb, 0);
        }
        code_timing_log_clear();
        sb_printf(sb, "call handover %s", k);
        put_state(sb, has ? &s : &none_state);
        dump_ct_handover(sb, code_timing_handover_by_end(&src->funcs, k, has ? &s : &none_state, &src->tables, &consts));
        dump_ct_log(sb, 0);
        code_timing_log_clear();
        sb_printf(sb, "call bumps %s\n", k);
        dump_ct_bumps(sb, code_timing_bumps_on_end(&src->funcs, k));
        dump_ct_log(sb, 0);
        code_timing_log_clear();
        sb_printf(sb, "call spawn %s\n", k);
        st = code_timing_spawn_flag(&src->funcs, k, &src->tables, &consts, &f);
        dump_ct_spawn(sb, st, f);
        code_timing_spawn_flag_free(f);
        dump_ct_log(sb, 0);
    }
    for (size_t j = 0; j <= seen.n; j++) {
        const CtAnim *s = j ? &seen.v[j - 1] : NULL;
        CtInitStep *is;
        code_timing_log_clear();
        sb_puts(sb, "call effect -");
        put_state(sb, s);
        is = code_timing_effect_init_step(&src->funcs, s, &src->tables, &consts);
        dump_ct_init_step(sb, is);
        code_timing_init_step_free(is);
        dump_ct_log(sb, 0);
    }
    code_timing_log_clear();
    VEC_FREE(&seen);
    smap_free(&consts);
    code_timing_reader_caches_clear();
    move_catalog_src_free(src);
    move_catalog_src_defs_free(defs);
}

static bool answers_file(const char *name)
{
    return (util_startswith(name, "s_pl") || util_startswith(name, "shl") || util_startswith(name, "pls")) && ends_ci(name, ".c");
}

int dump_ct_answers(const char *root, const char *out, long lo, long hi)
{
    char *srcdir = util_path_join(root, "src");
    StrList all = util_list_dir(srcdir, "*.c"), names = {0};
    StrBuf sb;
    size_t calls = 0, files = 0;
    calc_root_set(root);
    sb_init(&sb);
    for (size_t i = 0; i < all.n; i++)
        if (answers_file(all.v[i])) strlist_push(&names, all.v[i]);
    for (size_t i = 0; i < names.n; i++) {
        char *path;
        if ((long)i < lo || (hi >= 0 && (long)i >= hi)) continue;
        path = util_path_join(srcdir, names.v[i]);
        sb_clear(&sb);
        dump_ct_answers_file(&sb, root, names.v[i], path);
        for (const char *p = sb.s; (p = strstr(p, "\ncall ")) != NULL; p++) calls++;
        write_dump(out, "answers", names.v[i], &sb);
        files++;
        free(path);
    }
    printf("files %zu calls %zu\n", files, calls);
    sb_free(&sb);
    strlist_free(&all);
    strlist_free(&names);
    free(srcdir);
    return 0;
}
