/* flash_call: tools/move_editor/flash_call.py in C (see flash_call.h). One C function for each Python function, in the
 * Python's order, with the Python name in a comment.
 *
 * The Python's exceptions: every helper that can raise (through code_timing's _tree, _match_close, _unparen,
 * _strip_ptr_cast, _end_arg, _flag_test, the path runner, or its own `raise ct.Unsupported`) returns a CtStatus, and
 * flash_call_find's handler takes the place of `except ct._REFUSALS`. A helper's answer that the Python gives as a
 * string (the reason of a None) is a malloc'ed char * out parameter, NULL when the helper gave its other value.
 *
 * Sets: a frozenset of fighter names is a StrList without repeats in the order the names were added. The one place
 * where the Python reads a set's order, `next(iter(bound), "pl_w")` in _flash_call, takes the first name added; every
 * bound set the game's source gives holds one name, so the order does not show. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "code_timing_priv.h"
#include "flash_call.h"

const char *const FLASH_CALL_ROUTINES[FLASH_CALL_N_ROUTINES] = {
    "pl_hyper_start", "pl_hyper_flash", "pl_hyper_scr_flash", "pl_hyper_lvup_flash", "pl_hyper_flash3", "pl_snap_flash",
};

#define FC_DEPTH 4 /* _DEPTH */

/* ---- the regexes ---- */

static PyRe *flash_re(void) /* _FLASH_RE */
{
    return pyre_cached("\\b(pl_hyper_start|pl_hyper_flash|pl_hyper_scr_flash|pl_hyper_lvup_flash|pl_hyper_flash3|pl_snap_flash)\\s*\\(", 0);
}
static PyRe *flag_re(void) /* _FLAG_RE */
{
    return pyre_cached("\\b(\\w+)\\s*->\\s*cg_(type|prm)\\b", 0);
}
static PyRe *ge_re(void) /* _GE_RE */
{
    return pyre_cached("^\\s*pl_char_move2?\\s*\\((.+)\\)\\s*>=\\s*0\\s*$", PYRE_S);
}
static PyRe *set_re(void) /* _SET_RE */
{
    return pyre_cached("^\\s*pl_char_set2?\\s*\\(\\s*(?:\\(\\s*PLAYER_WORK\\s*\\*\\s*\\)\\s*)?(\\w+)\\s*,", 0);
}
static PyRe *move_re(void) /* _MOVE_RE */
{
    return pyre_cached("\\bpl_char_move2?\\s*\\(\\s*(?:\\(\\s*PLAYER_WORK\\s*\\*\\s*\\)\\s*)?(\\w+)\\s*\\)", 0);
}
static PyRe *routine_re(void) /* _ROUTINE_RE */
{
    return pyre_cached("(?:(\\+\\+|--)\\s*(\\w+)\\s*->\\s*(routine_\\d)\\b)|"
                       "(?:\\b(\\w+)\\s*->\\s*(routine_\\d)\\s*(\\+\\+|--|[-+*/|&^]?=(?!=))\\s*([^;]*))",
                       0);
}
static PyRe *stop_re(void) /* _STOP_RE */
{
    return pyre_cached("\\b(\\w+)\\s*->\\s*stop_move_flag\\s*(?:[|+]?=)(?!=)\\s*([^;]+)", 0);
}
static PyRe *ctr_re(void) /* _CTR_RE */
{
    return pyre_cached("\\b(\\w+)\\s*->\\s*cg_ctr\\b\\s*(?:[-+|&^]?=(?!=)|\\+\\+|--)|(?:\\+\\+|--)\\s*(\\w+)\\s*->\\s*cg_ctr\\b", 0);
}
/* _DISPATCH_RE.format(re.escape(name)) */
static PyRe *dispatch_re(const char *name)
{
    char *esc = pyre_escape(name);
    StrBuf sb;
    PyRe *re;
    sb_init(&sb);
    sb_printf(&sb, "\\b%s\\s*\\[\\s*(\\w+)\\s*->\\s*(routine_\\d)\\s*\\]", esc);
    re = pyre_cached(sb.s, 0);
    sb_free(&sb);
    free(esc);
    return re;
}

/* ---- small helpers ---- */

static char *fmt(const char *f, ...) UTIL_PRINTF(1, 2);
static char *fmt(const char *f, ...)
{
    StrBuf sb;
    va_list ap;
    sb_init(&sb);
    va_start(ap, f);
    sb_vprintf(&sb, f, ap);
    va_end(ap);
    return sb_take(&sb);
}

static bool has(const StrList *l, const char *s)
{
    for (size_t i = 0; i < l->n; i++)
        if (!strcmp(l->v[i], s)) return true;
    return false;
}

static void add(StrList *set, const char *s)
{
    if (!has(set, s)) strlist_push(set, s);
}

static bool is_flash_routine(const char *name)
{
    for (size_t i = 0; i < FLASH_CALL_N_ROUTINES; i++)
        if (!strcmp(FLASH_CALL_ROUTINES[i], name)) return true;
    return false;
}

static bool consts_lookup(void *ctx, const char *name, int64_t *out)
{
    SmapVal v;
    if (!smap_get(ctx, name, &v)) return false;
    *out = v.i;
    return true;
}

/* m.group(g) is the text t (a group that did not take part is None, never equal) */
static bool group_is(const PyReMatch *m, int g, const char *t)
{
    char *s = pyre_m_group(m, g);
    bool eq = s && !strcmp(s, t);
    free(s);
    return eq;
}

/* m.group(g) in set */
static bool group_in(const PyReMatch *m, int g, const StrList *set)
{
    char *s = pyre_m_group(m, g);
    bool in = s && has(set, s);
    free(s);
    return in;
}

static char *strip(const char *s)
{
    return util_py_strip(s);
}

static char *slice(const char *s, int64_t a, int64_t b)
{
    return util_xstrndup(s + a, (size_t)(b - a));
}

/* The Python's str() of the error a status stands for. */
static char *err_str(CtStatus st)
{
    const char *r = code_timing_err.repr ? code_timing_err.repr : "";
    const char *open;
    size_t n;
    if (st == CT_UNSUPPORTED) return util_xstrdup(code_timing_err.text ? code_timing_err.text : "");
    if (st == CT_NOEVAL) return util_xstrdup("");
    /* `Class('message')`: str() of a KeyError is the repr of its key, of the others the message. py-text-unverified for
     * a message with a quote or an escape in it: only the KeyError of code_timing_interp.c is raised today. */
    open = strchr(r, '(');
    if (!open) return util_xstrdup(r);
    open++;
    n = strlen(open);
    if (n && open[n - 1] == ')') n--;
    if (code_timing_err.cls && !strcmp(code_timing_err.cls, "KeyError")) return util_xstrndup(open, n);
    if (n >= 2 && (open[0] == '\'' || open[0] == '"')) return util_xstrndup(open + 1, n - 2);
    return util_xstrndup(open, n);
}

/* ---- the run's context ---- */

typedef struct Stage { /* _Stage */
    char *table;
    char *field;
    StrList entries;
} Stage;
typedef VEC(Stage *) Stages;

typedef struct Link { /* one element of _Site.chain: (node, "a" / "b" / loop kind, fighter names) */
    const CtNode *node;
    const char *br;
    const StrList *bound;
} Link;
typedef VEC(Link) Chain;

typedef struct Site { /* _Site */
    const Stage *stage;
    size_t index;
    char *func;
    int64_t line;
    Chain chain;
} Site;
typedef VEC(Site) Sites;

typedef struct Ctx {
    const StrMap *funcs, *tables, *consts;
    StrMap texts;            /* name -> fn.text, joined once */
    StrMap fields;           /* table -> its one routine counter, NULL when not exactly one */
    VEC(StrList *) bounds;   /* every frozenset of names the run made */
} Ctx;

static const CFunc *func_of(const Ctx *c, const char *name)
{
    return csrc_func_get(c->funcs, name);
}

static const char *text_of(Ctx *c, const char *name)
{
    SmapVal v;
    const CFunc *fn;
    if (smap_get(&c->texts, name, &v)) return v.p;
    fn = func_of(c, name);
    if (!fn) return NULL;
    v.p = csrc_func_text(fn);
    smap_set(&c->texts, name, v);
    return v.p;
}

