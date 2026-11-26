/* csrc_scan: the scanners of one function: enclosing_guards, enclosing_blocks, is_control_header,
 * braceless_header_before, the stance and value switch skips, cond_spawn, _vc_test and _stance_test. */
#include <string.h>

#include "csrc.h"

/* ---- line sets ---- */

void csrc_lineset_add(CLineSet *s, int64_t line)
{
    size_t lo = 0, hi = s->n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (s->v[mid] < line) lo = mid + 1;
        else hi = mid;
    }
    if (lo < s->n && s->v[lo] == line) return;
    VEC_PUSH(s, 0);
    memmove(s->v + lo + 1, s->v + lo, (s->n - 1 - lo) * sizeof *s->v);
    s->v[lo] = line;
}

bool csrc_lineset_has(const CLineSet *s, int64_t line)
{
    size_t lo = 0, hi = s->n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (s->v[mid] < line) lo = mid + 1;
        else hi = mid;
    }
    return lo < s->n && s->v[lo] == line;
}

void csrc_lineset_union(CLineSet *dst, const CLineSet *src)
{
    for (size_t i = 0; i < src->n; i++) csrc_lineset_add(dst, src->v[i]);
}

void csrc_skips_free(CSkips *s)
{
    VEC_FREE(&s->skip);
    s->has_stop = false;
    s->stop = 0;
}

static void skips_stop(CSkips *s, int64_t line)
{
    if (!s->has_stop || line < s->stop) s->stop = line;
    s->has_stop = true;
}

/* ---- parentheses and conditions ---- */

/* While c is `( ... )` as a whole, take the brackets off. Frees c and returns the result. */
static char *strip_outer_parens(char *c)
{
    while (c[0] == '(' && csrc_balanced_paren(c, 0) == (int64_t)strlen(c) - 1) {
        char *inner = util_xstrndup(c + 1, strlen(c) - 2);
        free(c);
        c = util_py_strip(inner);
        free(inner);
    }
    return c;
}

/* The `==` or `!=` of a match of _VC_TEST_RE or _STANCE_TEST_RE (group 1, else group 2) as True for `==`. */
static int test_result(PyReMatch *m)
{
    char *g = pyre_m_group(m, 1);
    int r;
    if (!g) g = pyre_m_group(m, 2);
    r = g && !strcmp(g, "==");
    free(g);
    pyre_match_free(m);
    return r;
}

int csrc_vc_test(const char *cond)
{
    char *c = strip_outer_parens(util_py_strip(cond));
    PyReMatch *m = pyre_match(csrc_res()->vc_test, c, 0, PYRE_END);
    int r = m ? test_result(m) : -1;
    free(c);
    return r;
}

int csrc_stance_test(const char *cond)
{
    char *c = strip_outer_parens(util_py_strip(cond));
    PyReMatch *m = pyre_match(csrc_res()->stance_test, c, 0, PYRE_END);
    int r = m ? test_result(m) : -1;
    free(c);
    return r;
}

bool csrc_cond_spawn(const char *cond, CSpawn *out)
{
    const CsrcRegexes *r = csrc_res();
    StrList or_parts = csrc_split_logic(cond, "||");
    StrList and_parts = csrc_split_logic(or_parts.v[0], "&&");
    char *e = util_py_strip(and_parts.v[0]);
    PyReMatch *m;
    int64_t open;
    strlist_free(&or_parts);
    strlist_free(&and_parts);
    for (;;) {
        char *prev = util_xstrdup(e), *t, *u;
        bool same;
        t = pyre_sub(pyre_cached("\\s*[!=]=\\s*0$", 0), "", e, 0);
        free(e);
        e = util_py_strip(t);
        free(t);
        if (e[0] == '!') {
            t = util_py_strip(e + 1);
            free(e);
            e = t;
        }
        if (e[0] == '(' && csrc_balanced_paren(e, 0) == (int64_t)strlen(e) - 1) {
            t = util_xstrndup(e + 1, strlen(e) - 2);
            u = util_py_strip(t);
            free(t);
            free(e);
            e = u;
        }
        t = pyre_sub(pyre_cached("^[A-Za-z_][\\w\\.]*(?:\\s*->\\s*[\\w\\.]+)?\\s*=(?!=)\\s*", 0), "", e, 0);
        free(e);
        e = t;
        same = !strcmp(e, prev);
        free(prev);
        if (same) break;
    }
    m = pyre_fullmatch(r->cond_spawn, e, 0, PYRE_END);
    if (!m) {
        free(e);
        return false;
    }
    open = (int64_t)(strchr(e, '(') - e);
    if (csrc_balanced_paren(e, open) != (int64_t)strlen(e) - 1) {
        pyre_match_free(m);
        free(e);
        return false;
    }
    *out = csrc_spawn_from_match(m);
    pyre_match_free(m);
    free(e);
    return true;
}

