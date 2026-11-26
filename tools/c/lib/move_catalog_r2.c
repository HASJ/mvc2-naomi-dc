/* move_catalog: the `routine_2` and assist readers of tools/move_editor/move_catalog.py (lines 983 to 1170): `_routine_2_value`,
 * `assist_start`, `assist_air`, `_routine_2_fixed`, `_check_routine_2` and `_start_routine_2`. See move_catalog.h. */
#include <stdio.h>
#include <string.h>

#include "move_catalog.h"

#define ROUTINE_2_SET_RE "\\bpl_w\\s*->\\s*routine_2\\s*=(?!=)\\s*([^;]+);"
#define ROUTINE_2_STEP_RE "\\bpl_w\\s*->\\s*routine_2\\s*(?:\\+\\+|--|[-+*/%&|^]=)|(?:\\+\\+|--)\\s*pl_w\\s*->\\s*routine_2\\b"
#define CONTROL_RE "\\b(?:if|else|for|while|do|switch|case|default)\\b"
#define PERSONAL_SWITCH_RE "\\bswitch\\s*\\(\\s*pl_w\\s*->\\s*pl_personal\\s*\\)\\s*\\{"
#define STANCE_SET_RE "\\bpl_w\\s*->\\s*pl_stance\\s*=(?!=)\\s*([^;]+);"

static bool search(const char *pattern, const char *s)
{
    return csrc_re_search(pattern, 0, s);
}

static int64_t count_char(const char *s, char c)
{
    int64_t n = 0;
    for (; *s; s++)
        if (*s == c) n++;
    return n;
}

/* s[:n] as a new string. */
static char *head_of(const char *s, size_t n)
{
    return util_xstrndup(s, n);
}

/* A stripped copy tested by is_control_header. */
static bool control_header_of(const char *s)
{
    char *t = util_py_strip(s);
    bool r = csrc_is_control_header(t);
    free(t);
    return r;
}

/* ---- _routine_2_value ---- */

bool move_catalog_routine_2_value(const char *rhs, const McDefs *defs, int64_t *out)
{
    StrList parts = util_py_split(rhs, "=");
    char *last = util_py_strip(parts.v[parts.n - 1]);
    CEnv env;
    const StrMap *layers[1];
    CEvalResult r;
    bool ok = false;
    strlist_free(&parts);
    if (!csrc_re_fullmatch("0[xX][0-9a-fA-F]+|\\d+|[A-Z_][A-Z0-9_]*", 0, last)) {
        free(last);
        return false;
    }
    env.vars = &defs->values;
    env.tables = NULL;
    layers[0] = &defs->pl_values;
    r = csrc_c_eval_layered(last, &env, layers, 1);
    if (r.status == CEVAL_OK) {
        if (out) *out = r.value;
        ok = true;
    } else if (r.status == CEVAL_ERROR) {
        util_die("_routine_2_value(%s): c_eval raised %s", last, r.err);
    }
    csrc_eval_free(&r);
    free(last);
    return ok;
}

/* ---- assist_start ---- */

typedef VEC(const char *) LineVec;

static McAssistStartFn assist_start_override;
void move_catalog_set_assist_start_override(McAssistStartFn fn) { assist_start_override = fn; }

