/* throw_states: see throw_states.h. Ported from tools/move_editor/throw_states.py, statement for statement.
 *
 * The Python's `set`s never reach the output in an order: `alts` and the sets of `_values` are sorted when read, and the
 * set of keys in `_forget_branch_writes` is handled key by key with no state shared between the keys, so a sorted vector
 * (or a plain pass over the keys) gives the same result. */
#include "throw_states.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "csrc.h"

typedef VEC(int64_t) IVec;

/* ---- the patterns, as the Python writes them ---- */

#define RE_WORD "[A-Za-z_]\\w*"
#define RE_TABLE "(\\w+)\\s*\\[\\s*\\]\\s*\\)?\\s*\\([^)]*\\)\\s*=\\s*\\{([^}]*)\\}"
#define RE_CALL "(?<![\\w>.])(\\w+)\\s*\\("
#define RE_INDEX_CALL "(\\w+)\\s*\\[(.*)\\]\\s*\\("
#define RE_ASSIGN "^((?:\\w+\\s*->\\s*)*)(\\w+(?:\\.\\w+)*)\\s*=(?!=)\\s*(.+)$"
#define RE_CHAR_SET "\\bpl_char_set\\s*\\(\\s*\\w+\\s*,(.+)\\)\\s*$"
#define RE_LEAD_ASSIGN "^\\s*(?:\\w+\\s*->\\s*)*\\w+\\s*=(?!=)\\s*(.*)$"
#define RE_LVALUE_PAREN "\\(\\s*(?:\\w+\\s*->\\s*)*\\w+\\s*=(?!=)"
#define RE_INT_TABLE "(\\w+)\\s*(?:\\[[^\\]]*\\]\\s*)+=\\s*\\{"
#define RE_INDEXED "\\b(\\w+)((?:\\s*\\[[^\\[\\]]*\\])+)"
#define RE_CATCH_CK_CALL "\\bpl_catch_ck\\s*\\([^()]*\\)"
#define RE_BRACKET_IDX "\\[([^\\[\\]]*)\\]"
#define RE_TABLE_INDEX "\\s*(\\w+)\\s*\\[([^\\[\\]]*)\\]\\s*"
#define RE_PLW_PREFIX "^pl_w\\s*->\\s*"
#define RE_ARROW_END "\\s*->\\s*$"
#define RE_SPACES "\\s+"
#define RE_CMP_EQ "[=!<>]="
#define RE_ROUTINE "\\broutine_\\d\\b"
#define RE_DIRECT "pl_w\\s*->\\s*catch_no\\s*=(?!=)\\s*([^;]+?)\\s*;"
#define RE_SPLIT_EQ "(?<![=!<>])=(?!=)"
#define RE_SP_TYPE "\\bpl_sp_type\\s*=(?!=)\\s*pl\\w\\w_(sp_\\w+)\\s*;"

#define RE(pat, fl) pyre_cached((pat), (fl))

#define MAX_DEPTH 8
#define CATCH_NO_MASK 0x3F

/* ---- small helpers ---- */

static char *slice(const char *s, size_t a, size_t b)
{
    return util_xstrndup(s + a, b - a);
}

static char *dec(int64_t v)
{
    char buf[32];
    snprintf(buf, sizeof buf, "%lld", (long long)v);
    return util_xstrdup(buf);
}

static bool ivec_has(const IVec *v, int64_t x)
{
    for (size_t i = 0; i < v->n; i++)
        if (v->v[i] == x) return true;
    return false;
}

/* A sorted set of integers. */
static void iset_add(IVec *s, int64_t x)
{
    size_t i = 0;
    while (i < s->n && s->v[i] < x) i++;
    if (i < s->n && s->v[i] == x) return;
    VEC_PUSH(s, 0);
    memmove(&s->v[i + 1], &s->v[i], (s->n - 1 - i) * sizeof s->v[0]);
    s->v[i] = x;
}

typedef VEC(ThrowState) StateVec;
typedef VEC(ThrowSpec *) SpecPtrVec;

static int cmp_state(const void *a, const void *b)
{
    const ThrowState *x = a, *y = b;
    if (x->group != y->group) return x->group < y->group ? -1 : 1;
    if (x->anim != y->anim) return x->anim < y->anim ? -1 : 1;
    return 0;
}

static bool states_has(const StateVec *v, int64_t group, int64_t anim)
{
    for (size_t i = 0; i < v->n; i++)
        if (v->v[i].group == group && v->v[i].anim == anim) return true;
    return false;
}

/* ---- Python's eval of an integer table body ---- */

typedef struct TVal TVal;
struct TVal {
    bool is_list;
    int64_t i;
    TVal **v;
    size_t n, cap;
};

static TVal *tv_int(int64_t i)
{
    TVal *t = util_xcalloc(1, sizeof *t);
    t->i = i;
    return t;
}

static void tv_free(TVal *t)
{
    if (!t) return;
    for (size_t i = 0; i < t->n; i++) tv_free(t->v[i]);
    free(t->v);
    free(t);
}

static void tv_push(TVal *l, TVal *x)
{
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 8;
        l->v = util_xrealloc(l->v, l->cap * sizeof *l->v);
    }
    l->v[l->n++] = x;
}

/* The reader. `fail`: eval would raise (a name, a syntax error, a TypeError ...), so the table is skipped. `unsupp`: eval
 * would succeed with a value this reader does not model; a successful read with `unsupp` set stops the program. */
typedef struct {
    const char *s;
    size_t i, n;
    bool fail, unsupp;
} EP;

static TVal *ep_expr(EP *e);

static bool ep_idstart(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c >= 0x80;
}

static bool ep_digit(unsigned char c)
{
    return c >= '0' && c <= '9';
}

static bool ep_idchar(unsigned char c)
{
    return ep_idstart(c) || ep_digit(c);
}

static void ep_skip(EP *e)
{
    while (e->i < e->n) {
        char c = e->s[e->i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f') {
            e->i++;
        } else if (c == '#') {
            while (e->i < e->n && e->s[e->i] != '\n') e->i++;
        } else {
            break;
        }
    }
}

static TVal *ep_number(EP *e)
{
    const char *s = e->s;
    size_t st = e->i, j = st;
    bool is_float = false;
    char *tok;
    int64_t v;
    bool ok;
    if (s[j] == '0' && j + 1 < e->n && strchr("xXoObB", s[j + 1])) {
        j += 2;
        while (j < e->n && ep_idchar((unsigned char)s[j])) j++;
        tok = slice(s, st, j);
        ok = util_py_int(tok, 0, &v);
        free(tok);
        if (!ok) {
            e->fail = true;
            return NULL;
        }
        e->i = j;
        return tv_int(v);
    }
    while (j < e->n && (ep_digit((unsigned char)s[j]) || s[j] == '_')) j++;
    if (j < e->n && s[j] == '.') {
        is_float = true;
        j++;
        while (j < e->n && (ep_digit((unsigned char)s[j]) || s[j] == '_')) j++;
    }
    if (j < e->n && (s[j] == 'e' || s[j] == 'E')) {
        size_t k = j + 1;
        if (k < e->n && (s[k] == '+' || s[k] == '-')) k++;
        if (k < e->n && ep_digit((unsigned char)s[k])) {
            is_float = true;
            j = k;
            while (j < e->n && (ep_digit((unsigned char)s[j]) || s[j] == '_')) j++;
        }
    }
    if (j < e->n && (s[j] == 'j' || s[j] == 'J')) {
        is_float = true;
        j++;
    }
    if (j < e->n && ep_idchar((unsigned char)s[j])) {
        e->fail = true;
        return NULL;
    }
    e->i = j;
    if (is_float) {
        e->unsupp = true;
        return tv_int(0);
    }
    tok = slice(s, st, j);
    ok = util_py_int(tok, 0, &v);
    free(tok);
    if (!ok) {
        e->fail = true;
        return NULL;
    }
    return tv_int(v);
}

