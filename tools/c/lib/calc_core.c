/* calc_core: interned names, the run arena, the value's equality, the ordered containers and the root (calc_core.h).
 *
 * The three containers share one core, Ord: a dense array of keys (and values, for the maps) in insertion order, and an
 * open-addressed index of entry numbers. A delete removes the entry, shifts the rest down and rebuilds the index, so the
 * order stays the Python dict's: what is left keeps its order, and a deleted key set again goes to the end. */
#include "calc_core.h"

#include <math.h>
#include <string.h>

#include "util.h"

/* ---- interned names ---- */

static struct {
    char **slot; /* NULL for empty */
    uint32_t *hash;
    size_t nslots, n;
} syms;

static uint32_t sym_hash(const char *s, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) {
        h ^= (unsigned char)s[i];
        h *= 16777619u;
    }
    return h;
}

static void sym_grow(void)
{
    size_t nn = syms.nslots ? syms.nslots * 2 : 1024;
    char **ns = util_xcalloc(nn, sizeof *ns);
    uint32_t *nh = util_xcalloc(nn, sizeof *nh);
    for (size_t i = 0; i < syms.nslots; i++) {
        if (!syms.slot[i]) continue;
        size_t j = syms.hash[i] & (nn - 1);
        while (ns[j]) j = (j + 1) & (nn - 1);
        ns[j] = syms.slot[i];
        nh[j] = syms.hash[i];
    }
    free(syms.slot);
    free(syms.hash);
    syms.slot = ns;
    syms.hash = nh;
    syms.nslots = nn;
}

CalcSym calc_sym_n(const char *s, size_t n)
{
    uint32_t h = sym_hash(s, n);
    size_t j;
    if ((syms.n + 1) * 2 > syms.nslots) sym_grow();
    j = h & (syms.nslots - 1);
    while (syms.slot[j]) {
        if (syms.hash[j] == h && strncmp(syms.slot[j], s, n) == 0 && syms.slot[j][n] == '\0') return syms.slot[j];
        j = (j + 1) & (syms.nslots - 1);
    }
    syms.slot[j] = util_xstrndup(s, n);
    syms.hash[j] = h;
    syms.n++;
    return syms.slot[j];
}

CalcSym calc_sym(const char *s)
{
    return calc_sym_n(s, strlen(s));
}

/* ---- the run arena ---- */

#define ARENA_CHUNK 65536

typedef struct ArenaChunk {
    struct ArenaChunk *next;
    unsigned char *data;
    size_t used, size;
} ArenaChunk;

typedef struct {
    void (*fn)(void *);
    void *p;
} ArenaCleanup;

struct CalcArena {
    ArenaChunk *head; /* the chunk being filled; the big allocations hang behind it */
    VEC(ArenaCleanup) cleanups;
};

CalcArena *calc_arena_new(void)
{
    return util_xcalloc(1, sizeof(CalcArena));
}

static ArenaChunk *chunk_new(size_t size)
{
    ArenaChunk *c = util_xcalloc(1, sizeof *c);
    c->data = util_xmalloc(size);
    c->size = size;
    return c;
}

void *calc_arena_alloc(CalcArena *a, size_t n)
{
    size_t need = (n + 7) & ~(size_t)7;
    void *p;
    if (need == 0) need = 8;
    if (need > ARENA_CHUNK / 4) { /* a big one gets a chunk of its own, put behind the current one */
        ArenaChunk *c = chunk_new(need);
        c->used = need;
        if (a->head) {
            c->next = a->head->next;
            a->head->next = c;
        } else {
            a->head = c;
        }
        memset(c->data, 0, need);
        return c->data;
    }
    if (!a->head || a->head->size - a->head->used < need) {
        ArenaChunk *c = chunk_new(ARENA_CHUNK);
        c->next = a->head;
        a->head = c;
    }
    p = a->head->data + a->head->used;
    a->head->used += need;
    memset(p, 0, need);
    return p;
}

