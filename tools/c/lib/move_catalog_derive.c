/* move_catalog: `_derive_move` and its helpers of tools/move_editor/move_catalog.py (lines 1172 to 1481): `_derive_move` with its
 * inner `overwritten`, `process`, `tagged` and `stance_walks`, `_add_vc_states`, `_stance_states`, `_overwritten_atck`,
 * `_stance_hits` and `_order_hits`, and the deep copies of the model objects. See move_catalog.h.
 *
 * The Python's dicts keyed by (group, anim) and by atck_no are pointer vectors with unique keys in insertion order. Its sets reach
 * no output here in their own order: `levels` is read only when it holds one value, `played` is compared with {"air"} and tested
 * for "air" and "ground", the line set of `_overwritten_atck` and `dead` is only tested for membership, and the set differences of
 * `complete` and the loop on `more` are only tested for emptiness. StateInfo.versions and HitInfo.versions are sorted lists. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "move_catalog.h"

/* ---- copies ---- */

McState *move_catalog_state_copy(const McState *s)
{
    McState *c = move_catalog_state_new(s->group, s->anim);
    free(c->label);
    c->label = util_xstrdup(s->label);
    for (size_t i = 0; i < s->funcs.n; i++) strlist_push(&c->funcs, s->funcs.v[i]);
    for (size_t i = 0; i < s->versions.n; i++) strlist_push(&c->versions, s->versions.v[i]);
    for (size_t i = 0; i < s->hits.n; i++) {
        McIntVec *ids = move_catalog_hitmap_setdefault(&c->hits, s->hits.v[i].key);
        for (size_t k = 0; k < s->hits.v[i].ids.n; k++) VEC_PUSH(ids, s->hits.v[i].ids.v[k]);
    }
    c->effect = s->effect;
    for (size_t i = 0; i < s->tags.n; i++) {
        CTag t;
        t.name = util_xstrdup(s->tags.v[i].name);
        t.value = s->tags.v[i].value;
        VEC_PUSH(&c->tags, t);
    }
    c->custom_label = s->custom_label;
    free(c->stance);
    c->stance = util_xstrdup(s->stance);
    c->vc_only = s->vc_only;
    return c;
}

McHit *move_catalog_hit_copy(const McHit *h)
{
    McHit *c = move_catalog_hit_new(h->atck_no);
    for (size_t i = 0; i < h->versions.n; i++) strlist_push(&c->versions, h->versions.v[i]);
    free(c->label);
    free(c->sym);
    free(c->note);
    free(c->stance);
    c->label = util_xstrdup(h->label);
    c->sym = util_xstrdup(h->sym);
    c->note = util_xstrdup(h->note);
    c->stance = util_xstrdup(h->stance);
    c->variable_counter = h->variable_counter;
    c->effect = h->effect;
    c->vc_only = h->vc_only;
    return c;
}

McTimer *move_catalog_timer_copy(const McTimer *t)
{
    McTimer *c = move_catalog_timer_new(t->func, t->line, t->field_name, t->text);
    for (size_t i = 0; i < t->values.n; i++) move_catalog_keyint_set(&c->values, t->values.v[i].key, t->values.v[i].val);
    return c;
}

static McVersion version_copy(const McVersion *v)
{
    McVersion c;
    memset(&c, 0, sizeof c);
    c.key = util_xstrdup(v->key);
    c.label = util_xstrdup(v->label);
    for (size_t i = 0; i < v->combos.n; i++) VEC_PUSH(&c.combos, v->combos.v[i]);
    return c;
}

McMove *move_catalog_move_copy(const McMove *m)
{
    McMove *c = move_catalog_move_new(m->key, m->name);
    free(c->command);
    free(c->kind);
    free(c->form_label);
    c->command = util_xstrdup(m->command);
    c->kind = util_xstrdup(m->kind);
    for (size_t i = 0; i < m->sp_types.n; i++) VEC_PUSH(&c->sp_types, m->sp_types.v[i]);
    for (size_t i = 0; i < m->versions.n; i++) {
        McVersion v = version_copy(&m->versions.v[i]);
        VEC_PUSH(&c->versions, v);
    }
    for (size_t i = 0; i < m->states.n; i++) VEC_PUSH(&c->states, move_catalog_state_copy(m->states.v[i]));
    for (size_t i = 0; i < m->hits.n; i++) VEC_PUSH(&c->hits, move_catalog_hit_copy(m->hits.v[i]));
    for (size_t i = 0; i < m->timers.n; i++) VEC_PUSH(&c->timers, move_catalog_timer_copy(m->timers.v[i]));
    for (size_t i = 0; i < m->notes.n; i++) strlist_push(&c->notes, m->notes.v[i]);
    for (size_t i = 0; i < m->alt_commands.n; i++) strlist_push(&c->alt_commands, m->alt_commands.v[i]);
    c->form = m->form ? util_xstrdup(m->form) : NULL;
    c->form_label = util_xstrdup(m->form_label);
    for (size_t i = 0; i < m->funcs_seen.n; i++) strlist_push(&c->funcs_seen, m->funcs_seen.v[i]);
    c->hit_from_mark = m->hit_from_mark;
    for (size_t i = 0; i < m->start_routine_2.n; i++)
        move_catalog_optmap_set(&c->start_routine_2, m->start_routine_2.v[i].key, m->start_routine_2.v[i].has, m->start_routine_2.v[i].val);
    for (size_t i = 0; i < m->version_levels.n; i++) move_catalog_keyint_set(&c->version_levels, m->version_levels.v[i].key, m->version_levels.v[i].val);
    c->super_freeze = m->super_freeze;
    return c;
}

/* ---- the keyed vectors ---- */

