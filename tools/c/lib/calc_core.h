/* calc_core: the shared core of the calculator's C port (code_timing, routine_run and its two stages).
 *
 * It holds what every calculator module needs, as SDD/design-calc-values.md (Parts 1, 5 and 8) and the supervisor's
 * rulings in SDD/tasks/task-P1-review.md give it:
 *   - interned names (CalcSym): two equal strings give one pointer, so a name compares and hashes by its address;
 *   - a bump arena with a cleanup list (CalcArena), for the small objects of one run;
 *   - the value (CalcVal) with its kinds, and calc_num_eq, Python's == between two numbers;
 *   - three insertion-ordered containers keyed by pointer or int64: CalcMap (CalcSym -> CalcVal), CalcIntMap
 *     (int64_t -> CalcVal) and CalcSet (a set of CalcSym). All three are opaque and are held by pointer. Their order is a
 *     Python dict's: a key set again keeps its place, a key deleted and set again goes to the end;
 *   - the repo root of the process (calc_root_set, calc_root).
 * Memory that runs out stops the program (util_die). Nothing here is thread safe. */
#ifndef MVC2TOOLS_CALC_CORE_H
#define MVC2TOOLS_CALC_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- interned names ---- */

typedef const char *CalcSym; /* an interned string: two equal names are one pointer */

/* The interned copy of s (NUL-terminated) or of its first n bytes (which must hold no NUL). The table lives for the
 * process; a CalcSym is never freed. */
CalcSym calc_sym(const char *s);
CalcSym calc_sym_n(const char *s, size_t n);

/* ---- the run arena ---- */

typedef struct CalcArena CalcArena;
CalcArena *calc_arena_new(void);
void *calc_arena_alloc(CalcArena *a, size_t n); /* zeroed, aligned to 8; n == 0 gives a valid unique pointer */
char *calc_arena_strdup(CalcArena *a, const char *s);
/* Register fn(p) to run when the arena is freed. The cleanups run last registered first. */
void calc_arena_on_free(CalcArena *a, void (*fn)(void *), void *p);
void calc_arena_free(CalcArena *a); /* runs the cleanups, then frees the chunks; NULL is accepted */

/* ---- the value (Part 1) ---- */

typedef enum CalcKind {
    CV_NONE = 0, /* None: the run does not hold the value */
    CV_INT,      /* int, held in int64 (Part 7) */
    CV_F32,      /* a float that f32 rounded: routine_run_float's plain float */
    CV_DBL,      /* routine_run_float.Dbl */
    CV_WORK,     /* routine_run.Work, and routine_run_effects._EffectWork (work->fx != NULL) */
    CV_LOCAL,    /* routine_run.Local */
    CV_SCRATCH,  /* routine_run.Scratch */
    CV_OPAQUE,   /* routine_run.OpaquePtr */
    CV_VSSYS,    /* routine_run.VsSys: m->vs */
    CV_SCRWORK,  /* routine_run.ScrWork: m->scr */
    CV_FN,       /* routine_run.Fn */
    CV_TBL,      /* routine_run.Tbl */
    CV_GROUND,   /* routine_run.GROUND */
    CV_FARR,     /* routine_run_float.FArr */
    CV_FPTR,     /* routine_run_float.FPtr */
    CV_FSTRUCT,  /* routine_run_float.FStruct */
    CV_FLOCAL,   /* the dict of FloatEval._local_array */
    CV_NAMES,    /* the set in vars_["$float"] */
    CV_EFWK      /* routine_run_effects._EfWkC */
} CalcKind;

struct RrWork;
struct RrLocal;
struct RrScratch;
struct RrOpaque;
struct RrVsSys;
struct RrTbl;
struct RrfRef;
struct RrfLocalArr;
struct CalcSet;
struct RrxEfWk;

typedef struct CalcVal {
    uint8_t kind; /* CalcKind */
    union {
        int64_t i;                 /* CV_INT */
        float f;                   /* CV_F32 */
        double d;                  /* CV_DBL */
        CalcSym fn;                /* CV_FN: the routine's name */
        struct RrWork *work;       /* CV_WORK */
        struct RrLocal *local;     /* CV_LOCAL */
        struct RrScratch *scratch; /* CV_SCRATCH */
        struct RrOpaque *opaque;   /* CV_OPAQUE */
        struct RrVsSys *vs;        /* CV_VSSYS and CV_SCRWORK */
        const struct RrTbl *tbl;   /* CV_TBL */
        const struct RrfRef *fref; /* CV_FARR, CV_FPTR, CV_FSTRUCT */
        struct RrfLocalArr *farr;  /* CV_FLOCAL */
        struct CalcSet *names;     /* CV_NAMES */
        struct RrxEfWk *efwk;      /* CV_EFWK */
    } u;
} CalcVal;