CSpawn csrc_spawn_from_match(const PyReMatch *m)
{
    CSpawn s;
    s.prefix = pyre_m_group(m, 1);
    s.mid = pyre_m_group(m, 2);
    s.args = pyre_m_group(m, 3);
    return s;
}

void csrc_spawn_free(CSpawn *s)
{
    free(s->prefix);
    free(s->mid);
    free(s->args);
    memset(s, 0, sizeof *s);
}

/* ---- enclosing_guards ---- */

static CGuards *gl_new(void)
{
    return util_xcalloc(1, sizeof(CGuards));
}

void csrc_guards_free(CGuards *g)
{
    for (size_t i = 0; i < g->n; i++) free(g->v[i].cond);
    VEC_FREE(g);
}

static void gl_free(CGuards *g)
{
    if (!g) return;
    csrc_guards_free(g);
    free(g);
}

static void gl_push(CGuards *g, const char *cond, bool truth)
{
    CGuard item;
    item.cond = util_xstrdup(cond);
    item.truth = truth;
    VEC_PUSH(g, item);
}

static CGuards *gl_copy(const CGuards *g)
{
    CGuards *c = gl_new();
    if (g)
        for (size_t i = 0; i < g->n; i++) gl_push(c, g->v[i].cond, g->v[i].truth);
    return c;
}

typedef struct {
    CGuards *guards; /* never NULL */
    CGuards *neg;    /* the chain to continue after the block, or NULL */
} GFrame;

typedef struct {
    CGuards **v; /* the chain, by depth; NULL for no entry */
    size_t n;
} GChain;

static void chain_pop(GChain *c, size_t depth)
{
    if (depth < c->n) {
        gl_free(c->v[depth]);
        c->v[depth] = NULL;
    }
}

static void chain_set(GChain *c, size_t depth, CGuards *g)
{
    if (depth >= c->n) {
        c->v = util_xrealloc(c->v, (depth + 1) * sizeof *c->v);
        for (size_t i = c->n; i <= depth; i++) c->v[i] = NULL;
        c->n = depth + 1;
    }
    gl_free(c->v[depth]);
    c->v[depth] = g;
}

static const CGuards *chain_get(const GChain *c, size_t depth)
{
    return depth < c->n ? c->v[depth] : NULL;
}

