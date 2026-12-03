/* state_groups_branch.c: the Ground and Air branches of a move entry. See state_groups.h. New C, no Python behind it. */
#include "state_groups.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "constants.h"
#include "csrc.h"
#include "pyre.h"

#define CHAR_SET_RE "\\bpl_char_set\\s*\\(\\s*pl_w\\s*,\\s*(\\w+)\\s*,\\s*(\\d+)\\s*\\)"

static bool in_list(const StrList *l, const char *s)
{
    for (size_t i = 0; i < l->n; i++)
        if (!strcmp(l->v[i], s)) return true;
    return false;
}

static int64_t list_index(const StrList *l, const char *s)
{
    for (size_t i = 0; i < l->n; i++)
        if (!strcmp(l->v[i], s)) return (int64_t)i;
    return -1;
}

static char *func_text(const StrMap *funcs, const char *name)
{
    const CFunc *f = funcs ? csrc_func_get(funcs, name) : NULL;
    return f ? csrc_func_text(f) : NULL;
}

/* The identifiers of `text` in order, each once. */
static StrList identifiers(const char *text)
{
    StrList out = {0};
    for (const char *p = text; *p;) {
        if (isalpha((unsigned char)*p) || *p == '_') {
            const char *s = p;
            while (isalnum((unsigned char)*p) || *p == '_') p++;
            if (s > text && (isalnum((unsigned char)s[-1]) || s[-1] == '_' || s[-1] == '.')) continue;
            char *w = util_xstrndup(s, (size_t)(p - s));
            if (!in_list(&out, w)) strlist_push(&out, w);
            free(w);
        } else if (isdigit((unsigned char)*p)) {
            while (isalnum((unsigned char)*p) || *p == '_') p++;
        } else {
            p++;
        }
    }
    return out;
}

/* Depth-first from `name` over the routines of the move (`seen`) the text names, `stop` left out. */
static void reach(const StrMap *funcs, const StrList *seen, const StrList *stop, const char *name, StrList *out)
{
    if (in_list(out, name) || in_list(stop, name) || !in_list(seen, name)) return;
    char *text = func_text(funcs, name);
    if (!text) return;
    strlist_push(out, name);
    StrList ids = identifiers(text);
    free(text);
    for (size_t i = 0; i < ids.n; i++) reach(funcs, seen, stop, ids.v[i], out);
    strlist_free(&ids);
}

/* Whether `{ g, a }` names a ground and an air version: `{ X, jX }` (sp_illusion), or a stem with a ground suffix and the
 * same stem with `_air` (`{ bomb_ground, bomb_air }`, `{ plasma_gnd, plasma_air }`, `{ strike_stand, strike_air }`). */
static bool ground_air_names(const char *g, const char *a)
{
    if (a[0] == 'j' && !strcmp(a + 1, g)) return true;
    size_t al = strlen(a);
    if (al <= 4 || strcmp(a + al - 4, "_air")) return false;
    size_t stem = al - 4;
    if (strncmp(g, a, stem)) return false;
    const char *suf = g + stem;
    return !strcmp(suf, "_ground") || !strcmp(suf, "_gnd") || !strcmp(suf, "_stand");
}

/* The brace lists `{ X, jX }` (or `{ X_ground, X_air }`, see ground_air_names) of `text` whose two routines are functions
 * of the source. */
static void find_pairs(const char *text, const StrMap *funcs, StrList *roots)
{
    for (const char *p = strchr(text, '{'); p; p = strchr(p + 1, '{')) {
        const char *q = p + 1;
        StrList words = {0};
        bool ok = true;
        while (ok && *q && *q != '}') {
            while (isspace((unsigned char)*q)) q++;
            if (*q == '}' && words.n) break; /* a trailing comma */
            const char *s = q;
            while (isalnum((unsigned char)*q) || *q == '_') q++;
            if (q == s) {
                ok = false;
                break;
            }
            strlist_push_n(&words, s, (size_t)(q - s));
            while (isspace((unsigned char)*q)) q++;
            if (*q == ',') q++;
            else if (*q != '}') ok = false;
        }
        if (ok && *q == '}' && words.n == 2 && ground_air_names(words.v[0], words.v[1]) &&
            csrc_func_get(funcs, words.v[0]) && csrc_func_get(funcs, words.v[1]) && !in_list(roots, words.v[0])) {
            strlist_push(roots, words.v[0]);
            strlist_push(roots, words.v[1]);
        }
        strlist_free(&words);
    }
}

