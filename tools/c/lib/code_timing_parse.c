/* code_timing_parse.c: the statement half of the CT1 reader (code_timing.py 39-337): the error slot, unknown_log, the
 * routine's preprocessor, the statement parser and the caches of _tree and _local_tables.
 *
 * The parser's offsets follow the Python's: `p` may pass the end of the text by one (after a `case` label that runs to
 * the end), and every test against the end is `p >= len`, as the Python's `self.p >= len(t)`. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "code_timing.h"
#include "code_timing_priv.h"
#include "csrc.h"
#include "pyre.h"
#include "util.h"

/* ---- the error slot ---- */

CtErr code_timing_err;

void code_timing_err_clear(void)
{
    free(code_timing_err.text);
    free(code_timing_err.repr);
    memset(&code_timing_err, 0, sizeof code_timing_err);
}

CtStatus ct_unsupported(const char *fmt, ...)
{
    StrBuf sb;
    va_list ap;
    sb_init(&sb);
    va_start(ap, fmt);
    sb_vprintf(&sb, fmt, ap);
    va_end(ap);
    code_timing_err_clear();
    code_timing_err.text = sb_take(&sb);
    return CT_UNSUPPORTED;
}

CtStatus ct_internal(const char *cls, const char *msg)
{
    StrBuf sb;
    char *r = code_timing_py_repr_str(msg);
    sb_init(&sb);
    sb_printf(&sb, "%s(%s)", cls, r);
    free(r);
    code_timing_err_clear();
    code_timing_err.cls = cls;
    code_timing_err.repr = sb_take(&sb);
    return CT_INTERNAL;
}

/* ---- unknown_log ---- */

CtLog code_timing_unknown_log;

void code_timing_log(const char *name, const char *text)
{
    CtLogLine l;
    l.name = util_xstrdup(name);
    l.text = util_xstrdup(text);
    VEC_PUSH(&code_timing_unknown_log, l);
}

void code_timing_log_clear(void)
{
    for (size_t i = 0; i < code_timing_unknown_log.n; i++) {
        free(code_timing_unknown_log.v[i].name);
        free(code_timing_unknown_log.v[i].text);
    }
    VEC_FREE(&code_timing_unknown_log);
}

/* ---- the build ---- */

const CtDefine CODE_TIMING_BUILD_DEFINES[CODE_TIMING_N_BUILD_DEFINES] = {{"TARGET_DC", 1}, {"HOST_PORT", 1}, {"BUILD_DATE", 20000529}};
const char *const CODE_TIMING_UNDEFINED[CODE_TIMING_N_UNDEFINED] = {"ROM_BOARD"};

static bool build_define(const char *name, int64_t *v)
{
    for (size_t i = 0; i < CODE_TIMING_N_BUILD_DEFINES; i++) {
        if (strcmp(CODE_TIMING_BUILD_DEFINES[i].name, name) == 0) {
            if (v) *v = CODE_TIMING_BUILD_DEFINES[i].value;
            return true;
        }
    }
    return false;
}

static bool build_undefined(const char *name)
{
    for (size_t i = 0; i < CODE_TIMING_N_UNDEFINED; i++)
        if (strcmp(CODE_TIMING_UNDEFINED[i], name) == 0) return true;
    return false;
}

/* ---- nodes ---- */

static const char *const KIND_NAMES[] = {"block", "if",     "while", "for",  "do",    "switch", "case", "default",
                                         "break", "continue", "return", "goto", "label", "expr",   "empty"};

const char *code_timing_kind_name(CtKind k)
{
    if ((size_t)k >= sizeof KIND_NAMES / sizeof KIND_NAMES[0]) util_die("code_timing: no node kind %d", (int)k);
    return KIND_NAMES[k];
}

static CtNode *node_new(CtKind kind, int64_t line, const char *text, size_t textlen)
{
    CtNode *n = util_xcalloc(1, sizeof *n);
    n->kind = kind;
    n->line = line;
    n->text = text ? util_xstrndup(text, textlen) : util_xstrdup("");
    return n;
}

void code_timing_node_free(CtNode *n)
{
    if (!n) return;
    code_timing_node_free(n->a);
    code_timing_node_free(n->b);
    for (size_t i = 0; i < n->items.n; i++) code_timing_node_free(n->items.v[i]);
    VEC_FREE(&n->items);
    free(n->text);
    free(n);
}

/* ---- _directive_value ---- */