static StrList *new_bound(Ctx *c)
{
    StrList *b = util_xcalloc(1, sizeof *b);
    VEC_PUSH(&c->bounds, b);
    return b;
}

static const CTable *table_of(const Ctx *c, const char *name)
{
    SmapVal v;
    return smap_get(c->tables, name, &v) ? v.p : NULL;
}

/* _entry */
static char *entry_of(const char *text)
{
    char *s = pyre_sub(pyre_cached("^\\s*(?:\\(.*\\)\\s*)?&?\\s*", 0), "", text, 0);
    char *out = strip(s);
    free(s);
    return out;
}

static StrList table_entries(const CTable *t)
{
    StrList out = {0};
    for (size_t i = 0; i < t->rows.v[0].n; i++) {
        char *e = entry_of(t->rows.v[0].v[i]);
        VEC_PUSH(&out, e);
    }
    return out;
}

/* `{m.group(2) for fn in funcs.values() for m in pat.finditer(fn.text)}` when it holds one counter; NULL otherwise */
static const char *table_field(Ctx *c, const char *name)
{
    SmapVal v;
    StrList fields = {0};
    size_t i = 0;
    const char *fname;
    SmapVal fv;
    PyRe *pat;
    if (smap_get(&c->fields, name, &v)) return v.p;
    pat = dispatch_re(name);
    while (smap_next(c->funcs, &i, &fname, &fv)) {
        PyReIter *it = pyre_finditer(pat, text_of(c, fname), 0, PYRE_END);
        PyReMatch *m;
        while ((m = pyre_iter_next(it))) {
            char *g = pyre_m_group(m, 2);
            add(&fields, g);
            free(g);
            pyre_match_free(m);
        }
        pyre_iter_free(it);
    }
    v.p = fields.n == 1 ? util_xstrdup(fields.v[0]) : NULL;
    smap_set(&c->fields, name, v);
    strlist_free(&fields);
    return v.p;
}

static Stage *stage_new(const char *table, const char *field, StrList entries)
{
    Stage *s = util_xcalloc(1, sizeof *s);
    s->table = util_xstrdup(table);
    s->field = util_xstrdup(field);
    s->entries = entries;
    return s;
}

static void stage_free(Stage *s)
{
    if (!s) return;
    free(s->table);
    free(s->field);
    strlist_free(&s->entries);
    free(s);
}

/* ---- _callees ---- */

typedef struct Todo {
    char *name;
    int depth;
} Todo;

static void callees(Ctx *c, const StrList *names, StrList *out)
{
    VEC(Todo) todo = {0};
    for (size_t i = 0; i < names->n; i++) {
        Todo t = {util_xstrdup(names->v[i]), 0};
        VEC_PUSH(&todo, t);
    }
    while (todo.n) {
        Todo cur = todo.v[--todo.n];
        const char *text = text_of(c, cur.name);
        if (text && cur.depth < FC_DEPTH) {
            PyReIter *it = pyre_finditer(ct_call_re(), text, 0, PYRE_END);
            PyReMatch *m;
            while ((m = pyre_iter_next(it))) {
                char *name = pyre_m_group(m, 1);
                if (group_is(m, 2, "(") && func_of(c, name) && !ct_is_engine_call(name) && !has(out, name)) {
                    Todo t = {util_xstrdup(name), cur.depth + 1};
                    strlist_push(out, name);
                    VEC_PUSH(&todo, t);
                }
                free(name);
                pyre_match_free(m);
            }
            pyre_iter_free(it);
        }
        free(cur.name);
    }
    VEC_FREE(&todo);
}

/* ---- _stages ---- */

static bool any_in(const StrList *names, const StrList *entries)
{
    for (size_t i = 0; i < names->n; i++)
        if (has(entries, names->v[i])) return true;
    return false;
}

static void stages_of(Ctx *c, const StrList *setters, const StrList *first, Stages *out)
{
    size_t i = 0;
    const char *name;
    SmapVal tv;
    Stages all = {0};
    VEC(bool) own = {0};
    bool any_own = false;
    while (smap_next(c->tables, &i, &name, &tv)) {
        const CTable *t = tv.p;
        StrList entries;
        const char *field;
        if (t->rows.n != 1) continue;
        entries = table_entries(t);
        if (!any_in(setters, &entries) || !(field = table_field(c, name))) {
            strlist_free(&entries);
            continue;
        }
        VEC_PUSH(&all, stage_new(name, field, entries));
    }
    for (size_t s = 0; s < all.n; s++) {
        bool o = any_in(first, &all.v[s]->entries);
        VEC_PUSH(&own, o);
        any_own = any_own || o;
    }
    if (!any_own) {
        *out = all;
        VEC_FREE(&own);
        return;
    }
    {
        StrList names = {0}, called = {0};
        memset(out, 0, sizeof *out);
        for (size_t s = 0; s < all.n; s++)
            if (own.v[s])
                for (size_t e = 0; e < all.v[s]->entries.n; e++) strlist_push(&names, all.v[s]->entries.v[e]);
        callees(c, &names, &called);
        for (size_t s = 0; s < all.n; s++) {
            bool keep = own.v[s];
            if (!keep)
                for (size_t e = 0; e < all.v[s]->entries.n; e++) {
                    const char *en = all.v[s]->entries.v[e];
                    if (has(setters, en) && !has(&called, en)) keep = true;
                }
            if (keep) VEC_PUSH(out, all.v[s]);
            else stage_free(all.v[s]);
        }
        strlist_free(&names);
        strlist_free(&called);
        VEC_FREE(&all);
        VEC_FREE(&own);
    }
}

/* ---- _bound_args ---- */

static CtStatus bound_args(Ctx *c, const char *text, int64_t start, const char *callee, const StrList *bound, StrList *out)
{
    int64_t close;
    char *inner, *s;
    StrList args = {0}, params;
    CtStatus st = ct_match_close(text, start, &close);
    if (st != CT_OK) return st;
    inner = slice(text, start + 1, close);
    s = strip(inner);
    if (*s) {
        StrList parts = ct_split_top(inner, ',');
        for (size_t i = 0; i < parts.n && st == CT_OK; i++) {
            char *a;
            st = ct_strip_ptr_cast(parts.v[i], &a);
            if (st == CT_OK) VEC_PUSH(&args, a);
        }
        strlist_free(&parts);
    }
    free(s);
    free(inner);
    if (st != CT_OK) {
        strlist_free(&args);
        return st;
    }
    params = code_timing_params(func_of(c, callee));
    for (size_t i = 0; i < params.n && i < args.n; i++) {
        char *a = strip(args.v[i]);
        if (has(bound, a)) add(out, params.v[i]);
        free(a);
    }
    strlist_free(&params);
    strlist_free(&args);
    return CT_OK;
}

/* ---- _find_sites ---- */

typedef struct Finder {
    Ctx *c;
    const Stage *stage;
    size_t index;
    Sites *out;
    Chain chain; /* the enclosing tests of the statement being read */
    VEC(const char *) stack;
} Finder;

static CtStatus fs_visit(Finder *f, const CtNode *n, const char *name, const StrList *bound);

static CtStatus fs_walk(Finder *f, const char *name, const StrList *bound)
{
    const CtNode *tree;
    CtStatus st;
    for (size_t i = 0; i < f->stack.n; i++)
        if (!strcmp(f->stack.v[i], name)) return ct_unsupported("%s is recursive or too deep", name);
    if (f->stack.n >= FC_DEPTH) return ct_unsupported("%s is recursive or too deep", name);
    st = code_timing_tree(func_of(f->c, name), &tree);
    if (st != CT_OK) return st;
    VEC_PUSH(&f->stack, name);
    st = fs_visit(f, tree, name, bound);
    f->stack.n--;
    return st;
}

