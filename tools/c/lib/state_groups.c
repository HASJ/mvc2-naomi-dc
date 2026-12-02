/* state_groups.c: state_groups.py above `_Builder`: the tables, `ternary_links`, the dropdown rows (`group_actions` and its helpers),
 * the name table, the raw names, the tree's data model (Item, Entry, Folder, MoveTree), `editor_key`, `model_actions`,
 * `last_hit_row` and `_same_table_as_lower`. See state_groups.h. */
#include "state_groups.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "constants.h"
#include "csrc.h"
#include "move_catalog_src.h"

/* The non-ASCII characters of the Python's texts, as UTF-8. */
#define MIDDOT "\xc2\xb7"     /* U+00B7 */
#define TRIANGLE "\xe2\x96\xbc" /* U+25BC */

/* ---- sets, the stable sort and the ref index ---- */

static int ref_cmp(int64_t g1, int64_t a1, int64_t g2, int64_t a2)
{
    if (g1 != g2) return g1 < g2 ? -1 : 1;
    if (a1 != a2) return a1 < a2 ? -1 : 1;
    return 0;
}

static size_t refset_pos(const SgRefVec *set, int64_t group, int64_t anim, bool *found)
{
    size_t lo = 0, hi = set->n;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int c = ref_cmp(set->v[mid].group, set->v[mid].anim, group, anim);
        if (c == 0) {
            *found = true;
            return mid;
        }
        if (c < 0) lo = mid + 1;
        else hi = mid;
    }
    *found = false;
    return lo;
}

void state_groups_refset_add(SgRefVec *set, int64_t group, int64_t anim)
{
    bool found;
    size_t pos = refset_pos(set, group, anim, &found);
    SgRef r = {group, anim};
    if (found) return;
    VEC_PUSH(set, r);
    memmove(&set->v[pos + 1], &set->v[pos], (set->n - 1 - pos) * sizeof *set->v);
    set->v[pos] = r;
}

bool state_groups_refset_has(const SgRefVec *set, int64_t group, int64_t anim)
{
    bool found;
    refset_pos(set, group, anim, &found);
    return found;
}

static size_t intset_pos(const McIntVec *set, int64_t v, bool *found)
{
    size_t lo = 0, hi = set->n;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (set->v[mid] == v) {
            *found = true;
            return mid;
        }
        if (set->v[mid] < v) lo = mid + 1;
        else hi = mid;
    }
    *found = false;
    return lo;
}

void state_groups_intset_add(McIntVec *set, int64_t v)
{
    bool found;
    size_t pos = intset_pos(set, v, &found);
    if (found) return;
    VEC_PUSH(set, v);
    memmove(&set->v[pos + 1], &set->v[pos], (set->n - 1 - pos) * sizeof *set->v);
    set->v[pos] = v;
}

bool state_groups_intset_has(const McIntVec *set, int64_t v)
{
    bool found;
    intset_pos(set, v, &found);
    return found;
}

static void merge_sort(void **v, void **tmp, size_t n, SgCmp cmp, void *ctx)
{
    size_t mid = n / 2, i = 0, j = mid, k = 0;
    if (n < 2) return;
    merge_sort(v, tmp, mid, cmp, ctx);
    merge_sort(v + mid, tmp, n - mid, cmp, ctx);
    while (i < mid && j < n) {
        if (cmp(v[j], v[i], ctx) < 0) tmp[k++] = v[j++];
        else tmp[k++] = v[i++];
    }
    while (i < mid) tmp[k++] = v[i++];
    while (j < n) tmp[k++] = v[j++];
    memcpy(v, tmp, n * sizeof *v);
}

void state_groups_stable_sort(void **v, size_t n, SgCmp cmp, void *ctx)
{
    void **tmp;
    if (n < 2) return;
    tmp = util_xmalloc(n * sizeof *tmp);
    merge_sort(v, tmp, n, cmp, ctx);
    free(tmp);
}

static int refidx_cmp(const void *pa, const void *pb)
{
    const SgRefIdx *a = pa, *b = pb;
    int c = ref_cmp(a->group, a->anim, b->group, b->anim);
    if (c) return c;
    return a->idx < b->idx ? -1 : a->idx > b->idx ? 1 : 0;
}

void state_groups_refindex_build(SgRefIndex *ix, const ActionEntry *const *acts, size_t n)
{
    size_t k = 0;
    memset(ix, 0, sizeof *ix);
    for (size_t i = 0; i < n; i++) {
        SgRefIdx r = {acts[i]->group, acts[i]->anim_idx, i};
        VEC_PUSH(ix, r);
    }
    if (ix->n) qsort(ix->v, ix->n, sizeof *ix->v, refidx_cmp);
    /* a later action with the same ref replaces the value, as the dict comprehension does */
    for (size_t i = 0; i < ix->n; i++) {
        if (i + 1 < ix->n && ix->v[i + 1].group == ix->v[i].group && ix->v[i + 1].anim == ix->v[i].anim) continue;
        ix->v[k++] = ix->v[i];
    }
    ix->n = k;
}