CGuards csrc_enclosing_guards(const CFunc *fn, int64_t lineno)
{
    const CsrcRegexes *r = csrc_res();
    VEC(GFrame) stack = {0};
    GChain chain = {NULL, 0};
    StrBuf header;
    int64_t paren = 0;
    CGuards out = {0};
    sb_init(&header);
    for (size_t li = 0; li < fn->lines.n; li++) {
        const char *text = fn->lines.v[li].text;
        size_t len = strlen(text);
        if (fn->lines.v[li].line >= lineno) break;
        for (size_t ci = 0; ci <= len; ci++) {
            char ch = ci < len ? text[ci] : ' ';
            if (ch == '(') {
                paren++;
            } else if (ch == ')') {
                paren--;
            } else if (paren <= 0 && ch == ';') {
                chain_pop(&chain, stack.n);
                sb_clear(&header);
                continue;
            } else if (paren <= 0 && ch == '{') {
                char *h = util_py_strip(header.s);
                size_t depth = stack.n;
                PyReMatch *m = pyre_match(r->header, h, 0, PYRE_END);
                GFrame fr;
                fr.guards = gl_new();
                fr.neg = NULL;
                if (m) {
                    int64_t end = csrc_balanced_paren(h, pyre_m_end(m, 0) - 1);
                    if (end > 0) {
                        int64_t cs = pyre_m_end(m, 0);
                        char *raw_cond = util_xstrndup(h + cs, (size_t)(end - cs));
                        char *cond = util_py_strip(raw_cond);
                        char *g1 = pyre_m_group(m, 1);
                        const CGuards *prior = util_startswith(g1, "else") ? chain_get(&chain, depth) : NULL;
                        CGuards *g = gl_copy(prior), *neg = gl_copy(prior);
                        gl_push(g, cond, true);
                        gl_push(neg, cond, false);
                        gl_free(fr.guards);
                        fr.guards = g;
                        fr.neg = neg;
                        free(g1);
                        free(cond);
                        free(raw_cond);
                    }
                    pyre_match_free(m);
                } else if (!strcmp(h, "else")) {
                    gl_free(fr.guards);
                    fr.guards = gl_copy(chain_get(&chain, depth));
                }
                chain_pop(&chain, depth);
                VEC_PUSH(&stack, fr);
                sb_clear(&header);
                free(h);
                continue;
            } else if (paren <= 0 && ch == '}') {
                if (stack.n) {
                    GFrame fr = stack.v[--stack.n];
                    gl_free(fr.guards);
                    if (fr.neg != NULL) chain_set(&chain, stack.n, fr.neg);
                    else chain_pop(&chain, stack.n);
                }
                sb_clear(&header);
                continue;
            }
            sb_putc(&header, ch);
        }
    }
    for (size_t i = 0; i < stack.n; i++) {
        for (size_t k = 0; k < stack.v[i].guards->n; k++) gl_push(&out, stack.v[i].guards->v[k].cond, stack.v[i].guards->v[k].truth);
        gl_free(stack.v[i].guards);
        gl_free(stack.v[i].neg);
    }
    VEC_FREE(&stack);
    for (size_t i = 0; i < chain.n; i++) gl_free(chain.v[i]);
    free(chain.v);
    sb_free(&header);
    return out;
}

/* ---- enclosing_blocks, is_control_header, braceless_header_before ---- */

StrList csrc_enclosing_blocks(const CFunc *fn, int64_t lineno)
{
    StrList stack = {0}, out = {0};
    StrBuf header;
    int64_t paren = 0;
    sb_init(&header);
    for (size_t li = 0; li < fn->lines.n; li++) {
        const char *text = fn->lines.v[li].text;
        size_t len = strlen(text);
        if (fn->lines.v[li].line >= lineno) break;
        for (size_t ci = 0; ci <= len; ci++) {
            char ch = ci < len ? text[ci] : ' ';
            if (ch == '(') {
                paren++;
            } else if (ch == ')') {
                paren--;
            } else if (paren <= 0 && ch == ';') {
                sb_clear(&header);
                continue;
            } else if (paren <= 0 && ch == '{') {
                char *h = util_py_strip(header.s);
                strlist_push(&stack, h);
                free(h);
                sb_clear(&header);
                continue;
            } else if (paren <= 0 && ch == '}') {
                if (stack.n) free(stack.v[--stack.n]);
                sb_clear(&header);
                continue;
            }
            sb_putc(&header, ch);
        }
    }
    for (size_t i = 1; i < stack.n; i++) strlist_push(&out, stack.v[i]);
    strlist_free(&stack);
    sb_free(&header);
    return out;
}

bool csrc_is_control_header(const char *text)
{
    char *t = util_py_strip(text);
    PyReMatch *m = pyre_match(csrc_res()->braceless_header, t, 0, PYRE_END);
    bool hit = m != NULL;
    pyre_match_free(m);
    free(t);
    return hit;
}