static CtStatus fs_expr(Finder *f, const char *text, int64_t line, const char *name, const StrList *bound)
{
    PyReIter *it = pyre_finditer(ct_call_re(), text, 0, PYRE_END);
    PyReMatch *m;
    CtStatus st = CT_OK;
    while (st == CT_OK && (m = pyre_iter_next(it))) {
        char *callee = pyre_m_group(m, 1);
        if (group_is(m, 2, "(") && !ct_is_keyword(callee)) {
            PyReMatch *fm = pyre_match(flash_re(), text, (size_t)pyre_m_start(m, 0), PYRE_END);
            int64_t end = pyre_m_end(m, 0);
            if (fm) {
                int64_t close;
                pyre_match_free(fm);
                st = ct_match_close(text, end - 1, &close);
                if (st == CT_OK) {
                    char *inner = slice(text, end, close), *arg, *a;
                    StrList parts = ct_split_top(inner, ',');
                    st = ct_strip_ptr_cast(parts.v[0], &arg);
                    if (st == CT_OK) {
                        a = strip(arg);
                        if (has(bound, a)) {
                            Site s;
                            s.stage = f->stage;
                            s.index = f->index;
                            s.func = util_xstrdup(name);
                            s.line = line;
                            memset(&s.chain, 0, sizeof s.chain);
                            for (size_t i = 0; i < f->chain.n; i++) VEC_PUSH(&s.chain, f->chain.v[i]);
                            VEC_PUSH(f->out, s);
                        }
                        free(a);
                        free(arg);
                    }
                    strlist_free(&parts);
                    free(inner);
                }
            } else if (func_of(f->c, callee) && !ct_is_engine_call(callee) && !has(&f->stage->entries, callee)) {
                /* a call into another stage of the table is that stage's code, read as that stage */
                StrList *nb = new_bound(f->c);
                st = bound_args(f->c, text, end - 1, callee, bound, nb);
                if (st == CT_OK) st = fs_walk(f, callee, nb);
            }
        }
        free(callee);
        pyre_match_free(m);
    }
    pyre_iter_free(it);
    return st;
}

static bool is_loop(CtKind k)
{
    return k == CTK_WHILE || k == CTK_FOR || k == CTK_DO || k == CTK_SWITCH;
}

static CtStatus fs_visit(Finder *f, const CtNode *n, const char *name, const StrList *bound)
{
    CtStatus st = CT_OK;
    bool pushed = false;
    Link l;
    if (!n) return CT_OK;
    if (n->kind == CTK_EXPR || n->kind == CTK_RETURN) return fs_expr(f, n->text, n->line, name, bound);
    if (n->kind == CTK_IF || is_loop(n->kind)) {
        st = fs_expr(f, n->text, n->line, name, bound);
        if (st != CT_OK) return st;
    }
    l.node = n;
    l.bound = bound;
    if (n->kind == CTK_IF) {
        l.br = "a";
        VEC_PUSH(&f->chain, l);
        st = fs_visit(f, n->a, name, bound);
        f->chain.n--;
        if (st != CT_OK) return st;
        l.br = "b";
        VEC_PUSH(&f->chain, l);
        st = fs_visit(f, n->b, name, bound);
        f->chain.n--;
        return st;
    }
    if (is_loop(n->kind)) {
        l.br = code_timing_kind_name(n->kind);
        VEC_PUSH(&f->chain, l);
        pushed = true;
    }
    st = fs_visit(f, n->a, name, bound);
    if (st == CT_OK) st = fs_visit(f, n->b, name, bound);
    for (size_t i = 0; i < n->items.n && st == CT_OK; i++) st = fs_visit(f, n->items.v[i], name, bound);
    if (pushed) f->chain.n--;
    return st;
}

static CtStatus find_sites(Ctx *c, const Stage *stage, size_t index, Sites *out)
{
    const char *root = stage->entries.v[index];
    Finder f;
    StrList params, *bound;
    CtStatus st;
    if (!func_of(c, root)) return CT_OK;
    memset(&f, 0, sizeof f);
    f.c = c;
    f.stage = stage;
    f.index = index;
    f.out = out;
    params = code_timing_params(func_of(c, root));
    bound = new_bound(c);
    if (params.n && params.v[0][0]) strlist_push(bound, params.v[0]);
    strlist_free(&params);
    st = fs_walk(&f, root, bound);
    VEC_FREE(&f.chain);
    VEC_FREE(&f.stack);
    return st;
}

/* ---- _statements ---- */

static bool is_statement(CtKind k)
{
    return k == CTK_EXPR || k == CTK_RETURN || k == CTK_IF || is_loop(k);
}

static CtNodeRefs statements(const CtNode *n)
{
    CtNodeRefs all = {0}, out = {0};
    ct_walk_nodes(n, &all);
    for (size_t i = 0; i < all.n; i++)
        if (is_statement(all.v[i]->kind) && all.v[i]->text[0]) VEC_PUSH(&out, all.v[i]);
    VEC_FREE(&all);
    return out;
}

/* ---- _writes ---- */

typedef struct Write {
    char *field;
    bool inc; /* "++" */
    int64_t val;
} Write;
typedef VEC(Write) Writes;

static void writes_free(Writes *w)
{
    for (size_t i = 0; i < w->n; i++) free(w->v[i].field);
    VEC_FREE(w);
}

static Write *write_get(const Writes *w, const char *field)
{
    for (size_t i = 0; i < w->n; i++)
        if (!strcmp(w->v[i].field, field)) return &w->v[i];
    return NULL;
}

static void write_set(Writes *w, const char *field, bool inc, int64_t val)
{
    Write *x = write_get(w, field);
    if (!x) {
        Write n = {util_xstrdup(field), inc, val};
        VEC_PUSH(w, n);
        return;
    }
    x->inc = inc;
    x->val = val;
}

/* _writes: false for None. */
static bool writes_of(Ctx *c, const CtNode *branch, const StrList *bound, Writes *out)
{
    CtNodeRefs xs;
    bool ok = true;
    if (!branch) util_die("flash_call: _writes of a missing branch (the Python raises AttributeError)");
    memset(out, 0, sizeof *out);
    xs = statements(branch);
    for (size_t i = 0; i < xs.n && ok; i++) {
        const CtNode *x = xs.v[i];
        PyReIter *it = pyre_finditer(routine_re(), x->text, 0, PYRE_END);
        PyReMatch *m;
        while (ok && (m = pyre_iter_next(it))) {
            char *g1 = pyre_m_group(m, 1);
            char *obj = pyre_m_group(m, g1 ? 2 : 4), *field = pyre_m_group(m, g1 ? 3 : 5);
            if (has(bound, obj)) {
                char *op = g1 ? util_xstrdup(g1) : pyre_m_group(m, 6);
                bool direct = false;
                if (branch->kind == CTK_BLOCK) {
                    for (size_t d = 0; d < branch->items.n; d++)
                        if (branch->items.v[d] == x) direct = true;
                } else {
                    direct = branch == x;
                }
                if ((strcmp(op, "++") && strcmp(op, "=")) || x->kind != CTK_EXPR || !direct) {
                    ok = false;
                } else if (!strcmp(op, "++")) {
                    write_set(out, field, true, 0);
                } else {
                    char *g7 = pyre_m_group(m, 7);
                    int64_t v;
                    if (code_timing_evaluate(g7, consts_lookup, (void *)c->consts, &v)) write_set(out, field, false, v);
                    else ok = false;
                    free(g7);
                }
                free(op);
            }
            free(g1);
            free(obj);
            free(field);
            pyre_match_free(m);
        }
        pyre_iter_free(it);
    }
    VEC_FREE(&xs);
    if (!ok) writes_free(out);
    return ok;
}

/* ---- _dispatches ---- */

static bool dispatches(Ctx *c, const char *name, const Stage *stage)
{
    const char *text = text_of(c, name);
    PyReMatch *m;
    if (!text) return false;
    m = pyre_search(dispatch_re(stage->table), text, 0, PYRE_END);
    pyre_match_free(m);
    return m != NULL;
}

/* ---- _dispatch_each_call ---- */