static TVal *ep_atom(EP *e)
{
    unsigned char c;
    TVal *t;
    ep_skip(e);
    if (e->i >= e->n) {
        e->fail = true;
        return NULL;
    }
    c = (unsigned char)e->s[e->i];
    if (ep_digit(c) || (c == '.' && e->i + 1 < e->n && ep_digit((unsigned char)e->s[e->i + 1]))) return ep_number(e);
    if (c == '[') {
        t = util_xcalloc(1, sizeof *t);
        t->is_list = true;
        e->i++;
        for (;;) {
            TVal *el;
            ep_skip(e);
            if (e->i < e->n && e->s[e->i] == ']') {
                e->i++;
                break;
            }
            el = ep_expr(e);
            if (!el) {
                tv_free(t);
                return NULL;
            }
            tv_push(t, el);
            ep_skip(e);
            if (e->i < e->n && e->s[e->i] == ',') {
                e->i++;
                continue;
            }
            if (e->i < e->n && e->s[e->i] == ']') {
                e->i++;
                break;
            }
            e->fail = true;
            tv_free(t);
            return NULL;
        }
        return t;
    }
    if (c == '(') {
        bool tuple = false;
        e->i++;
        ep_skip(e);
        if (e->i < e->n && e->s[e->i] == ')') {
            e->i++;
            e->unsupp = true;
            return tv_int(0);
        }
        t = ep_expr(e);
        if (!t) return NULL;
        ep_skip(e);
        while (e->i < e->n && e->s[e->i] == ',') {
            tuple = true;
            e->i++;
            ep_skip(e);
            if (e->i < e->n && e->s[e->i] == ')') break;
            {
                TVal *more = ep_expr(e);
                if (!more) {
                    tv_free(t);
                    return NULL;
                }
                tv_free(more);
            }
            ep_skip(e);
        }
        if (e->i >= e->n || e->s[e->i] != ')') {
            e->fail = true;
            tv_free(t);
            return NULL;
        }
        e->i++;
        if (tuple) {
            e->unsupp = true;
            tv_free(t);
            return tv_int(0);
        }
        return t;
    }
    if (c == '\'' || c == '"') {
        size_t j = e->i + 1;
        while (j < e->n && e->s[j] != (char)c && e->s[j] != '\n') {
            if (e->s[j] == '\\') j++;
            j++;
        }
        if (j >= e->n || e->s[j] != (char)c) {
            e->fail = true;
            return NULL;
        }
        e->i = j + 1;
        e->unsupp = true;
        return tv_int(0);
    }
    if (ep_idstart(c)) {
        size_t j = e->i;
        while (j < e->n && ep_idchar((unsigned char)e->s[j])) j++;
        if ((j - e->i == 4 && !strncmp(e->s + e->i, "True", 4)) || (j - e->i == 5 && !strncmp(e->s + e->i, "False", 5)) ||
            (j - e->i == 4 && !strncmp(e->s + e->i, "None", 4))) {
            e->i = j;
            e->unsupp = true;
            return tv_int(0);
        }
        e->fail = true; /* a name: NameError (or a keyword: SyntaxError) */
        return NULL;
    }
    e->fail = true;
    return NULL;
}

/* An atom with its subscripts. */
static TVal *ep_postfix(EP *e)
{
    TVal *base = ep_atom(e);
    while (base) {
        ep_skip(e);
        if (e->i < e->n && e->s[e->i] == '[') {
            TVal *idx;
            e->i++;
            idx = ep_expr(e);
            if (!idx) {
                tv_free(base);
                return NULL;
            }
            ep_skip(e);
            if (e->i < e->n && e->s[e->i] == ':') {
                size_t depth = 1;
                e->unsupp = true; /* a slice */
                while (e->i < e->n && depth) {
                    if (e->s[e->i] == '[') depth++;
                    else if (e->s[e->i] == ']') depth--;
                    e->i++;
                }
                tv_free(idx);
                continue;
            }
            if (e->i >= e->n || e->s[e->i] != ']') {
                e->fail = true;
                tv_free(idx);
                tv_free(base);
                return NULL;
            }
            e->i++;
            if (!base->is_list || idx->is_list) {
                e->fail = true;
                tv_free(idx);
                tv_free(base);
                return NULL;
            }
            {
                int64_t k = idx->i;
                TVal *hit = NULL;
                if (k < 0) k += (int64_t)base->n;
                if (k >= 0 && (size_t)k < base->n) {
                    hit = base->v[k];
                    base->v[k] = NULL;
                }
                tv_free(idx);
                tv_free(base);
                if (!hit) {
                    e->fail = true;
                    return NULL;
                }
                base = hit;
            }
            continue;
        }
        if (e->i < e->n && (e->s[e->i] == '(' || e->s[e->i] == '.')) {
            e->fail = true; /* a call or an attribute of a literal */
            tv_free(base);
            return NULL;
        }
        break;
    }
    return base;
}

static TVal *ep_unary(EP *e);

static TVal *ep_power(EP *e)
{
    TVal *base = ep_postfix(e);
    if (!base) return NULL;
    ep_skip(e);
    if (e->i + 1 < e->n && e->s[e->i] == '*' && e->s[e->i + 1] == '*') {
        TVal *ex;
        e->i += 2;
        ex = ep_unary(e);
        if (!ex) {
            tv_free(base);
            return NULL;
        }
        if (base->is_list || ex->is_list) {
            e->fail = true;
            tv_free(base);
            tv_free(ex);
            return NULL;
        }
        if (ex->i < 0) {
            if (base->i == 0) e->fail = true;
            else e->unsupp = true;
            tv_free(base);
            tv_free(ex);
            return e->fail ? NULL : tv_int(0);
        }
        {
            int64_t acc = 1;
            for (int64_t k = 0; k < ex->i; k++) acc = util_mul(acc, base->i);
            tv_free(base);
            tv_free(ex);
            return tv_int(acc);
        }
    }
    return base;
}

static TVal *ep_unary(EP *e)
{
    char c;
    ep_skip(e);
    c = e->i < e->n ? e->s[e->i] : 0;
    if (c == '-' || c == '+' || c == '~') {
        TVal *x;
        e->i++;
        x = ep_unary(e);
        if (!x) return NULL;
        if (x->is_list) {
            e->fail = true;
            tv_free(x);
            return NULL;
        }
        if (c == '-') x->i = util_sub(0, x->i);
        else if (c == '~') x->i = ~x->i;
        return x;
    }
    return ep_power(e);
}

/* The operator at the reader's position for a precedence level (0 `|`, 1 `^`, 2 `&`, 3 shifts, 4 `+ -`, 5 `* // / % @`). */
static int ep_op(const EP *e, int level, size_t *adv)
{
    char c = e->i < e->n ? e->s[e->i] : 0, d = e->i + 1 < e->n ? e->s[e->i + 1] : 0;
    *adv = 1;
    switch (level) {
    case 0: return c == '|' ? '|' : 0;
    case 1: return c == '^' ? '^' : 0;
    case 2: return c == '&' ? '&' : 0;
    case 3:
        if (c == '<' && d == '<') {
            *adv = 2;
            return 'L';
        }
        if (c == '>' && d == '>') {
            *adv = 2;
            return 'R';
        }
        return 0;
    case 4: return (c == '+' || c == '-') ? c : 0;
    default:
        if (c == '*' && d != '*') return '*';
        if (c == '/' && d == '/') {
            *adv = 2;
            return 'F';
        }
        if (c == '/' || c == '%' || c == '@') return c;
        return 0;
    }
}

static TVal *ep_apply(EP *e, int op, TVal *l, TVal *r)
{
    TVal *out = NULL;
    if (!l->is_list && !r->is_list) {
        int64_t a = l->i, b = r->i, v = 0;
        bool ok = true;
        switch (op) {
        case '|': v = a | b; break;
        case '^': v = a ^ b; break;
        case '&': v = a & b; break;
        case 'L':
            if (b < 0) ok = false;
            else v = util_shl(a, b);
            break;
        case 'R':
            if (b < 0) ok = false;
            else v = util_shr(a, b);
            break;
        case '+': v = util_add(a, b); break;
        case '-': v = util_sub(a, b); break;
        case '*': v = util_mul(a, b); break;
        case 'F':
            if (b == 0) ok = false;
            else v = util_py_floordiv(a, b);
            break;
        case '%':
            if (b == 0) ok = false;
            else v = util_py_mod(a, b);
            break;
        case '/':
            if (b == 0) ok = false;
            else e->unsupp = true; /* a float */
            break;
        default: ok = false; break; /* @ */
        }
        if (ok) out = tv_int(v);
    } else if ((op == '+' && l->is_list && r->is_list) || (op == '*' && l->is_list != r->is_list)) {
        e->unsupp = true; /* list concatenation and repetition */
        out = tv_int(0);
    }
    if (!out) e->fail = true;
    tv_free(l);
    tv_free(r);
    return out;
}

static TVal *ep_bin(EP *e, int level)
{
    TVal *l;
    if (level > 5) return ep_unary(e);
    l = ep_bin(e, level + 1);
    while (l) {
        size_t adv;
        int op;
        TVal *r;
        ep_skip(e);
        op = ep_op(e, level, &adv);
        if (!op) break;
        e->i += adv;
        r = ep_bin(e, level + 1);
        if (!r) {
            tv_free(l);
            return NULL;
        }
        l = ep_apply(e, op, l, r);
    }
    return l;
}