static McState *states_get(const McStatePtrs *v, int64_t group, int64_t anim)
{
    for (size_t i = 0; i < v->n; i++)
        if (v->v[i]->group == group && v->v[i]->anim == anim) return v->v[i];
    return NULL;
}

static McHit *hits_get(const McHitPtrs *v, int64_t atck_no)
{
    for (size_t i = 0; i < v->n; i++)
        if (v->v[i]->atck_no == atck_no) return v->v[i];
    return NULL;
}

static void states_free(McStatePtrs *v)
{
    for (size_t i = 0; i < v->n; i++) move_catalog_state_free(v->v[i]);
    VEC_FREE(v);
}

static void hits_free(McHitPtrs *v)
{
    for (size_t i = 0; i < v->n; i++) move_catalog_hit_free(v->v[i]);
    VEC_FREE(v);
}

void move_catalog_stance_walks_free(McStanceWalks *w)
{
    for (size_t i = 0; i < w->n; i++) {
        states_free(&w->v[i].states);
        hits_free(&w->v[i].hits);
    }
    VEC_FREE(w);
}

static bool ints_has(const McIntVec *v, int64_t x)
{
    for (size_t i = 0; i < v->n; i++)
        if (v->v[i] == x) return true;
    return false;
}

static void set_str(char **dst, const char *s)
{
    free(*dst);
    *dst = util_xstrdup(s);
}

/* ---- _add_vc_states ---- */

void move_catalog_add_vc_states(McStatePtrs *states, McStatePtrs *vc_states)
{
    for (size_t i = 0; i < vc_states->n; i++) {
        McState *st = vc_states->v[i];
        McState *cur = states_get(states, st->group, st->anim);
        if (!cur) {
            st->vc_only = true;
            VEC_PUSH(states, st);
            continue;
        }
        for (size_t k = 0; k < st->hits.n; k++) {
            McIntVec *row = NULL;
            for (size_t r = 0; r < cur->hits.n; r++)
                if (!strcmp(cur->hits.v[r].key, st->hits.v[k].key)) row = &cur->hits.v[r].ids;
            if (!row || row->n == 0) continue;
            for (size_t h = 0; h < st->hits.v[k].ids.n; h++)
                if (!ints_has(row, st->hits.v[k].ids.v[h])) VEC_PUSH(row, st->hits.v[k].ids.v[h]);
        }
        move_catalog_state_free(st);
    }
    VEC_FREE(vc_states);
}

/* ---- _stance_states ---- */

/* The walks whose states hold (group, anim): bit i for walks[i]. */
static unsigned played_states(const McStanceWalk *walks, size_t n, int64_t group, int64_t anim)
{
    unsigned m = 0;
    for (size_t i = 0; i < n; i++)
        if (states_get(&walks[i].states, group, anim)) m |= 1u << i;
    return m;
}

static int walk_index(const McStanceWalk *walks, size_t n, const char *stance)
{
    for (size_t i = 0; i < n; i++)
        if (!strcmp(walks[i].stance, stance)) return (int)i;
    return -1;
}

/* The stance the rule of `_stance_states` gives a ref the walks of `played` play, or NULL to keep it. */
static const char *stance_rule(const McStanceWalk *walks, size_t n, unsigned played)
{
    unsigned all = n >= 32 ? 0xFFFFFFFFu : (1u << n) - 1;
    int air = walk_index(walks, n, "air"), ground = walk_index(walks, n, "ground");
    if (!played || played == all) return NULL;
    for (size_t i = 0; i < n; i++)
        if (!(played & (1u << i)) && !walks[i].complete) return NULL;
    if (air >= 0 && played == (1u << air)) return "air";
    if (air < 0 || !(played & (1u << air))) return ground >= 0 && (played & (1u << ground)) ? "ground" : "crouch";
    return NULL;
}



void move_catalog_stance_states(McStatePtrs *states, const McStanceWalk *walks, size_t nwalks)
{
    McStatePtrs out = *states;
    McStatePtrs have = {0}; /* {s.ref: s}: the value of a repeated ref is the last */
    for (size_t i = 0; i < out.n; i++) {
        bool found = false;
        for (size_t k = 0; k < have.n; k++) {
            if (have.v[k]->group == out.v[i]->group && have.v[k]->anim == out.v[i]->anim) {
                have.v[k] = out.v[i];
                found = true;
            }
        }
        if (!found) VEC_PUSH(&have, out.v[i]);
    }
    for (size_t w = 0; w < nwalks; w++) {
        const McStatePtrs *refs = &walks[w].states;
        for (size_t i = 0; i < refs->n; i++) {
            size_t pos = 0;
            McState *copy;
            if (states_get(&have, refs->v[i]->group, refs->v[i]->anim)) continue;
            for (size_t p = i; p-- > 0;) {
                McState *prev = states_get(&have, refs->v[p]->group, refs->v[p]->anim);
                if (prev) {
                    size_t j = 0;
                    while (j < out.n && out.v[j] != prev) j++;
                    if (j == out.n) util_die("_stance_states: a state of `have` is not in the list (StopIteration)");
                    pos = j + 1;
                    break;
                }
            }
            copy = move_catalog_state_copy(refs->v[i]);
            VEC_PUSH(&out, copy); /* grow, then move into place */
            memmove(&out.v[pos + 1], &out.v[pos], (out.n - 1 - pos) * sizeof *out.v);
            out.v[pos] = copy;
            VEC_PUSH(&have, copy);
        }
    }
    for (size_t k = 0; k < have.n; k++) {
        McState *st = have.v[k];
        const char *s = stance_rule(walks, nwalks, played_states(walks, nwalks, st->group, st->anim));
        if (s) set_str(&st->stance, s);
    }
    VEC_FREE(&have);
    *states = out;
}