static CtStatus dispatch_each_call(Ctx *c, const char *name, const char *table, const char *field, bool *out)
{
    const CFunc *fn = func_of(c, name);
    StrList params;
    const char *me;
    char *esc;
    StrBuf sb;
    PyRe *pat;
    const CtNode *tree;
    CtStatus st;
    *out = false;
    if (!fn) return CT_OK;
    params = code_timing_params(fn);
    me = params.n ? params.v[0] : "";
    esc = pyre_escape(table);
    sb_init(&sb);
    sb_printf(&sb, "\\s*%s\\s*\\[\\s*(\\w+)\\s*->\\s*%s\\s*\\]\\s*\\(", esc, field);
    pat = pyre_cached(sb.s, 0);
    sb_free(&sb);
    free(esc);
    st = code_timing_tree(fn, &tree);
    if (st != CT_OK) {
        strlist_free(&params);
        return st;
    }
    for (size_t i = 0; i < tree->items.n; i++) {
        const CtNode *item = tree->items.v[i];
        PyReMatch *m;
        bool stop = false;
        if (item->kind != CTK_EXPR) break; /* a test, a loop or a return before the dispatch */
        m = pyre_match(pat, item->text, 0, PYRE_END);
        if (m) {
            *out = group_is(m, 1, me);
            pyre_match_free(m);
            break;
        }
        {
            char *ls = util_py_lstrip(item->text);
            bool decl = util_startswith(ls, "static");
            free(ls);
            if (decl) continue; /* the table's own declaration */
        }
        {
            PyReIter *it = pyre_finditer(ct_call_re(), item->text, 0, PYRE_END);
            while (!stop && (m = pyre_iter_next(it))) {
                if (group_is(m, 2, "(")) stop = true;
                pyre_match_free(m);
            }
            pyre_iter_free(it);
        }
        if (stop) break;
        {
            PyReIter *it = pyre_finditer(routine_re(), item->text, 0, PYRE_END);
            while (!stop && (m = pyre_iter_next(it))) {
                char *g = pyre_m_group(m, 2);
                if (!g) g = pyre_m_group(m, 4);
                if (g && !strcmp(g, me)) stop = true;
                free(g);
                pyre_match_free(m);
            }
            pyre_iter_free(it);
        }
        if (stop) break;
    }
    strlist_free(&params);
    return CT_OK;
}

/* ---- _next_stage ---- */

typedef struct Parent {
    Stage *stage;
    size_t k;
} Parent;

/* *out: the routine (malloc'ed), NULL for None. trail and why may be NULL (the Python's fresh lists). */
static CtStatus next_stage(Ctx *c, const Stage *stage, size_t index, const Writes *writes, StrList *trail, StrList *why, char **out)
{
    VEC(Parent) parents = {0};
    const Stage *parent;
    const Write *w;
    int64_t k;
    const char *nxt;
    char *cur = NULL;
    CtStatus st = CT_OK;
    *out = NULL;
    if (!writes->n) {
        if (trail) strlist_push(trail, stage->entries.v[index]);
        *out = util_xstrdup(stage->entries.v[index]);
        return CT_OK;
    }
    if (writes->n == 1 && !strcmp(writes->v[0].field, stage->field)) {
        w = &writes->v[0];
        k = w->inc ? (int64_t)index + 1 : w->val;
        if (!(0 <= k && k < (int64_t)stage->entries.n)) return CT_OK;
        if (trail) strlist_push(trail, stage->entries.v[k]);
        *out = util_xstrdup(stage->entries.v[k]);
        return CT_OK;
    }
    /* the counter of a table one level up: the stage that dispatches this table is one of its entries */
    {
        size_t i = 0;
        const char *name;
        SmapVal tv;
        while (smap_next(c->tables, &i, &name, &tv)) {
            const CTable *t = tv.p;
            StrList entries;
            const char *field;
            if (t->rows.n != 1 || !strcmp(name, stage->table)) continue;
            entries = table_entries(t);
            field = table_field(c, name);
            if (!field || !write_get(writes, field)) {
                strlist_free(&entries);
                continue;
            }
            for (size_t e = 0; e < entries.n; e++)
                if (dispatches(c, entries.v[e], stage)) {
                    StrList copy = {0};
                    Parent p;
                    for (size_t q = 0; q < entries.n; q++) strlist_push(&copy, entries.v[q]);
                    p.stage = stage_new(name, field, copy);
                    p.k = e;
                    VEC_PUSH(&parents, p);
                }
            strlist_free(&entries);
        }
    }
    if (parents.n > 1) {
        if (why) strlist_push(why, "more than one table above the stage dispatches it");
        goto done;
    }
    if (parents.n) {
        parent = parents.v[0].stage;
        k = (int64_t)parents.v[0].k;
    } else {
        bool inner = write_get(writes, stage->field) != NULL;
        for (size_t i = 0; i < writes->n && inner; i++)
            if (strcmp(writes->v[i].field, stage->field) < 0) inner = false;
        if (!inner) goto done;
        /* no table one level up: the other counters written are inner ones, read by the next stage's own table */
        parent = stage;
        k = (int64_t)index;
    }
    w = write_get(writes, parent->field);
    k = w->inc ? k + 1 : w->val;
    if (!(0 <= k && k < (int64_t)parent->entries.n)) goto done;
    nxt = parent->entries.v[k];
    if (trail) strlist_push(trail, nxt);
    cur = util_xstrdup(nxt);
    for (int d = 0; d < FC_DEPTH; d++) { /* a stage that dispatches its own table runs the entry its counter names */
        const char *text = text_of(c, cur);
        PyReMatch *m;
        char *g1, *g2;
        const CTable *t;
        const Write *wv;
        bool each;
        StrList entries;
        if (!text) break;
        m = pyre_search(pyre_cached("\\b(\\w+)\\s*\\[\\s*\\w+\\s*->\\s*(routine_\\d)\\s*\\]\\s*\\(", 0), text, 0, PYRE_END);
        if (!m) {
            *out = cur;
            cur = NULL;
            break;
        }
        g1 = pyre_m_group(m, 1);
        g2 = pyre_m_group(m, 2);
        pyre_match_free(m);
        t = table_of(c, g1);
        wv = write_get(writes, g2);
        if (!t || t->rows.n != 1 || !wv || wv->inc) {
            free(g1);
            free(g2);
            break;
        }
        st = dispatch_each_call(c, cur, g1, g2, &each);
        if (st != CT_OK || !each) {
            if (st == CT_OK && why) {
                char *s = fmt("%s does not reach its dispatch of %s on every call", cur, g1);
                strlist_push(why, s);
                free(s);
            }
            free(g1);
            free(g2);
            break;
        }
        free(g1);
        free(g2);
        k = wv->val;
        entries = table_entries(t);
        if (!(0 <= k && k < (int64_t)entries.n)) {
            strlist_free(&entries);
            break;
        }
        free(cur);
        cur = util_xstrdup(entries.v[k]);
        if (trail) strlist_push(trail, cur);
        strlist_free(&entries);
    }
done:
    free(cur);
    for (size_t i = 0; i < parents.n; i++) stage_free(parents.v[i].stage);
    VEC_FREE(&parents);
    return st;
}

/* ---- _set_sites ---- */

typedef struct SetSite {
    CtAnim st;
    const CtNode *branch; /* NULL for None */
} SetSite;
typedef VEC(SetSite) SetSites;

typedef struct SetWalk {
    Ctx *c;
    const CFunc *fn;
    const char *me;
    SetSites *out;
} SetWalk;