static TVal *ep_expr(EP *e)
{
    TVal *l = ep_bin(e, 0);
    while (l) {
        char c, d;
        size_t adv = 0;
        ep_skip(e);
        c = e->i < e->n ? e->s[e->i] : 0;
        d = e->i + 1 < e->n ? e->s[e->i + 1] : 0;
        if ((c == '<' || c == '>' || c == '=' || c == '!') && d == '=') adv = 2;
        else if ((c == '<' && d != '<') || (c == '>' && d != '>')) adv = 1;
        if (!adv) break;
        {
            TVal *r;
            e->i += adv;
            r = ep_bin(e, 0);
            tv_free(l);
            if (!r) return NULL;
            tv_free(r);
            e->unsupp = true; /* a comparison gives a bool */
            l = tv_int(0);
        }
    }
    return l;
}

/* eval(body, {"__builtins__": {}}, {}) for a body that starts with `[`: the value, or NULL when eval raises. */
static TVal *eval_table(const char *body)
{
    EP e;
    TVal *v;
    e.s = body;
    e.i = 0;
    e.n = strlen(body);
    e.fail = e.unsupp = false;
    v = ep_expr(&e);
    if (v) {
        ep_skip(&e);
        if (e.i < e.n) {
            tv_free(v);
            return NULL;
        }
        if (e.unsupp) util_die("throw_states: an integer table holds a value the C port does not model: %.80s", body);
    }
    return v;
}

/* _int_tables: name -> TVal* (a list). */
static StrMap int_tables(const char *text)
{
    StrMap out;
    PyReIter *it = pyre_finditer(RE(RE_INT_TABLE, 0), text, 0, PYRE_END);
    size_t n = strlen(text);
    PyReMatch *m;
    smap_init(&out);
    while ((m = pyre_iter_next(it))) {
        size_t open = (size_t)pyre_m_end(m, 0) - 1, j = open, end;
        int64_t depth = 0;
        char *body, *name;
        TVal *val;
        while (j < n) {
            if (text[j] == '{') depth++;
            else if (text[j] == '}') {
                depth--;
                if (depth == 0) break;
            }
            j++;
        }
        end = j < n ? j + 1 : n;
        body = slice(text, open, end);
        for (char *p = body; *p; p++) {
            if (*p == '{') *p = '[';
            else if (*p == '}') *p = ']';
        }
        val = eval_table(body);
        free(body);
        name = pyre_m_group(m, 1);
        if (val) {
            SmapVal old;
            if (smap_get(&out, name, &old)) tv_free(old.p);
            smap_set(&out, name, smap_val_p(val));
        }
        free(name);
        pyre_match_free(m);
    }
    pyre_iter_free(it);
    return out;
}

static void int_tables_free(StrMap *t)
{
    size_t it = 0;
    const char *k;
    SmapVal v;
    while (smap_next(t, &it, &k, &v)) tv_free(v.p);
    smap_free(t);
}

/* int_tables of `text + "\n" + "\n".join(function texts)`. */
static StrMap int_tables_of(const StrMap *funcs, const char *text)
{
    StrBuf sb;
    StrMap out;
    size_t it = 0, idx = 0;
    const char *k;
    SmapVal v;
    sb_init(&sb);
    sb_puts(&sb, text ? text : "");
    sb_putc(&sb, '\n');
    while (smap_next(funcs, &it, &k, &v)) {
        char *t = csrc_func_text(v.p);
        if (idx++) sb_putc(&sb, '\n');
        sb_puts(&sb, t);
        free(t);
    }
    out = int_tables(sb.s);
    sb_free(&sb);
    return out;
}

/* ---- a tiny statement parser (_P) ---- */

typedef struct Stmt Stmt;
typedef VEC(Stmt *) StmtList;
typedef struct {
    VEC(char *) labels; /* NULL: default */
    StmtList stmts;
} CaseGroup;
enum { S_BLOCK, S_LOOP, S_BREAK, S_RETURN, S_EXPR, S_IF, S_SWITCH };
struct Stmt {
    int kind;
    char *text;  /* the condition of an if or a switch, the text of a return or an expression */
    Stmt *a, *b; /* if: then, else. loop: a */
    StmtList list;
    VEC(CaseGroup *) groups;
};

static void stmt_free(Stmt *s)
{
    if (!s) return;
    free(s->text);
    stmt_free(s->a);
    stmt_free(s->b);
    for (size_t i = 0; i < s->list.n; i++) stmt_free(s->list.v[i]);
    VEC_FREE(&s->list);
    for (size_t i = 0; i < s->groups.n; i++) {
        CaseGroup *g = s->groups.v[i];
        for (size_t j = 0; j < g->labels.n; j++) free(g->labels.v[j]);
        VEC_FREE(&g->labels);
        for (size_t j = 0; j < g->stmts.n; j++) stmt_free(g->stmts.v[j]);
        VEC_FREE(&g->stmts);
        free(g);
    }
    VEC_FREE(&s->groups);
    free(s);
}

static Stmt *stmt_new(int kind)
{
    Stmt *s = util_xcalloc(1, sizeof *s);
    s->kind = kind;
    return s;
}

typedef struct {
    const char *s;
    size_t n, i;
} P;

static Stmt *p_stmt(P *p);

static void p_ws(P *p)
{
    while (p->i < p->n && util_py_isspace((unsigned char)p->s[p->i])) p->i++;
}

/* The length of the identifier at the position, 0 when there is none (`word()`). */
static size_t p_word(const P *p)
{
    PyReMatch *m = pyre_match(RE(RE_WORD, 0), p->s, p->i, PYRE_END);
    size_t len = 0;
    if (m) {
        len = (size_t)(pyre_m_end(m, 0) - pyre_m_start(m, 0));
        pyre_match_free(m);
    }
    return len;
}

static bool p_is(const P *p, size_t wl, const char *kw)
{
    return wl == strlen(kw) && !strncmp(p->s + p->i, kw, wl);
}

static char *p_paren(P *p)
{
    size_t j;
    int64_t depth = 0;
    p_ws(p);
    j = p->i;
    while (j < p->n) {
        if (p->s[j] == '(') {
            depth++;
        } else if (p->s[j] == ')') {
            depth--;
            if (depth == 0) {
                char *inner = slice(p->s, p->i + 1, j);
                p->i = j + 1;
                return inner;
            }
        }
        j++;
    }
    p->i = p->n;
    return util_xstrdup("");
}

static char *p_until_semicolon(P *p)
{
    size_t j = p->i;
    int64_t depth = 0;
    char *raw, *text;
    while (j < p->n) {
        char c = p->s[j];
        if (c == '(' || c == '{' || c == '[') depth++;
        else if (c == ')' || c == '}' || c == ']') depth--;
        else if (c == ';' && depth <= 0) break;
        j++;
    }
    raw = slice(p->s, p->i, j);
    text = util_py_strip(raw);
    free(raw);
    p->i = j + 1 < p->n ? j + 1 : p->n;
    return text;
}

static void p_block_into(P *p, StmtList *out)
{
    p->i += 1; /* the { */
    for (;;) {
        Stmt *st;
        p_ws(p);
        if (p->i >= p->n) return;
        if (p->s[p->i] == '}') {
            p->i++;
            return;
        }
        st = p_stmt(p);
        if (st) VEC_PUSH(out, st);
    }
}

static CaseGroup *group_new(void)
{
    return util_xcalloc(1, sizeof(CaseGroup));
}

static void p_cases(P *p, Stmt *sw)
{
    CaseGroup *cur = NULL;
    p->i += 1; /* the { */
    for (;;) {
        size_t wl;
        p_ws(p);
        if (p->i >= p->n) return;
        if (p->s[p->i] == '}') {
            p->i++;
            return;
        }
        wl = p_word(p);
        if (p_is(p, wl, "case") || p_is(p, wl, "default")) {
            char *label = NULL;
            bool is_case = p_is(p, wl, "case");
            p->i += wl;
            if (is_case) {
                const char *colon = memchr(p->s + p->i, ':', p->n - p->i);
                char *raw;
                if (!colon) util_die("throw_states: a case label with no colon (ValueError in the Python)");
                raw = slice(p->s, p->i, (size_t)(colon - p->s));
                label = util_py_strip(raw);
                free(raw);
                p->i = (size_t)(colon - p->s) + 1;
            } else {
                p_ws(p);
                p->i += 1;
            }
            if (!cur || cur->stmts.n) {
                cur = group_new();
                VEC_PUSH(&sw->groups, cur);
            }
            VEC_PUSH(&cur->labels, label);
            continue;
        }
        {
            Stmt *st = p_stmt(p);
            if (st) {
                if (!cur) {
                    cur = group_new();
                    VEC_PUSH(&sw->groups, cur);
                    VEC_PUSH(&cur->labels, NULL);
                }
                VEC_PUSH(&cur->stmts, st);
            }
        }
    }
}