int64_t state_groups_refindex_find(const SgRefIndex *ix, int64_t group, int64_t anim)
{
    size_t lo = 0, hi = ix->n;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int c = ref_cmp(ix->v[mid].group, ix->v[mid].anim, group, anim);
        if (c == 0) return (int64_t)ix->v[mid].idx;
        if (c < 0) lo = mid + 1;
        else hi = mid;
    }
    return -1;
}

/* ---- the tables ---- */

const char *const state_groups_folder_names[STATE_GROUPS_N_FOLDERS] = {
    "Movement", "Blocking", "Normals", "Command normals", "Throws", "Specials", "Hypers", "Assists & tag",
    "Getting hit", "Presentation", "Effects", "Unlinked",
};

const SgGroupHome state_groups_home_groups[STATE_GROUPS_N_HOME_GROUPS] = {
    {0, "Movement", "Stand and walk"},
    {3, "Movement", "Crouch"},
    {4, "Movement", "Turn"},
    {1, "Movement", "Jump, super jump and landing"},
    {2, "Movement", "Dash"},
    {26, "Movement", "Flight"},
    {5, "Blocking", "Stand and crouch block"},
    {6, "Blocking", "Air block"},
    {24, "Assists & tag", "Tag in / out and assist entry"},
    {13, "Getting hit", "Hit reactions and knockdown"},
    {14, "Getting hit", "Dizzy"},
    {16, "Getting hit", "Being thrown"},
    {17, "Getting hit", "Wakeup and tech"},
    {18, "Presentation", "Intro"},
    {19, "Presentation", "Win poses"},
};

const SgGroupHome state_groups_leftover_groups[STATE_GROUPS_N_LEFTOVER_GROUPS] = {
    {15, "Throws", "Other throw animations"},
    {20, "Presentation", "Taunt and the other group 20 animations"},
    {23, "Effects", "Projectile and effect animations (group 23)"},
    {27, "Effects", "Effect animations (group 27)"},
    {28, "Effects", "Effect animations (group 28)"},
};

const SgGroupHome *state_groups_home_group(int64_t group)
{
    for (size_t i = 0; i < STATE_GROUPS_N_HOME_GROUPS; i++)
        if (state_groups_home_groups[i].group == group) return &state_groups_home_groups[i];
    return NULL;
}

const SgGroupHome *state_groups_leftover_group(int64_t group)
{
    for (size_t i = 0; i < STATE_GROUPS_N_LEFTOVER_GROUPS; i++)
        if (state_groups_leftover_groups[i].group == group) return &state_groups_leftover_groups[i];
    return NULL;
}

bool state_groups_no_throw_code(int64_t char_id)
{
    return char_id == 0x04 || char_id == 0x18 || char_id == 0x19 || char_id == 0x1A || char_id == 0x34;
}

const char *state_groups_category_folder(const char *category)
{
    static const char *const map[][2] = {
        {"Normals", "Normals"}, {"Command Normals", "Command normals"}, {"Target Combos", "Command normals"},
        {"Throws", "Throws"},   {"Assists", "Assists & tag"},
    };
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(map[i][0], category)) return map[i][1];
    return NULL;
}

/* ---- ternary_links ---- */

const SgLink *state_groups_links_get(const SgLinks *links, int64_t group, int64_t anim)
{
    if (!links) return NULL;
    for (size_t i = 0; i < links->n; i++)
        if (links->v[i].group == group && links->v[i].anim == anim) return &links->v[i];
    return NULL;
}

void state_groups_link_push(SgLinks *links, int64_t group, int64_t anim, const char *key, const char *func)
{
    SgLink l = {group, anim, util_xstrdup(key), util_xstrdup(func)};
    VEC_PUSH(links, l);
}

void state_groups_links_free(SgLinks *links)
{
    for (size_t i = 0; i < links->n; i++) {
        free(links->v[i].key);
        free(links->v[i].func);
    }
    VEC_FREE(links);
}

