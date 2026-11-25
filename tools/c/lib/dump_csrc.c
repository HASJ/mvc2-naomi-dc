/* The csrc dump: writes csrc/<stem>.txt for every src/<stem>.c, and csrc/_patterns.txt. The scratch script
 * handoff/py/reader_dump_csrc.py writes the same text from the Python module. `--chars` has no effect on it.
 *
 * Environment: MVC2_DUMP_SAMPLE=K takes every K-th line (by index in the function) for the `at` lines (default 1).
 *
 * Strings are printed in double quotes with \\ \" \n \r \t escaped and every other byte outside 0x20 to 0x7e as \xNN.
 * A list of strings is [ "a" "b" ] without commas. "none" stands for Python's None.
 *
 * _patterns.txt: one line per module regex, `<name> <flags> "<pattern>"` (flags: 2 I, 8 M, 16 S).
 *
 * <stem>.txt, in this order:
 *   # csrc/<stem>.txt
 *   file <stem>.c
 *   strip <length> <fnv1a64 as 16 hex digits>            strip_comments of the file's text
 *   functions <n>                                         parse_functions of the stripped text, in dict order
 *   fn <name> start=<line_start> lines=<n> head="<head>"  then n lines:
 *     L <line> "<text>"
 *   tables <n>                                            parse_tables(stripped, raw), in dict order
 *   tbl <name> pos=<pos> end=<end> rows=<r>               then per row i:
 *     row <i> <count> "<entry>" ...
 *     cmt <i> <count> "<comment>" ...
 *   inttables <n>                                         parse_int_tables(stripped)
 *   itbl <name> <items>                                   nested: ["a" ["b" "c"]]
 *   scan K=<K>
 *   sfn <name>                                            per function, in dict order:
 *     at <line> g=[("<cond>" <1|0>) ...] b=[<blocks>] h=<"header"|none> c=<1|0>
 *                                                         enclosing_guards, enclosing_blocks, braceless_header_before
 *                                                         of the line, is_control_header of its text
 *     stance <ground|crouch|air> none | skip [<lines>] stop <line|none>      _stance_switch_skips
 *     value skip [<lines>] stop <line|none> | value error <ExceptionName>     _value_switch_skips; defs maps every
 *                                                         identifier of the function's text to its synthetic value
 *   exprs <n>                                             the corpus, deduplicated in first-seen order: per function
 *                                                         the conditions of the `at` lines' guards, then every `if`
 *                                                         header (_IF_RE, the text up to its balanced bracket) and
 *                                                         case label (_CASE_RE group 1) of its lines
 *   x <index> "<expr>"
 *     norm "<normalize_expr>"
 *     split [<split_top_level(expr, ",")>]
 *     tern none | "<cond>" "<a>" "<b>"
 *     spawn none | "<prefix>" "<mid>" "<args>"
 *     flags ver=<1|0> vc=<none|T|F> stance=<none|T|F>
 *     e0 <outcome>   c_eval with the file's int tables only
 *     e1 <outcome>   every identifier of normalize_expr(expr) bound to its synthetic value
 *     e2 <outcome>   only the identifiers whose FNV-1a 64 is even
 *   an outcome is `= <value>`, `unknown "<message>"` or `error <ExceptionName>`.
 * The synthetic value of a name is (fnv1a64(name) % 11) - 5. */
#include <stdio.h>
#include <string.h>

#include "csrc.h"
#include "dump.h"

static void put_q(StrBuf *sb, const char *s)
{
    sb_putc(sb, '"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '\\') sb_puts(sb, "\\\\");
        else if (c == '"') sb_puts(sb, "\\\"");
        else if (c == '\n') sb_puts(sb, "\\n");
        else if (c == '\r') sb_puts(sb, "\\r");
        else if (c == '\t') sb_puts(sb, "\\t");
        else if (c >= 0x20 && c <= 0x7e) sb_putc(sb, (char)c);
        else sb_printf(sb, "\\x%02x", c);
    }
    sb_putc(sb, '"');
}

static void put_qlist(StrBuf *sb, const StrList *l)
{
    sb_putc(sb, '[');
    for (size_t i = 0; i < l->n; i++) {
        if (i) sb_putc(sb, ' ');
        put_q(sb, l->v[i]);
    }
    sb_putc(sb, ']');
}

static void put_item(StrBuf *sb, const CItem *it)
{
    if (it->text != NULL) {
        put_q(sb, it->text);
        return;
    }
    sb_putc(sb, '[');
    for (size_t i = 0; i < it->n; i++) {
        if (i) sb_putc(sb, ' ');
        put_item(sb, &it->items[i]);
    }
    sb_putc(sb, ']');
}