static Stmt *p_stmt(P *p)
{
    char c;
    size_t wl;
    Stmt *st;
    p_ws(p);
    if (p->i >= p->n) return NULL;
    c = p->s[p->i];
    if (c == '{') {
        st = stmt_new(S_BLOCK);
        p_block_into(p, &st->list);
        return st;
    }
    if (c == ';') {
        p->i++;
        return NULL;
    }
    wl = p_word(p);
    if (p_is(p, wl, "if")) {
        p->i += 2;
        st = stmt_new(S_IF);
        st->text = p_paren(p);
        st->a = p_stmt(p);
        p_ws(p);
        if (p_is(p, p_word(p), "else")) {
            p->i += 4;
            st->b = p_stmt(p);
        }
        return st;
    }
    if (p_is(p, wl, "switch")) {
        p->i += 6;
        st = stmt_new(S_SWITCH);
        st->text = p_paren(p);
        p_ws(p);
        p_cases(p, st);
        return st;
    }
    if (p_is(p, wl, "for") || p_is(p, wl, "while")) {
        p->i += wl;
        free(p_paren(p));
        st = stmt_new(S_LOOP);
        st->a = p_stmt(p);
        return st;
    }
    if (p_is(p, wl, "do")) {
        p->i += 2;
        st = stmt_new(S_LOOP);
        st->a = p_stmt(p);
        p_ws(p);
        if (p_is(p, p_word(p), "while")) {
            p->i += 5;
            free(p_paren(p));
        }
        free(p_until_semicolon(p));
        return st;
    }
    if (p_is(p, wl, "return")) {
        p->i += 6;
        st = stmt_new(S_RETURN);
        st->text = p_until_semicolon(p);
        return st;
    }
    if (p_is(p, wl, "break")) {
        p->i += 5;
        free(p_until_semicolon(p));
        return stmt_new(S_BREAK);
    }
    st = stmt_new(S_EXPR);
    st->text = p_until_semicolon(p);
    return st;
}

/* _parse_body */
static StmtList *parse_body(const char *text)
{
    StmtList *out = util_xcalloc(1, sizeof *out);
    const char *brace = strchr(text, '{');
    if (brace) {
        P p;
        p.s = brace;
        p.n = strlen(brace);
        p.i = 0;
        p_block_into(&p, out);
    }
    return out;
}

static void body_free(StmtList *l)
{
    for (size_t i = 0; i < l->n; i++) stmt_free(l->v[i]);
    VEC_FREE(l);
    free(l);
}

/* ---- the interpreter (_Run) ---- */

typedef struct {
    const StrMap *funcs;
    StrMap defs; /* _CONSTS, then the character's constants */
    bool explore;
    const StrMap *itables; /* name -> TVal*; may be NULL */
    int64_t found;
    StateVec states, any_states;
    IVec atck, catch_nos;
    bool partial;
    StrList why;
    StrMap alts;   /* name -> IVec* (a sorted set) */
    StrMap parsed; /* name -> StmtList* */
    StrMap texts;  /* name -> char*: the function's text */
    StrMap tcache; /* name -> StrMap*: the function's `static T name[] = {...}` tables, name -> StrList* */
} Run;

typedef enum { X_NONE, X_RETURN, X_BREAK } XRes;

static void run_init(Run *r, const StrMap *funcs, const StrMap *defs, bool explore, const StrMap *itables)
{
    size_t it = 0;
    const char *k;
    SmapVal v;
    memset(r, 0, sizeof *r);
    r->funcs = funcs;
    r->explore = explore;
    r->itables = itables;
    r->found = 1;
    smap_init(&r->defs);
    smap_set(&r->defs, "STANCE_STAND", smap_val_i(0));
    smap_set(&r->defs, "STANCE_CROUCH", smap_val_i(1));
    smap_set(&r->defs, "STANCE_AIR", smap_val_i(2));
    smap_set(&r->defs, "STANCE_DOWN", smap_val_i(3));
    smap_set(&r->defs, "CATCH_NO_MASK", smap_val_i(CATCH_NO_MASK));
    smap_set(&r->defs, "ATCK_H", smap_val_i(1));
    while (smap_next(defs, &it, &k, &v)) smap_set(&r->defs, k, v);
    smap_init(&r->alts);
    smap_init(&r->parsed);
    smap_init(&r->texts);
    smap_init(&r->tcache);
}

static void run_free(Run *r)
{
    size_t it = 0;
    const char *k;
    SmapVal v;
    smap_free(&r->defs);
    VEC_FREE(&r->states);
    VEC_FREE(&r->any_states);
    VEC_FREE(&r->atck);
    VEC_FREE(&r->catch_nos);
    strlist_free(&r->why);
    while (smap_next(&r->alts, &it, &k, &v)) {
        IVec *s = v.p;
        VEC_FREE(s);
        free(s);
    }
    smap_free(&r->alts);
    it = 0;
    while (smap_next(&r->parsed, &it, &k, &v)) body_free(v.p);
    smap_free(&r->parsed);
    it = 0;
    while (smap_next(&r->texts, &it, &k, &v)) free(v.p);
    smap_free(&r->texts);
    it = 0;
    while (smap_next(&r->tcache, &it, &k, &v)) {
        StrMap *tm = v.p;
        size_t it2 = 0;
        const char *k2;
        SmapVal v2;
        while (smap_next(tm, &it2, &k2, &v2)) {
            strlist_free(v2.p);
            free(v2.p);
        }
        smap_free(tm);
        free(tm);
    }
    smap_free(&r->tcache);
}

/* funcs[name].text, cached. */
static const char *run_text(Run *r, const char *name)
{
    SmapVal v;
    char *t;
    if (smap_get(&r->texts, name, &v)) return v.p;
    if (!smap_get(r->funcs, name, &v)) util_die("throw_states: no function %s", name);
    t = csrc_func_text(v.p);
    smap_set(&r->texts, name, smap_val_p(t));
    return t;
}

static const StmtList *run_body(Run *r, const char *name)
{
    SmapVal v;
    if (smap_get(&r->parsed, name, &v)) return v.p;
    v.p = parse_body(run_text(r, name));
    smap_set(&r->parsed, name, v);
    return v.p;
}

/* `{name: [x.strip() for x in body.split(",") if x.strip()] for m in _TABLE_RE.finditer(text)}` of the function. */
static const StrMap *run_tables(Run *r, const char *name)
{
    SmapVal v;
    StrMap *tm;
    const char *text;
    PyReIter *it;
    PyReMatch *m;
    if (smap_get(&r->tcache, name, &v)) return v.p;
    tm = util_xcalloc(1, sizeof *tm);
    smap_init(tm);
    text = run_text(r, name);
    it = pyre_finditer(RE(RE_TABLE, 0), text, 0, PYRE_END);
    while ((m = pyre_iter_next(it))) {
        char *key = pyre_m_group(m, 1), *body = pyre_m_group(m, 2);
        StrList parts = util_py_split(body, ",");
        StrList *names = util_xcalloc(1, sizeof *names);
        SmapVal old;
        for (size_t i = 0; i < parts.n; i++) {
            char *s = util_py_strip(parts.v[i]);
            if (s[0]) strlist_push(names, s);
            free(s);
        }
        if (smap_get(tm, key, &old)) {
            strlist_free(old.p);
            free(old.p);
        }
        smap_set(tm, key, smap_val_p(names));
        strlist_free(&parts);
        free(key);
        free(body);
        pyre_match_free(m);
    }
    pyre_iter_free(it);
    smap_set(&r->tcache, name, smap_val_p(tm));
    return tm;
}

static const IVec *alts_get(const Run *r, const char *key)
{
    SmapVal v;
    return smap_get(&r->alts, key, &v) ? v.p : NULL;
}

static void alts_pop(Run *r, const char *key)
{
    SmapVal v;
    if (smap_get(&r->alts, key, &v)) {
        IVec *s = v.p;
        VEC_FREE(s);
        free(s);
        smap_del(&r->alts, key);
    }
}

/* alts[key] = a new set holding vals (the vector is taken over). */
static void alts_put(Run *r, const char *key, IVec *vals)
{
    IVec *s = util_xmalloc(sizeof *s);
    SmapVal old;
    if (smap_get(&r->alts, key, &old)) {
        IVec *o = old.p;
        VEC_FREE(o);
        free(o);
    }
    *s = *vals;
    smap_set(&r->alts, key, smap_val_p(s));
}