/* ---- _overwritten_atck ---- */

static const char ATCK_LINE_RE[] = "^pl_w\\s*->\\s*atck_no\\s*=(?!=)[^;]*;$";
static const char ATCK_USE_RE[] = "[{}]|\\b(?:pl_char_set2?|ef_char_set2?|return|break|case|default|goto|else|if|for|while|switch|do)\\b|\\b(?:shl|pls)[0-9a-fA-F]{2}_[0-9a-fA-F]{2}\\w*_set\\s*\\(|\\]\\s*\\(|\\batck_no\\b";

static bool guards_equal(const CGuards *a, const CGuards *b)
{
    if (a->n != b->n) return false;
    for (size_t i = 0; i < a->n; i++)
        if (a->v[i].truth != b->v[i].truth || strcmp(a->v[i].cond, b->v[i].cond) != 0) return false;
    return true;
}

static McOverwrittenAtckFn overwritten_atck_override;
void move_catalog_set_overwritten_atck_override(McOverwrittenAtckFn fn) { overwritten_atck_override = fn; }

CLineSet move_catalog_overwritten_atck(const CFunc *fn, const StrMap *local)
{
    if (overwritten_atck_override) return overwritten_atck_override(fn, local);
    CLineSet out = {0};
    VEC(size_t) plain = {0}; /* indices into fn->lines */
    PyRe *line_re = pyre_cached(ATCK_LINE_RE, 0), *use_re = pyre_cached(ATCK_USE_RE, 0);
    PyRe *atck_re = pyre_cached("\\batck_no\\b", 0), *call_re = pyre_cached("\\b([A-Za-z_]\\w*)\\s*\\(", 0);
    for (size_t i = 0; i < fn->lines.n; i++) {
        char *t = util_py_strip(fn->lines.v[i].text);
        PyReMatch *m = pyre_match(line_re, t, 0, PYRE_END);
        if (m) {
            VEC_PUSH(&plain, i);
            pyre_match_free(m);
        }
        free(t);
    }
    for (size_t k = 0; k + 1 < plain.n; k++) {
        size_t i = plain.v[k], j = plain.v[k + 1];
        bool skip = false;
        const char *eq;
        for (size_t b = i + 1; b < j && !skip; b++) {
            PyReMatch *m = pyre_search(use_re, fn->lines.v[b].text, 0, PYRE_END);
            if (m) {
                skip = true;
                pyre_match_free(m);
            }
        }
        if (skip) continue;
        eq = strchr(fn->lines.v[j].text, '=');
        if (!eq) util_die("_overwritten_atck: no `=` in a matched line (IndexError)");
        {
            PyReMatch *m = pyre_search(atck_re, eq + 1, 0, PYRE_END);
            if (m) {
                pyre_match_free(m);
                continue; /* the later assignment reads the earlier value */
            }
        }
        for (size_t b = i + 1; b < j && !skip; b++) {
            PyReFindall fa = pyre_findall(call_re, fn->lines.v[b].text, 0, PYRE_END);
            for (size_t q = 0; q < fa.n && !skip; q++)
                if (smap_get(local, fa.v[q * (size_t)fa.width], NULL)) skip = true;
            pyre_findall_free(&fa);
        }
        if (skip) continue;
        {
            CGuards g1 = csrc_enclosing_guards(fn, fn->lines.v[i].line), g2 = csrc_enclosing_guards(fn, fn->lines.v[j].line);
            bool same = guards_equal(&g1, &g2);
            csrc_guards_free(&g1);
            csrc_guards_free(&g2);
            if (!same) continue;
        }
        csrc_lineset_add(&out, fn->lines.v[i].line);
    }
    VEC_FREE(&plain);
    return out;
}

/* ---- _stance_hits ---- */

static McStanceHitsFn stance_hits_override;
void move_catalog_set_stance_hits_override(McStanceHitsFn fn) { stance_hits_override = fn; }

void move_catalog_stance_hits(McHitPtrs *hits, const McStanceWalk *walks, size_t nwalks)
{
    if (stance_hits_override) {
        stance_hits_override(hits, walks, nwalks);
        return;
    }
    for (size_t w = 0; w < nwalks; w++) {
        for (size_t i = 0; i < walks[w].hits.n; i++) {
            const McHit *hi = walks[w].hits.v[i];
            if (!hits_get(hits, hi->atck_no)) {
                McHit *h = move_catalog_hit_new(hi->atck_no);
                for (size_t k = 0; k < hi->versions.n; k++) strlist_push(&h->versions, hi->versions.v[k]);
                h->effect = hi->effect;
                VEC_PUSH(hits, h);
            }
        }
    }
    for (size_t i = 0; i < hits->n; i++) {
        McHit *hi = hits->v[i];
        unsigned played = 0;
        const char *s;
        for (size_t w = 0; w < nwalks; w++) {
            const McHit *wh = hits_get(&walks[w].hits, hi->atck_no);
            if (wh && (hi->effect || !wh->effect)) played |= 1u << w;
        }
        s = stance_rule(walks, nwalks, played);
        if (s) set_str(&hi->stance, s);
    }
}

/* ---- _order_hits ---- */

static char *ascii_lower(const char *s)
{
    char *o = util_xstrdup(s);
    for (char *p = o; *p; p++)
        if (*p >= 'A' && *p <= 'Z') *p = (char)(*p - 'A' + 'a');
    return o;
}