typedef struct {
    char *bad; /* the first name neither defined nor undefined */
} DefinedCtx;

/* The nested `defined` of _directive_value: "1" or "0", or the first unknown name kept in ctx (the Python raises there). */
static char *ct_directive_value_defined(const PyReMatch *m, void *vctx)
{
    DefinedCtx *ctx = vctx;
    char *name;
    const char *r;
    if (ctx->bad) return util_xstrdup("");
    name = pyre_m_group(m, 1);
    if (!name || !name[0]) {
        free(name);
        name = pyre_m_group(m, 2);
    }
    if (!build_define(name, NULL) && !build_undefined(name)) {
        ctx->bad = name;
        return util_xstrdup("");
    }
    r = build_define(name, NULL) ? "1" : "0";
    free(name);
    return util_xstrdup(r);
}

static bool directive_lookup(void *ctx, const char *name, int64_t *out)
{
    (void)ctx;
    if (build_define(name, out)) return true;
    if (build_undefined(name)) {
        *out = 0;
        return true;
    }
    return false;
}

CtStatus ct_directive_value(const char *expr, bool *out)
{
    DefinedCtx ctx = {NULL};
    char *e = pyre_sub_fn(pyre_cached("\\bdefined\\s*\\(\\s*(\\w+)\\s*\\)|\\bdefined\\s+(\\w+)", 0), ct_directive_value_defined, &ctx, expr, 0,
                          NULL);
    int64_t v;
    if (ctx.bad) {
        CtStatus st = ct_unsupported("defined() of a name the build neither defines nor leaves undefined: %s", ctx.bad);
        free(ctx.bad);
        free(e);
        return st;
    }
    if (!code_timing_evaluate(e, directive_lookup, NULL, &v)) {
        char *s = util_py_strip(expr);
        CtStatus st = ct_unsupported("a preprocessor condition the reader cannot evaluate: %s", s);
        free(s);
        free(e);
        return st;
    }
    free(e);
    *out = v != 0;
    return CT_OK;
}

/* ---- _preprocess ---- */

typedef struct {
    bool on, taken, outer;
} CtIfFrame;

static bool stack_on(const CtIfFrame *f, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (!(f[i].on && f[i].outer)) return false;
    return true;
}

CtStatus ct_preprocess(const CLineVec *lines, CtPLineVec *out)
{
    VEC(CtIfFrame) stack = {0};
    PyRe *re = pyre_cached("\\s*#\\s*(\\w+)\\s*(.*)$", 0);
    CtStatus st = CT_OK;
    memset(out, 0, sizeof *out);
    for (size_t li = 0; li < lines->n && st == CT_OK; li++) {
        const CLine *l = &lines->v[li];
        PyReMatch *m = pyre_match(re, l->text, 0, PYRE_END);
        char *word, *rest;
        bool outer;
        if (!m) {
            if (stack_on(stack.v, stack.n)) {
                CtPLine pl;
                pl.line = l->line;
                pl.text = l->text;
                VEC_PUSH(out, pl);
            }
            continue;
        }
        word = pyre_m_group(m, 1);
        rest = pyre_m_group(m, 2);
        pyre_match_free(m);
        outer = stack_on(stack.v, stack.n);
        if (strcmp(word, "if") == 0 || strcmp(word, "ifdef") == 0 || strcmp(word, "ifndef") == 0) {
            bool on = false;
            if (strcmp(word, "if") == 0) {
                if (outer) st = ct_directive_value(rest, &on);
            } else if (outer) {
                StrList parts = util_py_split_ws(rest);
                const char *name = parts.n ? parts.v[0] : "";
                if (!build_define(name, NULL) && !build_undefined(name))
                    st = ct_unsupported("#%s of a name the build neither defines nor leaves undefined: %s", word, name);
                else on = build_define(name, NULL) == (strcmp(word, "ifdef") == 0);
                strlist_free(&parts);
            }
            if (st == CT_OK) {
                CtIfFrame f;
                f.on = on;
                f.taken = on;
                f.outer = outer;
                VEC_PUSH(&stack, f);
            }
        } else if (strcmp(word, "elif") == 0 && stack.n) {
            CtIfFrame *f = &stack.v[stack.n - 1];
            bool on = false;
            if (!f->taken && f->outer) st = ct_directive_value(rest, &on);
            if (st == CT_OK) {
                f->on = on;
                f->taken = f->taken || on;
            }
        } else if (strcmp(word, "else") == 0 && stack.n) {
            CtIfFrame *f = &stack.v[stack.n - 1];
            f->on = !f->taken && f->outer;
            f->taken = true;
        } else if (strcmp(word, "endif") == 0 && stack.n) {
            stack.n--;
        } else {
            st = ct_unsupported("a preprocessor line inside the routine: #%s", word);
        }
        free(word);
        free(rest);
    }
    if (st == CT_OK && stack.n) st = ct_unsupported("an unclosed #if");
    VEC_FREE(&stack);
    if (st != CT_OK) VEC_FREE(out);
    return st;
}