static bool ev(Run *r, const char *expr, StrMap *env, int64_t *out);

/* c_eval(e, {**defs, **env}) with every failure (Unknown or another exception) as false. */
static bool eval_in(Run *r, const char *e, const StrMap *env, int64_t *out)
{
    CEnv ce;
    const StrMap *layers[1];
    CEvalResult res;
    bool ok;
    ce.vars = env;
    ce.tables = NULL;
    layers[0] = &r->defs;
    res = csrc_c_eval_layered(e, &ce, layers, 1);
    ok = res.status == CEVAL_OK;
    if (ok) *out = res.value;
    csrc_eval_free(&res);
    return ok;
}

/* _assign_parens: the text with each `( name = value )` replaced by its value, the assignment done; NULL when a value is not known. */
static char *assign_parens(Run *r, const char *cond_in, StrMap *env)
{
    char *cond = util_xstrdup(cond_in);
    for (;;) {
        PyReMatch *m = pyre_search(RE(RE_LVALUE_PAREN, 0), cond, 0, PYRE_END);
        size_t start, n, j;
        int64_t depth = 0, v;
        char *inner, *lhs_raw, *lhs, *lhs_clean, *rhs, *vs, *next;
        const char *eq;
        bool ok;
        StrBuf sb;
        if (!m) return cond;
        start = (size_t)pyre_m_start(m, 0);
        pyre_match_free(m);
        n = strlen(cond);
        j = start;
        while (j < n) {
            if (cond[j] == '(') {
                depth++;
            } else if (cond[j] == ')') {
                depth--;
                if (depth == 0) break;
            }
            j++;
        }
        inner = slice(cond, start + 1, j);
        eq = strchr(inner, '=');
        if (!eq) util_die("throw_states: a parenthesis with no assignment");
        lhs_raw = slice(inner, 0, (size_t)(eq - inner));
        rhs = util_xstrdup(eq + 1);
        lhs_clean = util_replace(lhs_raw, "pl_w->", "");
        lhs = util_py_strip(lhs_clean);
        ok = ev(r, rhs, env, &v);
        free(inner);
        free(lhs_raw);
        free(lhs_clean);
        free(rhs);
        if (!ok) {
            smap_del(env, lhs);
            free(lhs);
            free(cond);
            return NULL;
        }
        smap_set(env, lhs, smap_val_i(v));
        free(lhs);
        vs = dec(v);
        sb_init(&sb);
        sb_putn(&sb, cond, start);
        sb_puts(&sb, vs);
        if (j + 1 < n) sb_puts(&sb, cond + j + 1);
        next = sb_take(&sb);
        sb_free(&sb);
        free(vs);
        free(cond);
        cond = next;
    }
}

/* _lookups: `tbl[i][j]` of a known integer table replaced by its value; NULL when an index is not known. */
static char *lookups(Run *r, char *e, StrMap *env)
{
    for (;;) {
        PyReIter *it = pyre_finditer(RE(RE_INDEXED, 0), e, 0, PYRE_END);
        PyReMatch *m;
        TVal *val = NULL;
        size_t mstart = 0, mend = 0;
        char *group2 = NULL;
        while ((m = pyre_iter_next(it))) {
            char *name = pyre_m_group(m, 1);
            SmapVal tv;
            bool known = smap_get(r->itables, name, &tv);
            free(name);
            if (known) {
                val = tv.p;
                mstart = (size_t)pyre_m_start(m, 0);
                mend = (size_t)pyre_m_end(m, 0);
                group2 = pyre_m_group(m, 2);
                pyre_match_free(m);
                break;
            }
            pyre_match_free(m);
        }
        pyre_iter_free(it);
        if (!val) return e;
        {
            PyReFindall idxs = pyre_findall(RE(RE_BRACKET_IDX, 0), group2, 0, PYRE_END);
            StrBuf sb;
            char *vs, *next;
            free(group2);
            for (size_t k = 0; k < idxs.n; k++) {
                int64_t i;
                bool ok = ev(r, idxs.v[k * (size_t)idxs.width], env, &i);
                if (!ok || !val->is_list || i < 0 || (size_t)i >= val->n) {
                    pyre_findall_free(&idxs);
                    free(e);
                    return NULL;
                }
                val = val->v[i];
            }
            pyre_findall_free(&idxs);
            if (val->is_list) {
                free(e);
                return NULL;
            }
            vs = dec(val->i);
            sb_init(&sb);
            sb_putn(&sb, e, mstart);
            sb_puts(&sb, vs);
            sb_puts(&sb, e + mend);
            next = sb_take(&sb);
            sb_free(&sb);
            free(vs);
            free(e);
            e = next;
        }
    }
}

static bool ev(Run *r, const char *expr, StrMap *env, int64_t *out)
{
    char *e, *e2;
    char found_s[8];
    PyReMatch *m;
    snprintf(found_s, sizeof found_s, "%lld", (long long)r->found);
    e = pyre_sub(RE(RE_CATCH_CK_CALL, 0), found_s, expr, 0);
    e2 = assign_parens(r, e, env);
    free(e);
    if (!e2) return false;
    e = e2;
    m = pyre_match(RE(RE_LEAD_ASSIGN, PYRE_S), e, 0, PYRE_END);
    if (m) { /* `if( type = tbl[..] )`: the value of the assignment, which also sets the variable */
        char *eq = strchr(e, '='), *head, *clean, *lhs, *rest;
        int64_t v;
        bool ok;
        head = slice(e, 0, (size_t)(eq - e));
        clean = util_replace(head, "pl_w->", "");
        lhs = util_py_strip(clean);
        rest = pyre_m_group(m, 1);
        pyre_match_free(m);
        free(head);
        free(clean);
        free(e);
        ok = ev(r, rest, env, &v);
        free(rest);
        if (!ok) smap_del(env, lhs);
        else smap_set(env, lhs, smap_val_i(v));
        free(lhs);
        if (ok) *out = v;
        return ok;
    }
    if (r->itables && smap_len(r->itables) > 0) {
        e = lookups(r, e, env);
        if (!e) return false;
    }
    {
        bool ok = eval_in(r, e, env, out);
        free(e);
        return ok;
    }
}

/* _forget_branch_writes */
static void forget_branch_writes(Run *r, StrMap *env, StrMap **forked, size_t nforked)
{
    StrList keys = {0};
    for (size_t fi = 0; fi < nforked; fi++) {
        const StrMap *srcs[2];
        srcs[0] = forked[fi];
        srcs[1] = env;
        for (int si = 0; si < 2; si++) {
            size_t it = 0;
            const char *k;
            SmapVal v;
            while (smap_next(srcs[si], &it, &k, &v)) {
                SmapVal fv, ev_;
                bool fh = smap_get(forked[fi], k, &fv), eh = smap_get(env, k, &ev_);
                bool differs = fh != eh || (fh && fv.i != ev_.i);
                bool seen = false;
                if (!differs) continue;
                for (size_t q = 0; q < keys.n; q++)
                    if (!strcmp(keys.v[q], k)) seen = true;
                if (!seen) strlist_push(&keys, k);
            }
        }
    }
    for (size_t q = 0; q < keys.n; q++) {
        const char *k = keys.v[q];
        IVec vals = {0};
        SmapVal v;
        const IVec *old;
        if (smap_get(env, k, &v)) iset_add(&vals, v.i);
        for (size_t fi = 0; fi < nforked; fi++)
            if (smap_get(forked[fi], k, &v)) iset_add(&vals, v.i);
        old = alts_get(r, k);
        if (old)
            for (size_t i = 0; i < old->n; i++) iset_add(&vals, old->v[i]);
        alts_put(r, k, &vals);
        smap_del(env, k);
    }
    strlist_free(&keys);
}

static StrMap *env_copy(const StrMap *env)
{
    StrMap *c = util_xmalloc(sizeof *c);
    smap_copy(c, env);
    return c;
}

static void env_free(StrMap *c)
{
    smap_free(c);
    free(c);
}

/* _DOMAINS */
typedef struct {
    const char *name;
    size_t n;
    int64_t v[3];
} Domain;
static const Domain DOMAINS[2] = {{"atck_level", 2, {0, 1, 0}}, {"pl_stance", 3, {0, 1, 2}}};