static inline CalcVal calc_none(void)
{
    CalcVal v = {0};
    return v;
}
static inline CalcVal calc_int(int64_t i)
{
    CalcVal v = {0};
    v.kind = CV_INT;
    v.u.i = i;
    return v;
}
/* Added beyond Part 1, for the stages and the tests: a float32 and a double value. */
static inline CalcVal calc_f32(float f)
{
    CalcVal v = {0};
    v.kind = CV_F32;
    v.u.f = f;
    return v;
}
static inline CalcVal calc_dbl(double d)
{
    CalcVal v = {0};
    v.kind = CV_DBL;
    v.u.d = d;
    return v;
}
/* Whether v is one of CV_INT, CV_F32, CV_DBL. */
bool calc_is_num(CalcVal v);
/* Python == between two numbers (CV_INT, CV_F32, CV_DBL): exact, an int against a float too (the float must be finite,
 * integral and equal to the int; no int64 is converted to double). IEEE == between two floats, so -0.0 == 0.0 and a NaN
 * equals nothing. False when either side is not a number. */
bool calc_num_eq(CalcVal a, CalcVal b);

/* ---- CalcMap: CalcSym -> CalcVal in insertion order (Part 3) ---- */

typedef struct CalcMap CalcMap;
CalcMap *calc_map_new(void);
CalcMap *calc_map_copy(const CalcMap *m);               /* a copy that shares no storage; the values are copied as CalcVal */
void calc_map_assign(CalcMap *dst, const CalcMap *src); /* dst.clear(); dst.update(src) */
void calc_map_free(CalcMap *m);                         /* never frees what a value points to; NULL is accepted */
bool calc_map_get(const CalcMap *m, CalcSym k, CalcVal *out); /* false when absent; out may be NULL */
void calc_map_set(CalcMap *m, CalcSym k, CalcVal v);          /* an existing key keeps its place */
bool calc_map_del(CalcMap *m, CalcSym k);                     /* false when absent; a later set goes to the end */
size_t calc_map_len(const CalcMap *m);
/* Iterate in insertion order: size_t it = 0; while (calc_map_next(m, &it, &k, &v)) ...; k or v may be NULL. A map that
 * changes during the iteration is not supported. */
bool calc_map_next(const CalcMap *m, size_t *it, CalcSym *k, CalcVal *v);

/* ---- CalcIntMap: int64_t -> CalcVal in insertion order (the local float arrays) ---- */

typedef struct CalcIntMap CalcIntMap;
CalcIntMap *calc_intmap_new(void);
CalcIntMap *calc_intmap_copy(const CalcIntMap *m);
void calc_intmap_assign(CalcIntMap *dst, const CalcIntMap *src);
void calc_intmap_free(CalcIntMap *m);
bool calc_intmap_get(const CalcIntMap *m, int64_t k, CalcVal *out);
void calc_intmap_set(CalcIntMap *m, int64_t k, CalcVal v);
bool calc_intmap_del(CalcIntMap *m, int64_t k);
size_t calc_intmap_len(const CalcIntMap *m);
bool calc_intmap_next(const CalcIntMap *m, size_t *it, int64_t *k, CalcVal *v);

/* ---- CalcSet: a set of names, iterated in insertion order (which no output reads) ---- */

typedef struct CalcSet CalcSet;
CalcSet *calc_set_new(void);
CalcSet *calc_set_copy(const CalcSet *s);
void calc_set_free(CalcSet *s);
bool calc_set_has(const CalcSet *s, CalcSym k);
void calc_set_add(CalcSet *s, CalcSym k);
bool calc_set_discard(CalcSet *s, CalcSym k);                /* false when absent */
void calc_set_update(CalcSet *s, const CalcSet *from);       /* s |= from, from's new members appended in its order */
bool calc_set_equal(const CalcSet *a, const CalcSet *b);     /* the same members, in any order */
size_t calc_set_len(const CalcSet *s);
bool calc_set_next(const CalcSet *s, size_t *it, CalcSym *k); /* insertion order */

/* ---- the repo root of the process (Part 8, rule 11) ---- */

/* Set the root once, before the first call of a calculator module; a copy is kept. Setting it again replaces it. */
void calc_root_set(const char *root);
/* The root that calc_root_set gave; dies when none was set. */
const char *calc_root(void);

#endif