/* ---- _Parser ---- */

typedef struct CtParser {
    VEC(size_t) starts;
    VEC(int64_t) file_lines;
    char *text;
    size_t len;
    size_t p;
    int depth;
} CtParser;

static CtStatus ct_parser_init(CtParser *ps, const CFunc *fn)
{
    CtPLineVec pre;
    StrBuf sb;
    size_t off = 0;
    CtStatus st;
    memset(ps, 0, sizeof *ps);
    if ((st = ct_preprocess(&fn->lines, &pre)) != CT_OK) return st;
    sb_init(&sb);
    for (size_t i = 0; i < pre.n; i++) {
        size_t n = strlen(pre.v[i].text);
        VEC_PUSH(&ps->starts, off);
        VEC_PUSH(&ps->file_lines, pre.v[i].line);
        if (i) sb_putc(&sb, '\n');
        sb_putn(&sb, pre.v[i].text, n);
        off += n + 1;
    }
    VEC_FREE(&pre);
    ps->len = sb.len;
    ps->text = sb_take(&sb);
    return CT_OK;
}

static void ct_parser_free(CtParser *ps)
{
    VEC_FREE(&ps->starts);
    VEC_FREE(&ps->file_lines);
    free(ps->text);
}

static int64_t ct_parser_line(const CtParser *ps, size_t pos)
{
    size_t lo = 0, hi = ps->starts.n; /* bisect_right */
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (pos < ps->starts.v[mid]) hi = mid;
        else lo = mid + 1;
    }
    if (!ps->file_lines.n) util_die("code_timing: line() of an empty routine (the Python raises IndexError)");
    return ps->file_lines.v[lo ? lo - 1 : 0];
}

static void ct_parser_ws(CtParser *ps)
{
    while (ps->p < ps->len && util_py_isspace((unsigned char)ps->text[ps->p])) ps->p++;
}

/* Skip a string or character literal that starts at *k (the quote); *k ends on the closing quote or past the end. */
static void skip_quote(const char *t, size_t len, size_t *k)
{
    char ch = t[*k];
    size_t i = *k + 1;
    while (i < len && t[i] != ch) i += t[i] == '\\' ? 2 : 1;
    *k = i;
}

static CtStatus ct_parser_close(const CtParser *ps, size_t i, size_t *out)
{
    const char *t = ps->text;
    int64_t depth = 0;
    size_t k = i;
    while (k < ps->len) {
        char ch = t[k];
        if (ch == '"' || ch == '\'') {
            skip_quote(t, ps->len, &k);
        } else if (ch == '(' || ch == '[' || ch == '{') {
            depth++;
        } else if (ch == ')' || ch == ']' || ch == '}') {
            depth--;
            if (depth == 0) {
                *out = k;
                return CT_OK;
            }
        }
        k++;
    }
    return ct_unsupported("unbalanced brackets");
}

static CtStatus ct_parser_paren(CtParser *ps, char **out)
{
    size_t end;
    CtStatus st;
    ct_parser_ws(ps);
    if (ps->p >= ps->len || ps->text[ps->p] != '(') return ct_unsupported("expected (");
    if ((st = ct_parser_close(ps, ps->p, &end)) != CT_OK) return st;
    *out = util_xstrndup(ps->text + ps->p + 1, end - ps->p - 1);
    ps->p = end + 1;
    return CT_OK;
}

static CtStatus ct_parser_until_semicolon(CtParser *ps, size_t *start, size_t *n)
{
    const char *t = ps->text;
    size_t k = ps->p;
    while (k < ps->len) {
        char ch = t[k];
        if (ch == '"' || ch == '\'') {
            skip_quote(t, ps->len, &k);
        } else if (ch == '(' || ch == '[' || ch == '{') {
            CtStatus st = ct_parser_close(ps, k, &k);
            if (st != CT_OK) return st;
        } else if (ch == ')' || ch == ']' || ch == '}') {
            return ct_unsupported("unbalanced brackets");
        } else if (ch == ';') {
            *start = ps->p;
            *n = k - ps->p;
            ps->p = k + 1;
            return CT_OK;
        }
        k++;
    }
    return ct_unsupported("statement without a semicolon");
}

