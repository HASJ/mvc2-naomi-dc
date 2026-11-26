/* move_catalog: the data model, the forms block and the naming helpers of tools/move_editor/move_catalog.py (lines 47 to 340).
 * See move_catalog.h. */
#include "move_catalog.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pyfloat.h"

/* ---- small containers ---- */

void move_catalog_strset_add(StrList *set, const char *s)
{
    size_t lo = 0, hi = set->n;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int c = strcmp(set->v[mid], s);
        if (c == 0) return;
        if (c < 0) lo = mid + 1;
        else hi = mid;
    }
    strlist_push(set, s); /* appends; move it into place */
    {
        char *p = set->v[set->n - 1];
        memmove(&set->v[lo + 1], &set->v[lo], (set->n - 1 - lo) * sizeof *set->v);
        set->v[lo] = p;
    }
}

bool move_catalog_strset_has(const StrList *set, const char *s)
{
    for (size_t i = 0; i < set->n; i++)
        if (!strcmp(set->v[i], s)) return true;
    return false;
}

void move_catalog_keyint_set(McKeyIntVec *d, const char *key, int64_t val)
{
    McKeyInt e;
    for (size_t i = 0; i < d->n; i++) {
        if (!strcmp(d->v[i].key, key)) {
            d->v[i].val = val;
            return;
        }
    }
    e.key = util_xstrdup(key);
    e.val = val;
    VEC_PUSH(d, e);
}

bool move_catalog_keyint_get(const McKeyIntVec *d, const char *key, int64_t *out)
{
    for (size_t i = 0; i < d->n; i++) {
        if (!strcmp(d->v[i].key, key)) {
            if (out) *out = d->v[i].val;
            return true;
        }
    }
    return false;
}

void move_catalog_keyint_free(McKeyIntVec *d)
{
    for (size_t i = 0; i < d->n; i++) free(d->v[i].key);
    VEC_FREE(d);
}

void move_catalog_optmap_set(McOptMap *d, const char *key, bool has, int64_t val)
{
    McKeyOpt e;
    for (size_t i = 0; i < d->n; i++) {
        if (!strcmp(d->v[i].key, key)) {
            d->v[i].has = has;
            d->v[i].val = val;
            return;
        }
    }
    e.key = util_xstrdup(key);
    e.has = has;
    e.val = val;
    VEC_PUSH(d, e);
}

bool move_catalog_optmap_get(const McOptMap *d, const char *key, int64_t *out)
{
    for (size_t i = 0; i < d->n; i++) {
        if (!strcmp(d->v[i].key, key)) {
            if (!d->v[i].has) return false;
            if (out) *out = d->v[i].val;
            return true;
        }
    }
    return false;
}

void move_catalog_optmap_free(McOptMap *d)
{
    for (size_t i = 0; i < d->n; i++) free(d->v[i].key);
    VEC_FREE(d);
}

McIntVec *move_catalog_hitmap_setdefault(McHitMap *d, const char *key)
{
    McKeyInts e;
    for (size_t i = 0; i < d->n; i++)
        if (!strcmp(d->v[i].key, key)) return &d->v[i].ids;
    memset(&e, 0, sizeof e);
    e.key = util_xstrdup(key);
    VEC_PUSH(d, e);
    return &d->v[d->n - 1].ids;
}

const McIntVec *move_catalog_hitmap_get(const McHitMap *d, const char *key)
{
    for (size_t i = 0; i < d->n; i++)
        if (!strcmp(d->v[i].key, key)) return &d->v[i].ids;
    return NULL;
}

void move_catalog_hitmap_free(McHitMap *d)
{
    for (size_t i = 0; i < d->n; i++) {
        free(d->v[i].key);
        VEC_FREE(&d->v[i].ids);
    }
    VEC_FREE(d);
}

/* ---- the data model ---- */

void move_catalog_version_free(McVersion *v)
{
    free(v->key);
    free(v->label);
    VEC_FREE(&v->combos);
    memset(v, 0, sizeof *v);
}

void move_catalog_versions_free(McVersionVec *v)
{
    for (size_t i = 0; i < v->n; i++) move_catalog_version_free(&v->v[i]);
    VEC_FREE(v);
}

