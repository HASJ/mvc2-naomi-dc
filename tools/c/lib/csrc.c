/* csrc: comments, functions, jump tables, integer tables, small text helpers, events and the module's regexes.
 * The expression evaluator is in csrc_eval.c and the scanners of a function are in csrc_scan.c. */
#include "csrc.h"

#include <string.h>

/* ---- the module's regexes (the Python's text) ---- */

#define VC_FIGHTER "(?:pl_w|ew\\s*->\\s*master_w)\\s*->\\s*team_type"

typedef struct {
    const char *name;
    const char *pattern;
    int flags;
    PyRe **slot;
} ReDef;

static CsrcRegexes g_res;
static bool g_res_ready;

static const ReDef *re_defs(size_t *n)
{
    static const ReDef defs[] = {
        {"_BLOCK_RE", "/\\*.*?\\*/", PYRE_S, &g_res.block},
        {"_LINE_RE", "//[^\\n]*", 0, &g_res.line},
        {"_FUNC_HEAD_RE", "^(?:static\\s+)?(?:const\\s+)?[A-Za-z_][\\w \\t\\*]*?[ \\t\\*](\\w+)\\s*\\(", 0, &g_res.func_head},
        {"_TABLE_HEAD_RE", "\\(\\s*\\*\\s*(\\w+)\\s*(?:\\[[^\\]]*\\]\\s*)+\\)\\s*\\([^)]*\\)\\s*=\\s*\\{", 0, &g_res.table_head},
        {"_INT_TABLE_RE",
         "(?:static\\s+)?(?:const\\s+)?(Uint8|Uint16|Uint32|Sint8|Sint16|Sint32|int|short|char|long|unsigned(?:\\s+\\w+)?)"
         "\\s+(\\w+)\\s*(?:\\[[^\\]]*\\]\\s*)+=\\s*\\{",
         0, &g_res.int_table},
        {"_TOKEN_RE",
         "\\s*(0[xX][0-9a-fA-F]+[uUlL]*|\\d+\\.\\d*(?:[eE][-+]?\\d+)?f?|\\d+[uUlL]*|[A-Za-z_]\\w*|<<|>>|<=|>=|==|!=|&&|\\|\\||"
         "[-+*/%&|^~!<>?:(),\\[\\]])",
         0, &g_res.token},
        {"_CAST_RE", "\\(\\s*(?:const\\s+)?(?:Sint\\d+|Uint\\d+|int|short|char|long|unsigned)\\s*\\)", 0, &g_res.cast},
        {"_IF_RE", "^(?:\\}\\s*)?(?:else\\s+)?if\\s*\\(", 0, &g_res.if_re},
        {"_ASSIGN_RE", "^(?:(\\w+)\\s*->\\s*)?([A-Za-z_][\\w\\.]*)\\s*(?:->\\s*([\\w\\.]+))?\\s*=(?!=)\\s*(.+?)\\s*;?\\s*$", 0,
         &g_res.assign},
        {"_COMPOUND_RE", "^(\\w+)\\s*(<<|>>|[-+*/%&|^])=\\s*(.+?)\\s*;?\\s*$", 0, &g_res.compound},
        {"_CHAR_SET_RE", "\\b(?:pl_char_set2?|ef_char_set|ef_char_set2)\\s*\\(\\s*(\\w+)\\s*,\\s*(.+)\\)\\s*;", 0, &g_res.char_set},
        {"_SPAWN_RE", "\\b((?:shl|pls)[0-9a-fA-F]{2}_[0-9a-fA-F]{2})(\\w*?)_set\\s*\\(([^;]*)\\)\\s*;", 0, &g_res.spawn},
        {"_COND_SPAWN_RE", "((?:shl|pls)[0-9a-fA-F]{2}_[0-9a-fA-F]{2})(\\w*?)_set\\s*\\((.*)\\)", 0, &g_res.cond_spawn},
        {"_TIMER_RE", "^(?:\\w+\\s*->\\s*)?(timer\\d|cancel_timer)\\s*=(?!=)\\s*(.+?)\\s*;", 0, &g_res.timer},
        {"_RETURN_RE", "\\breturn\\b", 0, &g_res.ret},
        {"_STANCE_TEST_RE",
         "^(?:pl_w\\s*->\\s*pl_stance\\s*(==|!=)\\s*STANCE_AIR|STANCE_AIR\\s*(==|!=)\\s*pl_w\\s*->\\s*pl_stance)$", 0,
         &g_res.stance_test},
        {"_STANCE_SWITCH_RE", "^switch\\s*\\(\\s*pl_w\\s*->\\s*pl_stance\\s*\\)\\s*\\{$", 0, &g_res.stance_switch},
        {"_STANCE_SET_RE", "\\bpl_w\\s*->\\s*pl_stance\\s*=(?!=)", 0, &g_res.stance_set},
        {"_STANCE_SWITCH_HEADER_RE", "^switch\\s*\\(\\s*pl_w\\s*->\\s*pl_stance\\s*\\)$", 0, &g_res.stance_switch_header},
        {"_CASE_RE", "^(?:case\\s+(\\w+)|default)\\s*:$", 0, &g_res.case_re},
        {"_DISPATCH_RE", "\\b(\\w+)\\s*\\[\\s*([^\\]]+?)\\s*\\]\\s*\\(", 0, &g_res.dispatch},
        {"_VALUE_SWITCH_RE", "^switch\\s*\\((.*)\\)\\s*\\{$", 0, &g_res.value_switch},
        {"_VC_TEST_RE", "^(?:" VC_FIGHTER "\\s*(==|!=)\\s*3|3\\s*(==|!=)\\s*" VC_FIGHTER ")$", 0, &g_res.vc_test},
        {"_HEADER_RE", "^(else\\s+if|if)\\s*\\(", 0, &g_res.header},
        {"_BRACELESS_HEADER_RE",
         "^(?:\\}\\s*)?(?:else\\s+if\\s*\\(.*\\)|if\\s*\\(.*\\)|else|for\\s*\\(.*\\)|while\\s*\\(.*\\)|do)$", 0,
         &g_res.braceless_header},
    };
    *n = sizeof defs / sizeof defs[0];
    return defs;
}