SgLinks state_groups_ternary_links(const char *root, int char_id, const McCatalog *cat)
{
    SgLinks out = {0};
    McDefs *defs = move_catalog_src_parse_defs(root, char_id);
    char name[32], *path;
    McSrc *src;
    SgRefVec claimed = {0};
    snprintf(name, sizeof name, "src/s_pl%02x.c", (unsigned)char_id);
    path = util_path_join(root, name);
    src = move_catalog_src_load(path);
    free(path);
    if (!src) {
        move_catalog_src_defs_free(defs);
        return out;
    }
    for (size_t i = 0; i < cat->moves.n; i++) {
        const McMove *m = cat->moves.v[i];
        if (!strcmp(m->key, STATE_GROUPS_UNASSIGNED_KEY)) continue;
        for (size_t k = 0; k < m->states.n; k++) state_groups_refset_add(&claimed, m->states.v[k]->group, m->states.v[k]->anim);
    }
    for (size_t i = 0; i < cat->moves.n; i++) {
        const McMove *m = cat->moves.v[i];
        VEC(CVer) combos = {0};
        CWalkerOpts o;
        CWalker *w;
        if (!strcmp(m->key, STATE_GROUPS_UNASSIGNED_KEY) || m->funcs_seen.n == 0) continue;
        for (size_t v = 0; v < m->versions.n; v++)
            for (size_t c = 0; c < m->versions.v[v].combos.n; c++) VEC_PUSH(&combos, m->versions.v[v].combos.v[c]);
        if (combos.n == 0) {
            CVer z = {0, 0};
            VEC_PUSH(&combos, z);
        }
        memset(&o, 0, sizeof o);
        o.defs = &defs->values;
        o.versions = combos.v;
        o.nversions = combos.n;
        o.ternary_targets = true;
        w = csrc_walker_new(&o);
        for (size_t f = 0; f < m->funcs_seen.n; f++) {
            const CFunc *fn = csrc_func_get(&src->funcs, m->funcs_seen.v[f]);
            CEventVec ev = {0};
            const char *err = NULL;
            if (!fn) continue;
            if (!csrc_walker_walk(w, fn, NULL, 0, &ev, &err))
                util_die("ternary_links(%02x): the walk of %s raised %s", (unsigned)char_id, fn->name, err ? err : "?");
            for (size_t e = 0; e < ev.n; e++) {
                const CEvent *x = &ev.v[e];
                const char *obj = x->obj ? x->obj : "";
                if (strcmp(x->kind, "char") || x->group < 0) continue;
                if (strcmp(obj, "pl_w") && strcmp(obj, "ew") && strcmp(obj, "pw") && strcmp(obj, "w") && strcmp(obj, "")) continue;
                if (!state_groups_refset_has(&claimed, x->group, x->value) && !state_groups_links_get(&out, x->group, x->value))
                    state_groups_link_push(&out, x->group, x->value, m->key, m->funcs_seen.v[f]);
            }
            csrc_events_free(&ev);
        }
        csrc_walker_free(w);
        VEC_FREE(&combos);
    }
    VEC_FREE(&claimed);
    move_catalog_src_free(src);
    move_catalog_src_defs_free(defs);
    return out;
}

/* ---- the dropdown rows ---- */

void state_groups_rows_free(SgActionRows *rows)
{
    for (size_t i = 0; i < rows->n; i++) {
        free(rows->v[i].text);
        free(rows->v[i].move_key);
        free(rows->v[i].via);
    }
    VEC_FREE(rows);
}

char *state_groups_raw_label(const ActionEntry *act)
{
    return util_xstrdup(act->display_label);
}

char *state_groups_group_sym(int64_t group)
{
    const ConstIdNameDesc *g = constants_anim_group_by_id(group);
    StrBuf sb;
    if (g) return util_xstrdup(g->name);
    sb_init(&sb);
    sb_printf(&sb, "Group %lld", (long long)group);
    return sb_take(&sb);
}

char *state_groups_state_text(const ActionEntry *act, const char *move_name, const char *phase, const char *via)
{
    StrBuf sb;
    char *sym = state_groups_group_sym(act->group), *out;
    (void)move_name;
    sb_init(&sb);
    sb_printf(&sb, "   [%02lld:%02lld] %s " MIDDOT " %s (%s) %s", (long long)act->group, (long long)act->anim_idx, phase, act->seq_name, sym,
              via);
    out = util_py_rstrip(sb.s);
    sb_free(&sb);
    free(sym);
    return out;
}

const char *state_groups_shared_label(const McCatalog *cat, int64_t group, int64_t anim)
{
    for (size_t i = 0; i < cat->moves.n; i++) {
        const McMove *m = cat->moves.v[i];
        if (!strcmp(m->key, STATE_GROUPS_UNASSIGNED_KEY)) continue;
        for (size_t k = 0; k < m->states.n; k++) {
            const McState *s = m->states.v[k];
            if (s->group == group && s->anim == anim && s->label[0]) return s->label;
        }
    }
    return "";
}

char *state_groups_phase_of(const char *fn, const McMove *move)
{
    return move_catalog_phase_label(fn, move->key, "");
}

StrList state_groups_funcs_of(const McMove *move, int64_t group, int64_t anim, const SgLinks *links)
{
    StrList out = {0};
    const SgLink *l;
    for (size_t k = 0; k < move->states.n; k++) {
        const McState *s = move->states.v[k];
        if (s->group == group && s->anim == anim) {
            for (size_t f = 0; f < s->funcs.n; f++) strlist_push(&out, s->funcs.v[f]);
            return out;
        }
    }
    l = state_groups_links_get(links, group, anim);
    if (l) strlist_push(&out, l->func);
    return out;
}

void state_groups_state_order(const McMove *move, int64_t group, int64_t anim, int64_t out[2])
{
    for (size_t k = 0; k < move->states.n; k++) {
        const McState *s = move->states.v[k];
        if (s->group == group && s->anim == anim) {
            out[0] = s->effect ? 1 : 0;
            out[1] = (int64_t)k;
            return;
        }
    }
    out[0] = 0;
    out[1] = util_add(1000, util_add(util_mul(group, 100), anim));
}