/* word_at: the length of the _WORD_RE match at p, 0 for none. */
static size_t ct_parser_word_at(const CtParser *ps)
{
    PyReMatch *m;
    size_t n;
    if (ps->p > ps->len) return 0;
    m = pyre_match(ct_word_re(), ps->text, ps->p, PYRE_END);
    if (!m) return 0;
    n = (size_t)(pyre_m_end(m, 0) - pyre_m_start(m, 0));
    pyre_match_free(m);
    return n;
}

static bool word_is(const CtParser *ps, size_t wlen, const char *w)
{
    return wlen == strlen(w) && strncmp(ps->text + ps->p, w, wlen) == 0;
}

static CtStatus ct_parser_stmt(CtParser *ps, CtNode **out);

static CtStatus ct_parser_block(CtParser *ps, CtNode **out)
{
    CtNode *node = node_new(CTK_BLOCK, ct_parser_line(ps, ps->p), NULL, 0);
    ps->p++; /* { */
    for (;;) {
        CtNode *item;
        CtStatus st;
        ct_parser_ws(ps);
        if (ps->p >= ps->len) {
            code_timing_node_free(node);
            return ct_unsupported("unbalanced braces");
        }
        if (ps->text[ps->p] == '}') {
            ps->p++;
            *out = node;
            return CT_OK;
        }
        if ((st = ct_parser_stmt(ps, &item)) != CT_OK) {
            code_timing_node_free(node);
            return st;
        }
        VEC_PUSH(&node->items, item);
    }
}