const CsrcRegexes *csrc_res(void)
{
    if (!g_res_ready) {
        size_t n;
        const ReDef *defs = re_defs(&n);
        for (size_t i = 0; i < n; i++) *defs[i].slot = pyre_cached(defs[i].pattern, defs[i].flags);
        g_res_ready = true;
    }
    return &g_res;
}

bool csrc_pattern_info(size_t i, const char **name, const char **pattern, int *flags)
{
    size_t n;
    const ReDef *defs = re_defs(&n);
    if (i >= n) return false;
    *name = defs[i].name;
    *pattern = defs[i].pattern;
    *flags = defs[i].flags;
    return true;
}

/* ---- small helpers over pyre ---- */

/* A one-off match test for a pattern given as text. */
bool csrc_re_match(const char *pattern, int flags, const char *s)
{
    PyReMatch *m = pyre_match(pyre_cached(pattern, flags), s, 0, PYRE_END);
    bool hit = m != NULL;
    pyre_match_free(m);
    return hit;
}

bool csrc_re_search(const char *pattern, int flags, const char *s)
{
    PyReMatch *m = pyre_search(pyre_cached(pattern, flags), s, 0, PYRE_END);
    bool hit = m != NULL;
    pyre_match_free(m);
    return hit;
}

bool csrc_re_fullmatch(const char *pattern, int flags, const char *s)
{
    PyReMatch *m = pyre_fullmatch(pyre_cached(pattern, flags), s, 0, PYRE_END);
    bool hit = m != NULL;
    pyre_match_free(m);
    return hit;
}

/* ---- comments ---- */

/* re.sub(r"[^\n]", " ", m.group(0)) */
static char *blank_match(const PyReMatch *m, void *ctx)
{
    size_t a = (size_t)pyre_m_start(m, 0), b = (size_t)pyre_m_end(m, 0);
    char *out = util_xmalloc(b - a + 1);
    (void)ctx;
    for (size_t i = a; i < b; i++) out[i - a] = m->subject[i] == '\n' ? '\n' : ' ';
    out[b - a] = '\0';
    return out;
}

char *csrc_strip_comments(const char *text)
{
    const CsrcRegexes *r = csrc_res();
    char *no_block = pyre_sub_fn(r->block, blank_match, NULL, text, 0, NULL);
    char *out = pyre_sub_fn(r->line, blank_match, NULL, no_block, 0, NULL);
    free(no_block);
    return out;
}