McState *move_catalog_state_new(int64_t group, int64_t anim)
{
    McState *s = util_xcalloc(1, sizeof *s);
    s->group = group;
    s->anim = anim;
    s->label = util_xstrdup("");
    s->stance = util_xstrdup("");
    return s;
}

void move_catalog_state_free(McState *s)
{
    if (!s) return;
    free(s->label);
    strlist_free(&s->funcs);
    strlist_free(&s->versions);
    move_catalog_hitmap_free(&s->hits);
    for (size_t i = 0; i < s->tags.n; i++) free(s->tags.v[i].name);
    VEC_FREE(&s->tags);
    free(s->stance);
    free(s);
}

McHit *move_catalog_hit_new(int64_t atck_no)
{
    McHit *h = util_xcalloc(1, sizeof *h);
    h->atck_no = atck_no;
    h->label = util_xstrdup("");
    h->sym = util_xstrdup("");
    h->note = util_xstrdup("");
    h->stance = util_xstrdup("");
    return h;
}

void move_catalog_hit_free(McHit *h)
{
    if (!h) return;
    strlist_free(&h->versions);
    free(h->label);
    free(h->sym);
    free(h->note);
    free(h->stance);
    free(h);
}

McTimer *move_catalog_timer_new(const char *func, int64_t line, const char *field_name, const char *text)
{
    McTimer *t = util_xcalloc(1, sizeof *t);
    t->func = util_xstrdup(func);
    t->line = line;
    t->field_name = util_xstrdup(field_name);
    t->text = util_xstrdup(text ? text : "");
    return t;
}

void move_catalog_timer_free(McTimer *t)
{
    if (!t) return;
    free(t->func);
    free(t->field_name);
    move_catalog_keyint_free(&t->values);
    free(t->text);
    free(t);
}

McMove *move_catalog_move_new(const char *key, const char *name)
{
    McMove *m = util_xcalloc(1, sizeof *m);
    m->key = util_xstrdup(key);
    m->name = util_xstrdup(name);
    m->command = util_xstrdup("");
    m->kind = util_xstrdup("Special");
    m->form_label = util_xstrdup("");
    return m;
}

void move_catalog_move_free(McMove *m)
{
    if (!m) return;
    free(m->key);
    free(m->name);
    free(m->command);
    free(m->kind);
    VEC_FREE(&m->sp_types);
    move_catalog_versions_free(&m->versions);
    for (size_t i = 0; i < m->states.n; i++) move_catalog_state_free(m->states.v[i]);
    VEC_FREE(&m->states);
    for (size_t i = 0; i < m->hits.n; i++) move_catalog_hit_free(m->hits.v[i]);
    VEC_FREE(&m->hits);
    for (size_t i = 0; i < m->timers.n; i++) move_catalog_timer_free(m->timers.v[i]);
    VEC_FREE(&m->timers);
    strlist_free(&m->notes);
    strlist_free(&m->alt_commands);
    free(m->form);
    free(m->form_label);
    strlist_free(&m->funcs_seen);
    move_catalog_optmap_free(&m->start_routine_2);
    move_catalog_keyint_free(&m->version_levels);
    free(m);
}

const McVersion *move_catalog_move_version(const McMove *m, const char *key)
{
    for (size_t i = 0; i < m->versions.n; i++)
        if (!strcmp(m->versions.v[i].key, key)) return &m->versions.v[i];
    return NULL;
}

/* `s.stance in keep`, where keep is None (air == MC_NONE), ("", "air") or ("", "ground"). */
static bool stance_kept(const char *stance, int air)
{
    if (air == MC_NONE) return true;
    return !strcmp(stance, "") || !strcmp(stance, air ? "air" : "ground");
}

static bool version_kept(const StrList *versions, const char *vkey)
{
    return versions->n == 0 || move_catalog_strset_has(versions, vkey) || !strcmp(vkey, "*");
}

McStatePtrs move_catalog_move_states_for(const McMove *m, const char *vkey, int air, bool vc)
{
    McStatePtrs out = {0};
    for (size_t i = 0; i < m->states.n; i++) {
        McState *s = m->states.v[i];
        if (version_kept(&s->versions, vkey) && stance_kept(s->stance, air) && (vc || !s->vc_only)) VEC_PUSH(&out, s);
    }
    return out;
}