static bool hit_is_alt(int64_t h, const McDefs *defs)
{
    const McDefRow *r = move_catalog_src_def_row(&defs->at_by_value, h);
    const char *sym = r ? r->sym : "", *cmt = r ? r->cmt : "";
    char *low;
    bool alt;
    if (strstr(sym, "_vc_")) return true;
    low = ascii_lower(cmt);
    alt = strstr(low, "variable counter") || strstr(low, "not 0");
    free(low);
    return alt;
}

McIntVec move_catalog_order_hits(const int64_t *hits, size_t n, const McDefs *defs)
{
    McIntVec uniq = {0}, primary = {0}, alts = {0}, out = {0};
    for (size_t i = 0; i < n; i++)
        if (!ints_has(&uniq, hits[i])) VEC_PUSH(&uniq, hits[i]);
    for (size_t i = 0; i < uniq.n; i++) {
        if (hit_is_alt(uniq.v[i], defs)) VEC_PUSH(&alts, uniq.v[i]);
        else VEC_PUSH(&primary, uniq.v[i]);
    }
    if (primary.n) VEC_PUSH(&out, primary.v[primary.n - 1]);
    for (size_t i = 0; i + 1 < primary.n; i++) VEC_PUSH(&out, primary.v[i]);
    for (size_t i = 0; i < alts.n; i++) VEC_PUSH(&out, alts.v[i]);
    VEC_FREE(&uniq);
    VEC_FREE(&primary);
    VEC_FREE(&alts);
    return out;
}

/* ---- _derive_move ---- */

static const char VC_BRANCH_RE[] = "\\bteam_type\\s*[!=]=\\s*3\\b|\\b3\\s*[!=]=\\s*pl_w\\s*->\\s*team_type\\b";
static const char STANCE_TEST_RE[] = "\\bpl_stance\\s*[!=]=\\s*STANCE_AIR\\b|\\bSTANCE_AIR\\s*[!=]=\\s*\\w+\\s*->\\s*pl_stance\\b";

typedef struct {
    char *name;
    CLineSet lines;
} DeadEnt;

typedef struct {
    char *func;
    int64_t line;
    char *text;
} Vercode;
typedef VEC(Vercode) VercodeVec;

typedef struct {
    const CEvent *ev;
    bool eff;
    const char *pref;
} TEv; /* one item of `tagged(c)`: (event, is_eff, prefix) */
typedef VEC(TEv) TEvVec;

typedef struct {
    const char *const *roots;
    size_t nroots;
    const McSrc *src;
    const McDefs *defs;
    const McVersion *versions;
    size_t nversions;
    const CVer *combos;
    size_t ncombos;
    McCollectOpts walk_kw; /* form_env, read_tables, sp_type, level_map */
    VEC(DeadEnt) dead;
    const McMove *move;
} Derive;

/* overwritten(name), cached in `dead`. */
static const CLineSet *overwritten(Derive *d, const char *name)
{
    DeadEnt e;
    const CFunc *fn;
    for (size_t i = 0; i < d->dead.n; i++)
        if (!strcmp(d->dead.v[i].name, name)) return &d->dead.v[i].lines;
    fn = csrc_func_get(&d->src->funcs, name);
    e.name = util_xstrdup(name);
    memset(&e.lines, 0, sizeof e.lines);
    if (fn) e.lines = move_catalog_overwritten_atck(fn, &d->src->funcs);
    VEC_PUSH(&d->dead, e);
    return &d->dead.v[d->dead.n - 1].lines;
}

static TEvVec tagged(const McCollected *c)
{
    TEvVec out = {0};
    for (size_t i = 0; i < c->events.n; i++) {
        TEv t;
        t.ev = &c->events.v[i];
        t.eff = false;
        t.pref = "";
        VEC_PUSH(&out, t);
    }
    for (size_t i = 0; i < c->effect_events.n; i++) {
        TEv t;
        t.ev = &c->effect_events.v[i].ev;
        t.eff = true;
        t.pref = c->effect_events.v[i].prefix;
        VEC_PUSH(&out, t);
    }
    return out;
}

typedef struct {
    const char *pref, *func;
    CVer ver;
    McIntVec vals;
} FnAtck;
typedef struct {
    const char *pref;
    CVer ver;
    int64_t val;
} Carried;

static bool same_ver(CVer a, CVer b)
{
    return a.level == b.level && a.pk == b.pk;
}