/* ---- functions ---- */

static int64_t count_char(const char *s, char c)
{
    int64_t n = 0;
    for (; *s; s++) n += *s == c;
    return n;
}

static bool is_blank(const char *s)
{
    for (; *s; s++)
        if (!util_py_isspace((unsigned char)*s)) return false;
    return true;
}

/* The first character that is not Python whitespace, or NUL. */
static char first_nonspace(const char *s)
{
    while (*s && util_py_isspace((unsigned char)*s)) s++;
    return *s;
}

/* The last character that is not Python whitespace, or NUL. */
static char last_nonspace(const char *s)
{
    size_t n = strlen(s);
    while (n && util_py_isspace((unsigned char)s[n - 1])) n--;
    return n ? s[n - 1] : '\0';
}

char *csrc_func_text(const CFunc *fn)
{
    StrBuf sb;
    sb_init(&sb);
    for (size_t i = 0; i < fn->lines.n; i++) {
        if (i) sb_putc(&sb, '\n');
        sb_puts(&sb, fn->lines.v[i].text);
    }
    return sb_take(&sb);
}

static void func_free(CFunc *fn)
{
    for (size_t i = 0; i < fn->lines.n; i++) free(fn->lines.v[i].text);
    VEC_FREE(&fn->lines);
    free(fn->name);
    free(fn->head);
    free(fn);
}

void csrc_func_free(CFunc *fn)
{
    func_free(fn);
}

CFunc *csrc_func_new(const char *name, const char *text)
{
    CFunc *fn = util_xcalloc(1, sizeof *fn);
    StrList lines = util_py_split(text, "\n");
    fn->name = util_xstrdup(name);
    fn->line_start = 1;
    fn->head = util_xstrdup("");
    for (size_t i = 0; i < lines.n; i++) {
        CLine ln = {(int64_t)i + 1, util_xstrdup(lines.v[i])};
        VEC_PUSH(&fn->lines, ln);
    }
    strlist_free(&lines);
    return fn;
}

void csrc_funcs_free(StrMap *funcs)
{
    size_t it = 0;
    const char *key;
    SmapVal val;
    while (smap_next(funcs, &it, &key, &val)) func_free(val.p);
    smap_free(funcs);
}

const CFunc *csrc_func_get(const StrMap *funcs, const char *name)
{
    SmapVal val;
    return smap_get(funcs, name, &val) ? val.p : NULL;
}

bool csrc_in_not_func(const char *name)
{
    static const char *const not_func[] = {"if", "for", "while", "switch", "return", "typedef", "struct", "sizeof"};
    for (size_t i = 0; i < sizeof not_func / sizeof not_func[0]; i++)
        if (!strcmp(name, not_func[i])) return true;
    return false;
}

StrMap csrc_parse_functions(const char *stripped)
{
    const CsrcRegexes *r = csrc_res();
    StrList lines = util_py_split(stripped, "\n");
    StrMap funcs;
    size_t n = lines.n, i = 0;
    smap_init(&funcs);
    while (i < n) {
        const char *line = lines.v[i];
        if (line[0] && !util_py_isspace((unsigned char)line[0]) && line[0] != '#' && line[0] != '{' && line[0] != '}' &&
            last_nonspace(line) != ';') {
            PyReMatch *m = pyre_match(r->func_head, line, 0, PYRE_END);
            if (m) {
                char *name = pyre_m_group(m, 1);
                if (!csrc_in_not_func(name)) {
                    size_t j = i + 1;
                    while (j < n && is_blank(lines.v[j])) j++;
                    if (j < n && first_nonspace(lines.v[j]) == '{') {
                        CFunc *fn = util_xcalloc(1, sizeof *fn);
                        int64_t depth = 0;
                        size_t k = j;
                        SmapVal old;
                        while (k < n) {
                            const char *t = lines.v[k];
                            CLine ln;
                            depth += count_char(t, '{') - count_char(t, '}');
                            ln.line = (int64_t)k + 1;
                            ln.text = util_xstrdup(t);
                            VEC_PUSH(&fn->lines, ln);
                            if (depth <= 0) break;
                            k++;
                        }
                        fn->name = util_xstrdup(name);
                        fn->line_start = (int64_t)i + 1;
                        fn->head = util_xstrdup(line);
                        if (smap_get(&funcs, name, &old)) func_free(old.p);
                        smap_set(&funcs, name, smap_val_p(fn));
                        i = k + 1;
                        free(name);
                        pyre_match_free(m);
                        continue;
                    }
                }
                free(name);
                pyre_match_free(m);
            }
        }
        i++;
    }
    strlist_free(&lines);
    return funcs;
}