char *state_groups_header_text(const McMove *move, const SgRef *refs, size_t n)
{
    McIntVec groups = {0};
    StrBuf sb;
    char *label, *stripped;
    for (size_t i = 0; i < n; i++) state_groups_intset_add(&groups, refs[i].group);
    label = move_catalog_move_dropdown_label(move);
    stripped = util_py_strip(label);
    sb_init(&sb);
    sb_printf(&sb, TRIANGLE " %s  (", stripped);
    for (size_t i = 0; i < groups.n; i++) {
        char *sym = state_groups_group_sym(groups.v[i]);
        sb_printf(&sb, "%s%s", i ? ", " : "", sym);
        free(sym);
    }
    sb_putc(&sb, ')');
    free(label);
    free(stripped);
    VEC_FREE(&groups);
    return sb_take(&sb);
}

/* owner: state -> (move, phase text, how derived), in insertion order */
typedef struct {
    int64_t group, anim;
    const McMove *move;
    char *phase;
    const char *via;
} Owner;
typedef VEC(Owner) Owners;

static Owner *owner_get(const Owners *o, int64_t group, int64_t anim)
{
    for (size_t i = 0; i < o->n; i++)
        if (o->v[i].group == group && o->v[i].anim == anim) return &o->v[i];
    return NULL;
}

typedef struct {
    SgRef ref;
    int64_t order[2];
} Mine;

static int mine_cmp(const void *pa, const void *pb, void *ctx)
{
    const Mine *a = pa, *b = pb;
    (void)ctx;
    if (a->order[0] != b->order[0]) return a->order[0] < b->order[0] ? -1 : 1;
    if (a->order[1] != b->order[1]) return a->order[1] < b->order[1] ? -1 : 1;
    return 0;
}

static void push_row(SgActionRows *rows, char *text, const ActionEntry *act, const char *move_key, const char *via)
{
    SgActionRow r;
    r.text = text;
    r.action = act;
    r.move_key = util_xstrdup(move_key);
    r.via = util_xstrdup(via);
    VEC_PUSH(rows, r);
}

SgActionRows state_groups_group_actions(const ActionEntry *const *actions, size_t n, const McCatalog *cat, const SgLinks *links)
{
    SgActionRows rows = {0};
    SgRefIndex by_ref;
    Owners owner = {0};
    StrList emitted = {0};
    if (!cat) {
        for (size_t i = 0; i < n; i++) push_row(&rows, state_groups_raw_label(actions[i]), actions[i], "", "");
        return rows;
    }
    state_groups_refindex_build(&by_ref, actions, n);
    for (size_t i = 0; i < cat->moves.n; i++) {
        const McMove *m = cat->moves.v[i];
        if (!strcmp(m->key, STATE_GROUPS_UNASSIGNED_KEY)) continue;
        for (size_t k = 0; k < m->states.n; k++) {
            const McState *s = m->states.v[k];
            if (s->group < STATE_GROUPS_SHARED_BELOW && !s->effect) continue; /* rule 3: a shared state keeps its raw place */
            if (!owner_get(&owner, s->group, s->anim)) {
                Owner o = {s->group, s->anim, m, util_xstrdup(s->label), "walk"};
                VEC_PUSH(&owner, o);
            }
        }
    }
    for (size_t i = 0; links && i < links->n; i++) {
        const SgLink *l = &links->v[i];
        const McMove *m = NULL;
        if (owner_get(&owner, l->group, l->anim)) continue;
        for (size_t k = cat->moves.n; k-- > 0;) /* moves_by_key: the last move with the key */
            if (!strcmp(cat->moves.v[k]->key, l->key)) {
                m = cat->moves.v[k];
                break;
            }
        if (m) {
            StrBuf sb;
            char *ph = state_groups_phase_of(l->func, m);
            Owner o = {l->group, l->anim, m, NULL, "ternary"};
            sb_init(&sb);
            sb_printf(&sb, "%s: %s", m->name, ph);
            o.phase = sb_take(&sb);
            free(ph);
            VEC_PUSH(&owner, o);
        }
    }
    for (size_t i = 0; i < n; i++) {
        const ActionEntry *a = actions[i];
        const Owner *got = owner_get(&owner, a->group, a->anim_idx);
        const McMove *move;
        VEC(Mine *) mine = {0};
        Mine *store;
        size_t nm = 0;
        SgRef *refs;
        if (!got) {
            /* a common state the code names (STATE_NAMES), else the catalog's own name of a shared state */
            const char *lbl = state_groups_common_name(a->group, a->anim_idx);
            if (!lbl[0]) lbl = state_groups_shared_label(cat, a->group, a->anim_idx);
            if (lbl[0]) {
                StrBuf sb;
                sb_init(&sb);
                sb_printf(&sb, "[%02lld:%02lld] %s  " MIDDOT "  %s", (long long)a->group, (long long)a->anim_idx, lbl, a->seq_name);
                push_row(&rows, sb_take(&sb), a, "", "");
            } else {
                push_row(&rows, state_groups_raw_label(a), a, "", "");
            }
            continue;
        }
        move = got->move;
        if (move_catalog_strset_has(&emitted, move->key)) continue;
        move_catalog_strset_add(&emitted, move->key);
        store = util_xcalloc(owner.n ? owner.n : 1, sizeof *store);
        refs = util_xcalloc(owner.n ? owner.n : 1, sizeof *refs);
        for (size_t k = 0; k < owner.n; k++) {
            if (owner.v[k].move != move || state_groups_refindex_find(&by_ref, owner.v[k].group, owner.v[k].anim) < 0) continue;
            store[nm].ref.group = owner.v[k].group;
            store[nm].ref.anim = owner.v[k].anim;
            state_groups_state_order(move, owner.v[k].group, owner.v[k].anim, store[nm].order);
            refs[nm] = store[nm].ref;
            VEC_PUSH(&mine, &store[nm]);
            nm++;
        }
        push_row(&rows, state_groups_header_text(move, refs, nm), NULL, move->key, "");
        state_groups_stable_sort((void **)mine.v, mine.n, mine_cmp, NULL);
        for (size_t k = 0; k < mine.n; k++) {
            const SgRef r = mine.v[k]->ref;
            const ActionEntry *act = actions[state_groups_refindex_find(&by_ref, r.group, r.anim)];
            const Owner *ow = owner_get(&owner, r.group, r.anim);
            StrList funcs = state_groups_funcs_of(move, r.group, r.anim, links);
            StrBuf how;
            sb_init(&how);
            if (funcs.n) {
                char *j = strlist_join(&funcs, ", ");
                sb_printf(&how, "via %s%s", j, !strcmp(ow->via, "ternary") ? " (either branch of a ?:)" : "");
                free(j);
            }
            push_row(&rows, state_groups_state_text(act, move->name, ow->phase, how.s ? how.s : ""), act, move->key, ow->via);
            sb_free(&how);
            strlist_free(&funcs);
        }
        VEC_FREE(&mine);
        free(store);
        free(refs);
    }
    for (size_t i = 0; i < owner.n; i++) free(owner.v[i].phase);
    VEC_FREE(&owner);
    strlist_free(&emitted);
    VEC_FREE(&by_ref);
    return rows;
}