static CtStatus ss_walk(SetWalk *sw, const CtNode *const *items, size_t n, const CtNode *owner, bool last)
{
    CtStatus st = CT_OK;
    for (size_t i = 0; i < n && st == CT_OK; i++) {
        const CtNode *item = items[i];
        bool tail = last && i == n - 1;
        if (item->kind == CTK_IF) {
            const CtNode *brs[2];
            brs[0] = item->a;
            brs[1] = item->b;
            for (int b = 0; b < 2 && st == CT_OK; b++) {
                const CtNode *br = brs[b];
                const CtNode *const *inner;
                size_t ni;
                bool ends, whole;
                if (!br) continue;
                if (br->kind == CTK_BLOCK) {
                    inner = (const CtNode *const *)br->items.v;
                    ni = br->items.n;
                } else {
                    inner = &brs[b];
                    ni = 1;
                }
                ends = ni > 0 && inner[ni - 1]->kind == CTK_RETURN;
                whole = ni > 0;
                for (size_t q = 0; q + 1 < ni && whole; q++)
                    if (ct_leaves(inner[q])) whole = false;
                whole = whole && (ends || !ct_leaves(inner[ni - 1]));
                st = ss_walk(sw, inner, ni, whole && (ends || tail) ? br : NULL, tail);
            }
        } else if (item->kind == CTK_BLOCK) {
            /* a plain block runs whole: its statements keep the branch they sit in */
            st = ss_walk(sw, (const CtNode *const *)item->items.v, item->items.n, owner, tail);
        } else if (is_loop(item->kind) || item->kind == CTK_CASE || item->kind == CTK_DEFAULT) {
            CtNodeRefs xs = statements(item);
            for (size_t q = 0; q < xs.n && st == CT_OK; q++) {
                PyReMatch *m = pyre_match(set_re(), xs.v[q]->text, 0, PYRE_END);
                if (m && group_is(m, 1, sw->me)) st = ct_unsupported("%s: a pl_char_set under a loop or a switch", sw->fn->name);
                pyre_match_free(m);
            }
            VEC_FREE(&xs);
        } else if (item->kind == CTK_EXPR) {
            PyReMatch *m = pyre_match(set_re(), item->text, 0, PYRE_END);
            bool mine = m && group_is(m, 1, sw->me);
            char *ls;
            int64_t start, close;
            StrList args;
            char *inner;
            int64_t g, a;
            pyre_match_free(m);
            if (!mine) continue;
            ls = util_py_lstrip(item->text);
            if (!util_startswith(ls, "pl_char_set") || util_startswith(ls, "pl_char_set2")) {
                free(ls);
                st = ct_unsupported("%s:%lld: a set the reader does not evaluate", sw->fn->name, (long long)item->line);
                break;
            }
            free(ls);
            start = strchr(item->text, '(') - item->text;
            st = ct_match_close(item->text, start, &close);
            if (st != CT_OK) break;
            inner = slice(item->text, start + 1, close);
            args = ct_split_top(inner, ',');
            free(inner);
            if (args.n != 3 || !code_timing_evaluate(args.v[1], consts_lookup, (void *)sw->c->consts, &g) ||
                !code_timing_evaluate(args.v[2], consts_lookup, (void *)sw->c->consts, &a)) {
                strlist_free(&args);
                st = ct_unsupported("%s:%lld: a set the reader does not evaluate", sw->fn->name, (long long)item->line);
                break;
            }
            strlist_free(&args);
            {
                SetSite s;
                s.st.group = g;
                s.st.anim = a;
                s.branch = owner;
                VEC_PUSH(sw->out, s);
            }
        }
    }
    return st;
}

static CtStatus set_sites(Ctx *c, const CFunc *fn, const char *me, SetSites *out)
{
    const CtNode *tree;
    SetWalk sw;
    CtStatus st = code_timing_tree(fn, &tree);
    memset(out, 0, sizeof *out);
    if (st != CT_OK) return st;
    sw.c = c;
    sw.fn = fn;
    sw.me = me;
    sw.out = out;
    st = ss_walk(&sw, (const CtNode *const *)tree->items.v, tree->items.n, NULL, true);
    if (st != CT_OK) VEC_FREE(out);
    return st;
}

/* ---- _states_reaching ---- */

typedef VEC(CtAnim) Anims;

static bool anim_eq(const CtAnim *a, const CtAnim *b)
{
    return a->group == b->group && a->anim == b->anim;
}

static bool anims_has(const Anims *l, const CtAnim *s)
{
    for (size_t i = 0; i < l->n; i++)
        if (anim_eq(&l->v[i], s)) return true;
    return false;
}

/* CT_OK with *reason (the Python's string) or *out (the list). */
static CtStatus states_reaching(Ctx *c, const Site *site, size_t last, const Anims *cands, Anims *out, char **reason)
{
    const char *setter = site->stage->entries.v[last];
    const CFunc *fn = func_of(c, setter);
    StrList params, me_set = {0};
    const char *me;
    SetSites sets;
    Anims reaching = {0}, seen = {0};
    CtStatus st;
    memset(out, 0, sizeof *out);
    *reason = NULL;
    if (!fn) {
        *reason = fmt("%s is not found", setter);
        return CT_OK;
    }
    params = code_timing_params(fn);
    me = params.n ? params.v[0] : "";
    strlist_push(&me_set, me);
    st = set_sites(c, fn, me, &sets);
    for (size_t i = 0; i < sets.n && st == CT_OK; i++) {
        const SetSite *s = &sets.v[i];
        bool leaves = false;
        if (!anims_has(&seen, &s->st)) VEC_PUSH(&seen, s->st);
        if (s->branch) {
            Writes w;
            if (writes_of(c, s->branch, &me_set, &w)) {
                bool inc = false;
                for (size_t q = 0; q < w.n; q++)
                    if (w.v[q].inc) inc = true;
                if (w.n && !inc) {
                    StrList trail = {0};
                    char *nxt;
                    st = next_stage(c, site->stage, last, &w, &trail, NULL, &nxt);
                    if (st == CT_OK && nxt) {
                        /* a routine of the table up to the flash stage anywhere on the way keeps the state */
                        leaves = true;
                        for (size_t q = 0; q < trail.n; q++)
                            for (size_t e = 0; e <= site->index; e++)
                                if (!strcmp(trail.v[q], site->stage->entries.v[e])) leaves = false;
                    }
                    free(nxt);
                    strlist_free(&trail);
                }
                writes_free(&w);
            }
        }
        if (st == CT_OK && !leaves && !anims_has(&reaching, &s->st)) VEC_PUSH(&reaching, s->st);
    }
    if (st == CT_OK) {
        for (size_t i = 0; i < cands->n; i++)
            if (!anims_has(&seen, &cands->v[i])) {
                *reason = fmt("%s sets %lld:%lld outside its own body", setter, (long long)cands->v[i].group, (long long)cands->v[i].anim);
                break;
            }
        if (!*reason)
            for (size_t i = 0; i < cands->n; i++)
                if (anims_has(&reaching, &cands->v[i])) VEC_PUSH(out, cands->v[i]);
    }
    VEC_FREE(&sets);
    VEC_FREE(&reaching);
    VEC_FREE(&seen);
    strlist_free(&me_set);
    strlist_free(&params);
    return st;
}

/* ---- _steps_each_call ---- */

static bool moves_me(const char *text, const char *me)
{
    PyReIter *it = pyre_finditer(move_re(), text, 0, PYRE_END);
    PyReMatch *m;
    bool found = false;
    while (!found && (m = pyre_iter_next(it))) {
        if (group_is(m, 1, me)) found = true;
        pyre_match_free(m);
    }
    pyre_iter_free(it);
    return found;
}

static CtStatus steps_each_call(Ctx *c, const char *name, bool no_hit, int depth, bool *out)
{
    const CFunc *fn = func_of(c, name);
    StrList params;
    const char *me;
    const CtNode *tree;
    CtStatus st;
    PyRe *hit = NULL;
    *out = false;
    if (!fn || depth > 2) return CT_OK;
    params = code_timing_params(fn);
    me = params.n ? params.v[0] : "";
    st = code_timing_tree(fn, &tree);
    if (st != CT_OK) {
        strlist_free(&params);
        return st;
    }
    for (size_t i = 0; i < tree->items.n && st == CT_OK; i++) {
        const CtNode *item = tree->items.v[i];
        bool done = false;
        if ((item->kind == CTK_EXPR || item->kind == CTK_IF || item->kind == CTK_RETURN) && moves_me(item->text, me)) {
            *out = true;
            break;
        }
        if (item->kind == CTK_EXPR) {
            PyReIter *it = pyre_finditer(ct_call_re(), item->text, 0, PYRE_END);
            PyReMatch *m;
            while (st == CT_OK && !done && (m = pyre_iter_next(it))) {
                char *g1 = pyre_m_group(m, 1);
                if (group_is(m, 2, "(") && func_of(c, g1) && !ct_is_engine_call(g1)) {
                    bool sub;
                    st = steps_each_call(c, g1, no_hit, depth + 1, &sub);
                    if (st == CT_OK && sub) done = true;
                }
                free(g1);
                pyre_match_free(m);
            }
            pyre_iter_free(it);
            if (st != CT_OK) break;
            if (done) {
                *out = true;
                break;
            }
        }
        if (no_hit && item->kind == CTK_IF) {
            char *u, *us;
            PyReMatch *m;
            st = ct_unparen(item->text, &u);
            if (st != CT_OK) break;
            us = strip(u);
            free(u);
            if (!hit) {
                char *esc = pyre_escape(me);
                char *pat = fmt("!\\s*%s\\s*->\\s*hit_flag", esc);
                hit = pyre_cached(pat, 0);
                free(pat);
                free(esc);
            }
            m = pyre_fullmatch(hit, us, 0, PYRE_END);
            free(us);
            if (m) {
                const CtNode *one = item->a;
                const CtNode *const *inner;
                size_t ni;
                pyre_match_free(m);
                if (item->a && item->a->kind == CTK_BLOCK) {
                    inner = (const CtNode *const *)item->a->items.v;
                    ni = item->a->items.n;
                } else {
                    inner = &one;
                    ni = 1;
                }
                for (size_t q = 0; q < ni; q++) {
                    const CtNode *x = inner[q];
                    if (!x) continue;
                    if ((x->kind == CTK_EXPR || x->kind == CTK_IF) && moves_me(x->text, me)) {
                        done = true;
                        break;
                    }
                    if (x->kind == CTK_RETURN || ((x->kind == CTK_IF || is_loop(x->kind)) && ct_leaves(x))) break;
                }
                if (done) {
                    *out = true;
                    break;
                }
            }
        }
        if (item->kind == CTK_RETURN || ((item->kind == CTK_IF || is_loop(item->kind)) && ct_leaves(item))) break;
    }
    strlist_free(&params);
    return st;
}