char *csrc_braceless_header_before(const CFunc *fn, int64_t lineno)
{
    char *prev = util_xstrdup("");
    for (size_t i = fn->lines.n; i-- > 0;) {
        if (fn->lines.v[i].line < lineno) {
            char *t = util_py_strip(fn->lines.v[i].text);
            if (t[0]) {
                free(prev);
                prev = t;
                break;
            }
            free(t);
        }
    }
    if (csrc_is_control_header(prev)) return prev;
    free(prev);
    return NULL;
}

/* ---- the stripped lines of a function ---- */

static CLineVec stripped_lines(const CFunc *fn)
{
    CLineVec out = {0};
    for (size_t i = 0; i < fn->lines.n; i++) {
        CLine ln;
        ln.line = fn->lines.v[i].line;
        ln.text = util_py_strip(fn->lines.v[i].text);
        VEC_PUSH(&out, ln);
    }
    return out;
}

static void lines_free(CLineVec *l)
{
    for (size_t i = 0; i < l->n; i++) free(l->v[i].text);
    VEC_FREE(l);
}

/* sum(t.count("{") - t.count("}") for _, t in lines[:upto]) */
static int64_t brace_sum(const CLineVec *l, size_t upto)
{
    int64_t sum = 0;
    for (size_t i = 0; i < upto; i++)
        for (const char *p = l->v[i].text; *p; p++) sum += (*p == '{') - (*p == '}');
    return sum;
}

static bool has_brace(const char *t)
{
    return strchr(t, '{') != NULL || strchr(t, '}') != NULL;
}

/* ---- _stance_switch_skips ---- */

static CStanceSwitchSkipsFn stance_switch_skips_override;
void csrc_set_stance_switch_skips_override(CStanceSwitchSkipsFn fn) { stance_switch_skips_override = fn; }

bool csrc_stance_switch_skips(const CFunc *fn, const char *stance, CSkips *out)
{
    if (stance_switch_skips_override) return stance_switch_skips_override(fn, stance, out);
    const CsrcRegexes *r = csrc_res();
    CLineVec lines = stripped_lines(fn);
    size_t i = 0;
    bool ok = true;
    memset(out, 0, sizeof *out);
    while (ok && i < lines.n) {
        CLineVec body = {0};
        StrList labels = {0}; /* per body index: NULL entries are not stored; see lab_idx */
        VEC(size_t) lab_idx = {0};
        CLineSet runs = {0};
        size_t j;
        int64_t close;
        const char *want;
        bool have_start = false;
        size_t start = 0;
        PyReMatch *sm = pyre_match(r->stance_switch, lines.v[i].text, 0, PYRE_END);
        if (!sm) {
            i++;
            continue;
        }
        pyre_match_free(sm);
        if (brace_sum(&lines, i) != 1) {
            ok = false;
            goto next;
        }
        for (size_t k = 0; k < i && ok; k++) {
            PyReMatch *m = pyre_search(r->stance_set, lines.v[k].text, 0, PYRE_END);
            if (m) ok = false;
            pyre_match_free(m);
        }
        if (ok) {
            char *hdr = csrc_braceless_header_before(fn, lines.v[i].line);
            if (hdr) ok = false;
            free(hdr);
        }
        if (!ok) goto next;
        j = i + 1;
        while (j < lines.n && strcmp(lines.v[j].text, "}") != 0) {
            if (has_brace(lines.v[j].text)) {
                ok = false;
                goto next;
            }
            if (lines.v[j].text[0]) {
                CLine ln;
                ln.line = lines.v[j].line;
                ln.text = util_xstrdup(lines.v[j].text);
                VEC_PUSH(&body, ln);
            }
            j++;
        }
        if (j >= lines.n) {
            ok = false;
            goto next;
        }
        close = lines.v[j].line;
        want = csrc_stance_label(stance);
        for (size_t k = 0; k < body.n; k++) {
            const char *t = body.v[k].text;
            PyReMatch *m = pyre_match(r->case_re, t, 0, PYRE_END);
            char *g1;
            if (!m) {
                if (util_startswith(t, "case") || util_startswith(t, "default")) {
                    ok = false;
                    goto next;
                }
                continue;
            }
            g1 = pyre_m_group(m, 1);
            pyre_match_free(m);
            if (g1 != NULL && csrc_stance_of(g1) == NULL) {
                free(g1);
                ok = false;
                goto next;
            }
            strlist_push(&labels, g1 ? g1 : "");
            VEC_PUSH(&lab_idx, k);
            free(g1);
        }
        for (size_t q = 0; q < labels.n && !have_start; q++)
            if (want != NULL && !strcmp(labels.v[q], want)) {
                have_start = true;
                start = lab_idx.v[q];
            }
        for (size_t q = 0; q < labels.n && !have_start; q++)
            if (labels.v[q][0] == '\0') {
                have_start = true;
                start = lab_idx.v[q];
            }
        if (have_start) {
            for (size_t k = start + 1; k < body.n; k++) {
                const char *t = body.v[k].text;
                if (csrc_re_match("^(?:case\\s+(\\w+)|default)\\s*:$", 0, t)) continue;
                if (csrc_re_match("^break\\s*;$", 0, t)) break;
                if (csrc_re_match("^(?:if|else|for|while|do|switch)\\b", 0, t) ||
                    csrc_re_search("[;{}]\\s*(?:if|else|for|while|do|switch)\\b", 0, t)) {
                    ok = false;
                    goto next;
                }
                if (csrc_re_search("\\bgoto\\b", 0, t) || csrc_re_search("\\bbreak\\b", 0, t)) {
                    ok = false;
                    goto next;
                }
                csrc_lineset_add(&runs, body.v[k].line);
                if (csrc_re_search("\\breturn\\b", 0, t)) {
                    skips_stop(out, close);
                    break;
                }
            }
        }
        for (size_t k = 0; k < body.n; k++)
            if (!csrc_lineset_has(&runs, body.v[k].line)) csrc_lineset_add(&out->skip, body.v[k].line);
        i = j + 1;
    next:
        lines_free(&body);
        strlist_free(&labels);
        VEC_FREE(&lab_idx);
        VEC_FREE(&runs);
    }
    lines_free(&lines);
    if (!ok) csrc_skips_free(out);
    return ok;
}