SgArms state_groups_move_arms(const McMove *m, const StrMap *funcs)
{
    SgArms a = {0};
    if (!m || !funcs) return a;
    for (size_t i = 0; i < m->funcs_seen.n; i++) {
        if (list_index(&m->funcs_seen, m->funcs_seen.v[i]) != (int64_t)i) continue; /* read once */
        char *text = func_text(funcs, m->funcs_seen.v[i]);
        if (text) find_pairs(text, funcs, &a.roots);
        free(text);
    }
    if (!a.roots.n) return a;
    StrList ground_roots = {0}, air_roots = {0};
    for (size_t i = 0; i + 1 < a.roots.n; i += 2) {
        strlist_push(&ground_roots, a.roots.v[i]);
        strlist_push(&air_roots, a.roots.v[i + 1]);
    }
    for (size_t i = 0; i < ground_roots.n; i++) {
        StrList stop = {0}; /* the other version's roots; a root reaches itself */
        for (size_t k = 0; k < air_roots.n; k++) strlist_push(&stop, air_roots.v[k]);
        reach(funcs, &m->funcs_seen, &stop, ground_roots.v[i], &a.ground);
        strlist_free(&stop);
    }
    for (size_t i = 0; i < air_roots.n; i++) reach(funcs, &m->funcs_seen, &ground_roots, air_roots.v[i], &a.air);
    strlist_free(&ground_roots);
    strlist_free(&air_roots);
    return a;
}

void state_groups_arms_free(SgArms *a)
{
    strlist_free(&a->ground);
    strlist_free(&a->air);
    strlist_free(&a->roots);
}

static const McState *move_state(const McMove *m, int64_t g, int64_t a)
{
    for (size_t i = 0; m && i < m->states.n; i++)
        if (m->states.v[i]->group == g && m->states.v[i]->anim == a) return m->states.v[i];
    return NULL;
}

static unsigned stance_bits(const char *stance)
{
    if (!stance) return 0;
    if (!strcmp(stance, "air")) return SG_BRANCH_AIR;
    if (!strcmp(stance, "ground") || !strcmp(stance, "crouch")) return SG_BRANCH_GROUND;
    return 0;
}

unsigned state_groups_item_stance(const SgItem *it, const McMove *m, const SgArms *arms)
{
    const McState *st = move_state(m, it->ref[0], it->ref[1]);
    unsigned bits = st ? stance_bits(st->stance) : 0;
    if (bits || !arms) return bits;
    for (size_t i = 0; i < it->funcs.n; i++) {
        bool g = in_list(&arms->ground, it->funcs.v[i]), a = in_list(&arms->air, it->funcs.v[i]);
        if (g) bits |= SG_BRANCH_GROUND;
        if (a) bits |= SG_BRANCH_AIR;
    }
    return bits;
}

static int64_t group_of_sym(const char *sym)
{
    for (size_t i = 0; i < CONSTANTS_N_ANIM_GROUPS; i++)
        if (!strcmp(constants_anim_groups[i].name, sym)) return constants_anim_groups[i].id;
    return -1;
}

SgRefVec state_groups_routine_states(const StrList *fns, const StrMap *funcs)
{
    SgRefVec out = {0};
    for (size_t i = 0; fns && i < fns->n; i++) {
        char *text = func_text(funcs, fns->v[i]);
        if (!text) continue;
        PyReIter *iter = pyre_finditer(pyre_cached(CHAR_SET_RE, 0), text, 0, PYRE_END);
        PyReMatch *mt;
        while ((mt = pyre_iter_next(iter)) != NULL) {
            char *sym = pyre_m_group(mt, 1), *num = pyre_m_group(mt, 2);
            int64_t g = group_of_sym(sym), a = strtoll(num, NULL, 10);
            bool dup = false;
            for (size_t k = 0; k < out.n && !dup; k++) dup = out.v[k].group == g && out.v[k].anim == a;
            if (g >= 0 && !dup) {
                SgRef r = {g, a};
                VEC_PUSH(&out, r);
            }
            free(sym);
            free(num);
            pyre_match_free(mt);
        }
        pyre_iter_free(iter);
        free(text);
    }
    return out;
}

/* ---- the split ---- */

typedef struct {
    SgItem *it;
    int64_t rank, offset, index;
} Ranked;

/* Where `fn` sets the state of `it` (the offset of its pl_char_set), or a large number. */
static int64_t set_offset(const StrMap *funcs, const char *fn, const SgItem *it)
{
    char *text = func_text(funcs, fn);
    int64_t at = INT64_MAX / 2;
    if (!text) return at;
    PyReIter *iter = pyre_finditer(pyre_cached(CHAR_SET_RE, 0), text, 0, PYRE_END);
    PyReMatch *mt;
    while ((mt = pyre_iter_next(iter)) != NULL) {
        char *sym = pyre_m_group(mt, 1), *num = pyre_m_group(mt, 2);
        if (at == INT64_MAX / 2 && group_of_sym(sym) == it->ref[0] && strtoll(num, NULL, 10) == it->ref[1])
            at = (int64_t)pyre_m_start(mt, 0);
        free(sym);
        free(num);
        pyre_match_free(mt);
    }
    pyre_iter_free(iter);
    free(text);
    return at;
}

static int ranked_cmp(const void *pa, const void *pb, void *ctx)
{
    (void)ctx;
    const Ranked *a = pa, *b = pb;
    if (a->rank != b->rank) return a->rank < b->rank ? -1 : 1;
    if (a->offset != b->offset) return a->offset < b->offset ? -1 : 1;
    return a->index < b->index ? -1 : a->index > b->index;
}