/* ---- small text helpers ---- */

StrList csrc_split_top_level(const char *text, char sep)
{
    StrList parts = {0};
    int64_t depth = 0;
    size_t start = 0, len = strlen(text);
    for (size_t i = 0; i < len; i++) {
        char ch = text[i];
        if (ch == '(' || ch == '[' || ch == '{') {
            depth++;
        } else if (ch == ')' || ch == ']' || ch == '}') {
            depth--;
        } else if (ch == sep && depth == 0) {
            char *piece = util_xstrndup(text + start, i - start);
            char *s = util_py_strip(piece);
            strlist_push(&parts, s);
            free(s);
            free(piece);
            start = i + 1;
        }
    }
    {
        char *s = util_py_strip(text + start);
        if (s[0]) strlist_push(&parts, s);
        free(s);
    }
    return parts;
}

int64_t csrc_balanced_paren(const char *text, int64_t open_idx)
{
    int64_t depth = 0, len = (int64_t)strlen(text);
    for (int64_t i = open_idx; i < len; i++) {
        if (text[i] == '(') {
            depth++;
        } else if (text[i] == ')') {
            depth--;
            if (depth == 0) return i;
        }
    }
    return -1;
}

bool csrc_ternary_branches(const char *expr, CTernary *out)
{
    char *text = util_py_strip(expr);
    int64_t depth = 0, q = -1, nest = 0;
    size_t len;
    while (text[0] == '(' && csrc_balanced_paren(text, 0) == (int64_t)strlen(text) - 1) {
        char *inner = util_xstrndup(text + 1, strlen(text) - 2);
        char *s = util_py_strip(inner);
        free(inner);
        free(text);
        text = s;
    }
    len = strlen(text);
    for (size_t i = 0; i < len; i++) {
        char ch = text[i];
        if (ch == '(' || ch == '[' || ch == '{') {
            depth++;
        } else if (ch == ')' || ch == ']' || ch == '}') {
            depth--;
        } else if (depth == 0 && ch == '?') {
            if (q < 0) q = (int64_t)i;
            else nest++;
        } else if (depth == 0 && ch == ':' && q >= 0) {
            if (nest) {
                nest--;
            } else {
                char *c = util_xstrndup(text, (size_t)q);
                char *a = util_xstrndup(text + q + 1, i - (size_t)q - 1);
                out->cond = util_py_strip(c);
                out->a = util_py_strip(a);
                out->b = util_py_strip(text + i + 1);
                free(c);
                free(a);
                free(text);
                return true;
            }
        }
    }
    free(text);
    return false;
}

void csrc_ternary_free(CTernary *t)
{
    free(t->cond);
    free(t->a);
    free(t->b);
    t->cond = t->a = t->b = NULL;
}

/* ---- jump tables ---- */

/* _match_brace: the index of the `}` that closes the `{` at open_pos, or the last index when none does. */
int64_t csrc_match_brace(const char *text, int64_t open_pos)
{
    int64_t depth = 0, len = (int64_t)strlen(text);
    for (int64_t idx = open_pos; idx < len; idx++) {
        char ch = text[idx];
        if (ch == '{') {
            depth++;
        } else if (ch == '}') {
            depth--;
            if (depth == 0) return idx;
        }
    }
    return len - 1;
}

/* text[start:end] as Python slices it (empty when end <= start). Malloc'ed. */
static char *slice(const char *text, int64_t start, int64_t end)
{
    if (end <= start) return util_xstrdup("");
    return util_xstrndup(text + start, (size_t)(end - start));
}