/* ---- the name table ---- */

static VEC(SgStateName) names_tbl;
static bool names_ready;

char *state_groups_norm(const char *text)
{
    StrList parts = util_py_split_ws(text);
    char *out = strlist_join(&parts, " ");
    strlist_free(&parts);
    return out;
}

typedef struct {
    int64_t group, anim;
    const char *name;
} RefName;

/* _name(refs_names, src, func, *snippets): every ref gets a StateName with the normalised snippets (NULL ends both lists). */
static void sg_name(const RefName *refs_names, const char *src, const char *func, const char *const *snippets)
{
    for (; refs_names->name; refs_names++) {
        SgStateName n;
        size_t i;
        memset(&n, 0, sizeof n);
        n.group = refs_names->group;
        n.anim = refs_names->anim;
        n.name = refs_names->name;
        n.src = src;
        n.func = func;
        for (const char *const *s = snippets; *s; s++) {
            char *t = state_groups_norm(*s);
            strlist_push(&n.snippets, t);
            free(t);
        }
        for (i = 0; i < names_tbl.n; i++) /* STATE_NAMES[ref] = ...: a ref named again keeps its place */
            if (names_tbl.v[i].group == n.group && names_tbl.v[i].anim == n.anim) break;
        if (i < names_tbl.n) {
            strlist_free(&names_tbl.v[i].snippets);
            names_tbl.v[i] = n;
        } else {
            VEC_PUSH(&names_tbl, n);
        }
    }
}

#define NAME(refs, src, func, ...)                                         \
    do {                                                                   \
        static const RefName r_[] = {refs, {0, 0, NULL}};                  \
        static const char *const s_[] = {__VA_ARGS__, NULL};               \
        sg_name(r_, src, func, s_);                                        \
    } while (0)
#define R(g, a, n) {g, a, n}
#define RS(...) __VA_ARGS__