static const char *tri(int v)
{
    return v < 0 ? "none" : (v ? "T" : "F");
}

static int64_t synth(const char *name)
{
    return (int64_t)(util_fnv1a64(name, strlen(name)) % 11) - 5;
}

static bool name_even(const char *name)
{
    return util_fnv1a64(name, strlen(name)) % 2 == 0;
}

static void put_outcome(StrBuf *sb, const char *expr, const CEnv *env)
{
    CEvalResult r = csrc_c_eval(expr, env);
    if (r.status == CEVAL_OK) {
        sb_printf(sb, "= %lld", (long long)r.value);
    } else if (r.status == CEVAL_UNKNOWN) {
        sb_puts(sb, "unknown ");
        put_q(sb, r.msg);
    } else {
        sb_printf(sb, "error %s", r.err);
    }
    csrc_eval_free(&r);
}

static void put_skips(StrBuf *sb, const CSkips *s)
{
    sb_puts(sb, "skip [");
    for (size_t i = 0; i < s->skip.n; i++) sb_printf(sb, "%s%lld", i ? " " : "", (long long)s->skip.v[i]);
    sb_puts(sb, "] stop ");
    if (s->has_stop) sb_printf(sb, "%lld", (long long)s->stop);
    else sb_puts(sb, "none");
}

/* The identifiers of text (`[A-Za-z_]\w*`) with their values, all of them or only the even-hash ones. */
static void bind_names(StrMap *m, const char *text, bool even_only)
{
    PyReFindall fa = pyre_findall(pyre_cached("[A-Za-z_]\\w*", 0), text, 0, PYRE_END);
    for (size_t i = 0; i < fa.n; i++)
        if (!even_only || name_even(fa.v[i])) smap_set(m, fa.v[i], smap_val_i(synth(fa.v[i])));
    pyre_findall_free(&fa);
}

typedef struct {
    StrMap seen;
    StrList order;
} Corpus;

static void corpus_add(Corpus *c, const char *expr)
{
    if (smap_get(&c->seen, expr, NULL)) return;
    smap_set(&c->seen, expr, smap_val_i(1));
    strlist_push(&c->order, expr);
}

static bool defs_value_of(void *ctx, const char *expr, int64_t *value)
{
    CEvalResult r = csrc_c_eval(expr, ctx);
    bool ok = r.status == CEVAL_OK;
    if (ok) *value = r.value;
    csrc_eval_free(&r);
    return ok;
}

static void dump_function_scan(StrBuf *sb, const CFunc *fn, int64_t k, Corpus *corpus)
{
    const CsrcRegexes *re = csrc_res();
    char *text = csrc_func_text(fn);
    StrMap defs;
    CEnv defs_env;
    CSkips sk;
    const char *err = NULL;
    static const char *const stances[3] = {"ground", "crouch", "air"};
    sb_printf(sb, "sfn %s\n", fn->name);
    for (size_t idx = 0; idx < fn->lines.n; idx++) {
        const CLine *ln = &fn->lines.v[idx];
        CGuards guards;
        StrList blocks;
        char *bh;
        if ((int64_t)idx % k) continue;
        guards = csrc_enclosing_guards(fn, ln->line);
        blocks = csrc_enclosing_blocks(fn, ln->line);
        bh = csrc_braceless_header_before(fn, ln->line);
        sb_printf(sb, "  at %lld g=[", (long long)ln->line);
        for (size_t g = 0; g < guards.n; g++) {
            if (g) sb_putc(sb, ' ');
            sb_putc(sb, '(');
            put_q(sb, guards.v[g].cond);
            sb_printf(sb, " %d)", guards.v[g].truth ? 1 : 0);
            corpus_add(corpus, guards.v[g].cond);
        }
        sb_puts(sb, "] b=");
        put_qlist(sb, &blocks);
        sb_puts(sb, " h=");
        if (bh) put_q(sb, bh);
        else sb_puts(sb, "none");
        sb_printf(sb, " c=%d\n", csrc_is_control_header(ln->text) ? 1 : 0);
        free(bh);
        strlist_free(&blocks);
        csrc_guards_free(&guards);
    }
    for (size_t idx = 0; idx < fn->lines.n; idx++) {
        char *ts = util_py_strip(fn->lines.v[idx].text);
        PyReMatch *m = pyre_match(re->if_re, ts, 0, PYRE_END);
        if (m) {
            int64_t end = csrc_balanced_paren(ts, pyre_m_end(m, 0) - 1);
            if (end > 0) {
                int64_t cs = pyre_m_end(m, 0);
                char *raw = util_xstrndup(ts + cs, (size_t)(end - cs));
                char *cond = util_py_strip(raw);
                corpus_add(corpus, cond);
                free(cond);
                free(raw);
            }
            pyre_match_free(m);
        }
        m = pyre_match(re->case_re, ts, 0, PYRE_END);
        if (m) {
            char *g1 = pyre_m_group(m, 1);
            if (g1) corpus_add(corpus, g1);
            free(g1);
            pyre_match_free(m);
        }
        free(ts);
    }
    for (int s = 0; s < 3; s++) {
        sb_printf(sb, "  stance %s ", stances[s]);
        if (csrc_stance_switch_skips(fn, stances[s], &sk)) {
            put_skips(sb, &sk);
            csrc_skips_free(&sk);
        } else {
            sb_puts(sb, "none");
        }
        sb_putc(sb, '\n');
    }
    smap_init(&defs);
    bind_names(&defs, text, false);
    defs_env.vars = &defs;
    defs_env.tables = NULL;
    sb_puts(sb, "  value ");
    if (csrc_value_switch_skips(fn, defs_value_of, &defs_env, &defs_env, &sk, &err)) {
        put_skips(sb, &sk);
        csrc_skips_free(&sk);
    } else {
        sb_printf(sb, "error %s", err);
    }
    sb_putc(sb, '\n');
    smap_free(&defs);
    free(text);
}