/* [t.strip() for t in body.split(",") if t.strip()] */
static StrList split_nonblank(const char *body)
{
    StrList parts = util_py_split(body, ","), out = {0};
    for (size_t i = 0; i < parts.n; i++) {
        char *s = util_py_strip(parts.v[i]);
        if (s[0]) strlist_push(&out, s);
        free(s);
    }
    strlist_free(&parts);
    return out;
}

static void table_free(CTable *t)
{
    for (size_t i = 0; i < t->rows.n; i++) strlist_free(&t->rows.v[i]);
    for (size_t i = 0; i < t->entry_comments.n; i++) strlist_free(&t->entry_comments.v[i]);
    VEC_FREE(&t->rows);
    VEC_FREE(&t->entry_comments);
    free(t->name);
    free(t);
}

void csrc_tables_free(StrMap *tables)
{
    size_t it = 0;
    const char *key;
    SmapVal val;
    while (smap_next(tables, &it, &key, &val)) table_free(val.p);
    smap_free(tables);
}

StrMap csrc_parse_tables(const char *stripped, const char *raw)
{
    const CsrcRegexes *r = csrc_res();
    StrMap out;
    PyReIter *iter = pyre_finditer(r->table_head, stripped, 0, PYRE_END);
    PyReMatch *m;
    smap_init(&out);
    while ((m = pyre_iter_next(iter)) != NULL) {
        int64_t start = pyre_m_end(m, 0) - 1;
        int64_t end = csrc_match_brace(stripped, start);
        char *body = slice(stripped, start + 1, end);
        CTable *t = util_xcalloc(1, sizeof *t);
        SmapVal old;
        if (strchr(body, '{')) {
            PyReIter *ri = pyre_finditer(pyre_cached("\\{([^{}]*)\\}", 0), body, 0, PYRE_END);
            PyReMatch *rm;
            while ((rm = pyre_iter_next(ri)) != NULL) {
                char *g = pyre_m_group(rm, 1);
                StrList row = split_nonblank(g), empty = {0};
                VEC_PUSH(&t->rows, row);
                VEC_PUSH(&t->entry_comments, empty);
                free(g);
                pyre_match_free(rm);
            }
            pyre_iter_free(ri);
        } else {
            StrList row = split_nonblank(body), cmts = {0};
            VEC_PUSH(&t->rows, row);
            if (raw != NULL) {
                char *sub = slice(raw, start + 1, end);
                PyReIter *ei = pyre_finditer(pyre_cached("/\\*(.*?)\\*/|([A-Za-z_]\\w*)", PYRE_S), sub, 0, PYRE_END);
                PyReMatch *em;
                while ((em = pyre_iter_next(ei)) != NULL) {
                    char *id = pyre_m_group(em, 2);
                    if (id && id[0]) {
                        strlist_push(&cmts, "");
                    } else if (cmts.n) {
                        char *g = pyre_m_group(em, 1);
                        char *gs = util_py_strip(g);
                        StrBuf sb;
                        char *joined, *stripped_joined;
                        sb_init(&sb);
                        sb_puts(&sb, cmts.v[cmts.n - 1]);
                        sb_putc(&sb, ' ');
                        sb_puts(&sb, gs);
                        joined = sb_take(&sb);
                        stripped_joined = util_py_strip(joined);
                        free(cmts.v[cmts.n - 1]);
                        cmts.v[cmts.n - 1] = stripped_joined;
                        free(joined);
                        free(gs);
                        free(g);
                        sb_free(&sb);
                    }
                    free(id);
                    pyre_match_free(em);
                }
                pyre_iter_free(ei);
                free(sub);
            }
            VEC_PUSH(&t->entry_comments, cmts);
        }
        t->name = pyre_m_group(m, 1);
        t->pos = pyre_m_start(m, 0);
        t->end = end;
        if (smap_get(&out, t->name, &old)) table_free(old.p);
        smap_set(&out, t->name, smap_val_p(t));
        free(body);
        pyre_match_free(m);
    }
    pyre_iter_free(iter);
    return out;
}

/* ---- integer tables ---- */

void csrc_item_free(CItem *it)
{
    for (size_t i = 0; i < it->n; i++) csrc_item_free(&it->items[i]);
    free(it->items);
    free(it->text);
    it->items = NULL;
    it->text = NULL;
    it->n = 0;
    it->pointer_bits = 0;
    it->pointer_unsigned = false;
}