static void names_init(void)
{
    if (names_ready) return;
    names_ready = true;
    /* Walk: act_walk keys the animation on the back key, +6 for the heavy armour. */
    NAME(RS(R(0, 2, "Walk forward"), R(0, 3, "Walk back"), R(0, 8, "Walk forward (heavy armor)"), R(0, 9, "Walk back (heavy armor)")),
         "src/pl_act.c", "act_walk", "no = ( pl_w->pl_sw_new & KEY_BACK ) >> 10 ;", "if( pl_w->armor_flag & ARMOR_HEAVY ) no += 6 ;",
         "pl_char_set( pl_w, Char_Stand, no + 2 ) ;");
    NAME(RS(R(0, 0, "Stand"), R(0, 1, "Stand (heavy armor)")), "src/pl_act.c", "act_stand",
         "if( pl_w->armor_flag & ARMOR_HEAVY ) pl_w->char_no.b.no = 1 ;", "else pl_w->char_no.b.no = 0 ;",
         "pl_char_set( pl_w, Char_Stand, pl_w->char_no.b.no ) ;");
    /* Jump: act_jump picks 0 (no direction), 1 (forward) or 2 (back); act_sjump 6, 7, 8; the landing 3, 4, 5; the air 9, 10, 11. */
    NAME(RS(R(1, 0, "Jump, straight up"), R(1, 1, "Jump, forward"), R(1, 2, "Jump, back")), "src/pl_act.c", "act_jump",
         "else if( pl_w->pl_sw_new & KEY_FORWARD ) pl_w->jump_dir = 0 ;",
         "switch( pl_w->jump_dir ){ case 0: no = 1 ; break ; case 1: no = 2 ; break ; default: no = 0 ; break ; }",
         "pl_char_set( pl_w, Char_Jump, no ) ;");
    NAME(RS(R(1, 6, "Super jump, straight up"), R(1, 7, "Super jump, forward"), R(1, 8, "Super jump, back")), "src/pl_act.c", "act_sjump",
         "switch( pl_w->jump_dir ){ case 0: no = 7 ; break ; case 1: no = 8 ; break ; default: no = 6 ; break ; }",
         "pl_char_set( pl_w, Char_Jump, no ) ;");
    NAME(RS(R(1, 3, "Landing (straight jump)"), R(1, 4, "Landing (forward jump)"), R(1, 5, "Landing (back jump)")), "src/pl_act.c",
         "pl_land_set", "if( pl_w->jump_dir == -1 ) pl_w->char_no.b.no = 3 ;", "if( pl_w->jump_dir == 0 ) pl_w->char_no.b.no = 4 ;",
         "if( pl_w->jump_dir == 1 ) pl_w->char_no.b.no = 5 ;", "pl_char_set( pl_w, Char_Jump, pl_w->char_no.b.no ) ;");
    NAME(RS(R(1, 9, "In the air (straight jump)"), R(1, 10, "In the air (forward jump)"), R(1, 11, "In the air (back jump)")), "src/pl_act.c",
         "jump_ret_set", "if( pl_w->jump_dir < 0 ) pl_w->char_no.b.no = 9 ;", "else if( pl_w->jump_dir == 1 ) pl_w->char_no.b.no = 11 ;",
         "else pl_w->char_no.b.no = 10 ;", "pl_char_set( pl_w, Char_Jump, pl_w->char_no.b.no ) ;");
    NAME(RS(R(2, 0, "Dash forward")), "src/pl_act.c", "act_dash", "pl_char_set( pl_w, Char_Dash, 0 ) ;");
    NAME(RS(R(2, 1, "Dash back")), "src/pl_act.c", "act_back_dash", "pl_char_set( pl_w, Char_Dash, 1 ) ;");
    NAME(RS(R(3, 0, "Crouch down")), "src/pl_act.c", "act_crouch", "pl_char_set( pl_w, Char_Crouch, 0 ) ;");
    NAME(RS(R(3, 1, "Crouching")), "src/pl_act.c", "act_crouching", "pl_char_set( pl_w, Char_Crouch, 1 ) ;");
    NAME(RS(R(3, 2, "Stand up")), "src/pl_act.c", "act_stand_up", "pl_char_set( pl_w, Char_Crouch, 2 ) ;");
    NAME(RS(R(4, 0, "Turn, standing")), "src/pl_act.c", "act_turn", "pl_char_set( pl_w, Char_Turn, 0 ) ;");
    NAME(RS(R(4, 1, "Turn, crouching")), "src/pl_act.c", "act_crouch_turn", "pl_char_set( pl_w, Char_Turn, 1 ) ;");
    /* Block: act_guard starts it (0 stand, 4 crouch); the hold is 1 / 5, its end 2 / 6, and a blocked hit 3 / 7. */
    NAME(RS(R(5, 0, "Block start, standing"), R(5, 4, "Block start, crouching")), "src/pl_act.c", "act_guard",
         "pl_w->char_no.b.no = 0 ;", "pl_w->char_no.b.no = 4 ;", "pl_char_set( pl_w, Char_Guard, pl_w->char_no.b.no ) ;");
    NAME(RS(R(5, 1, "Block hold, standing"), R(5, 5, "Block hold, crouching")), "src/pl_main.c", "act_guard_start",
         "pl_w->char_no.b.no = pl_w->pl_stance == STANCE_CROUCH ? 5 : 1 ;", "pl_char_set( pl_w, Char_Guard, pl_w->char_no.b.no ) ;");
    NAME(RS(R(5, 2, "Block end, standing"), R(5, 6, "Block end, crouching")), "src/pl_main.c", "act_guard_hold",
         "pl_w->char_no.b.no = pl_w->pl_stance == STANCE_CROUCH ? 6 : 2 ;", "pl_char_set( pl_w, Char_Guard, pl_w->char_no.b.no ) ;");
    NAME(RS(R(5, 3, "Block hit, standing"), R(5, 7, "Block hit, crouching")), "src/pl_dmg.c", "guard_char_set", "no[0] = 3 ;",
         "no[0] = 7 ;", "pl_char_set( dm_w, Char_Guard, no[0] ) ;");
    NAME(RS(R(6, 0, "Air block start")), "src/pl_act.c", "act_air_guard", "pl_char_set( pl_w, Char_Air_Guard, 0 ) ;");
    NAME(RS(R(6, 1, "Air block hold")), "src/pl_main.c", "act_air_guard_start", "pl_char_set( pl_w, Char_Air_Guard, 1 ) ;");
    NAME(RS(R(6, 2, "Air block hit")), "src/pl_dmg.c", "guard_char_set", "pl_char_set( dm_w, Char_Air_Guard, 2 ) ;");
}