/* ---- _end_next_handover ---- */

/* The reason, malloc'ed, or NULL for the Python's "". */
static char *end_next_handover(Ctx *c, const char *nxt, const FcStateFuncs *order, size_t n, const CtAnim *state)
{
    size_t k = 0;
    const CtAnim *after;
    const char *h;
    CtInitStep *v;
    char *out = NULL;
    while (k < n && !anim_eq(&order[k].state, state)) k++;
    if (k == n) util_die("flash_call: a state that is not one of the move's (the Python raises ValueError)");
    if (k + 1 >= n) return fmt("the stage after the flash (%s) has no next state of the move to set", nxt);
    after = &order[k + 1].state;
    /* the set comes in the next stage's first call only when it sets the animation whenever it runs */
    h = code_timing_handover_by_end(c->funcs, nxt, after, c->tables, c->consts);
    if (!h || strcmp(h, "set"))
        return fmt("the stage after the flash (%s) does not set %lld:%lld at once whenever it runs", nxt, (long long)after->group,
                   (long long)after->anim);
    v = code_timing_init_step(c->funcs, nxt, after, c->tables, c->consts);
    if (!v) return fmt("the stage after the flash (%s) is not read to set %lld:%lld", nxt, (long long)after->group, (long long)after->anim);
    if (v->steps) {
        char *cite = code_timing_init_step_cite(v);
        out = fmt("the stage after the flash (%s) runs pl_char_move in the call that sets %lld:%lld (%s)", nxt, (long long)after->group,
                  (long long)after->anim, cite);
        free(cite);
    }
    code_timing_init_step_free(v);
    return out;
}

/* ---- _classify ---- */

typedef struct Kind {
    const char *trigger;
    const char *flag;
    int64_t mask;
    bool has_value;
    int64_t value;
} Kind;

static bool is_top(const CtNode *a, const CtNode *x)
{
    if (a && a->kind == CTK_BLOCK) {
        for (size_t i = 0; i < a->items.n; i++)
            if (a->items.v[i] == x) return true;
        return false;
    }
    return a == x;
}

/* An outer test: whether the reader reads it (the animation did not run out). */
static CtStatus outer_read(const Link *l, bool *ok)
{
    char *u = NULL, *end = NULL;
    PyReMatch *ge = NULL;
    CtStatus st = CT_OK;
    *ok = false;
    if (l->node->kind == CTK_IF) {
        st = ct_unparen(l->node->text, &u);
        if (st == CT_OK) ge = pyre_match(ge_re(), u, 0, PYRE_END);
        if (st == CT_OK) st = ct_end_arg(l->node->text, &end);
    }
    if (st == CT_OK && ge && !strcmp(l->br, "a")) {
        char *g = pyre_m_group(ge, 1), *arg;
        st = ct_strip_ptr_cast(g, &arg);
        if (st == CT_OK) {
            char *a = strip(arg);
            *ok = has(l->bound, a);
            free(a);
            free(arg);
        }
        free(g);
    }
    if (st == CT_OK && !*ok && end && has(l->bound, end) && !strcmp(l->br, "b")) *ok = true;
    pyre_match_free(ge);
    free(u);
    free(end);
    return st;
}

static char *squeeze(const char *x)
{
    return pyre_sub(pyre_cached("\\s+", 0), "", x, 0);
}