/* _values: what an expression may be, sorted without repeats; empty when unknown. */
static IVec values(Run *r, const char *text, StrMap *env)
{
    IVec out = {0};
    int64_t v;
    size_t used[2], nused = 0;
    PyReMatch *m;
    char *stripped, *key;
    const IVec *al;
    SmapVal sv;
    if (ev(r, text, env, &v)) {
        VEC_PUSH(&out, v);
        return out;
    }
    for (size_t d = 0; d < 2; d++) {
        char pat[64];
        PyReMatch *hit;
        snprintf(pat, sizeof pat, "\\b%s\\b", DOMAINS[d].name);
        hit = pyre_search(RE(pat, 0), text, 0, PYRE_END);
        if (hit) {
            pyre_match_free(hit);
            if (!smap_get(env, DOMAINS[d].name, NULL)) used[nused++] = d;
        }
    }
    if (nused == 1 && !alts_get(r, DOMAINS[used[0]].name)) {
        bool all_known = true;
        IVec vals = {0};
        for (size_t di = 0; di < DOMAINS[used[0]].n; di++) {
            StrMap *c = env_copy(env);
            int64_t x;
            smap_set(c, DOMAINS[used[0]].name, smap_val_i(DOMAINS[used[0]].v[di]));
            if (ev(r, text, c, &x)) iset_add(&vals, x);
            else all_known = false;
            env_free(c);
        }
        if (all_known) {
            VEC_FREE(&out);
            return vals;
        }
        VEC_FREE(&vals);
    }
    m = pyre_fullmatch(RE(RE_TABLE_INDEX, 0), text, 0, PYRE_END);
    if (m) {
        char *name = pyre_m_group(m, 1);
        TVal *tv = NULL;
        bool flat = false;
        if (r->itables && smap_get(r->itables, name, &sv)) {
            tv = sv.p;
            flat = tv->is_list;
            for (size_t i = 0; flat && i < tv->n; i++)
                if (tv->v[i]->is_list) flat = false;
        }
        free(name);
        if (flat) {
            char *idx = pyre_m_group(m, 2);
            int64_t x;
            bool known = ev(r, idx, env, &x);
            free(idx);
            pyre_match_free(m);
            if (known) return out; /* an index we know, past the end of the table: no entry */
            for (size_t i = 0; i < tv->n; i++) iset_add(&out, tv->v[i]->i);
            return out;
        }
        pyre_match_free(m);
    }
    stripped = util_py_strip(text);
    key = pyre_sub(RE(RE_PLW_PREFIX, 0), "", stripped, 0);
    free(stripped);
    if (smap_get(env, key, &sv)) {
        VEC_PUSH(&out, sv.i);
        free(key);
        return out;
    }
    al = alts_get(r, key);
    if (al)
        for (size_t i = 0; i < al->n; i++) VEC_PUSH(&out, al->v[i]);
    free(key);
    return out;
}

static void run_function(Run *r, const char *name, StrMap *env, int depth);
static void expr_stmt(Run *r, const char *text, StrMap *env, const StrMap *tables, int depth);

/* calls: follow the calls in a statement: the file's own functions and the entries of a function-pointer table. */
static void calls(Run *r, const char *text, StrMap *env, const StrMap *tables, int depth)
{
    PyReMatch *m = pyre_search(RE(RE_INDEX_CALL, 0), text, 0, PYRE_END);
    PyReIter *it;
    PyReMatch *cm;
    if (m) {
        char *tname = pyre_m_group(m, 1);
        SmapVal tv;
        if (smap_get(tables, tname, &tv)) {
            const StrList *names = tv.p;
            char *idx_s = pyre_m_group(m, 2);
            int64_t idx;
            size_t count;
            pyre_match_free(m);
            if (ev(r, idx_s, env, &idx)) {
                if (idx >= 0 && (size_t)idx < names->n) run_function(r, names->v[idx], env, depth + 1); /* the callee's work fields are ours */
                free(idx_s);
                free(tname);
                return; /* a throw number the table has no entry for starts nothing here */
            }
            if (r->explore) {
                PyReMatch *rm = pyre_search(RE(RE_ROUTINE, 0), idx_s, 0, PYRE_END);
                if (rm) {
                    pyre_match_free(rm);
                } else {
                    /* a state machine (`routine_2`) runs all of its steps; any other index we cannot tell is a guess */
                    char *t = util_py_strip(idx_s);
                    StrBuf sb;
                    sb_init(&sb);
                    sb_printf(&sb, "table %s[%s]", tname, t);
                    r->partial = true;
                    strlist_push(&r->why, sb.s);
                    sb_free(&sb);
                    free(t);
                }
            }
            count = r->explore ? names->n : (names->n ? 1 : 0);
            for (size_t i = 0; i < count; i++) {
                StrMap *c = env_copy(env);
                run_function(r, names->v[i], c, depth + 1);
                env_free(c);
            }
            free(idx_s);
            free(tname);
            return;
        }
        free(tname);
        pyre_match_free(m);
    }
    it = pyre_finditer(RE(RE_CALL, 0), text, 0, PYRE_END);
    while ((cm = pyre_iter_next(it))) {
        char *fname = pyre_m_group(cm, 1);
        if (smap_get(r->funcs, fname, NULL)) run_function(r, fname, env, depth + 1);
        free(fname);
        pyre_match_free(cm);
    }
    pyre_iter_free(it);
}

/* expr: one expression statement. */
static void expr_stmt(Run *r, const char *text, StrMap *env, const StrMap *tables, int depth)
{
    PyReMatch *m = pyre_search(RE(RE_CHAR_SET, PYRE_S), text, 0, PYRE_END);
    if (m) {
        char *g1 = pyre_m_group(m, 1);
        StrList parts = csrc_split_top_level(g1, ',');
        pyre_match_free(m);
        free(g1);
        if (parts.n >= 2) {
            int64_t grp = 0;
            bool have_grp = ev(r, parts.v[0], env, &grp);
            IVec nos = values(r, parts.v[1], env);
            if (nos.n == 0) { /* `[None]`: a ternary gives its two values */
                CTernary t;
                VEC_FREE(&nos);
                if (csrc_ternary_branches(parts.v[1], &t)) {
                    int64_t a, b;
                    bool ka = ev(r, t.a, env, &a);
                    bool kb = ev(r, t.b, env, &b);
                    if (ka && kb) {
                        VEC_PUSH(&nos, a);
                        VEC_PUSH(&nos, b);
                    }
                    csrc_ternary_free(&t);
                }
                if (nos.n == 0) {
                    char *s = util_py_strip(parts.v[1]);
                    StrBuf sb;
                    sb_init(&sb);
                    sb_printf(&sb, "state %s", s);
                    r->partial = true;
                    strlist_push(&r->why, sb.s);
                    sb_free(&sb);
                    free(s);
                }
            }
            for (size_t i = 0; i < nos.n; i++) {
                int64_t n = nos.v[i];
                ThrowState st;
                st.group = grp;
                st.anim = n;
                if (have_grp && !states_has(&r->any_states, grp, n)) VEC_PUSH(&r->any_states, st);
                if (have_grp && grp == THROW_CHAR_CATCH && !states_has(&r->states, THROW_CHAR_CATCH, n)) VEC_PUSH(&r->states, st);
            }
            VEC_FREE(&nos);
        }
        strlist_free(&parts);
        return;
    }
    m = pyre_match(RE(RE_ASSIGN, PYRE_S), text, 0, PYRE_END);
    if (m && !util_startswith(text, "if") && !util_startswith(text, "else") && !util_startswith(text, "for") &&
        !util_startswith(text, "while")) {
        char *g1 = pyre_m_group(m, 1), *g2 = pyre_m_group(m, 2), *g3 = pyre_m_group(m, 3);
        char *nows, *obj, *lhs = g2, *rhs, *stripped_rhs, *cmpless;
        PyReMatch *inner;
        pyre_match_free(m);
        nows = pyre_sub(RE(RE_SPACES, 0), "", g1, 0);
        obj = pyre_sub(RE(RE_ARROW_END, 0), "", nows, 0);
        free(nows);
        free(g1);
        rhs = util_py_strip(g3);
        free(g3);
        cmpless = pyre_sub(RE(RE_CMP_EQ, 0), "", rhs, 0);
        inner = strchr(cmpless, '=') ? pyre_match(RE(RE_ASSIGN, PYRE_S), rhs, 0, PYRE_END) : NULL;
        free(cmpless);
        if (inner) { /* `a = b->atck_no = X`: both get it */
            char *ig3;
            pyre_match_free(inner);
            expr_stmt(r, rhs, env, tables, depth);
            inner = pyre_match(RE(RE_ASSIGN, PYRE_S), rhs, 0, PYRE_END);
            ig3 = pyre_m_group(inner, 3);
            pyre_match_free(inner);
            stripped_rhs = util_py_strip(ig3);
            free(ig3);
            free(rhs);
            rhs = stripped_rhs;
        }
        if (!strcmp(lhs, "atck_no") && strcmp(obj, "") && strcmp(obj, "pl_w")) {
            IVec vs = values(r, rhs, env);
            for (size_t i = 0; i < vs.n; i++) {
                int64_t x = vs.v[i] & 0x7F;
                if (!ivec_has(&r->atck, x)) VEC_PUSH(&r->atck, x);
            }
            VEC_FREE(&vs);
        } else if (!strcmp(obj, "") || !strcmp(obj, "pl_w")) {
            int64_t v;
            bool known;
            bool is_plw = !strcmp(obj, "pl_w");
            if (strchr(rhs, '(')) calls(r, rhs, env, tables, depth);
            known = ev(r, rhs, env, &v);
            alts_pop(r, lhs);
            if (!known) {
                smap_del(env, lhs);
                if (is_plw) { /* the code wrote it, so what the input code would have left there no longer applies */
                    IVec vs = values(r, rhs, env);
                    IVec set = {0};
                    for (size_t i = 0; i < vs.n; i++) iset_add(&set, vs.v[i]);
                    VEC_FREE(&vs);
                    alts_put(r, lhs, &set);
                }
                if (is_plw && !strcmp(lhs, "catch_no")) { /* `catch_no = tbl[Rnd() & 3]`: every number the table holds */
                    IVec vs = values(r, rhs, env);
                    for (size_t i = 0; i < vs.n; i++) {
                        int64_t w = vs.v[i] & CATCH_NO_MASK;
                        if (!ivec_has(&r->catch_nos, w)) VEC_PUSH(&r->catch_nos, w);
                    }
                    VEC_FREE(&vs);
                }
            } else {
                smap_set(env, lhs, smap_val_i(v));
                if (is_plw && !strcmp(lhs, "catch_no") && !ivec_has(&r->catch_nos, v & CATCH_NO_MASK)) VEC_PUSH(&r->catch_nos, v & CATCH_NO_MASK);
            }
        } else {
            calls(r, rhs, env, tables, depth);
        }
        free(obj);
        free(lhs);
        free(rhs);
        return;
    }
    if (m) pyre_match_free(m);
    calls(r, text, env, tables, depth);
}