McHitPtrs move_catalog_move_hits_for(const McMove *m, const char *vkey, int air, bool vc)
{
    McHitPtrs out = {0};
    for (size_t i = 0; i < m->hits.n; i++) {
        McHit *h = m->hits.v[i];
        if (version_kept(&h->versions, vkey) && stance_kept(h->stance, air) && (vc || !h->vc_only)) VEC_PUSH(&out, h);
    }
    return out;
}

bool move_catalog_move_primary_hit(const McMove *m, const char *vkey, int air, int64_t *out)
{
    McHitPtrs cands = move_catalog_move_hits_for(m, vkey, air, false);
    bool found = false;
    for (int pred = 0; pred < 3 && !found; pred++) {
        for (size_t i = 0; i < cands.n; i++) {
            const McHit *h = cands.v[i];
            bool ok = pred == 0 ? (!h->effect && !h->variable_counter) : pred == 1 ? !h->variable_counter : true;
            if (ok) {
                *out = h->atck_no;
                found = true;
                break;
            }
        }
    }
    VEC_FREE(&cands);
    return found;
}

char *move_catalog_move_dropdown_label(const McMove *m)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s: %s", m->kind, m->name);
    if (m->command[0]) sb_printf(&sb, "  [%s]", m->command);
    if (m->form && m->form[0] && m->form_label[0]) sb_printf(&sb, "  (%s)", m->form_label);
    return sb_take(&sb);
}

/* ---- forms ---- */

static void form_info_free(McFormInfo *f)
{
    free(f->id);
    free(f->name);
    free(f->short_name);
    free(f->enter);
    free(f->enter_setup);
}

void move_catalog_forms_free(McForms *f)
{
    if (!f) return;
    free(f->var);
    free(f->default_form);
    for (size_t i = 0; i < f->forms.n; i++) form_info_free(&f->forms.v[i]);
    VEC_FREE(&f->forms);
    free(f);
}

const McFormInfo *move_catalog_forms_get(const McForms *f, const char *fid)
{
    for (size_t i = 0; i < f->forms.n; i++)
        if (!strcmp(f->forms.v[i].id, fid)) return &f->forms.v[i];
    return NULL;
}

void move_catalog_forms_env(const McForms *f, const char *fid, StrMap *out)
{
    const McFormInfo *fi = move_catalog_forms_get(f, fid);
    if (!fi) util_die("KeyError: %s (FormsCfg.env)", fid);
    smap_init(out);
    smap_set(out, f->var, smap_val_i(fi->value));
}

/* bool(v) of a loaded JSON value. */
static bool json_truthy(const PyJson *v)
{
    switch (pyjson_type(v)) {
    case PYJSON_NULL: return false;
    case PYJSON_BOOL: return pyjson_get_bool(v);
    case PYJSON_INT: return pyjson_get_int(v) != 0;
    case PYJSON_FLOAT: return pyjson_get_float(v) != 0.0;
    case PYJSON_STRING: return pyjson_get_strlen(v) != 0;
    case PYJSON_ARRAY: return pyjson_arr_len(v) != 0;
    case PYJSON_OBJECT: return pyjson_obj_len(v) != 0;
    }
    return false;
}

/* str(v) of a truthy JSON scalar. A list or an object would print as a Python repr, which the C does not model. */
static char *json_str(const PyJson *v)
{
    switch (pyjson_type(v)) {
    case PYJSON_STRING: return util_xstrndup(pyjson_get_str(v), pyjson_get_strlen(v));
    case PYJSON_INT: {
        char buf[32];
        snprintf(buf, sizeof buf, "%lld", (long long)pyjson_get_int(v));
        return util_xstrdup(buf);
    }
    case PYJSON_BOOL: return util_xstrdup(pyjson_get_bool(v) ? "True" : "False");
    case PYJSON_FLOAT: return pyfloat_repr(pyjson_get_float(v));
    case PYJSON_NULL: return util_xstrdup("None");
    default: break;
    }
    util_die("parse_forms: str() of a list or an object is not modelled");
}

/* `str(d.get(key) or default)`. */
static char *get_str_or(const PyJson *d, const char *key, const char *dflt)
{
    const PyJson *v = pyjson_obj_get(d, key);
    if (v && json_truthy(v)) return json_str(v);
    return util_xstrdup(dflt);
}