static void dump_expr(StrBuf *sb, size_t n, const char *expr, const StrMap *itabs)
{
    char *norm = csrc_normalize_expr(expr);
    StrList sp = csrc_split_top_level(expr, ',');
    CTernary tb;
    bool has_tb = csrc_ternary_branches(expr, &tb);
    CSpawn cs;
    bool has_cs = csrc_cond_spawn(expr, &cs);
    StrMap env1, env2;
    CEnv e0 = {NULL, itabs}, e1, e2;
    sb_printf(sb, "x %zu ", n);
    put_q(sb, expr);
    sb_puts(sb, "\n  norm ");
    put_q(sb, norm);
    sb_puts(sb, "\n  split ");
    put_qlist(sb, &sp);
    sb_puts(sb, "\n  tern ");
    if (has_tb) {
        put_q(sb, tb.cond);
        sb_putc(sb, ' ');
        put_q(sb, tb.a);
        sb_putc(sb, ' ');
        put_q(sb, tb.b);
        csrc_ternary_free(&tb);
    } else {
        sb_puts(sb, "none");
    }
    sb_puts(sb, "\n  spawn ");
    if (has_cs) {
        put_q(sb, cs.prefix);
        sb_putc(sb, ' ');
        put_q(sb, cs.mid);
        sb_putc(sb, ' ');
        put_q(sb, cs.args);
        csrc_spawn_free(&cs);
    } else {
        sb_puts(sb, "none");
    }
    sb_printf(sb, "\n  flags ver=%d vc=%s stance=%s\n", csrc_uses_version(expr) ? 1 : 0, tri(csrc_vc_test(expr)), tri(csrc_stance_test(expr)));
    smap_init(&env1);
    smap_init(&env2);
    bind_names(&env1, norm, false);
    bind_names(&env2, norm, true);
    e1.vars = &env1;
    e1.tables = itabs;
    e2.vars = &env2;
    e2.tables = itabs;
    sb_puts(sb, "  e0 ");
    put_outcome(sb, expr, &e0);
    sb_puts(sb, "\n  e1 ");
    put_outcome(sb, expr, &e1);
    sb_puts(sb, "\n  e2 ");
    put_outcome(sb, expr, &e2);
    sb_putc(sb, '\n');
    smap_free(&env1);
    smap_free(&env2);
    strlist_free(&sp);
    free(norm);
}