/* ---- _value_switch_skips ---- */

typedef enum { DEC_NONE, DEC_OK, DEC_ERR } Decision;

/* _decide_value_switch. `value` is NULL for None. On DEC_OK, *skip and *returns are filled. */
static Decision decide_value_switch(const CFunc *fn, const CLineVec *lines, size_t i, size_t j, const int64_t *value, const CEnv *defs,
                                    CLineSet *skip, bool *returns, const char **err)
{
    CLineVec body = {0};
    CLineSet runs = {0};
    Decision result = DEC_NONE;
    bool have_start = false, have_default = false;
    size_t start = 0, def = 0;
    *returns = false;
    if (value == NULL || j >= lines->n) return DEC_NONE;
    if (brace_sum(lines, i) != 1) return DEC_NONE;
    {
        char *hdr = csrc_braceless_header_before(fn, lines->v[i].line);
        bool braceless = hdr != NULL;
        free(hdr);
        if (braceless) return DEC_NONE;
    }
    for (size_t k = i + 1; k < j; k++) {
        if (lines->v[k].text[0]) {
            CLine ln;
            ln.line = lines->v[k].line;
            ln.text = util_xstrdup(lines->v[k].text);
            VEC_PUSH(&body, ln);
        }
    }
    for (size_t k = 0; k < body.n; k++)
        if (has_brace(body.v[k].text)) goto done;
    for (size_t k = 0; k < body.n; k++) {
        const char *t = body.v[k].text;
        PyReMatch *lm = pyre_match(pyre_cached("^(?:case\\s+(.+?)|default)\\s*:$", 0), t, 0, PYRE_END);
        char *label;
        CEvalResult res;
        if (!lm) {
            if (util_startswith(t, "case") || util_startswith(t, "default")) goto done;
            continue;
        }
        label = pyre_m_group(lm, 1);
        pyre_match_free(lm);
        if (label == NULL) {
            have_default = true;
            def = k;
            continue;
        }
        res = csrc_c_eval(label, defs);
        free(label);
        if (res.status == CEVAL_UNKNOWN) {
            csrc_eval_free(&res);
            goto done;
        }
        if (res.status == CEVAL_ERROR) {
            *err = res.err;
            result = DEC_ERR;
            goto done;
        }
        if (res.value == *value && !have_start) {
            have_start = true;
            start = k;
        }
    }
    if (!have_start && have_default) {
        have_start = true;
        start = def;
    }
    if (have_start) {
        for (size_t k = start + 1; k < body.n; k++) {
            const char *t = body.v[k].text;
            bool conditional;
            if (csrc_re_match("^(?:case\\s+.+?|default)\\s*:$", 0, t)) continue;
            if (csrc_re_match("^break\\s*;$", 0, t)) break;
            if (csrc_re_match("^(?:for|while|do|switch)\\b", 0, t) || csrc_re_search("[;{}]\\s*(?:for|while|do|switch)\\b", 0, t)) goto done;
            if (csrc_re_search("\\b(?:goto|break|continue)\\b", 0, t)) goto done;
            conditional = csrc_re_match("^(?:if|else)\\b", 0, t) || csrc_re_search("[;{}]\\s*(?:if|else)\\b", 0, t);
            if (conditional && (csrc_re_search("\\breturn\\b", 0, t) || csrc_is_control_header(t))) goto done;
            csrc_lineset_add(&runs, body.v[k].line);
            if (csrc_re_search("\\breturn\\b", 0, t)) {
                *returns = true;
                break;
            }
        }
    }
    for (size_t k = 0; k < body.n; k++)
        if (!csrc_lineset_has(&runs, body.v[k].line)) csrc_lineset_add(skip, body.v[k].line);
    result = DEC_OK;
done:
    lines_free(&body);
    VEC_FREE(&runs);
    return result;
}