/* int(v). */
static int64_t json_int(const PyJson *v)
{
    switch (pyjson_type(v)) {
    case PYJSON_INT: return pyjson_get_int(v);
    case PYJSON_BOOL: return pyjson_get_bool(v) ? 1 : 0;
    case PYJSON_FLOAT: {
        double d = pyjson_get_float(v);
        if (d != d || d - d != 0.0) util_die("parse_forms: int() of a float that is not finite (ValueError)");
        d = d < 0 ? ceil(d) : floor(d);
        if (d >= 9223372036854775808.0 || d < -9223372036854775808.0) util_die("parse_forms: int() overflows int64");
        return (int64_t)d;
    }
    case PYJSON_STRING: {
        int64_t out;
        char *s = util_xstrndup(pyjson_get_str(v), pyjson_get_strlen(v));
        /* a NUL inside the text: Python's int() refuses it, and util_py_int would stop reading there */
        bool ok = memchr(s, '\0', pyjson_get_strlen(v)) == NULL && util_py_int(s, 10, &out);
        if (!ok) util_die("parse_forms: int(%s) raises ValueError", s);
        free(s);
        return out;
    }
    default: break;
    }
    util_die("parse_forms: int() of a list, an object or null raises TypeError");
}

McForms *move_catalog_parse_forms(const PyJson *data)
{
    const PyJson *block, *raw;
    McForms *cfg;
    char *var;
    if (!data || !json_truthy(data)) return NULL; /* `(data or {}).get("forms")` of None or an empty value */
    if (pyjson_type(data) != PYJSON_OBJECT) util_die("parse_forms: the data is not a dict (AttributeError)");
    block = pyjson_obj_get(data, "forms");
    if (!block || pyjson_type(block) != PYJSON_OBJECT) return NULL;
    var = get_str_or(block, "var", "");
    raw = pyjson_obj_get(block, "forms");
    if (!var[0] || !raw || pyjson_type(raw) != PYJSON_OBJECT || pyjson_obj_len(raw) < 2) {
        free(var);
        return NULL;
    }
    cfg = util_xcalloc(1, sizeof *cfg);
    cfg->var = var;
    for (size_t i = 0; i < pyjson_obj_len(raw); i++) {
        const PyJson *fd = pyjson_obj_val(raw, i);
        McFormInfo fi;
        char *fid;
        if (pyjson_type(fd) != PYJSON_OBJECT || !pyjson_obj_get(fd, "value")) {
            move_catalog_forms_free(cfg);
            return NULL;
        }
        fid = util_xstrndup(pyjson_obj_key(raw, i), pyjson_obj_keylen(raw, i));
        memset(&fi, 0, sizeof fi);
        fi.name = get_str_or(fd, "name", fid);
        fi.id = fid;
        fi.value = json_int(pyjson_obj_get(fd, "value"));
        fi.short_name = get_str_or(fd, "short", fi.name);
        fi.enter = get_str_or(fd, "enter", "");
        fi.enter_setup = get_str_or(fd, "enter_setup", "");
        VEC_PUSH(&cfg->forms, fi);
    }
    cfg->default_form = get_str_or(block, "default", cfg->forms.v[0].id);
    if (!move_catalog_forms_get(cfg, cfg->default_form)) {
        move_catalog_forms_free(cfg);
        return NULL;
    }
    return cfg;
}

/* ---- CharCatalog ---- */

McCatalog *move_catalog_catalog_new(int char_id)
{
    McCatalog *c = util_xcalloc(1, sizeof *c);
    c->char_id = char_id;
    return c;
}

static void intstr_free(McIntStrMap *m)
{
    for (size_t i = 0; i < m->n; i++) free(m->v[i].val);
    VEC_FREE(m);
}

void move_catalog_catalog_free(McCatalog *c)
{
    if (!c) return;
    for (size_t i = 0; i < c->moves.n; i++) move_catalog_move_free(c->moves.v[i]);
    VEC_FREE(&c->moves);
    intstr_free(&c->hit_names);
    intstr_free(&c->hit_notes);
    move_catalog_forms_free(c->forms);
    free(c);
}