static void dump_file(const char *src_dir, const char *out_dir, const char *fname, int64_t k)
{
    char *path = util_path_join(src_dir, fname);
    char *raw = util_read_text(path);
    StrBuf sb;
    char stem[256];
    char *stripped, *outpath, *outname;
    StrMap funcs, tables, itabs;
    Corpus corpus;
    size_t it = 0;
    const char *key;
    SmapVal val;
    if (!raw) util_die("cannot read %s", path);
    snprintf(stem, sizeof stem, "%.*s", (int)(strlen(fname) - 2), fname);
    sb_init(&sb);
    sb_printf(&sb, "# csrc/%s.txt\nfile %s\n", stem, fname);
    stripped = csrc_strip_comments(raw);
    sb_printf(&sb, "strip %zu %016llx\n", strlen(stripped), (unsigned long long)util_fnv1a64(stripped, strlen(stripped)));
    funcs = csrc_parse_functions(stripped);
    sb_printf(&sb, "functions %zu\n", smap_len(&funcs));
    while (smap_next(&funcs, &it, &key, &val)) {
        const CFunc *fn = val.p;
        sb_printf(&sb, "fn %s start=%lld lines=%zu head=", fn->name, (long long)fn->line_start, fn->lines.n);
        put_q(&sb, fn->head);
        sb_putc(&sb, '\n');
        for (size_t i = 0; i < fn->lines.n; i++) {
            sb_printf(&sb, "  L %lld ", (long long)fn->lines.v[i].line);
            put_q(&sb, fn->lines.v[i].text);
            sb_putc(&sb, '\n');
        }
    }
    tables = csrc_parse_tables(stripped, raw);
    sb_printf(&sb, "tables %zu\n", smap_len(&tables));
    it = 0;
    while (smap_next(&tables, &it, &key, &val)) {
        const CTable *t = val.p;
        sb_printf(&sb, "tbl %s pos=%lld end=%lld rows=%zu\n", t->name, (long long)t->pos, (long long)t->end, t->rows.n);
        for (size_t r = 0; r < t->rows.n; r++) {
            sb_printf(&sb, "  row %zu %zu", r, t->rows.v[r].n);
            for (size_t e = 0; e < t->rows.v[r].n; e++) {
                sb_putc(&sb, ' ');
                put_q(&sb, t->rows.v[r].v[e]);
            }
            sb_putc(&sb, '\n');
        }
        for (size_t r = 0; r < t->entry_comments.n; r++) {
            sb_printf(&sb, "  cmt %zu %zu", r, t->entry_comments.v[r].n);
            for (size_t e = 0; e < t->entry_comments.v[r].n; e++) {
                sb_putc(&sb, ' ');
                put_q(&sb, t->entry_comments.v[r].v[e]);
            }
            sb_putc(&sb, '\n');
        }
    }
    itabs = csrc_parse_int_tables(stripped);
    sb_printf(&sb, "inttables %zu\n", smap_len(&itabs));
    it = 0;
    while (smap_next(&itabs, &it, &key, &val)) {
        sb_printf(&sb, "itbl %s ", key);
        put_item(&sb, val.p);
        sb_putc(&sb, '\n');
    }
    sb_printf(&sb, "scan K=%lld\n", (long long)k);
    smap_init(&corpus.seen);
    memset(&corpus.order, 0, sizeof corpus.order);
    it = 0;
    while (smap_next(&funcs, &it, &key, &val)) dump_function_scan(&sb, val.p, k, &corpus);
    sb_printf(&sb, "exprs %zu\n", corpus.order.n);
    for (size_t i = 0; i < corpus.order.n; i++) dump_expr(&sb, i, corpus.order.v[i], &itabs);
    outname = util_xmalloc(strlen(stem) + 5);
    sprintf(outname, "%s.txt", stem);
    outpath = util_path_join(out_dir, outname);
    if (!util_write_bytes(outpath, sb.s, sb.len)) util_die("cannot write %s", outpath);
    free(outpath);
    free(outname);
    smap_free(&corpus.seen);
    strlist_free(&corpus.order);
    csrc_int_tables_free(&itabs);
    csrc_tables_free(&tables);
    csrc_funcs_free(&funcs);
    free(stripped);
    sb_free(&sb);
    free(raw);
    free(path);
}

int dump_csrc(const DumpOpts *opts)
{
    const char *env = getenv("MVC2_DUMP_SAMPLE");
    int64_t k = 1;
    char *src_dir = util_path_join(opts->root, "src");
    char *out_dir = util_path_join(opts->out_dir, "csrc");
    char *pat_path;
    StrList files;
    StrBuf pats;
    const char *name, *pattern;
    int flags;
    if (env && !util_py_int(env, 10, &k)) util_die("MVC2_DUMP_SAMPLE is not an integer: %s", env);
    if (k < 1) util_die("MVC2_DUMP_SAMPLE must be at least 1");
    if (!util_mkdirs(out_dir)) util_die("cannot create %s", out_dir);
    sb_init(&pats);
    for (size_t i = 0; csrc_pattern_info(i, &name, &pattern, &flags); i++) {
        sb_printf(&pats, "%s %d ", name, flags & (2 | 8 | 16));
        put_q(&pats, pattern);
        sb_putc(&pats, '\n');
    }
    pat_path = util_path_join(out_dir, "_patterns.txt");
    if (!util_write_bytes(pat_path, pats.s, pats.len)) util_die("cannot write %s", pat_path);
    free(pat_path);
    sb_free(&pats);
    files = util_list_dir(src_dir, "*.c");
    for (size_t i = 0; i < files.n; i++) dump_file(src_dir, out_dir, files.v[i], k);
    strlist_free(&files);
    free(src_dir);
    free(out_dir);
    return 0;
}