/* process(events, states, hit_infos, timers, vercode_lines): `timers` and `vercode` NULL are the Python's throwaway `{}`. */
static void process(Derive *d, const TEvVec *all, McStatePtrs *states, McHitPtrs *hit_infos, McTimerPtrs *timers, VercodeVec *vercode)
{
    TEvVec events = {0};
    VEC(FnAtck) fn_atcks = {0};
    VEC(Carried) carried = {0};
    for (size_t i = 0; i < all->n; i++) {
        const TEv *t = &all->v[i];
        if (!strcmp(t->ev->kind, "atck") && !t->eff && csrc_lineset_has(overwritten(d, t->ev->func), t->ev->line)) continue;
        VEC_PUSH(&events, *t);
    }
    for (size_t i = 0; i < events.n; i++) {
        const TEv *t = &events.v[i];
        FnAtck *f = NULL;
        if (strcmp(t->ev->kind, "atck") != 0) continue;
        for (size_t k = 0; k < fn_atcks.n; k++) {
            FnAtck *c = &fn_atcks.v[k];
            if (!strcmp(c->pref, t->pref) && !strcmp(c->func, t->ev->func) && same_ver(c->ver, t->ev->ver)) f = c;
        }
        if (!f) {
            FnAtck e;
            memset(&e, 0, sizeof e);
            e.pref = t->pref;
            e.func = t->ev->func;
            e.ver = t->ev->ver;
            VEC_PUSH(&fn_atcks, e);
            f = &fn_atcks.v[fn_atcks.n - 1];
        }
        VEC_PUSH(&f->vals, t->ev->value);
    }
    for (size_t i = 0; i < events.n; i++) {
        const TEv *t = &events.v[i];
        const CEvent *ev = t->ev;
        const char *vkey = move_catalog_version_key_for_combo(d->versions, d->nversions, ev->ver);
        if (!strcmp(ev->kind, "atck")) {
            McHit *hi;
            bool set = false;
            for (size_t k = 0; k < carried.n; k++) {
                if (!strcmp(carried.v[k].pref, t->pref) && same_ver(carried.v[k].ver, ev->ver)) {
                    carried.v[k].val = ev->value;
                    set = true;
                }
            }
            if (!set) {
                Carried c;
                c.pref = t->pref;
                c.ver = ev->ver;
                c.val = ev->value;
                VEC_PUSH(&carried, c);
            }
            hi = hits_get(hit_infos, ev->value);
            if (!hi) {
                hi = move_catalog_hit_new(ev->value);
                hi->effect = true;
                VEC_PUSH(hit_infos, hi);
            }
            move_catalog_strset_add(&hi->versions, vkey);
            if (!t->eff) hi->effect = false; /* also assigned by the fighter himself */
        } else if (!strcmp(ev->kind, "char") && ev->group >= 0) {
            McState *st;
            McIntVec own = {0};
            const char *obj = ev->obj ? ev->obj : "";
            if (strcmp(obj, "pl_w") && strcmp(obj, "ew") && strcmp(obj, "pw") && strcmp(obj, "w") && strcmp(obj, "") && !t->eff) continue;
            st = states_get(states, ev->group, ev->value);
            if (!st) {
                st = move_catalog_state_new(ev->group, ev->value);
                st->effect = t->eff;
                VEC_PUSH(states, st);
            }
            if (!move_catalog_strset_has(&st->funcs, ev->func)) strlist_push(&st->funcs, ev->func);
            if (ev->tag.n && !st->tags.n) {
                for (size_t k = 0; k < ev->tag.n; k++) {
                    CTag tg;
                    tg.name = util_xstrdup(ev->tag.v[k].name);
                    tg.value = ev->tag.v[k].value;
                    VEC_PUSH(&st->tags, tg);
                }
            }
            move_catalog_strset_add(&st->versions, vkey);
            for (size_t k = 0; k < fn_atcks.n; k++) {
                const FnAtck *c = &fn_atcks.v[k];
                if (!strcmp(c->pref, t->pref) && !strcmp(c->func, ev->func) && same_ver(c->ver, ev->ver))
                    for (size_t q = 0; q < c->vals.n; q++) VEC_PUSH(&own, c->vals.v[q]);
            }
            if (!own.n) {
                for (size_t k = 0; k < carried.n; k++)
                    if (!strcmp(carried.v[k].pref, t->pref) && same_ver(carried.v[k].ver, ev->ver)) VEC_PUSH(&own, carried.v[k].val);
            }
            if (own.n) {
                McIntVec ordered = move_catalog_order_hits(own.v, own.n, d->defs);
                McIntVec *cur = move_catalog_hitmap_setdefault(&st->hits, vkey);
                for (size_t q = 0; q < ordered.n; q++)
                    if (!ints_has(cur, ordered.v[q])) VEC_PUSH(cur, ordered.v[q]);
                VEC_FREE(&ordered);
            }
            VEC_FREE(&own);
        } else if (!strcmp(ev->kind, "timer")) {
            McTimer *tm = NULL;
            if (!timers) continue;
            for (size_t k = 0; k < timers->n; k++) {
                McTimer *c = timers->v[k];
                if (!strcmp(c->func, ev->func) && c->line == ev->line && !strcmp(c->field_name, ev->name)) tm = c;
            }
            if (!tm) {
                tm = move_catalog_timer_new(ev->func, ev->line, ev->name, ev->text);
                VEC_PUSH(timers, tm);
            }
            move_catalog_keyint_set(&tm->values, vkey, ev->value);
        } else if (!strcmp(ev->kind, "vercode") && !t->eff) {
            bool set = false;
            if (!vercode) continue;
            for (size_t k = 0; k < vercode->n; k++) {
                if (!strcmp(vercode->v[k].func, ev->func) && vercode->v[k].line == ev->line) {
                    set_str(&vercode->v[k].text, ev->text);
                    set = true;
                }
            }
            if (!set) {
                Vercode vc;
                vc.func = util_xstrdup(ev->func);
                vc.line = ev->line;
                vc.text = util_xstrdup(ev->text);
                VEC_PUSH(vercode, vc);
            }
        }
    }
    for (size_t k = 0; k < fn_atcks.n; k++) VEC_FREE(&fn_atcks.v[k].vals);
    VEC_FREE(&fn_atcks);
    VEC_FREE(&carried);
    VEC_FREE(&events);
}

static bool any_text_matches(const StrMap *texts, const char *pattern)
{
    size_t it = 0;
    const char *k;
    SmapVal v;
    while (smap_next(texts, &it, &k, &v))
        if (csrc_re_search(pattern, 0, v.p)) return true;
    return false;
}

static bool unread_has(const McCollected *c, const CUnread *u)
{
    for (size_t i = 0; i < c->unread_chars.n; i++)
        if (c->unread_chars.v[i].line == u->line && !strcmp(c->unread_chars.v[i].func, u->func)) return true;
    return false;
}

/* `a - b` is empty. */
static bool lineset_minus_empty(const CLineSet *a, const CLineSet *b)
{
    for (size_t i = 0; i < a->n; i++)
        if (!csrc_lineset_has(b, a->v[i])) return false;
    return true;
}