char *calc_arena_strdup(CalcArena *a, const char *s)
{
    size_t n = strlen(s);
    char *d = calc_arena_alloc(a, n + 1);
    memcpy(d, s, n + 1);
    return d;
}

void calc_arena_on_free(CalcArena *a, void (*fn)(void *), void *p)
{
    ArenaCleanup c;
    c.fn = fn;
    c.p = p;
    VEC_PUSH(&a->cleanups, c);
}

void calc_arena_free(CalcArena *a)
{
    ArenaChunk *c;
    if (!a) return;
    for (size_t i = a->cleanups.n; i-- > 0;) a->cleanups.v[i].fn(a->cleanups.v[i].p);
    VEC_FREE(&a->cleanups);
    c = a->head;
    while (c) {
        ArenaChunk *next = c->next;
        free(c->data);
        free(c);
        c = next;
    }
    free(a);
}

/* ---- the value ---- */

bool calc_is_num(CalcVal v)
{
    return v.kind == CV_INT || v.kind == CV_F32 || v.kind == CV_DBL;
}

static double num_as_double(CalcVal v)
{
    return v.kind == CV_F32 ? (double)v.u.f : v.u.d;
}

/* An int against a float: Python compares them exactly. */
static bool int_eq_float(int64_t i, double d)
{
    if (!isfinite(d) || d != floor(d)) return false;
    if (d >= 9223372036854775808.0 || d < -9223372036854775808.0) return false;
    return (int64_t)d == i;
}

bool calc_num_eq(CalcVal a, CalcVal b)
{
    if (!calc_is_num(a) || !calc_is_num(b)) return false;
    if (a.kind == CV_INT && b.kind == CV_INT) return a.u.i == b.u.i;
    if (a.kind == CV_INT) return int_eq_float(a.u.i, num_as_double(b));
    if (b.kind == CV_INT) return int_eq_float(b.u.i, num_as_double(a));
    return num_as_double(a) == num_as_double(b);
}

/* ---- the ordered core ---- */

typedef struct {
    uint64_t *keys;
    CalcVal *vals; /* NULL in a set */
    size_t n, cap;
    uint32_t *slots; /* entry number + 1; 0 is empty */
    size_t nslots;   /* 0 or a power of two, at least twice n */
} Ord;

static size_t ord_hash(uint64_t k)
{
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ULL;
    k ^= k >> 33;
    return (size_t)k;
}

static void ord_reindex(Ord *o, size_t nslots)
{
    free(o->slots);
    o->nslots = nslots;
    o->slots = nslots ? util_xcalloc(nslots, sizeof *o->slots) : NULL;
    for (size_t e = 0; e < o->n; e++) {
        size_t j = ord_hash(o->keys[e]) & (nslots - 1);
        while (o->slots[j]) j = (j + 1) & (nslots - 1);
        o->slots[j] = (uint32_t)(e + 1);
    }
}

/* The entry number of k, or (size_t)-1. */
static size_t ord_find(const Ord *o, uint64_t k)
{
    size_t j;
    if (!o->nslots) return (size_t)-1;
    j = ord_hash(k) & (o->nslots - 1);
    while (o->slots[j]) {
        size_t e = o->slots[j] - 1;
        if (o->keys[e] == k) return e;
        j = (j + 1) & (o->nslots - 1);
    }
    return (size_t)-1;
}