static CValueSwitchSkipsFn value_switch_skips_override;
void csrc_set_value_switch_skips_override(CValueSwitchSkipsFn fn) { value_switch_skips_override = fn; }

bool csrc_value_switch_skips(const CFunc *fn, CValueOf value_of, void *ctx, const CEnv *defs, CSkips *out, const char **err)
{
    if (value_switch_skips_override) return value_switch_skips_override(fn, value_of, ctx, defs, out, err);
    const CsrcRegexes *r = csrc_res();
    CLineVec lines = stripped_lines(fn);
    size_t i = 0;
    bool ok = true;
    memset(out, 0, sizeof *out);
    while (i < lines.n) {
        PyReMatch *m = pyre_match(r->value_switch, lines.v[i].text, 0, PYRE_END);
        PyReMatch *st = m ? pyre_match(r->stance_switch, lines.v[i].text, 0, PYRE_END) : NULL;
        size_t j, nxt;
        char *g1;
        int64_t val = 0;
        bool has_val;
        CLineSet skip = {0};
        bool returns;
        Decision d;
        if (!m || st) {
            pyre_match_free(m);
            pyre_match_free(st);
            i++;
            continue;
        }
        j = i + 1;
        while (j < lines.n && strcmp(lines.v[j].text, "}") != 0) j++;
        nxt = j + 1;
        g1 = pyre_m_group(m, 1);
        pyre_match_free(m);
        has_val = value_of(ctx, g1, &val);
        free(g1);
        d = decide_value_switch(fn, &lines, i, j, has_val ? &val : NULL, defs, &skip, &returns, err);
        if (d == DEC_ERR) {
            VEC_FREE(&skip);
            ok = false;
            break;
        }
        if (d == DEC_OK) {
            csrc_lineset_union(&out->skip, &skip);
            if (returns) skips_stop(out, lines.v[j].line);
        }
        VEC_FREE(&skip);
        i = nxt;
    }
    lines_free(&lines);
    if (!ok) csrc_skips_free(out);
    return ok;
}