CItem csrc_brace_items(const char *body)
{
    StrList parts = csrc_split_top_level(body, ',');
    CItem list = {0};
    if (parts.n) list.items = util_xcalloc(parts.n, sizeof *list.items);
    for (size_t i = 0; i < parts.n; i++) {
        const char *p = parts.v[i];
        size_t len = strlen(p);
        if (len >= 1 && p[0] == '{' && p[len - 1] == '}') {
            /* part[1:-1]; a lone "{" cannot also end in "}", so len >= 2 here */
            char *inner = util_xstrndup(p + 1, len >= 2 ? len - 2 : 0);
            list.items[i] = csrc_brace_items(inner);
            free(inner);
        } else {
            list.items[i].text = util_xstrdup(p);
        }
        list.n++;
    }
    strlist_free(&parts);
    return list;
}

void csrc_int_tables_free(StrMap *tables)
{
    size_t it = 0;
    const char *key;
    SmapVal val;
    while (smap_next(tables, &it, &key, &val)) {
        csrc_item_free(val.p);
        free(val.p);
    }
    smap_free(tables);
}

static void mark_pointer_width(CItem *item, unsigned bits, bool is_unsigned)
{
    if (item->text) return;
    item->pointer_bits = bits;
    item->pointer_unsigned = is_unsigned;
    for (size_t i = 0; i < item->n; i++) mark_pointer_width(&item->items[i], bits, is_unsigned);
}

StrMap csrc_parse_int_tables(const char *stripped)
{
    const CsrcRegexes *r = csrc_res();
    StrMap out;
    PyReIter *iter = pyre_finditer(r->int_table, stripped, 0, PYRE_END);
    PyReMatch *m;
    smap_init(&out);
    while ((m = pyre_iter_next(iter)) != NULL) {
        int64_t start = pyre_m_end(m, 0) - 1;
        int64_t end = csrc_match_brace(stripped, start);
        char *body = slice(stripped, start + 1, end);
        char *type = pyre_m_group(m, 1), *name = pyre_m_group(m, 2);
        CItem *item = util_xmalloc(sizeof *item);
        SmapVal old;
        *item = csrc_brace_items(body);
        if (!strcmp(type, "Sint8") || !strcmp(type, "Uint8")) mark_pointer_width(item, 8, type[0] == 'U');
        else if (!strcmp(type, "Sint16") || !strcmp(type, "Uint16")) mark_pointer_width(item, 16, type[0] == 'U');
        else if (!strcmp(type, "Sint32") || !strcmp(type, "Uint32")) mark_pointer_width(item, 32, type[0] == 'U');
        if (smap_get(&out, name, &old)) {
            csrc_item_free(old.p);
            free(old.p);
        }
        smap_set(&out, name, smap_val_p(item));
        free(name);
        free(type);
        free(body);
        pyre_match_free(m);
    }
    pyre_iter_free(iter);
    return out;
}