static XRes exec_stmt(Run *r, const Stmt *st, StrMap *env, const StrMap *tables, int depth);

static XRes exec_list(Run *r, const StmtList *stmts, StrMap *env, const StrMap *tables, int depth)
{
    for (size_t i = 0; i < stmts->n; i++) {
        XRes x = exec_stmt(r, stmts->v[i], env, tables, depth);
        if (x != X_NONE) return x;
    }
    return X_NONE;
}

static XRes exec_stmt(Run *r, const Stmt *st, StrMap *env, const StrMap *tables, int depth)
{
    int64_t v;
    switch (st->kind) {
    case S_BLOCK: return exec_list(r, &st->list, env, tables, depth);
    case S_LOOP: return st->a ? exec_stmt(r, st->a, env, tables, depth) : X_NONE;
    case S_BREAK: return X_BREAK;
    case S_RETURN:
        calls(r, st->text, env, tables, depth);
        return X_RETURN;
    case S_EXPR:
        expr_stmt(r, st->text, env, tables, depth);
        return X_NONE;
    case S_IF: {
        StrMap *forked[2];
        XRes outs[2];
        size_t nf = 0;
        bool all_return;
        if (ev(r, st->text, env, &v)) {
            const Stmt *branch = v ? st->a : st->b;
            return branch ? exec_stmt(r, branch, env, tables, depth) : X_NONE;
        }
        if (!r->explore) return st->a ? exec_stmt(r, st->a, env, tables, depth) : X_NONE;
        for (int bi = 0; bi < 2; bi++) {
            const Stmt *branch = bi ? st->b : st->a;
            if (branch) {
                forked[nf] = env_copy(env);
                outs[nf] = exec_stmt(r, branch, forked[nf], tables, depth);
                nf++;
            }
        }
        forget_branch_writes(r, env, forked, nf);
        all_return = nf > 0;
        for (size_t i = 0; i < nf; i++)
            if (outs[i] != X_RETURN) all_return = false;
        for (size_t i = 0; i < nf; i++) env_free(forked[i]);
        return (all_return && st->b) ? X_RETURN : X_NONE;
    }
    case S_SWITCH:
        if (ev(r, st->text, env, &v)) {
            size_t ng = st->groups.n, start = ng;
            for (size_t gi = 0; gi < ng && start == ng; gi++) {
                const CaseGroup *g = st->groups.v[gi];
                for (size_t li = 0; li < g->labels.n; li++) {
                    int64_t lv;
                    if (g->labels.v[li] && ev(r, g->labels.v[li], env, &lv) && lv == v) {
                        start = gi;
                        break;
                    }
                }
            }
            if (start == ng) {
                for (size_t gi = 0; gi < ng && start == ng; gi++) {
                    const CaseGroup *g = st->groups.v[gi];
                    for (size_t li = 0; li < g->labels.n; li++)
                        if (!g->labels.v[li]) {
                            start = gi;
                            break;
                        }
                }
            }
            if (start == ng) return X_NONE;
            for (size_t gi = start; gi < ng; gi++) {
                XRes x = exec_list(r, &st->groups.v[gi]->stmts, env, tables, depth);
                if (x == X_BREAK) return X_NONE;
                if (x != X_NONE) return x;
            }
            return X_NONE;
        } else {
            StrMap **forked = util_xcalloc(st->groups.n ? st->groups.n : 1, sizeof *forked);
            size_t nf = 0, count = r->explore ? st->groups.n : (st->groups.n ? 1 : 0);
            for (size_t gi = 0; gi < count; gi++) {
                forked[nf] = env_copy(env);
                exec_list(r, &st->groups.v[gi]->stmts, forked[nf], tables, depth);
                nf++;
            }
            forget_branch_writes(r, env, forked, nf);
            for (size_t i = 0; i < nf; i++) env_free(forked[i]);
            free(forked);
            return X_NONE;
        }
    default: return X_NONE;
    }
}

/* run_function: the function's own tables, then its body. */
static void run_function(Run *r, const char *name, StrMap *env, int depth)
{
    if (smap_get(r->funcs, name, NULL) && depth < MAX_DEPTH) {
        const StrMap *tables = run_tables(r, name);
        const StmtList *body = run_body(r, name);
        exec_list(r, body, env, tables, depth);
    }
}

/* ---- the throws ---- */

size_t throw_states_stances(const ThrowSpec *s, const char *out[3])
{
    static const char *const kinds[3] = {"ground", "crouch", "air"};
    size_t n = 0;
    for (int k = 0; k < 3; k++) {
        for (size_t i = 0; i < s->inputs.n; i++) {
            if (!strcmp(s->inputs.v[i].stance, kinds[k])) {
                out[n++] = kinds[k];
                break;
            }
        }
    }
    return n;
}

size_t throw_states_buttons(const ThrowSpec *s, const char *stance, const char *out[2])
{
    static const char *const btns[2] = {"HP", "HK"};
    size_t n = 0;
    for (int b = 0; b < 2; b++) {
        for (size_t i = 0; i < s->inputs.n; i++) {
            if (!strcmp(s->inputs.v[i].stance, stance) && !strcmp(s->inputs.v[i].button, btns[b])) {
                out[n++] = btns[b];
                break;
            }
        }
    }
    return n;
}

static ThrowSpec *spec_get(SpecPtrVec *specs, int64_t no)
{
    ThrowSpec *s;
    for (size_t i = 0; i < specs->n; i++)
        if (specs->v[i]->catch_no == no) return specs->v[i];
    s = util_xcalloc(1, sizeof *s);
    s->catch_no = no;
    s->command = util_xstrdup("");
    VEC_PUSH(specs, s);
    return s;
}

static bool strlist_has(const StrList *l, const char *s)
{
    for (size_t i = 0; i < l->n; i++)
        if (!strcmp(l->v[i], s)) return true;
    return false;
}

static void spec_free(ThrowSpec *s)
{
    VEC_FREE(&s->inputs);
    free(s->command);
    VEC_FREE(&s->states);
    VEC_FREE(&s->atck_nos);
    strlist_free(&s->why);
    strlist_free(&s->setters);
    strlist_free(&s->hands_to);
}

void throw_states_specs_free(ThrowSpecVec *v)
{
    for (size_t i = 0; i < v->n; i++) spec_free(&v->v[i]);
    VEC_FREE(v);
}

static int cmp_spec_ptr(const void *a, const void *b)
{
    int64_t x = (*(ThrowSpec *const *)a)->catch_no, y = (*(ThrowSpec *const *)b)->catch_no;
    return (x > y) - (x < y);
}