static CtStatus stmt_inner(CtParser *ps, CtNode **out)
{
    const char *t = ps->text;
    int64_t ln;
    char ch;
    size_t wlen;
    CtStatus st;
    *out = NULL;
    ct_parser_ws(ps);
    if (ps->p >= ps->len) return ct_unsupported("unexpected end of the routine");
    ln = ct_parser_line(ps, ps->p);
    ch = t[ps->p];
    if (ch == '#') return ct_unsupported("a preprocessor line inside the routine");
    if (ch == '{') return ct_parser_block(ps, out);
    if (ch == ';') {
        ps->p++;
        *out = node_new(CTK_EMPTY, ln, NULL, 0);
        return CT_OK;
    }
    wlen = ct_parser_word_at(ps);
    if (word_is(ps, wlen, "if") || word_is(ps, wlen, "while") || word_is(ps, wlen, "for") || word_is(ps, wlen, "switch")) {
        CtKind kind = t[ps->p] == 'i' ? CTK_IF : t[ps->p] == 'w' ? CTK_WHILE : t[ps->p] == 'f' ? CTK_FOR : CTK_SWITCH;
        char *cond;
        CtNode *body, *node;
        ps->p += wlen;
        if ((st = ct_parser_paren(ps, &cond)) != CT_OK) return st;
        if ((st = ct_parser_stmt(ps, &body)) != CT_OK) {
            free(cond);
            return st;
        }
        node = node_new(kind, ln, NULL, 0);
        free(node->text);
        node->text = cond;
        node->a = body;
        if (kind == CTK_IF) {
            ct_parser_ws(ps);
            if (word_is(ps, ct_parser_word_at(ps), "else")) {
                ps->p += 4;
                if ((st = ct_parser_stmt(ps, &node->b)) != CT_OK) {
                    code_timing_node_free(node);
                    return st;
                }
            }
        }
        *out = node;
        return CT_OK;
    }
    if (word_is(ps, wlen, "do")) {
        CtNode *body, *node;
        char *cond;
        ps->p += 2;
        if ((st = ct_parser_stmt(ps, &body)) != CT_OK) return st;
        ct_parser_ws(ps);
        if (!word_is(ps, ct_parser_word_at(ps), "while")) {
            code_timing_node_free(body);
            return ct_unsupported("do without while");
        }
        ps->p += 5;
        if ((st = ct_parser_paren(ps, &cond)) != CT_OK) {
            code_timing_node_free(body);
            return st;
        }
        ct_parser_ws(ps);
        if (ps->p < ps->len && t[ps->p] == ';') ps->p++;
        node = node_new(CTK_DO, ln, NULL, 0);
        free(node->text);
        node->text = cond;
        node->a = body;
        *out = node;
        return CT_OK;
    }
    if (word_is(ps, wlen, "break") || word_is(ps, wlen, "continue")) {
        CtKind kind = wlen == 5 ? CTK_BREAK : CTK_CONTINUE;
        size_t s, n;
        ps->p += wlen;
        if ((st = ct_parser_until_semicolon(ps, &s, &n)) != CT_OK) return st;
        *out = node_new(kind, ln, NULL, 0);
        return CT_OK;
    }
    if (word_is(ps, wlen, "goto")) {
        size_t s, n;
        char *raw, *str;
        ps->p += 4;
        if ((st = ct_parser_until_semicolon(ps, &s, &n)) != CT_OK) return st;
        raw = util_xstrndup(t + s, n);
        str = util_py_strip(raw);
        free(raw);
        *out = node_new(CTK_GOTO, ln, NULL, 0);
        free((*out)->text);
        (*out)->text = str;
        return CT_OK;
    }
    if (word_is(ps, wlen, "return")) {
        size_t s, n;
        ps->p += 6;
        if ((st = ct_parser_until_semicolon(ps, &s, &n)) != CT_OK) return st;
        *out = node_new(CTK_RETURN, ln, t + s, n);
        return CT_OK;
    }
    if (word_is(ps, wlen, "case")) {
        size_t k;
        ps->p += 4;
        k = ps->p;
        while (k < ps->len && !(t[k] == ':' && !(k + 1 < ps->len && t[k + 1] == ':'))) {
            if (t[k] == '(' || t[k] == '[') {
                if ((st = ct_parser_close(ps, k, &k)) != CT_OK) return st;
            }
            k++;
        }
        *out = node_new(CTK_CASE, ln, t + ps->p, k > ps->p ? k - ps->p : 0);
        ps->p = k + 1;
        return CT_OK;
    }
    if (word_is(ps, wlen, "default")) {
        ps->p += 7;
        ct_parser_ws(ps);
        if (ps->p < ps->len && t[ps->p] == ':') {
            ps->p++;
            *out = node_new(CTK_DEFAULT, ln, NULL, 0);
            return CT_OK;
        }
        return ct_unsupported("default without a colon");
    }
    if (wlen) {
        size_t q = ps->p + wlen;
        while (q < ps->len && (t[q] == ' ' || t[q] == '\t')) q++;
        if (q < ps->len && t[q] == ':' && !(q + 1 < ps->len && t[q + 1] == ':')) {
            *out = node_new(CTK_LABEL, ln, t + ps->p, wlen);
            ps->p = q + 1;
            return CT_OK;
        }
    }
    {
        size_t s, n;
        if ((st = ct_parser_until_semicolon(ps, &s, &n)) != CT_OK) return st;
        *out = node_new(CTK_EXPR, ln, t + s, n);
        return CT_OK;
    }
}

static CtStatus ct_parser_stmt(CtParser *ps, CtNode **out)
{
    CtStatus st;
    if (++ps->depth > CT_MAX_RECURSION / 2)
        util_die("code_timing parse_body: statements nested past %d levels (the Python raises RecursionError)", CT_MAX_RECURSION / 2);
    st = stmt_inner(ps, out);
    ps->depth--;
    return st;
}

CtStatus code_timing_parse_body(const CFunc *fn, CtNode **out)
{
    CtParser ps;
    CtStatus st = ct_parser_init(&ps, fn);
    *out = NULL;
    if (st != CT_OK) return st;
    ct_parser_ws(&ps);
    if (ps.p >= ps.len || ps.text[ps.p] != '{') st = ct_unsupported("no body");
    else st = ct_parser_block(&ps, out);
    ct_parser_free(&ps);
    return st;
}

/* ---- the caches, keyed by the CFunc's address ---- */

typedef struct {
    const CFunc *fn;
    CtNode *tree;  /* or NULL with */
    char *refusal; /* the Unsupported text */
    StrMap *tables;
} CacheEntry;

static struct {
    CacheEntry *slots; /* fn == NULL is empty */
    size_t nslots, n;
} cache;

static size_t ptr_hash(const void *p)
{
    uint64_t k = (uint64_t)(uintptr_t)p;
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return (size_t)k;
}