StrMap csrc_parse_chain_ptr_tables(const char *stripped, const StrMap *int_tables)
{
    StrMap out;
    PyRe *re = pyre_cached("\\bstatic\\s+(Sint8|Sint16|Sint32)\\s*\\*\\s*(atck_tbl|nml_tbl|jump_tbl|nml_atck_tbl|jump_atck_tbl|tornado_spd_tbl|smash_spd_tbl|cpu_tbl|cpu_beat_tbl)\\s*\\[\\s*(\\d+)\\s*\\]\\s*=\\s*\\{", 0);
    PyReIter *iter = pyre_finditer(re, stripped, 0, PYRE_END);
    PyReMatch *m;
    smap_init(&out);
    while ((m = pyre_iter_next(iter)) != NULL) {
        int64_t start = pyre_m_end(m, 0) - 1, end = csrc_match_brace(stripped, start);
        char *type = pyre_m_group(m, 1), *name = pyre_m_group(m, 2), *size = pyre_m_group(m, 3);
        bool speed = !strcmp(name, "tornado_spd_tbl") || !strcmp(name, "smash_spd_tbl");
        bool beat = !strcmp(name, "cpu_beat_tbl");
        bool cpu = !strcmp(name, "cpu_tbl") || beat;
        size_t width = speed ? (!strcmp(name, "tornado_spd_tbl") ? 8 : 12) : 4;
        if (end > start) {
            char *body = slice(stripped, start + 1, end);
            CItem *item = util_xmalloc(sizeof *item);
            *item = csrc_brace_items(body);
            bool valid = item->n > 0 && item->n == strtoul(size, NULL, 10) &&
                         !strcmp(type, cpu ? "Sint16" : speed ? "Sint32" : "Sint8") && (!cpu || item->n == 4);
            for (size_t i = 0; valid && i < item->n; i++) {
                SmapVal alias;
                const char *target = item->items[i].text;
                valid = target && smap_get(int_tables, target, &alias) &&
                        ((CItem *)alias.p)->pointer_bits == (cpu ? 16u : speed ? 32u : 8u) &&
                        !((CItem *)alias.p)->pointer_unsigned;
                if (valid) {
                    CItem *a = alias.p;
                    valid = cpu ? a->n > 0 && a->n % (beat ? 3u : 2u) == 0 : a->n == width;
                    if (cpu) for (size_t j = 0; valid && j < a->n; j++) valid = a->items[j].text != NULL;
                    if (beat) for (size_t j = 0; valid && j < a->n; j++) {
                        const char *s = a->items[j].text;
                        char *tail;
                        long n = strtol(s, &tail, 0);
                        valid = tail != s && !*tail && n >= 0 &&
                            (j % 3 == 0 ? n <= 0xff : j % 3 == 1 ? n <= 31 :
                             n > 0 && n <= 0x7fff && ((n == 0x7fff) == (j + 1 == a->n)));
                    }
                }
                /* Speed aliases must refer to actual Sint32 arrays, not
                 * an arbitrary equal-length table with different element type. */
                if (valid && speed) {
                    PyReMatch *id = pyre_match(pyre_cached("^[A-Za-z_]\\w*$", 0), target, 0, PYRE_END);
                    valid = id != NULL;
                    pyre_match_free(id);
                    if (valid) {
                        StrBuf pat;
                        sb_init(&pat);
                        sb_printf(&pat, "\\bstatic\\s+(?:const\\s+)?Sint32\\s+%s\\s*\\[\\s*%zu\\s*\\]\\s*=\\s*\\{", target, width);
                        PyReMatch *decl = pyre_search(pyre_cached(pat.s, 0), stripped, 0, PYRE_END);
                        valid = decl != NULL;
                        pyre_match_free(decl);
                        sb_free(&pat);
                    }
                }
            }
            if (valid && !smap_get(&out, name, NULL)) smap_set(&out, name, smap_val_p(item));
            else { csrc_item_free(item); free(item); }
            free(body);
        }
        free(name);
        free(type);
        free(size);
        pyre_match_free(m);
    }
    pyre_iter_free(iter);
    return out;
}

/* ---- versions and events ---- */

void csrc_event_init(CEvent *e, const char *kind, const char *func, int64_t line, CVer ver)
{
    memset(e, 0, sizeof *e);
    e->kind = kind;
    e->func = util_xstrdup(func);
    e->line = line;
    e->ver = ver;
    e->group = -1;
    e->name = util_xstrdup("");
    e->obj = util_xstrdup("");
    e->text = util_xstrdup("");
}

void csrc_event_free(CEvent *e)
{
    for (size_t i = 0; i < e->tag.n; i++) free(e->tag.v[i].name);
    free(e->func);
    free(e->name);
    free(e->obj);
    free(e->text);
    VEC_FREE(&e->args);
    VEC_FREE(&e->tag);
    memset(e, 0, sizeof *e);
}

bool csrc_uses_version(const char *expr)
{
    return strstr(expr, "atck_level") != NULL || strstr(expr, "atck_pk") != NULL;
}

const char *csrc_stance_of(const char *sym)
{
    if (!strcmp(sym, "STANCE_STAND")) return "ground";
    if (!strcmp(sym, "STANCE_CROUCH")) return "crouch";
    if (!strcmp(sym, "STANCE_AIR")) return "air";
    return NULL;
}

const char *csrc_stance_label(const char *stance)
{
    if (!strcmp(stance, "ground")) return "STANCE_STAND";
    if (!strcmp(stance, "crouch")) return "STANCE_CROUCH";
    if (!strcmp(stance, "air")) return "STANCE_AIR";
    return NULL;
}