/* The entry of k, appended (with a none value) when it is absent. */
static size_t ord_put(Ord *o, uint64_t k, bool with_vals)
{
    size_t e = ord_find(o, k), j;
    if (e != (size_t)-1) return e;
    if (o->n == o->cap) {
        o->cap = o->cap ? o->cap * 2 : 8;
        if (o->cap > UINT32_MAX - 1) util_die("calc_core: a container past 2^32 entries");
        o->keys = util_xrealloc(o->keys, o->cap * sizeof *o->keys);
        if (with_vals) o->vals = util_xrealloc(o->vals, o->cap * sizeof *o->vals);
    }
    e = o->n++;
    o->keys[e] = k;
    if (with_vals) o->vals[e] = calc_none();
    if (o->n * 2 > o->nslots) {
        ord_reindex(o, o->nslots ? o->nslots * 2 : 16);
    } else {
        j = ord_hash(k) & (o->nslots - 1);
        while (o->slots[j]) j = (j + 1) & (o->nslots - 1);
        o->slots[j] = (uint32_t)(e + 1);
    }
    return e;
}

static bool ord_del(Ord *o, uint64_t k)
{
    size_t e = ord_find(o, k);
    if (e == (size_t)-1) return false;
    memmove(o->keys + e, o->keys + e + 1, (o->n - e - 1) * sizeof *o->keys);
    if (o->vals) memmove(o->vals + e, o->vals + e + 1, (o->n - e - 1) * sizeof *o->vals);
    o->n--;
    ord_reindex(o, o->nslots);
    return true;
}

static void ord_free(Ord *o)
{
    free(o->keys);
    free(o->vals);
    free(o->slots);
    memset(o, 0, sizeof *o);
}

static void ord_copy(Ord *dst, const Ord *src, bool with_vals)
{
    memset(dst, 0, sizeof *dst);
    dst->n = dst->cap = src->n;
    if (src->n) {
        dst->keys = util_xmalloc(src->n * sizeof *dst->keys);
        memcpy(dst->keys, src->keys, src->n * sizeof *dst->keys);
        if (with_vals) {
            dst->vals = util_xmalloc(src->n * sizeof *dst->vals);
            memcpy(dst->vals, src->vals, src->n * sizeof *dst->vals);
        }
    }
    dst->nslots = src->nslots;
    if (src->nslots) {
        dst->slots = util_xmalloc(src->nslots * sizeof *dst->slots);
        memcpy(dst->slots, src->slots, src->nslots * sizeof *dst->slots);
    }
}

/* ---- CalcMap ---- */

struct CalcMap {
    Ord o;
};

static uint64_t sym_key(CalcSym k)
{
    return (uint64_t)(uintptr_t)k;
}

CalcMap *calc_map_new(void)
{
    return util_xcalloc(1, sizeof(CalcMap));
}

CalcMap *calc_map_copy(const CalcMap *m)
{
    CalcMap *c = util_xmalloc(sizeof *c);
    ord_copy(&c->o, &m->o, true);
    return c;
}

void calc_map_assign(CalcMap *dst, const CalcMap *src)
{
    if (dst == src) return;
    ord_free(&dst->o);
    ord_copy(&dst->o, &src->o, true);
}

void calc_map_free(CalcMap *m)
{
    if (!m) return;
    ord_free(&m->o);
    free(m);
}

bool calc_map_get(const CalcMap *m, CalcSym k, CalcVal *out)
{
    size_t e = ord_find(&m->o, sym_key(k));
    if (e == (size_t)-1) return false;
    if (out) *out = m->o.vals[e];
    return true;
}

void calc_map_set(CalcMap *m, CalcSym k, CalcVal v)
{
    size_t e = ord_put(&m->o, sym_key(k), true);
    m->o.vals[e] = v;
}

bool calc_map_del(CalcMap *m, CalcSym k)
{
    return ord_del(&m->o, sym_key(k));
}

size_t calc_map_len(const CalcMap *m)
{
    return m->o.n;
}

bool calc_map_next(const CalcMap *m, size_t *it, CalcSym *k, CalcVal *v)
{
    if (*it >= m->o.n) return false;
    if (k) *k = (CalcSym)(uintptr_t)m->o.keys[*it];
    if (v) *v = m->o.vals[*it];
    (*it)++;
    return true;
}

/* ---- CalcIntMap ---- */

struct CalcIntMap {
    Ord o;
};