/* CT_OK with *reason (the Python's string) or *out. */
static CtStatus classify(Ctx *c, const Site *site, Kind *out, char **reason)
{
    const Link *inner;
    const CtNode *in;
    const StrList *bound;
    CtNodeRefs xs = {0};
    CtStatus st = CT_OK;
    char *end = NULL, *cond = NULL;
    VEC(PyReMatch *) flags = {0};
    memset(out, 0, sizeof *out);
    *reason = NULL;
    if (!site->chain.n) {
        *reason = util_xstrdup("the flash is under no test: no signal");
        return CT_OK;
    }
    inner = &site->chain.v[site->chain.n - 1];
    in = inner->node;
    bound = inner->bound;
    if (in->kind != CTK_IF || strcmp(inner->br, "a")) {
        *reason = fmt("the flash is in a %s %s branch", code_timing_kind_name(in->kind), inner->br);
        return CT_OK;
    }
    for (size_t i = 0; i + 1 < site->chain.n; i++) {
        bool ok;
        st = outer_read(&site->chain.v[i], &ok);
        if (st != CT_OK) return st;
        if (!ok) {
            char *t = strip(site->chain.v[i].node->text);
            *reason = fmt("an outer test the reader does not read: %s", t);
            free(t);
            return CT_OK;
        }
    }
    xs = statements(in->a);
    for (size_t i = 0; i < xs.n && !*reason; i++) {
        const char *text = xs.v[i]->text;
        PyReIter *it = pyre_finditer(stop_re(), text, 0, PYRE_END);
        PyReMatch *m;
        while (!*reason && (m = pyre_iter_next(it))) {
            if (group_in(m, 1, bound)) {
                char *g2 = pyre_m_group(m, 2);
                int64_t v;
                if (!code_timing_evaluate(g2, consts_lookup, (void *)c->consts, &v) || v != 0)
                    *reason = util_xstrdup("the flash branch writes a non-zero stop_move_flag: the fighter animates through the freeze");
                free(g2);
            }
            pyre_match_free(m);
        }
        pyre_iter_free(it);
        if (*reason) break;
        it = pyre_finditer(ctr_re(), text, 0, PYRE_END);
        while (!*reason && (m = pyre_iter_next(it))) {
            char *g = pyre_m_group(m, 1);
            if (!g) g = pyre_m_group(m, 2);
            if (g && has(bound, g)) *reason = util_xstrdup("the flash branch writes cg_ctr");
            free(g);
            pyre_match_free(m);
        }
        pyre_iter_free(it);
    }
    if (*reason) goto done;
    st = ct_end_arg(in->text, &end);
    if (st != CT_OK) goto done;
    if (end) {
        size_t nsets = 0;
        if (!has(bound, end)) {
            *reason = util_xstrdup("the end test is on another object");
            goto done;
        }
        for (size_t i = 0; i < xs.n && !*reason; i++) {
            const CtNode *x = xs.v[i];
            PyReMatch *m;
            if (x->kind != CTK_EXPR) continue;
            m = pyre_match(set_re(), x->text, 0, PYRE_END);
            if (!m) continue;
            nsets++;
            if (!group_in(m, 1, bound) || !is_top(in->a, x))
                *reason = util_xstrdup("the next animation is set under a further test, or on another object");
            pyre_match_free(m);
        }
        if (*reason) goto done;
        if (!nsets) {
            /* a routine of the file called in the flash branch can set the next animation in the flash call itself */
            for (size_t i = 0; i < xs.n && !*reason; i++) {
                PyReIter *it = pyre_finditer(ct_call_re(), xs.v[i]->text, 0, PYRE_END);
                PyReMatch *m;
                while (!*reason && (m = pyre_iter_next(it))) {
                    char *g1 = pyre_m_group(m, 1);
                    if (group_is(m, 2, "(") && func_of(c, g1) && !ct_is_engine_call(g1) && !is_flash_routine(g1))
                        *reason = fmt("the flash branch calls %s, whose sets in the flash call are not read", g1);
                    free(g1);
                    pyre_match_free(m);
                }
                pyre_iter_free(it);
            }
            if (*reason) goto done;
        }
        out->trigger = nsets ? "end_same" : "end_next";
        out->flag = "";
        goto done;
    }
    {
        PyReIter *it = pyre_finditer(flag_re(), in->text, 0, PYRE_END);
        PyReMatch *m;
        while ((m = pyre_iter_next(it))) {
            if (group_in(m, 1, bound)) VEC_PUSH(&flags, m);
            else pyre_match_free(m);
        }
        pyre_iter_free(it);
    }
    if (flags.n != 1) {
        char *t = strip(in->text);
        *reason = fmt("the test is not one frame code of the fighter: %s", t);
        free(t);
        goto done;
    }
    /* a term joined with `&&` other than the frame code's own can hold the flash back; the one further term read is the
     * step itself, `pl_char_move( pl_w ) >= 0` */
    st = ct_unparen(in->text, &cond);
    if (st != CT_OK) goto done;
    {
        CtSpans spans;
        if (!ct_and_terms(cond, &spans)) {
            char *t = strip(in->text);
            *reason = fmt("a test of the frame code the reader does not read: %s", t);
            free(t);
            goto done;
        }
        for (size_t i = 0; i < spans.n && st == CT_OK && !*reason; i++) {
            char *term = slice(cond, spans.v[i].a, spans.v[i].b), *ts, *u;
            bool own = false, ok = false;
            PyReIter *it = pyre_finditer(flag_re(), term, 0, PYRE_END);
            PyReMatch *m;
            while (!own && (m = pyre_iter_next(it))) {
                if (group_in(m, 1, bound)) own = true;
                pyre_match_free(m);
            }
            pyre_iter_free(it);
            if (own) {
                free(term);
                continue;
            }
            ts = strip(term);
            st = ct_unparen(ts, &u);
            if (st == CT_OK) {
                PyReMatch *ge = pyre_match(ge_re(), u, 0, PYRE_END);
                if (ge) {
                    char *g = pyre_m_group(ge, 1), *arg;
                    st = ct_strip_ptr_cast(g, &arg);
                    if (st == CT_OK) {
                        char *a = strip(arg);
                        ok = has(bound, a);
                        free(a);
                        free(arg);
                    }
                    free(g);
                    pyre_match_free(ge);
                }
                free(u);
                if (st == CT_OK && !ok) *reason = fmt("a term of the test the reader does not read: %s", ts);
            }
            free(ts);
            free(term);
        }
        VEC_FREE(&spans);
        if (st != CT_OK || *reason) goto done;
    }
    {
        CtFlagTest ft;
        st = ct_flag_test(in->text, pyre_m_start(flags.v[0], 0), pyre_m_end(flags.v[0], 0), false, &ft);
        if (st != CT_OK) goto done;
        if (!ft.plain) {
            char *g0 = pyre_m_group(flags.v[0], 0), *sq = squeeze(g0), *esc = pyre_escape(sq), *pat = fmt("%s<0", esc), *u;
            st = ct_unparen(in->text, &u);
            if (st == CT_OK) {
                char *su = squeeze(u);
                PyReMatch *m = pyre_fullmatch(pyre_cached(pat, 0), su, 0, PYRE_END);
                if (m) {
                    /* `cg_type` and `cg_prm` are `Sint8`: `< 0` is the frame code's bit 7 */
                    ft.plain = true;
                    ft.has_value = false;
                    ft.bits = 0x80;
                }
                pyre_match_free(m);
                free(su);
                free(u);
            }
            free(g0);
            free(sq);
            free(esc);
            free(pat);
            if (st != CT_OK) goto done;
        }
        if (!ft.plain) {
            char *t = strip(in->text);
            *reason = fmt("a test of the frame code the reader does not read: %s", t);
            free(t);
            goto done;
        }
        {
            CtInterp *it = ct_interp_new(c->funcs, c->tables, c->consts, NULL, false, NULL, in);
            CtStates fin;
            bool mt, mf;
            st = ct_interp_run_entry(it, site->stage->entries.v[site->index], NULL, &fin);
            if (st != CT_OK) {
                ct_interp_free(it);
                goto done;
            }
            ct_states_free(it, &fin);
            ct_interp_marks(it, &mt, &mf);
            ct_interp_free(it);
            if (!mt || mf) {
                *reason = util_xstrdup("the test is not reached after pl_char_move on every path");
                goto done;
            }
        }
        out->trigger = "type";
        out->flag = group_is(flags.v[0], 2, "type") ? "type" : "prm";
        out->mask = ft.bits;
        out->has_value = ft.has_value;
        out->value = ft.value;
    }
done:
    for (size_t i = 0; i < flags.n; i++) pyre_match_free(flags.v[i]);
    VEC_FREE(&flags);
    VEC_FREE(&xs);
    free(end);
    free(cond);
    return st;
}

/* ---- FlashCall, why_none ---- */

char *flash_call_why_none;

void flash_call_why_none_clear(void)
{
    free(flash_call_why_none);
    flash_call_why_none = NULL;
}

char *flash_call_cite(const FcCall *f)
{
    return fmt("%s:%lld", f->func, (long long)f->line);
}

void flash_call_free(FcCall *f)
{
    if (!f) return;
    free(f->func);
    free(f);
}

static FcCall *call_new(const Site *site, const Kind *k, const CtAnim *state)
{
    FcCall *f = util_xcalloc(1, sizeof *f);
    f->func = util_xstrdup(site->func);
    f->line = site->line;
    f->trigger = k->trigger;
    f->state = *state;
    f->flag = k->flag;
    f->mask = k->mask;
    f->has_value = k->has_value;
    f->value = k->value;
    return f;
}

/* ---- _flash_call ---- */

typedef VEC(FcCall *) Calls;

static size_t order_index(const FcStateFuncs *order, size_t n, const CtAnim *s)
{
    for (size_t i = 0; i < n; i++)
        if (anim_eq(&order[i].state, s)) return i;
    util_die("flash_call: a state that is not one of the move's (the Python raises ValueError)");
}