/* stance_walks(c, standard): the walks into the empty *out (no item when the move's code tells no stance apart). */
static bool stance_walks(Derive *d, const McCollected *c, bool standard, McStanceWalks *out, const char **err)
{
    StrList own_texts = {0};
    McOptMap starts = {0};
    bool differ, any_switch = false, crouch = false, test = false;
    int64_t g = 0, a = 0;
    bool hg, ha;
    static const char *const stances[3] = {"ground", "air", "crouch"};
    size_t nst;
    for (size_t i = 0; i < c->funcs_seen.n; i++) {
        const CFunc *f = csrc_func_get(&d->src->funcs, c->funcs_seen.v[i]);
        if (f) {
            char *t = csrc_func_text(f);
            strlist_push(&own_texts, t);
            free(t);
        }
    }
    if (move_catalog_routine_2_fixed((const char *const *)own_texts.v, own_texts.n, d->defs))
        for (size_t i = 0; i < d->move->start_routine_2.n; i++)
            move_catalog_optmap_set(&starts, d->move->start_routine_2.v[i].key, d->move->start_routine_2.v[i].has, d->move->start_routine_2.v[i].val);
    for (size_t i = 0; i < own_texts.n; i++) {
        if (csrc_re_search("\\bswitch\\s*\\(\\s*pl_w\\s*->\\s*pl_stance\\s*\\)", 0, own_texts.v[i])) {
            any_switch = true;
            if (csrc_re_search("\\bcase\\s+STANCE_CROUCH\\b", 0, own_texts.v[i])) crouch = true;
        }
    }
    hg = move_catalog_optmap_get(&starts, "ground", &g);
    ha = move_catalog_optmap_get(&starts, "air", &a);
    differ = hg && ha && g != a;
    test = any_text_matches(&c->texts, STANCE_TEST_RE);
    strlist_free(&own_texts);
    if (!(test || any_switch || differ)) {
        move_catalog_optmap_free(&starts);
        return true;
    }
    nst = crouch ? 3 : 2;
    for (size_t s = 0; s < nst; s++) {
        McStanceWalk w;
        int64_t seed;
        bool has_seed = move_catalog_optmap_get(&starts, s == 1 ? "air" : "ground", &seed);
        StrMap start;
        CLineSet more = {0};
        McCollected sc;
        TEvVec tev;
        bool ok = true;
        smap_init(&start);
        if (has_seed) smap_set(&start, "routine_2", smap_val_i(seed));
        move_catalog_collected_init(&sc);
        for (int round = 0; round < 4; round++) {
            McCollectOpts o = d->walk_kw;
            o.stance = stances[s];
            o.start = has_seed ? &start : NULL;
            o.more_idx = &more;
            o.standard = standard;
            move_catalog_collected_free(&sc);
            move_catalog_collected_init(&sc);
            if (!move_catalog_dfs_collect(d->roots, d->nroots, d->src, d->defs, d->combos, d->ncombos, &o, &sc, err)) {
                ok = false;
                break;
            }
            if (lineset_minus_empty(&sc.missing_idx, &more)) break;
            csrc_lineset_union(&more, &sc.missing_idx);
        }
        smap_free(&start);
        if (!ok) {
            move_catalog_collected_free(&sc);
            VEC_FREE(&more);
            move_catalog_optmap_free(&starts);
            return false;
        }
        memset(&w, 0, sizeof w);
        w.stance = stances[s];
        tev = tagged(&sc);
        process(d, &tev, &w.states, &w.hits, NULL, NULL);
        VEC_FREE(&tev);
        w.complete = true;
        for (size_t i = 0; i < sc.unread_chars.n && w.complete; i++)
            if (!unread_has(c, &sc.unread_chars.v[i])) w.complete = false;
        if (sc.open_dispatch) w.complete = false;
        if (!lineset_minus_empty(&sc.missing_idx, &more)) w.complete = false;
        VEC_PUSH(out, w);
        move_catalog_collected_free(&sc);
        VEC_FREE(&more);
    }
    move_catalog_optmap_free(&starts);
    return true;
}

/* "\n".join(texts.values()) */
static void join_texts(StrBuf *sb, const StrMap *texts)
{
    size_t it = 0, idx = 0;
    const char *k;
    SmapVal v;
    while (smap_next(texts, &it, &k, &v)) {
        if (idx++) sb_putc(sb, '\n');
        sb_puts(sb, v.p);
    }
}

static bool combos_equal(const CVer *a, size_t na, const CVer *b, size_t nb)
{
    if (na != nb) return false;
    for (size_t i = 0; i < na; i++)
        if (!same_ver(a[i], b[i])) return false;
    return true;
}

static const char *path_name(const char *path)
{
    const char *s = strrchr(path, '/'), *b = strrchr(path, '\\');
    if (b && (!s || b > s)) s = b;
    return s ? s + 1 : path;
}

/* key (h.variable_counter or h.vc_only, h.effect) of move.hits.sort */
static int hit_sort_key(const McHit *h)
{
    return ((h->variable_counter || h->vc_only) ? 2 : 0) + (h->effect ? 1 : 0);
}

static int timer_cmp(const McTimer *a, const McTimer *b)
{
    if (a->line != b->line) return a->line < b->line ? -1 : 1;
    return strcmp(a->field_name, b->field_name);
}

static void free_derive(Derive *d)
{
    for (size_t i = 0; i < d->dead.n; i++) {
        free(d->dead.v[i].name);
        VEC_FREE(&d->dead.v[i].lines);
    }
    VEC_FREE(&d->dead);
}