bool move_catalog_assist_start(const McSrc *src, const McDefs *defs, int char_id, int64_t personal, McAssistStart *out)
{
    if (assist_start_override) return assist_start_override(src, defs, char_id, personal, out);
    char name[32];
    const CFunc *fn;
    char *text;
    StrList lines;
    PyReMatch *m;
    LineVec picked = {0}, cases = {0};
    const char *stance = "ground";
    bool has_routine = false;
    int64_t routine = 0;
    int64_t depth = 0;
    char *prev = util_xstrdup("");
    bool may_exit = false;
    bool result = false;

    snprintf(name, sizeof name, "pl%02x_sp_assist", char_id);
    fn = csrc_func_get(&src->funcs, name);
    if (!fn) {
        free(prev);
        return false;
    }
    text = csrc_func_text(fn);
    lines = util_py_split(text, "\n");
    m = pyre_search(pyre_cached(PERSONAL_SWITCH_RE, 0), text, 0, PYRE_END);
    if (!m) {
        for (size_t i = 0; i < lines.n; i++) VEC_PUSH(&picked, lines.v[i]);
    } else {
        size_t start = 0, end = 0;
        bool have_end = false, taking = false, returned = false;
        char pstr[32];
        for (ptrdiff_t i = 0; i < pyre_m_start(m, 0); i++)
            if (text[i] == '\n') start++;
        pyre_match_free(m);
        {
            int64_t dep = 0;
            for (size_t i = start; i < lines.n; i++) {
                dep += count_char(lines.v[i], '{') - count_char(lines.v[i], '}');
                if (dep == 0 && i > start) {
                    end = i;
                    have_end = true;
                    break;
                }
            }
        }
        if (!have_end) goto out_none;
        if (start && control_header_of(lines.v[start - 1])) goto out_none; /* the whole switch is the statement of a braceless header */
        snprintf(pstr, sizeof pstr, "%lld", (long long)personal);
        for (size_t i = start + 1; i < end; i++) {
            const char *line = lines.v[i];
            PyReFindall labels = pyre_findall(pyre_cached("\\bcase\\s+(\\w+)\\s*:", 0), line, 0, PYRE_END);
            bool is_default = csrc_re_match("^\\s*default\\s*:", 0, line);
            char *body;
            if (labels.n > 0 || is_default) {
                if (!taking)
                    for (size_t k = 0; k < labels.n; k++)
                        if (!strcmp(labels.v[k], pstr)) taking = true;
                pyre_findall_free(&labels);
                if (taking) {
                    char *rest = pyre_sub(pyre_cached("^\\s*(?:(?:case\\s+\\w+|default)\\s*:\\s*)+", 0), "", line, 0);
                    char *stripped = util_py_strip(rest);
                    bool stmt = stripped[0] != '\0';
                    free(rest);
                    free(stripped);
                    if (stmt) goto out_none; /* a statement on the label's line */
                }
                continue;
            }
            pyre_findall_free(&labels);
            if (!taking) continue;
            body = util_py_strip(line);
            if (csrc_re_match("^break\\s*;$", 0, body) && !(cases.n && control_header_of(cases.v[cases.n - 1]))) {
                free(body);
                break;
            }
            if (search("\\bbreak\\b|\\bgoto\\b", body)) {
                free(body);
                goto out_none; /* a `break` that is not a line of its own, a conditional `break`, or a jump */
            }
            VEC_PUSH(&cases, line);
            if (csrc_re_match("^return\\b", 0, body) && !(cases.n > 1 ? control_header_of(cases.v[cases.n - 2]) : csrc_is_control_header(""))) {
                returned = true; /* nothing after the switch runs */
                free(body);
                break;
            }
            free(body);
        }
        if (cases.n == 0) goto out_none;
        for (size_t i = 0; i < start; i++) VEC_PUSH(&picked, lines.v[i]);
        for (size_t i = 0; i < cases.n; i++) VEC_PUSH(&picked, cases.v[i]);
        if (!returned)
            for (size_t i = end + 1; i < lines.n; i++) VEC_PUSH(&picked, lines.v[i]);
    }

    for (size_t li = 0; li < picked.n; li++) {
        char *body = util_py_strip(picked.v[li]);
        PyReMatch *s1, *s2, *s3, *rt;
        ptrdiff_t first = -1;
        if (!body[0]) {
            free(body);
            continue;
        }
        s1 = pyre_search(pyre_cached(ROUTINE_2_SET_RE, 0), body, 0, PYRE_END);
        s2 = pyre_search(pyre_cached(STANCE_SET_RE, 0), body, 0, PYRE_END);
        s3 = pyre_search(pyre_cached(ROUTINE_2_STEP_RE, 0), body, 0, PYRE_END);
        {
            PyReMatch *all[3];
            all[0] = s1;
            all[1] = s2;
            all[2] = s3;
            for (int k = 0; k < 3; k++) {
                if (!all[k]) continue;
                if (first < 0 || pyre_m_start(all[k], 0) < first) first = pyre_m_start(all[k], 0);
            }
            if (first >= 0) {
                char *before = head_of(body, (size_t)first);
                bool bad = may_exit || depth + count_char(before, '{') - count_char(before, '}') > 1 || search(CONTROL_RE, before) ||
                           csrc_is_control_header(prev);
                free(before);
                if (bad) {
                    for (int k = 0; k < 3; k++)
                        if (all[k]) pyre_match_free(all[k]);
                    free(body);
                    goto out_none;
                }
            }
            for (int k = 0; k < 3; k++)
                if (all[k]) pyre_match_free(all[k]);
        }
        rt = pyre_search(pyre_cached("\\breturn\\b", 0), body, 0, PYRE_END);
        if (rt) {
            char *before = head_of(body, (size_t)pyre_m_start(rt, 0));
            if (search(CONTROL_RE, before) || csrc_is_control_header(prev) || depth > 1) may_exit = true;
            free(before);
            pyre_match_free(rt);
        }
        depth += count_char(body, '{') - count_char(body, '}');
        {
            PyReIter *it = pyre_finditer(pyre_cached(ROUTINE_2_SET_RE, 0), body, 0, PYRE_END);
            PyReMatch *r;
            while ((r = pyre_iter_next(it)) != NULL) {
                char *g = pyre_m_group(r, 1);
                has_routine = move_catalog_routine_2_value(g, defs, &routine);
                free(g);
                pyre_match_free(r);
            }
            pyre_iter_free(it);
        }
        if (search(ROUTINE_2_STEP_RE, body)) has_routine = false;
        {
            PyReIter *it = pyre_finditer(pyre_cached(STANCE_SET_RE, 0), body, 0, PYRE_END);
            PyReMatch *r;
            while ((r = pyre_iter_next(it)) != NULL) {
                char *g = pyre_m_group(r, 1);
                char *nm = util_py_strip(g);
                const char *st = csrc_stance_of(nm);
                free(g);
                free(nm);
                pyre_match_free(r);
                if (!st) {
                    pyre_iter_free(it);
                    free(body);
                    goto out_none;
                }
                stance = st;
            }
            pyre_iter_free(it);
        }
        free(prev);
        prev = body;
    }
    out->stance = stance;
    out->has_routine = has_routine;
    out->routine = has_routine ? routine : 0;
    result = true;
out_none:
    free(prev);
    VEC_FREE(&picked);
    VEC_FREE(&cases);
    strlist_free(&lines);
    free(text);
    return result;
}