/* One site: CT_OK with *reason (the Python's string, without the site's prefix) or a call added to found. */
static CtStatus read_site(Ctx *c, const Site *site, const FcStateFuncs *order, size_t n, Calls *found, char **reason)
{
    Kind kind;
    const Link *inner;
    const StrList *bound;
    Anims cands = {0};
    int64_t last = -1;
    CtAnim state;
    Writes writes;
    StrList why = {0};
    char *nxt = NULL;
    CtStatus st = classify(c, site, &kind, reason);
    if (st != CT_OK || *reason) return st;
    inner = &site->chain.v[site->chain.n - 1];
    bound = inner->bound;
    /* the state that plays while the stage runs: the one the latest earlier entry of the table sets */
    for (size_t s = 0; s < n; s++)
        for (size_t q = 0; q < order[s].funcs.n; q++)
            for (size_t k = 0; k < site->index; k++)
                if (!strcmp(site->stage->entries.v[k], order[s].funcs.v[q]) && (int64_t)k > last) last = (int64_t)k;
    if (last < 0) {
        *reason = fmt("no earlier stage of %s sets one of the move's states", site->stage->table);
        return CT_OK;
    }
    for (size_t s = 0; s < n; s++)
        for (size_t q = 0; q < order[s].funcs.n; q++)
            if (!strcmp(site->stage->entries.v[last], order[s].funcs.v[q]) && !anims_has(&cands, &order[s].state))
                VEC_PUSH(&cands, order[s].state);
    if (cands.n > 1) {
        /* the setter sets more than one of the move's states: the one the flash stage plays is read from the paths */
        Anims reach;
        st = states_reaching(c, site, (size_t)last, &cands, &reach, reason);
        if (st != CT_OK || *reason) {
            VEC_FREE(&cands);
            return st;
        }
        if (reach.n != 1) {
            const Anims *l = reach.n ? &reach : &cands;
            StrBuf sb;
            sb_init(&sb);
            sb_printf(&sb, "%s sets more than one of the move's states on the paths to the flash stage: ", site->stage->entries.v[last]);
            for (size_t i = 0; i < l->n; i++)
                sb_printf(&sb, "%s%lld:%lld", i ? ", " : "", (long long)l->v[i].group, (long long)l->v[i].anim);
            *reason = sb_take(&sb);
            VEC_FREE(&reach);
            VEC_FREE(&cands);
            return CT_OK;
        }
        VEC_FREE(&cands);
        cands = reach;
    }
    state = cands.v[0];
    VEC_FREE(&cands);
    if (!writes_of(c, inner->node->a, bound, &writes)) {
        *reason = util_xstrdup("the flash branch writes a routine counter the reader does not follow");
        return CT_OK;
    }
    st = next_stage(c, site->stage, site->index, &writes, NULL, &why, &nxt);
    writes_free(&writes);
    if (st != CT_OK) {
        strlist_free(&why);
        return st;
    }
    if (!nxt) {
        if (why.n) *reason = fmt("the stage after the flash is not found (%s)", why.v[0]);
        else *reason = util_xstrdup("the stage after the flash is not found");
        strlist_free(&why);
        return CT_OK;
    }
    strlist_free(&why);
    if (!strcmp(kind.trigger, "end_next")) {
        *reason = end_next_handover(c, nxt, order, n, &state);
        if (!*reason) {
            FcCall *f = call_new(site, &kind, &state);
            VEC_PUSH(found, f);
        }
        free(nxt);
        return CT_OK;
    }
    {
        bool no_hit = false, steps;
        char *esc = pyre_escape(bound->n ? bound->v[0] : "pl_w");
        char *pat = fmt("\\bHIT_RESET\\s*\\(\\s*%s\\s*\\)", esc);
        PyRe *re = pyre_cached(pat, 0);
        StrMap fields;
        free(pat);
        free(esc);
        for (size_t e = 0; e <= site->index && !no_hit; e++) {
            const char *text = text_of(c, site->stage->entries.v[e]);
            PyReMatch *m;
            if (!text) continue;
            m = pyre_search(re, text, 0, PYRE_END);
            if (m) no_hit = true;
            pyre_match_free(m);
        }
        st = steps_each_call(c, nxt, no_hit, 0, &steps);
        if (st != CT_OK) {
            free(nxt);
            return st;
        }
        if (!steps) {
            *reason = fmt("the stage after the flash (%s) does not run pl_char_move on every call", nxt);
            free(nxt);
            return CT_OK;
        }
        smap_init(&fields);
        ct_fields_written(c->funcs, nxt, &fields);
        if (smap_get(&fields, "cg_ctr", NULL)) *reason = fmt("the stage after the flash (%s) writes cg_ctr", nxt);
        smap_free(&fields);
        free(nxt);
        if (*reason) return CT_OK;
        VEC_PUSH(found, call_new(site, &kind, &state));
    }
    return CT_OK;
}

/* The reason of a None (malloc'ed), or NULL with *out. */
static char *flash_call_inner(Ctx *c, const FcStateFuncs *order, size_t n, FcCall **out)
{
    StrList setters = {0}, first = {0};
    Stages stages = {0};
    Sites sites = {0};
    Calls found = {0};
    char *reason = NULL;
    CtStatus st = CT_OK;
    *out = NULL;
    for (size_t s = 0; s < n; s++)
        for (size_t q = 0; q < order[s].funcs.n; q++)
            if (func_of(c, order[s].funcs.v[q])) strlist_push(&setters, order[s].funcs.v[q]);
    if (n)
        for (size_t q = 0; q < order[0].funcs.n; q++)
            if (func_of(c, order[0].funcs.v[q])) strlist_push(&first, order[0].funcs.v[q]);
    stages_of(c, &setters, &first, &stages);
    for (size_t s = 0; s < stages.n && st == CT_OK; s++)
        for (size_t k = 0; k < stages.v[s]->entries.n && st == CT_OK; k++) st = find_sites(c, stages.v[s], k, &sites);
    if (st == CT_OK && !sites.n) reason = util_xstrdup("no stage of the move calls a flash routine");
    for (size_t i = 0; i < sites.n && st == CT_OK && !reason; i++) {
        char *r = NULL;
        st = read_site(c, &sites.v[i], order, n, &found, &r);
        if (st == CT_OK && r) {
            reason = fmt("%s:%lld: %s", sites.v[i].func, (long long)sites.v[i].line, r);
            free(r);
        }
    }
    if (st != CT_OK) {
        char *e = err_str(st);
        ct_refused("flash_call", st);
        reason = fmt("a routine the reader cannot follow: %s", e);
        free(e);
    }
    if (!reason) {
        bool same = found.n > 0;
        for (size_t i = 1; i < found.n; i++)
            if (strcmp(found.v[i]->trigger, found.v[0]->trigger)) same = false;
        if (!same) {
            StrBuf sb;
            sb_init(&sb);
            sb_puts(&sb, "the move's flashes have different triggers: ");
            for (size_t i = 0; i < found.n; i++) {
                char *cite = flash_call_cite(found.v[i]);
                sb_printf(&sb, "%s%s %s", i ? ", " : "", cite, found.v[i]->trigger);
                free(cite);
            }
            reason = sb_take(&sb);
        }
    }
    if (!reason) {
        size_t best = 0, bi = order_index(order, n, &found.v[0]->state);
        const FcCall *f0;
        bool differ = false;
        for (size_t i = 1; i < found.n; i++) {
            size_t k = order_index(order, n, &found.v[i]->state);
            if (k < bi) {
                bi = k;
                best = i;
            }
        }
        f0 = found.v[best];
        /* two frame-code flashes on one state that test different codes: which frame comes first is not read here */
        for (size_t i = 0; i < found.n; i++) {
            const FcCall *f = found.v[i];
            if (!anim_eq(&f->state, &f0->state)) continue;
            if (strcmp(f->flag, f0->flag) || f->mask != f0->mask || f->has_value != f0->has_value ||
                (f->has_value && f->value != f0->value))
                differ = true;
        }
        if (differ) {
            StrBuf sb;
            sb_init(&sb);
            sb_puts(&sb, "the move's flashes test different frame codes on one state: ");
            for (size_t i = 0; i < found.n; i++) {
                char *cite = flash_call_cite(found.v[i]);
                sb_printf(&sb, "%s%s", i ? ", " : "", cite);
                free(cite);
            }
            reason = sb_take(&sb);
        } else {
            *out = found.v[best];
            found.v[best] = NULL;
        }
    }
    for (size_t i = 0; i < found.n; i++) flash_call_free(found.v[i]);
    VEC_FREE(&found);
    for (size_t i = 0; i < sites.n; i++) {
        free(sites.v[i].func);
        VEC_FREE(&sites.v[i].chain);
    }
    VEC_FREE(&sites);
    for (size_t i = 0; i < stages.n; i++) stage_free(stages.v[i]);
    VEC_FREE(&stages);
    strlist_free(&setters);
    strlist_free(&first);
    return reason;
}

/* ---- flash_call ---- */

FcCall *flash_call_find(const StrMap *funcs, const FcStateFuncs *state_funcs, size_t n_states, const StrMap *tables,
                        const StrMap *consts)
{
    static const StrMap empty; /* `tables or {}`, `consts or {}` */
    Ctx c;
    FcCall *out;
    char *reason;
    size_t i = 0;
    const char *k;
    SmapVal v;
    memset(&c, 0, sizeof c);
    c.funcs = funcs;
    c.tables = tables ? tables : &empty;
    c.consts = consts ? consts : &empty;
    smap_init(&c.texts);
    smap_init(&c.fields);
    reason = flash_call_inner(&c, state_funcs, n_states, &out);
    if (reason) {
        free(flash_call_why_none);
        flash_call_why_none = reason;
    }
    while (smap_next(&c.texts, &i, &k, &v)) free(v.p);
    smap_free(&c.texts);
    i = 0;
    while (smap_next(&c.fields, &i, &k, &v)) free(v.p);
    smap_free(&c.fields);
    for (size_t b = 0; b < c.bounds.n; b++) {
        strlist_free(c.bounds.v[b]);
        free(c.bounds.v[b]);
    }
    VEC_FREE(&c.bounds);
    return out;
}