bool move_catalog_derive_move(const char *key, const char *const *roots, size_t nroots, const McSrc *src, const McDefs *defs, const int64_t *sp_types,
                              size_t ntypes, const McCommand *command, const StrMap *form_env, McMove **out, const char **err)
{
    CVer probe[4];
    size_t nprobe = 0;
    int pkv[2], npk = 0;
    bool has_type = false;
    int64_t sp_type = 0;
    McLevelMap level_map;
    Derive d;
    McCollected texts_probe, col2;
    const McCollected *col;
    bool uses_level, uses_pk, have_col2 = false;
    McVersionSet vs;
    McMove *move;
    McStatePtrs states = {0}, vc_states = {0};
    McHitPtrs hit_infos = {0};
    McTimerPtrs timers = {0};
    VercodeVec vercode = {0};
    McStanceWalks by_stance = {0};
    TEvVec tev;
    const char *dummy = NULL;
    if (!err) err = &dummy;
    *out = NULL;

    if (command->pks & 1u) pkv[npk++] = 0;
    if (command->pks & 2u) pkv[npk++] = 1;
    if (!npk) {
        pkv[0] = 0;
        pkv[1] = 1;
        npk = 2;
    }
    for (int lv = 0; lv < 2; lv++)
        for (int k = 0; k < npk; k++) {
            probe[nprobe].level = lv;
            probe[nprobe].pk = pkv[k];
            nprobe++;
        }
    if (!move_catalog_entry_type_and_levels(src, defs, sp_types, ntypes, &has_type, &sp_type, &level_map, err)) return false;

    memset(&d, 0, sizeof d);
    d.roots = roots;
    d.nroots = nroots;
    d.src = src;
    d.defs = defs;
    move_catalog_collect_opts_init(&d.walk_kw);
    d.walk_kw.form_env = form_env;
    d.walk_kw.read_tables = !level_map.is_none;
    d.walk_kw.has_sp_type = has_type;
    d.walk_kw.sp_type = sp_type;
    d.walk_kw.level_map = level_map.map.n ? level_map.map.v : NULL;
    d.walk_kw.nlevel_map = level_map.map.n;

    move_catalog_collected_init(&texts_probe);
    if (!move_catalog_dfs_collect(roots, nroots, src, defs, probe, nprobe, &d.walk_kw, &texts_probe, err)) {
        move_catalog_collected_free(&texts_probe);
        move_catalog_level_map_free(&level_map);
        return false;
    }
    {
        StrBuf all;
        sb_init(&all);
        join_texts(&all, &texts_probe.texts);
        join_texts(&all, &texts_probe.texts); /* `"\n".join(texts) + "\n".join(texts)`: no separator between the two */
        uses_level = strstr(all.s, "atck_level") != NULL;
        uses_pk = strstr(all.s, "atck_pk") != NULL;
        sb_free(&all);
    }
    vs = move_catalog_version_set(uses_level, uses_pk, command->pks);
    d.versions = vs.versions.v;
    d.nversions = vs.versions.n;
    d.combos = vs.combos.v;
    d.ncombos = vs.combos.n;
    if (combos_equal(vs.combos.v, vs.combos.n, probe, nprobe)) {
        col = &texts_probe;
    } else {
        move_catalog_collected_init(&col2);
        have_col2 = true;
        if (!move_catalog_dfs_collect(roots, nroots, src, defs, vs.combos.v, vs.combos.n, &d.walk_kw, &col2, err)) {
            move_catalog_collected_free(&col2);
            move_catalog_collected_free(&texts_probe);
            move_catalog_version_set_free(&vs);
            move_catalog_level_map_free(&level_map);
            return false;
        }
        col = &col2;
    }

    move = move_catalog_move_new(key, "");
    set_str(&move->command, command->notation);
    for (size_t i = 0; i < ntypes; i++) VEC_PUSH(&move->sp_types, sp_types[i]);
    move->versions = vs.versions; /* the move owns them now; d.versions still points at them */
    memset(&vs.versions, 0, sizeof vs.versions);
    set_str(&move->kind, command->is_hyper ? "Hyper" : "Special");
    for (size_t i = 0; i < col->funcs_seen.n; i++) strlist_push(&move->funcs_seen, col->funcs_seen.v[i]);
    if (level_map.map.n) {
        for (size_t i = 0; i < move->versions.n; i++) {
            const McVersion *v = &move->versions.v[i];
            McIntVec levels = {0};
            for (size_t k = 0; k < v->combos.n; k++) {
                int64_t lv = v->combos.v[k].level;
                for (size_t q = 0; q < level_map.map.n; q++)
                    if (same_ver(level_map.map.v[q].ver, v->combos.v[k])) lv = level_map.map.v[q].level;
                if (!ints_has(&levels, lv)) VEC_PUSH(&levels, lv);
            }
            if (levels.n == 1) move_catalog_keyint_set(&move->version_levels, v->key, levels.v[0]);
            VEC_FREE(&levels);
        }
    }
    move->hit_from_mark = any_text_matches(&col->texts, "\\batck_no\\s*=\\s*pl_w\\s*->\\s*cg_flag1\\s*;");
    move->super_freeze = any_text_matches(&col->texts, "\\bpl_hyper_(?:start|flash)\\s*\\(") && !any_text_matches(&col->texts, "\\bpl_catch_ck\\s*\\(");

    tev = tagged(col);
    process(&d, &tev, &states, &hit_infos, &timers, &vercode);
    VEC_FREE(&tev);
    move->start_routine_2 = move_catalog_start_routine_2(src, defs, sp_types, ntypes);
    d.move = move;

    if (!stance_walks(&d, col, true, &by_stance, err)) goto fail;
    if (by_stance.n) move_catalog_stance_hits(&hit_infos, by_stance.v, by_stance.n);
    if (any_text_matches(&col->texts, VC_BRANCH_RE)) {
        McCollected vcol;
        McCollectOpts o = d.walk_kw;
        McStatePtrs vstates = {0};
        McHitPtrs vhits = {0};
        McStanceWalks v_by = {0};
        o.standard = false;
        move_catalog_collected_init(&vcol);
        if (!move_catalog_dfs_collect(roots, nroots, src, defs, d.combos, d.ncombos, &o, &vcol, err)) {
            move_catalog_collected_free(&vcol);
            goto fail;
        }
        tev = tagged(&vcol);
        process(&d, &tev, &vstates, &vhits, NULL, NULL);
        VEC_FREE(&tev);
        if (!stance_walks(&d, &vcol, false, &v_by, err)) {
            move_catalog_collected_free(&vcol);
            states_free(&vstates);
            hits_free(&vhits);
            move_catalog_stance_walks_free(&v_by);
            goto fail;
        }
        move_catalog_collected_free(&vcol);
        if (v_by.n) move_catalog_stance_hits(&vhits, v_by.v, v_by.n);
        for (size_t i = 0; i < vhits.n; i++) {
            McHit *hi = vhits.v[i];
            if (!hits_get(&hit_infos, hi->atck_no)) {
                hi->vc_only = true;
                VEC_PUSH(&hit_infos, hi);
            } else {
                move_catalog_hit_free(hi);
            }
        }
        VEC_FREE(&vhits);
        vc_states = vstates;
        if (v_by.n) move_catalog_stance_states(&vc_states, v_by.v, v_by.n);
        move_catalog_stance_walks_free(&v_by);
    }
    for (size_t i = 0; i < hit_infos.n; i++) {
        McHit *hi = hit_infos.v[i];
        const McDefRow *r = move_catalog_src_def_row(&defs->at_by_value, hi->atck_no);
        char *low;
        set_str(&hi->sym, r ? r->sym : "");
        set_str(&hi->note, r ? r->cmt : "");
        low = ascii_lower(hi->note);
        hi->variable_counter = strstr(hi->sym, "_vc_") || strstr(low, "variable counter");
        free(low);
        VEC_PUSH(&move->hits, hi);
    }
    VEC_FREE(&hit_infos);
    /* primary hit first: a stable sort on (variable_counter or vc_only, effect) */
    for (size_t i = 1; i < move->hits.n; i++) {
        McHit *h = move->hits.v[i];
        size_t j = i;
        while (j > 0 && hit_sort_key(move->hits.v[j - 1]) > hit_sort_key(h)) {
            move->hits.v[j] = move->hits.v[j - 1];
            j--;
        }
        move->hits.v[j] = h;
    }
    move->states = states;
    memset(&states, 0, sizeof states);
    if (by_stance.n) move_catalog_stance_states(&move->states, by_stance.v, by_stance.n);
    move_catalog_add_vc_states(&move->states, &vc_states);
    /* sorted(timers.values(), key=lambda t: (t.line, t.field_name)), stable */
    for (size_t i = 0; i < timers.n; i++) {
        McTimer *t = timers.v[i];
        size_t j = move->timers.n;
        VEC_PUSH(&move->timers, t);
        while (j > 0 && timer_cmp(move->timers.v[j - 1], t) > 0) {
            move->timers.v[j] = move->timers.v[j - 1];
            j--;
        }
        move->timers.v[j] = t;
    }
    VEC_FREE(&timers);
    if (vercode.n) {
        VEC(const Vercode *) order = {0};
        for (size_t i = 0; i < vercode.n; i++) {
            size_t j = order.n;
            VEC_PUSH(&order, &vercode.v[i]);
            while (j > 0 && order.v[j - 1]->line > vercode.v[i].line) {
                order.v[j] = order.v[j - 1];
                j--;
            }
            order.v[j] = &vercode.v[i];
        }
        for (size_t i = 0; i < order.n && i < 4; i++) {
            char *s1 = util_py_strip(order.v[i]->text);
            char *s2 = util_py_rstrip_chars(s1, ";");
            char *s3 = util_py_strip(s2);
            StrBuf sb;
            sb_init(&sb);
            sb_printf(&sb, "Light/Heavy (or Punch/Kick) also change behavior in code, e.g. %s:%lld `%s`", path_name(src->path),
                      (long long)order.v[i]->line, s3);
            strlist_push(&move->notes, sb.s);
            sb_free(&sb);
            free(s1);
            free(s2);
            free(s3);
        }
        VEC_FREE(&order);
    }
    for (size_t i = 0; i < vercode.n; i++) {
        free(vercode.v[i].func);
        free(vercode.v[i].text);
    }
    VEC_FREE(&vercode);
    move_catalog_stance_walks_free(&by_stance);
    if (have_col2) move_catalog_collected_free(&col2);
    move_catalog_collected_free(&texts_probe);
    move_catalog_version_set_free(&vs);
    move_catalog_level_map_free(&level_map);
    free_derive(&d);
    *out = move;
    return true;

fail:
    states_free(&states);
    states_free(&vc_states);
    hits_free(&hit_infos);
    for (size_t i = 0; i < timers.n; i++) move_catalog_timer_free(timers.v[i]);
    VEC_FREE(&timers);
    for (size_t i = 0; i < vercode.n; i++) {
        free(vercode.v[i].func);
        free(vercode.v[i].text);
    }
    VEC_FREE(&vercode);
    move_catalog_stance_walks_free(&by_stance);
    if (have_col2) move_catalog_collected_free(&col2);
    move_catalog_collected_free(&texts_probe);
    move_catalog_version_set_free(&vs);
    move_catalog_level_map_free(&level_map);
    free_derive(&d);
    move_catalog_move_free(move);
    return false;
}