/* _ck_env */
static StrMap ck_env(int64_t stance, int64_t pk, const StrMap *defs)
{
    StrMap env;
    SmapVal fw, bk;
    int64_t forward = smap_get(defs, "KEY_FORWARD", &fw) ? fw.i : 0x0800;
    int64_t back = smap_get(defs, "KEY_BACK", &bk) ? bk.i : 0x0400;
    smap_init(&env);
    smap_set(&env, "pl_stance", smap_val_i(stance));
    smap_set(&env, "atck_pk", smap_val_i(pk));
    smap_set(&env, "atck_level", smap_val_i(1));
    smap_set(&env, "dir", smap_val_i(3));
    smap_set(&env, "atck_lever", smap_val_i(forward | back));
    return env;
}

ThrowSpecVec throw_states_extract_throw_specs(const StrMap *funcs, const StrMap *defs, int char_id, const ThrowCommand *cmds,
                                              size_t ncmds, const char *text)
{
    static const char *const stance_kind[3] = {"ground", "crouch", "air"};
    char pre[16], names[4][64];
    SpecPtrVec specs = {0};
    StrMap itables = int_tables_of(funcs, text);
    Run text_run;
    ThrowSpecVec out = {0};
    size_t it;
    const char *key;
    SmapVal val;
    snprintf(pre, sizeof pre, "pl%02x_", char_id);
    snprintf(names[0], sizeof names[0], "%scatch_ck", pre);
    snprintf(names[1], sizeof names[1], "%scatch_set", pre);
    snprintf(names[2], sizeof names[2], "%scatch", pre);
    snprintf(names[3], sizeof names[3], "%shold", pre);
    run_init(&text_run, funcs, defs, true, &itables); /* only for the cache of function texts */

    if (smap_get(funcs, names[0], NULL)) {
        for (int stance = 0; stance < 3; stance++) {
            for (int pk = 0; pk < 2; pk++) {
                Run run;
                StrMap env = ck_env(stance, pk, defs);
                run_init(&run, funcs, defs, true, &itables); /* what the check cannot decide (a flag, a distance) runs both ways */
                run_function(&run, names[0], &env, 0);
                for (size_t i = 0; i < run.catch_nos.n; i++) {
                    ThrowSpec *s = spec_get(&specs, run.catch_nos.v[i]);
                    ThrowInput pair;
                    bool have = false;
                    pair.stance = stance_kind[stance];
                    pair.button = pk ? "HK" : "HP";
                    for (size_t q = 0; q < s->inputs.n; q++)
                        if (!strcmp(s->inputs.v[q].stance, pair.stance) && !strcmp(s->inputs.v[q].button, pair.button)) have = true;
                    if (!have) VEC_PUSH(&s->inputs, pair);
                }
                smap_free(&env);
                run_free(&run);
            }
        }
    }
    for (size_t ci = 0; ci < ncmds; ci++) {
        Run run;
        StrMap env;
        smap_init(&env);
        run_init(&run, funcs, defs, true, &itables); /* `if( !com_nml_ck(...) ) return 0` cannot be decided: take every branch */
        run_function(&run, cmds[ci].func, &env, 0);
        for (size_t i = 0; i < run.catch_nos.n; i++) {
            ThrowSpec *s = spec_get(&specs, run.catch_nos.v[i]);
            if (s->inputs.n == 0 && !s->command[0]) {
                free(s->command);
                s->command = util_xstrdup(cmds[ci].command);
            }
        }
        smap_free(&env);
        run_free(&run);
    }
    it = 0;
    while (smap_next(funcs, &it, &key, &val)) {
        const char *fname = key;
        const char *ftext;
        PyReIter *mit;
        PyReMatch *m;
        bool own = false;
        for (int q = 0; q < 4; q++)
            if (!strcmp(fname, names[q])) own = true;
        for (size_t ci = 0; ci < ncmds; ci++)
            if (!strcmp(fname, cmds[ci].func)) own = true;
        if (own) continue;
        ftext = run_text(&text_run, fname);
        mit = pyre_finditer(RE(RE_DIRECT, 0), ftext, 0, PYRE_END);
        while ((m = pyre_iter_next(mit))) {
            char *g1 = pyre_m_group(m, 1);
            PyReSplit sp = pyre_split(RE(RE_SPLIT_EQ, 0), g1, 0);
            const char *last = sp.n ? sp.v[sp.n - 1] : g1;
            CEnv ce;
            CEvalResult res;
            ce.vars = defs;
            ce.tables = NULL;
            res = csrc_c_eval(last, &ce); /* `pl_w->catch_no = pl_w->target_w->catch_no = 0xc2`: the last value is the number */
            if (res.status == CEVAL_OK) {
                int64_t no = res.value & CATCH_NO_MASK;
                ThrowSpec *s = spec_get(&specs, no);
                if (s->inputs.n == 0 && !s->command[0] && !strlist_has(&s->setters, fname)) {
                    PyReFindall fa;
                    strlist_push(&s->setters, fname);
                    fa = pyre_findall(RE(RE_SP_TYPE, 0), ftext, 0, PYRE_END);
                    for (size_t q = 0; q < fa.n; q++) {
                        const char *sp_name = fa.v[q * (size_t)fa.width];
                        if (!strlist_has(&s->hands_to, sp_name)) strlist_push(&s->hands_to, sp_name);
                    }
                    pyre_findall_free(&fa);
                }
            }
            csrc_eval_free(&res); /* a number the code computes (a variable): not followed */
            pyre_split_free(&sp);
            free(g1);
            pyre_match_free(m);
        }
        pyre_iter_free(mit);
    }
    for (size_t si = 0; si < specs.n; si++) {
        ThrowSpec *s = specs.v[si];
        Run run;
        run_init(&run, funcs, defs, true, &itables);
        for (int q = 1; q < 4; q++) {
            StrMap env;
            smap_init(&env);
            smap_set(&env, "catch_no", smap_val_i(s->catch_no));
            run_function(&run, names[q], &env, 0);
            smap_free(&env);
        }
        for (size_t q = 0; q < s->setters.n; q++) { /* the special that grabs sets states of its own, with the target in reach or not */
            for (int found = 1; found >= 0; found--) {
                StrMap env;
                smap_init(&env);
                run.found = found;
                run_function(&run, s->setters.v[q], &env, 0);
                smap_free(&env);
            }
        }
        run.found = 1;
        if (run.states.n) qsort(run.states.v, run.states.n, sizeof run.states.v[0], cmp_state);
        s->states.v = run.states.v; /* the spec takes the vectors over */
        s->states.n = run.states.n;
        s->states.cap = run.states.cap;
        run.states.v = NULL;
        run.states.n = run.states.cap = 0;
        s->atck_nos.v = run.atck.v;
        s->atck_nos.n = run.atck.n;
        s->atck_nos.cap = run.atck.cap;
        run.atck.v = NULL;
        run.atck.n = run.atck.cap = 0;
        s->partial = run.partial;
        s->why = run.why;
        memset(&run.why, 0, sizeof run.why);
        run_free(&run);
    }
    if (specs.n) qsort(specs.v, specs.n, sizeof specs.v[0], cmp_spec_ptr);
    for (size_t si = 0; si < specs.n; si++) {
        VEC_PUSH(&out, *specs.v[si]);
        free(specs.v[si]);
    }
    VEC_FREE(&specs);
    run_free(&text_run);
    int_tables_free(&itables);
    return out;
}

ThrowAnimVec throw_states_extract_chain_states(const StrMap *funcs, const StrMap *defs, const char *func, int64_t case_no, int64_t group,
                                               const char *text)
{
    ThrowAnimVec out = {0};
    StrBuf mv;
    StrMap itables, env;
    Run run;
    sb_init(&mv);
    sb_printf(&mv, "%s_move", func);
    if (!smap_get(funcs, mv.s, NULL)) {
        sb_free(&mv);
        return out;
    }
    itables = int_tables_of(funcs, text);
    run_init(&run, funcs, defs, true, &itables);
    smap_init(&env);
    smap_set(&env, "nml_no", smap_val_i(case_no));
    run_function(&run, mv.s, &env, 0);
    {
        IVec set = {0};
        for (size_t i = 0; i < run.any_states.n; i++)
            if (run.any_states.v[i].group == group) iset_add(&set, run.any_states.v[i].anim);
        out.v = set.v;
        out.n = set.n;
        out.cap = set.cap;
    }
    smap_free(&env);
    run_free(&run);
    int_tables_free(&itables);
    sb_free(&mv);
    return out;
}