const McMove *move_catalog_catalog_move_for_sp(const McCatalog *c, bool has_sp, int64_t sp)
{
    const McMove *first = NULL;
    const char *dflt = c->forms ? c->forms->default_form : NULL;
    if (!has_sp) return NULL;
    for (size_t i = 0; i < c->moves.n; i++) {
        const McMove *m = c->moves.v[i];
        bool has = false;
        for (size_t k = 0; k < m->sp_types.n; k++)
            if (m->sp_types.v[k] == sp) has = true;
        if (!has) continue;
        if (!first) first = m;
        if (!m->form || (dflt && !strcmp(m->form, dflt))) return m;
    }
    return first;
}

McMovePtrs move_catalog_catalog_moves_for_state(const McCatalog *c, int64_t group, int64_t anim)
{
    McMovePtrs out = {0};
    for (size_t i = 0; i < c->moves.n; i++) {
        McMove *m = c->moves.v[i];
        for (size_t k = 0; k < m->states.n; k++) {
            if (m->states.v[k]->group == group && m->states.v[k]->anim == anim) {
                VEC_PUSH(&out, m);
                break;
            }
        }
    }
    return out;
}

McMovePtrs move_catalog_catalog_moves_for_hit(const McCatalog *c, int64_t atck_no)
{
    McMovePtrs out = {0};
    for (size_t i = 0; i < c->moves.n; i++) {
        McMove *m = c->moves.v[i];
        for (size_t k = 0; k < m->hits.n; k++) {
            if (m->hits.v[k]->atck_no == atck_no) {
                VEC_PUSH(&out, m);
                break;
            }
        }
    }
    return out;
}

const char *move_catalog_catalog_state_label(const McCatalog *c, int64_t group, int64_t anim)
{
    McMovePtrs ms = move_catalog_catalog_moves_for_state(c, group, anim);
    const char *found = "";
    for (size_t i = 0; i < ms.n && !found[0]; i++) {
        for (size_t k = 0; k < ms.v[i]->states.n; k++) {
            const McState *s = ms.v[i]->states.v[k];
            if (s->group == group && s->anim == anim && s->label[0]) {
                found = s->label;
                break;
            }
        }
    }
    VEC_FREE(&ms);
    return found;
}

McMoveStates move_catalog_catalog_state_info(const McCatalog *c, int64_t group, int64_t anim)
{
    McMoveStates out = {0};
    for (size_t i = 0; i < c->moves.n; i++) {
        for (size_t k = 0; k < c->moves.v[i]->states.n; k++) {
            const McState *s = c->moves.v[i]->states.v[k];
            if (s->group == group && s->anim == anim) {
                McMoveState e;
                e.move = c->moves.v[i];
                e.state = s;
                VEC_PUSH(&out, e);
            }
        }
    }
    return out;
}

const char *move_catalog_catalog_hit_label(const McCatalog *c, int64_t atck_no)
{
    McMovePtrs ms = move_catalog_catalog_moves_for_hit(c, atck_no);
    const char *found = "";
    for (size_t i = 0; i < ms.n && !found[0]; i++) {
        for (size_t k = 0; k < ms.v[i]->hits.n; k++) {
            const McHit *h = ms.v[i]->hits.v[k];
            if (h->atck_no == atck_no && h->label[0]) {
                found = h->label;
                break;
            }
        }
    }
    VEC_FREE(&ms);
    return found;
}

const McMove *move_catalog_catalog_move_by_key(const McCatalog *c, const char *key)
{
    for (size_t i = 0; i < c->moves.n; i++)
        if (!strcmp(c->moves.v[i]->key, key)) return c->moves.v[i];
    return NULL;
}

char *move_catalog_override_dir(const char *root)
{
    char *a = util_path_join(root, "tools/move_editor");
    char *b = util_path_join(a, "move_overrides");
    free(a);
    return b;
}

bool move_catalog_key_to_digit(const char *name, int *digit)
{
    static const struct {
        const char *name;
        int digit;
    } tbl[] = {{"KEY_UP", 8}, {"KEY_DOWN", 2}, {"KEY_FORWARD", 6}, {"KEY_BACK", 4}};
    for (size_t i = 0; i < sizeof tbl / sizeof tbl[0]; i++) {
        if (!strcmp(name, tbl[i].name)) {
            if (digit) *digit = tbl[i].digit;
            return true;
        }
    }
    return false;
}

/* ---- naming helpers ---- */