int move_catalog_assist_air(const McMove *move, const McAssistStart *start, const McOptMap *checks)
{
    int64_t got;
    if (!start || (strcmp(start->stance, "ground") != 0 && strcmp(start->stance, "air") != 0) || !start->has_routine) return MC_NONE;
    if (!move_catalog_optmap_get(checks ? checks : &move->start_routine_2, start->stance, &got) || got != start->routine) return MC_NONE;
    return !strcmp(start->stance, "air") ? 1 : 0;
}

/* ---- _routine_2_fixed, _check_routine_2, _start_routine_2 ---- */

bool move_catalog_routine_2_fixed(const char *const *texts, size_t ntexts, const McDefs *defs)
{
    for (size_t i = 0; i < ntexts; i++) {
        PyReIter *it;
        PyReMatch *m;
        if (search(ROUTINE_2_STEP_RE, texts[i])) return false;
        it = pyre_finditer(pyre_cached(ROUTINE_2_SET_RE, 0), texts[i], 0, PYRE_END);
        while ((m = pyre_iter_next(it)) != NULL) {
            char *g = pyre_m_group(m, 1);
            bool ok = move_catalog_routine_2_value(g, defs, NULL);
            free(g);
            pyre_match_free(m);
            if (!ok) {
                pyre_iter_free(it);
                return false;
            }
        }
        pyre_iter_free(it);
    }
    return true;
}

/* A set of Optional ints: the distinct values seen. */
typedef struct {
    bool has_none;
    McIntVec vals;
} OptSet;

static void optset_add(OptSet *s, bool has, int64_t v)
{
    if (!has) {
        s->has_none = true;
        return;
    }
    for (size_t i = 0; i < s->vals.n; i++)
        if (s->vals.v[i] == v) return;
    VEC_PUSH(&s->vals, v);
}