static CacheEntry *cache_entry(const CFunc *fn)
{
    size_t j;
    if ((cache.n + 1) * 2 > cache.nslots) {
        size_t nn = cache.nslots ? cache.nslots * 2 : 256;
        CacheEntry *ns = util_xcalloc(nn, sizeof *ns);
        for (size_t i = 0; i < cache.nslots; i++) {
            if (!cache.slots[i].fn) continue;
            j = ptr_hash(cache.slots[i].fn) & (nn - 1);
            while (ns[j].fn) j = (j + 1) & (nn - 1);
            ns[j] = cache.slots[i];
        }
        free(cache.slots);
        cache.slots = ns;
        cache.nslots = nn;
    }
    j = ptr_hash(fn) & (cache.nslots - 1);
    while (cache.slots[j].fn && cache.slots[j].fn != fn) j = (j + 1) & (cache.nslots - 1);
    if (!cache.slots[j].fn) {
        cache.slots[j].fn = fn;
        cache.n++;
    }
    return &cache.slots[j];
}

static void tables_free(StrMap *m)
{
    size_t it = 0;
    const char *k;
    SmapVal v;
    while (smap_next(m, &it, &k, &v)) {
        strlist_free(v.p);
        free(v.p);
    }
    smap_free(m);
    free(m);
}

static unsigned reader_generation = 1;

unsigned code_timing_reader_generation(void) { return reader_generation; }

void code_timing_reader_caches_clear(void)
{
    reader_generation++;
    if (!reader_generation) reader_generation = 1;
    for (size_t i = 0; i < cache.nslots; i++) {
        CacheEntry *e = &cache.slots[i];
        if (!e->fn) continue;
        code_timing_node_free(e->tree);
        free(e->refusal);
        if (e->tables) tables_free(e->tables);
    }
    free(cache.slots);
    memset(&cache, 0, sizeof cache);
}

CtStatus code_timing_tree(const CFunc *fn, const CtNode **out)
{
    CacheEntry *e = cache_entry(fn);
    *out = NULL;
    if (!e->tree && !e->refusal) {
        CtNode *tree;
        CtStatus st = code_timing_parse_body(fn, &tree);
        if (st == CT_UNSUPPORTED) {
            e = cache_entry(fn);
            e->refusal = util_xstrdup(code_timing_err.text);
            return st;
        }
        if (st != CT_OK) return st; /* not cached, as the Python's other exceptions */
        e = cache_entry(fn);
        e->tree = tree;
    }
    if (e->refusal) return ct_unsupported("%s", e->refusal);
    *out = e->tree;
    return CT_OK;
}

/* ---- _params, _param_names, _local_tables ---- */

StrList ct_param_names(const char *text)
{
    StrList out = {0};
    StrList parts = util_py_split(text, ",");
    for (size_t i = 0; i < parts.n; i++) {
        char *s = util_py_strip(parts.v[i]);
        bool skip = strcmp(s, "") == 0 || strcmp(s, "void") == 0;
        free(s);
        if (skip) continue;
        {
            PyReFindall w = pyre_findall(ct_word_re(), parts.v[i], 0, PYRE_END);
            strlist_push(&out, w.n ? w.v[w.n - 1] : "");
            pyre_findall_free(&w);
        }
    }
    strlist_free(&parts);
    return out;
}

StrList code_timing_params(const CFunc *fn)
{
    StrList out = {0};
    const char *head = fn->head ? fn->head : "";
    PyReMatch *m = pyre_search(pyre_cached("\\((.*)\\)", 0), head, 0, PYRE_END);
    if (m) {
        char *g = pyre_m_group(m, 1);
        out = ct_param_names(g);
        free(g);
        pyre_match_free(m);
    }
    return out;
}

CtStatus code_timing_local_tables(const CFunc *fn, const StrMap **out)
{
    CacheEntry *e = cache_entry(fn);
    if (!e->tables) {
        char *text = csrc_func_text(fn);
        StrMap tabs = csrc_parse_tables(text, NULL);
        StrMap *m = util_xmalloc(sizeof *m);
        size_t it = 0;
        const char *k;
        SmapVal v;
        smap_init(m);
        while (smap_next(&tabs, &it, &k, &v)) {
            const CTable *t = v.p;
            StrList *row = util_xcalloc(1, sizeof *row);
            if (t->rows.n)
                for (size_t i = 0; i < t->rows.v[0].n; i++) strlist_push(row, t->rows.v[0].v[i]);
            smap_set(m, k, smap_val_p(row));
        }
        csrc_tables_free(&tabs);
        free(text);
        e = cache_entry(fn);
        e->tables = m;
    }
    *out = e->tables;
    return CT_OK;
}