static const struct {
    const char *word, *label;
} PHASE_WORDS[] = {
    {"init", "start-up"}, {"start", "start-up"}, {"wait", "wait"},   {"ride", "ride"},   {"out", "vanish"}, {"in", "reappear"},
    {"jump", "jump"},     {"fall", "fall"},      {"land", "landing"}, {"dive", "dive"},   {"dash", "dash"},   {"slash", "slash"},
    {"move", "move"},     {"hit", "on hit"},     {"end", "end"},      {"last", "last hit"}, {"run", "run"},  {"fly", "fly"},
    {"blink", "blink"},   {"catch", "grab"},     {"up", "rising"},    {"down", "falling"}, {"shot", "shot"}, {"keep", "hold"},
    {"rush", "rush"},     {"leap", "leap"},      {"bomb", "bomb"},
};

static const char *phase_word(const char *t)
{
    for (size_t i = 0; i < sizeof PHASE_WORDS / sizeof PHASE_WORDS[0]; i++)
        if (!strcmp(t, PHASE_WORDS[i].word)) return PHASE_WORDS[i].label;
    return t;
}

/* re.sub(r"\s+", " ", s) */
static char *collapse_ws(const char *s)
{
    return pyre_sub(pyre_cached("\\s+", 0), " ", s, 0);
}

char *move_catalog_humanize(const char *name)
{
    char *rep = util_replace(name, "_", " ");
    char *col = collapse_ws(rep);
    char *out = util_py_strip(col);
    free(rep);
    free(col);
    return out;
}

char *move_catalog_title(const char *name)
{
    char *h = move_catalog_humanize(name);
    if (h[0] >= 'a' && h[0] <= 'z') h[0] = (char)(h[0] - 'a' + 'A'); /* ASCII upper(), as the sources are ASCII */
    return h;
}

char *move_catalog_phase_label(const char *func, const char *move_key, const char *effect_prefix)
{
    const char *base = func;
    char *stem, *with_us;
    PyReSplit toks;
    StrBuf out;
    bool first = true;
    if (effect_prefix && effect_prefix[0] && util_startswith(base, effect_prefix)) base += strlen(effect_prefix);
    stem = pyre_sub(pyre_cached("^sp_", 0), "", move_key, 0);
    with_us = util_xcalloc(strlen(stem) + 2, 1);
    strcpy(with_us, stem);
    strcat(with_us, "_");
    {
        const char *strips[2];
        strips[0] = with_us;
        strips[1] = stem;
        for (int k = 0; k < 2; k++) {
            if (util_startswith(base, strips[k]) && strcmp(base, strips[k]) != 0) {
                base += strlen(strips[k]);
                break;
            }
        }
    }
    toks = pyre_split(pyre_cached("[_\\s]+", 0), base, 0);
    sb_init(&out);
    for (size_t i = 0; i < toks.n; i++) {
        const char *t = toks.v[i];
        char *t2;
        bool digits = t[0] != '\0';
        if (!t[0]) continue;
        for (const char *p = t; *p; p++)
            if (*p < '0' || *p > '9') digits = false;
        if (digits) continue; /* t.isdigit() */
        t2 = pyre_sub(pyre_cached("\\d+$", 0), "", t, 0);
        {
            const char *w = phase_word(t2);
            if (w[0]) {
                if (!first) sb_putc(&out, ' ');
                sb_puts(&out, w);
                first = false;
            }
        }
        free(t2);
    }
    pyre_split_free(&toks);
    free(stem);
    free(with_us);
    if (out.len == 0) {
        sb_free(&out);
        return util_xstrdup("state");
    }
    return sb_take(&out);
}

char *move_catalog_short_comment(const char *text, int64_t limit)
{
    char *col = collapse_ws(text);
    char *t = util_py_strip(col);
    PyReSplit parts = pyre_split(pyre_cached("[;(]", 0), t, 0);
    char *head = util_py_strip(parts.v[0]);
    int64_t len = (int64_t)strlen(head);
    StrBuf out;
    free(col);
    free(t);
    pyre_split_free(&parts);
    if (len <= limit) return head;
    /* t[: limit - 1] + "..." with Python's slice rules for a negative bound */
    {
        int64_t n = limit - 1;
        if (n < 0) n += len;
        if (n < 0) n = 0;
        if (n > len) n = len;
        sb_init(&out);
        sb_putn(&out, head, (size_t)n);
        sb_puts(&out, "\xE2\x80\xA6"); /* U+2026 */
        free(head);
        return sb_take(&out);
    }
}