/* `next(iter(values)) if len(values) == 1 else None`. */
static bool optset_only(const OptSet *s, int64_t *out)
{
    if (s->vals.n + (s->has_none ? 1 : 0) != 1 || s->has_none) return false;
    *out = s->vals.v[0];
    return true;
}

bool move_catalog_check_routine_2(const McSrc *src, const McDefs *defs, const char *name, int64_t *out)
{
    const CFunc *fn = csrc_func_get(&src->funcs, name);
    StrList called;
    OptSet values = {0};
    int64_t depth = 0;
    char *prev;
    bool result = false;
    if (!fn) return false;
    called = move_catalog_called_functions(src, name);
    for (size_t i = 1; i < called.n; i++) {
        char *t = csrc_func_text(csrc_func_get(&src->funcs, called.v[i]));
        bool bad = search(ROUTINE_2_SET_RE, t) || search(ROUTINE_2_STEP_RE, t);
        free(t);
        if (bad) {
            strlist_free(&called);
            return false;
        }
    }
    strlist_free(&called);
    {
        char *t = csrc_func_text(fn);
        bool bad = search(ROUTINE_2_STEP_RE, t);
        free(t);
        if (bad) return false;
    }
    prev = util_xstrdup("");
    for (size_t li = 0; li < fn->lines.n; li++) {
        const char *text = fn->lines.v[li].text;
        PyReIter *it = pyre_finditer(pyre_cached(ROUTINE_2_SET_RE, 0), text, 0, PYRE_END);
        PyReMatch *m;
        char *stripped;
        while ((m = pyre_iter_next(it)) != NULL) {
            char *before = head_of(text, (size_t)pyre_m_start(m, 0));
            /* the assignment is a plain statement of the function's own block: no other block, no control keyword before it
             * on its line, and no braceless header on the line before */
            bool bad = depth + count_char(before, '{') - count_char(before, '}') != 1 || search(CONTROL_RE, before) ||
                       csrc_is_control_header(prev);
            free(before);
            if (bad) {
                pyre_match_free(m);
                pyre_iter_free(it);
                goto done;
            }
            {
                char *g = pyre_m_group(m, 1);
                int64_t v = 0;
                bool has = move_catalog_routine_2_value(g, defs, &v);
                free(g);
                optset_add(&values, has, v);
            }
            pyre_match_free(m);
        }
        pyre_iter_free(it);
        depth += count_char(text, '{') - count_char(text, '}');
        stripped = util_py_strip(text);
        if (stripped[0]) {
            free(prev);
            prev = stripped;
        } else {
            free(stripped);
        }
    }
    result = optset_only(&values, out);
done:
    free(prev);
    VEC_FREE(&values.vals);
    return result;
}

static McStartRoutine2Fn start_routine_2_override;
void move_catalog_set_start_routine_2_override(McStartRoutine2Fn fn) { start_routine_2_override = fn; }

McOptMap move_catalog_start_routine_2(const McSrc *src, const McDefs *defs, const int64_t *sp_types, size_t ntypes)
{
    if (start_routine_2_override) return start_routine_2_override(src, defs, sp_types, ntypes);
    McOptMap out = {0};
    McCommandInfoVec infos = move_catalog_parse_command_infos(src->stripped, defs, &src->funcs);
    static const char *const stances[2] = {"ground", "air"};
    for (int s = 0; s < 2; s++) {
        OptSet values = {0};
        int64_t v = 0;
        for (size_t i = 0; i < infos.n; i++) {
            const McCommandInfo *c = &infos.v[i];
            bool in_types = false, excluded;
            int64_t cv = 0;
            bool has = false;
            for (size_t k = 0; k < ntypes; k++)
                if (sp_types[k] == c->sp_type) in_types = true;
            if (!c->has_sp_type || !in_types) continue;
            excluded = s == 0 ? c->is_air : c->is_ground;
            if (excluded) continue;
            if (c->func[0]) has = move_catalog_check_routine_2(src, defs, c->func, &cv);
            optset_add(&values, has, cv);
        }
        {
            bool has = optset_only(&values, &v);
            move_catalog_optmap_set(&out, stances[s], has, has ? v : 0);
        }
        VEC_FREE(&values.vals);
    }
    move_catalog_command_infos_free(&infos);
    return out;
}