CalcIntMap *calc_intmap_new(void)
{
    return util_xcalloc(1, sizeof(CalcIntMap));
}

CalcIntMap *calc_intmap_copy(const CalcIntMap *m)
{
    CalcIntMap *c = util_xmalloc(sizeof *c);
    ord_copy(&c->o, &m->o, true);
    return c;
}

void calc_intmap_assign(CalcIntMap *dst, const CalcIntMap *src)
{
    if (dst == src) return;
    ord_free(&dst->o);
    ord_copy(&dst->o, &src->o, true);
}

void calc_intmap_free(CalcIntMap *m)
{
    if (!m) return;
    ord_free(&m->o);
    free(m);
}

bool calc_intmap_get(const CalcIntMap *m, int64_t k, CalcVal *out)
{
    size_t e = ord_find(&m->o, (uint64_t)k);
    if (e == (size_t)-1) return false;
    if (out) *out = m->o.vals[e];
    return true;
}

void calc_intmap_set(CalcIntMap *m, int64_t k, CalcVal v)
{
    size_t e = ord_put(&m->o, (uint64_t)k, true);
    m->o.vals[e] = v;
}

bool calc_intmap_del(CalcIntMap *m, int64_t k)
{
    return ord_del(&m->o, (uint64_t)k);
}

size_t calc_intmap_len(const CalcIntMap *m)
{
    return m->o.n;
}

bool calc_intmap_next(const CalcIntMap *m, size_t *it, int64_t *k, CalcVal *v)
{
    if (*it >= m->o.n) return false;
    if (k) *k = (int64_t)m->o.keys[*it];
    if (v) *v = m->o.vals[*it];
    (*it)++;
    return true;
}

/* ---- CalcSet ---- */

struct CalcSet {
    Ord o;
};

CalcSet *calc_set_new(void)
{
    return util_xcalloc(1, sizeof(CalcSet));
}

CalcSet *calc_set_copy(const CalcSet *s)
{
    CalcSet *c = util_xmalloc(sizeof *c);
    ord_copy(&c->o, &s->o, false);
    return c;
}

void calc_set_free(CalcSet *s)
{
    if (!s) return;
    ord_free(&s->o);
    free(s);
}

bool calc_set_has(const CalcSet *s, CalcSym k)
{
    return ord_find(&s->o, sym_key(k)) != (size_t)-1;
}

void calc_set_add(CalcSet *s, CalcSym k)
{
    ord_put(&s->o, sym_key(k), false);
}

bool calc_set_discard(CalcSet *s, CalcSym k)
{
    return ord_del(&s->o, sym_key(k));
}

void calc_set_update(CalcSet *s, const CalcSet *from)
{
    size_t n = from->o.n; /* s == from adds nothing */
    for (size_t e = 0; e < n; e++) ord_put(&s->o, from->o.keys[e], false);
}

bool calc_set_equal(const CalcSet *a, const CalcSet *b)
{
    if (a == b) return true;
    if (a->o.n != b->o.n) return false;
    for (size_t e = 0; e < a->o.n; e++) {
        if (ord_find(&b->o, a->o.keys[e]) == (size_t)-1) return false;
    }
    return true;
}

size_t calc_set_len(const CalcSet *s)
{
    return s->o.n;
}

bool calc_set_next(const CalcSet *s, size_t *it, CalcSym *k)
{
    if (*it >= s->o.n) return false;
    if (k) *k = (CalcSym)(uintptr_t)s->o.keys[*it];
    (*it)++;
    return true;
}

/* ---- the root ---- */

static char *the_root;

void calc_root_set(const char *root)
{
    free(the_root);
    the_root = util_xstrdup(root);
}

const char *calc_root(void)
{
    if (!the_root) util_die("calc_root: no root was set (calc_root_set)");
    return the_root;
}

_Static_assert(sizeof(CalcVal) == 16, "CalcVal is 16 bytes on the 32-bit build (Part 1)");