const SgStateName *state_groups_state_names(size_t *n)
{
    names_init();
    *n = names_tbl.n;
    return names_tbl.v;
}

const char *state_groups_common_name(int64_t group, int64_t anim)
{
    names_init();
    for (size_t i = 0; i < names_tbl.n; i++)
        if (names_tbl.v[i].group == group && names_tbl.v[i].anim == anim) return names_tbl.v[i].name;
    return "";
}

char *state_groups_anim_raw_name(int64_t group, int64_t anim, const char *seq_name)
{
    StrBuf sb;
    char *sym = state_groups_group_sym(group);
    sb_init(&sb);
    sb_printf(&sb, "%s #%lld", sym, (long long)anim);
    if (seq_name && seq_name[0]) sb_printf(&sb, " " MIDDOT " %s", seq_name);
    free(sym);
    return sb_take(&sb);
}

char *state_groups_hit_raw_name(int64_t row, const char *atck_name)
{
    StrBuf sb;
    sb_init(&sb);
    /* f"{row:02X}": a negative row is "-" and the digits, the width counting the sign */
    if (row < 0) sb_printf(&sb, "hit row 0x-%llX", (unsigned long long)(-(row + 1)) + 1u);
    else sb_printf(&sb, "hit row 0x%02llX", (unsigned long long)row);
    if (atck_name && atck_name[0]) sb_printf(&sb, " " MIDDOT " %s", atck_name);
    return sb_take(&sb);
}

/* ---- the tree's data model ---- */

SgItem *state_groups_item_new(const char *kind, int64_t ref0, int64_t ref1, const char *name, const char *raw, const char *via,
                              const StrList *funcs, bool effect, const char *note)
{
    SgItem *it = util_xcalloc(1, sizeof *it);
    it->kind = kind;
    it->ref[0] = ref0;
    it->ref[1] = ref1;
    it->name = util_xstrdup(name);
    it->raw = util_xstrdup(raw);
    it->via = util_xstrdup(via ? via : "");
    for (size_t i = 0; funcs && i < funcs->n; i++) strlist_push(&it->funcs, funcs->v[i]);
    it->effect = effect;
    it->note = util_xstrdup(note ? note : "");
    it->key = util_xstrdup("");
    return it;
}

void state_groups_item_free(SgItem *it)
{
    if (!it) return;
    free(it->name);
    free(it->raw);
    free(it->via);
    strlist_free(&it->funcs);
    free(it->note);
    strlist_free(&it->shared_with);
    free(it->key);
    free(it->members);
    free(it);
}

SgEntry *state_groups_entry_new(const char *key, const char *name, const char *kind, const char *input, const char *raw)
{
    SgEntry *e = util_xcalloc(1, sizeof *e);
    e->key = util_xstrdup(key);
    e->name = util_xstrdup(name);
    e->kind = util_xstrdup(kind);
    e->input = util_xstrdup(input ? input : "");
    e->raw = util_xstrdup(raw ? raw : "");
    return e;
}

void state_groups_entry_free(SgEntry *e)
{
    if (!e) return;
    for (size_t i = 0; i < e->items.n; i++) state_groups_item_free(e->items.v[i]);
    VEC_FREE(&e->items);
    free(e->key);
    free(e->name);
    free(e->kind);
    free(e->input);
    free(e->raw);
    free(e);
}

static SgItemPtrs entry_of_kind(const SgEntry *e, const char *kind)
{
    SgItemPtrs out = {0};
    for (size_t i = 0; i < e->items.n; i++)
        if (!strcmp(e->items.v[i]->kind, kind)) VEC_PUSH(&out, e->items.v[i]);
    return out;
}

SgItemPtrs state_groups_entry_anims(const SgEntry *e)
{
    return entry_of_kind(e, "anim");
}

SgItemPtrs state_groups_entry_hits(const SgEntry *e)
{
    return entry_of_kind(e, "hit");
}

bool state_groups_item_in_strip(const SgEntry *e, const SgItem *it)
{
    return e && it && e->kind && it->kind && !strcmp(e->kind, "move") && !strcmp(it->kind, "anim") && !it->effect;
}

const SgItem *state_groups_entry_branch(const SgEntry *e, unsigned branch)
{
    for (size_t i = 0; e && i < e->items.n; i++)
        if (!strcmp(e->items.v[i]->kind, "branch") && (unsigned)e->items.v[i]->ref[0] == branch) return e->items.v[i];
    return NULL;
}

bool state_groups_entry_split(const SgEntry *e)
{
    return state_groups_entry_branch(e, SG_BRANCH_GROUND) && state_groups_entry_branch(e, SG_BRANCH_AIR);
}

SgItemPtrs state_groups_strip_items(const SgEntry *e, unsigned branch)
{
    SgItemPtrs out = {0};
    const SgItem *b = state_groups_entry_split(e) ? state_groups_entry_branch(e, branch ? branch : SG_BRANCH_GROUND) : NULL;
    if (b) {
        for (size_t i = 0; i < b->n_members; i++) VEC_PUSH(&out, b->members[i]);
        return out;
    }
    for (size_t i = 0; e && i < e->items.n; i++)
        if (state_groups_item_in_strip(e, e->items.v[i])) VEC_PUSH(&out, e->items.v[i]);
    return out;
}