/* The branch item of `e` for `bit`, its members the strip items of that branch in play order. */
static SgItem *branch_item(SgEntry *e, unsigned bit, const SgArms *arms, const StrMap *funcs)
{
    bool air = bit == SG_BRANCH_AIR;
    SgItem *b = state_groups_item_new("branch", (int64_t)bit, 0, air ? "Air" : "Ground", air ? "air version" : "ground version",
                                      "code", NULL, false, "");
    free(b->key);
    b->key = util_xstrdup(air ? "air" : "ground");
    b->branch = bit;
    const StrList *order = air ? &arms->air : &arms->ground;
    Ranked *rs = util_xcalloc(e->items.n ? e->items.n : 1, sizeof *rs);
    void **ptrs = util_xcalloc(e->items.n ? e->items.n : 1, sizeof *ptrs);
    size_t n = 0;
    for (size_t i = 0; i < e->items.n; i++) {
        SgItem *it = e->items.v[i];
        if (!state_groups_item_in_strip(e, it) || !(it->branch & bit)) continue;
        Ranked r = {it, INT64_MAX / 2, INT64_MAX / 2, (int64_t)i};
        for (size_t k = 0; order->n && k < it->funcs.n; k++) {
            int64_t at = list_index(order, it->funcs.v[k]);
            if (at >= 0 && at < r.rank) {
                r.rank = at;
                r.offset = set_offset(funcs, it->funcs.v[k], it);
            }
        }
        if (!order->n) r.rank = r.offset = 0; /* no routines to go by: the entry's order */
        rs[n] = r;
        ptrs[n] = &rs[n];
        n++;
    }
    state_groups_stable_sort(ptrs, n, ranked_cmp, NULL);
    b->members = util_xcalloc(n ? n : 1, sizeof *b->members);
    for (size_t i = 0; i < n; i++) b->members[i] = ((Ranked *)ptrs[i])->it;
    b->n_members = n;
    free(ptrs);
    free(rs);
    return b;
}

static const McMove *catalog_move(const McCatalog *cat, const char *entry_key)
{
    for (size_t i = 0; cat && i < cat->moves.n; i++) {
        const McMove *m = cat->moves.v[i];
        size_t kl = strlen(m->key);
        const char *form = m->form ? m->form : "";
        if (!strncmp(entry_key, m->key, kl) && entry_key[kl] == '@' && !strcmp(entry_key + kl + 1, form)) return m;
    }
    return NULL;
}

static void split_entry(SgEntry *e, const McMove *m, const StrMap *funcs)
{
    SgArms arms = state_groups_move_arms(m, funcs);
    bool ground = false, air = false;
    unsigned *bits = util_xcalloc(e->items.n ? e->items.n : 1, sizeof *bits);
    for (size_t i = 0; i < e->items.n; i++) {
        const SgItem *it = e->items.v[i];
        if (strcmp(it->kind, "anim")) continue;
        bits[i] = state_groups_item_stance(it, m, &arms);
        if (!state_groups_item_in_strip(e, it)) continue;
        ground = ground || bits[i] == SG_BRANCH_GROUND;
        /* a state of the common groups below Char_Special (21), such as the jump fall 01:09 a ground move ends in when it
         * leaves the ground (Rogue's Power Drain), is no air version by itself */
        air = air || (bits[i] == SG_BRANCH_AIR && it->ref[0] >= 21);
    }
    if (ground && air) {
        size_t at = 0;
        for (size_t i = 0; i < e->items.n; i++) {
            SgItem *it = e->items.v[i];
            if (!strcmp(it->kind, "ver")) at = i + 1;
            if (!strcmp(it->kind, "anim")) it->branch = bits[i] ? bits[i] : SG_BRANCH_GROUND | SG_BRANCH_AIR;
            if (!strcmp(it->kind, "hit"))
                for (size_t k = 0; k < m->hits.n && !it->branch; k++)
                    if (m->hits.v[k]->atck_no == it->ref[0]) it->branch = stance_bits(m->hits.v[k]->stance);
        }
        SgItem *g = branch_item(e, SG_BRANCH_GROUND, &arms, funcs), *a = branch_item(e, SG_BRANCH_AIR, &arms, funcs);
        VEC_PUSH(&e->items, NULL);
        VEC_PUSH(&e->items, NULL);
        memmove(&e->items.v[at + 2], &e->items.v[at], (e->items.n - at - 2) * sizeof *e->items.v);
        e->items.v[at] = g;
        e->items.v[at + 1] = a;
    }
    free(bits);
    state_groups_arms_free(&arms);
}

void state_groups_split_branches(SgTree *t, const McCatalog *cat, const StrMap *funcs)
{
    for (size_t f = 0; t && f < t->folders.n; f++)
        for (size_t i = 0; i < t->folders.v[f]->entries.n; i++) {
            SgEntry *e = t->folders.v[f]->entries.v[i];
            if (strcmp(e->kind, "move") || state_groups_entry_split(e)) continue;
            const McMove *m = catalog_move(cat, e->key);
            if (m) split_entry(e, m, funcs);
        }
}