SgFolder *state_groups_folder_new(const char *name)
{
    SgFolder *f = util_xcalloc(1, sizeof *f);
    f->name = util_xstrdup(name);
    return f;
}

void state_groups_folder_free(SgFolder *f)
{
    if (!f) return;
    for (size_t i = 0; i < f->entries.n; i++) state_groups_entry_free(f->entries.v[i]);
    VEC_FREE(&f->entries);
    free(f->name);
    free(f);
}

void state_groups_tree_free(SgTree *t)
{
    if (!t) return;
    for (size_t i = 0; i < t->folders.n; i++) state_groups_folder_free(t->folders.v[i]);
    VEC_FREE(&t->folders);
    free(t);
}

SgItemPtrs state_groups_tree_items(const SgTree *t, const char *kind)
{
    SgItemPtrs out = {0};
    for (size_t f = 0; f < t->folders.n; f++)
        for (size_t e = 0; e < t->folders.v[f]->entries.n; e++) {
            const SgEntry *en = t->folders.v[f]->entries.v[e];
            for (size_t i = 0; i < en->items.n; i++)
                if (!kind || !strcmp(en->items.v[i]->kind, kind)) VEC_PUSH(&out, en->items.v[i]);
        }
    return out;
}

SgRefVec state_groups_tree_anims(const SgTree *t)
{
    SgRefVec out = {0};
    SgItemPtrs items = state_groups_tree_items(t, "anim");
    for (size_t i = 0; i < items.n; i++) state_groups_refset_add(&out, items.v[i]->ref[0], items.v[i]->ref[1]);
    VEC_FREE(&items);
    return out;
}

McIntVec state_groups_tree_hit_rows(const SgTree *t)
{
    McIntVec out = {0};
    SgItemPtrs items = state_groups_tree_items(t, "hit");
    for (size_t i = 0; i < items.n; i++) state_groups_intset_add(&out, items.v[i]->ref[0]);
    VEC_FREE(&items);
    return out;
}

SgFolder *state_groups_tree_folder(const SgTree *t, const char *name)
{
    for (size_t f = 0; f < t->folders.n; f++)
        if (!strcmp(t->folders.v[f]->name, name)) return t->folders.v[f];
    return NULL;
}

SgEntry *state_groups_tree_entry(const SgTree *t, const char *folder, const char *name_part)
{
    SgFolder *f = state_groups_tree_folder(t, folder);
    if (!f) return NULL;
    for (size_t e = 0; e < f->entries.n; e++) {
        SgEntry *en = f->entries.v[e];
        if (strstr(en->name, name_part) || !strcmp(name_part, en->input)) return en;
    }
    return NULL;
}

/* ---- the movelist rows and the helpers above _Builder ---- */

void state_groups_editor_move_free(SgEditorMove *em)
{
    free(em->category);
    free(em->label);
    free(em->input);
    free(em->move_id);
    VEC_FREE(&em->states);
    free(em->catalog_key);
    free(em->form);
}

char *state_groups_editor_key(const SgEditorMove *em)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "em:%s:%s", em->move_id[0] ? em->move_id : em->label, em->input);
    return sb_take(&sb);
}

SgActs state_groups_model_actions(const CharSourceData *cd)
{
    SgActs out = {0};
    const StrList *tbl = &cd->char_tbl;
    for (size_t i = 0; i < cd->actions.n; i++) {
        const ActionEntry *a = &cd->actions.v[i];
        int64_t g = a->group;
        bool alias = false;
        if (g >= STATE_GROUPS_ANIM_GROUPS) continue;
        if (g >= STATE_GROUPS_ALIAS_FROM && g < (int64_t)tbl->n)
            for (int64_t h = 0; h < g && !alias; h++)
                if (!strcmp(tbl->v[h], tbl->v[g])) alias = true;
        if (alias) continue;
        VEC_PUSH(&out, a);
    }
    return out;
}

int64_t state_groups_last_hit_row(const HitData *hit_data, size_t n)
{
    int64_t last = 0;
    for (size_t i = 0; i < n; i++) {
        /* any(astuple(h)): a field that is not zero, or a comment */
        bool any = hit_data[i].comment && hit_data[i].comment[0];
        for (int k = 0; k < C_DATA_HIT_DATA_FIELDS && !any; k++) any = hit_data[i].v[k] != 0;
        if (any) last = (int64_t)i + 1;
    }
    return last;
}

int64_t state_groups_same_table_as_lower(const CharSourceData *cd, int64_t g)
{
    const StrList *tbl = &cd->char_tbl;
    if (g >= (int64_t)tbl->n || g < 0) return -1; /* a negative g: range(g) is empty */
    if (!strcmp(tbl->v[g], "0") || !tbl->v[g][0]) return -1;
    for (int64_t h = 0; h < g; h++)
        if (!strcmp(tbl->v[h], tbl->v[g])) return h;
    return -1;
}
