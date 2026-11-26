/* mismatch_triage: the library half of the former tools/mismatch_triage.py (deleted after bd9d7e3). See mismatch_triage.h. */
#include "mismatch_triage.h"

#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pyfloat.h"

const char *const mismatch_triage_abyss[MISMATCH_TRIAGE_NABYSS] = {"18", "19", "1a"};
const char *const mismatch_triage_columns[MISMATCH_TRIAGE_NCOLUMNS] = {"st", "act", "rec", "hit", "blk"};
const char *const mismatch_triage_buckets[MISMATCH_TRIAGE_NBUCKETS] = {
    "chain",      "busy",       "adv-proj",     "adv-normal", "adv-special", "proj-spawn", "proj-hyper",
    "proj-special", "open-hyper", "open-special", "startup",    "recovery",    "mixed",
};
const char *const mismatch_triage_tags[MISMATCH_TRIAGE_NTAGS] = {"st-1", "air", "timers"};
const char *const mismatch_triage_cause_kinds[MISMATCH_TRIAGE_NCAUSE_KINDS] = {"situational", "residual"};

/* ---- exceptions ---- */

void (*mismatch_triage_raise_hook)(const char *line) = NULL;

_Noreturn void mismatch_triage_raise(const char *type, const char *fmt, ...)
{
    StrBuf sb;
    va_list ap;
    sb_init(&sb);
    sb_printf(&sb, "%s: ", type);
    va_start(ap, fmt);
    sb_vprintf(&sb, fmt, ap);
    va_end(ap);
    if (mismatch_triage_raise_hook) mismatch_triage_raise_hook(sb.s);
    fflush(stdout);
    fprintf(stderr, "mismatch_triage: a Python exception stopped the program\n%s\n", sb.s);
    fflush(stderr);
    exit(1);
}

/* ---- the Python helpers ---- */

/* Copied from the static str_repr of pyfloat.c (with its UTF-8 decoder and the table of non-printable code points), so that
 * repr() of a str matches Python's. It moves into a shared module after step 2 is committed. */
#include "pyfloat_uni.inc"

static uint32_t utf8_decode(const unsigned char *s, size_t avail, size_t *len)
{
    unsigned char c = s[0];
    size_t n = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0;
    if (n == 0 || n > avail) goto invalid;
    uint32_t cp = n == 1 ? c : n == 2 ? c & 0x1f : n == 3 ? c & 0x0f : c & 0x07;
    for (size_t i = 1; i < n; i++) {
        if ((s[i] & 0xc0) != 0x80) goto invalid;
        cp = (cp << 6) | (s[i] & 0x3f);
    }
    *len = n;
    return cp;
invalid:
    *len = 1;
    return c;
}

static bool uni_is_nonprintable(uint32_t cp)
{
    size_t lo = 0, hi = sizeof uni_nonprint / sizeof uni_nonprint[0];
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (cp < uni_nonprint[mid][0]) hi = mid;
        else if (cp > uni_nonprint[mid][1]) lo = mid + 1;
        else return true;
    }
    return false;
}

bool mismatch_triage_uni_isspace(uint32_t cp)
{
    if (cp < 0x80) return cp == ' ' || (cp >= 9 && cp <= 13) || (cp >= 0x1c && cp <= 0x1f);
    for (size_t i = 0; i < sizeof uni_space / sizeof uni_space[0]; i++) {
        if (uni_space[i] == cp) return true;
    }
    return false;
}

int mismatch_triage_uni_digit(uint32_t cp)
{
    if (cp >= '0' && cp <= '9') return (int)(cp - '0');
    for (size_t i = 0; i < sizeof uni_digit_zero / sizeof uni_digit_zero[0]; i++) {
        if (cp >= uni_digit_zero[i] && cp < uni_digit_zero[i] + 10) return (int)(cp - uni_digit_zero[i]);
    }
    return -1;
}

uint32_t mismatch_triage_utf8_decode(const char *s, size_t avail, size_t *len)
{
    return utf8_decode((const unsigned char *)s, avail, len);
}

void mismatch_triage_str_repr_sb(StrBuf *sb, const char *s, size_t n)
{
    bool has_sq = memchr(s, '\'', n) != NULL, has_dq = memchr(s, '"', n) != NULL;
    char q = has_sq && !has_dq ? '"' : '\'';
    sb_putc(sb, q);
    for (size_t i = 0; i < n;) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80) {
            i++;
            if (c == (unsigned char)q || c == '\\') {
                sb_putc(sb, '\\');
                sb_putc(sb, (char)c);
            } else if (c == '\t') {
                sb_puts(sb, "\\t");
            } else if (c == '\n') {
                sb_puts(sb, "\\n");
            } else if (c == '\r') {
                sb_puts(sb, "\\r");
            } else if (c < 0x20 || c == 0x7f) {
                sb_printf(sb, "\\x%02x", c);
            } else {
                sb_putc(sb, (char)c);
            }
            continue;
        }
        size_t len;
        uint32_t cp = utf8_decode((const unsigned char *)s + i, n - i, &len);
        if (len == 1) {
            sb_putc(sb, (char)c); /* not valid UTF-8 */
        } else if (!uni_is_nonprintable(cp)) {
            sb_putn(sb, s + i, len);
        } else if (cp < 0x100) {
            sb_printf(sb, "\\x%02x", (unsigned)cp);
        } else if (cp < 0x10000) {
            sb_printf(sb, "\\u%04x", (unsigned)cp);
        } else {
            sb_printf(sb, "\\U%08x", (unsigned)cp);
        }
        i += len;
    }
    sb_putc(sb, q);
}

static const char *type_name(const PyJson *v)
{
    if (!v) return "NoneType";
    switch (pyjson_type(v)) {
    case PYJSON_NULL: return "NoneType";
    case PYJSON_BOOL: return "bool";
    case PYJSON_INT: return "int";
    case PYJSON_FLOAT: return "float";
    case PYJSON_STRING: return "str";
    case PYJSON_ARRAY: return "list";
    case PYJSON_OBJECT: return "dict";
    }
    return "object";
}

static bool is_type(const PyJson *v, PyJsonType t)
{
    return v && pyjson_type(v) == t;
}

/* sb's string, and sb released: sb_take leaves a fresh empty buffer in sb, which sb_free frees. */
static char *take(StrBuf *sb)
{
    char *s = sb_take(sb);
    sb_free(sb);
    return s;
}

/* The text of a JSON string. A string that holds a NUL is a limit of the port. */
static const char *jstr(const PyJson *v)
{
    const char *s = pyjson_get_str(v);
    if (strlen(s) != pyjson_get_strlen(v)) util_die("mismatch_triage: a string that holds a NUL is not supported");
    return s;
}

/* The i-th key of an object, with the same limit. */
static const char *jkey(const PyJson *obj, size_t i)
{
    const char *k = pyjson_obj_key(obj, i);
    if (strlen(k) != pyjson_obj_keylen(obj, i)) util_die("mismatch_triage: a key that holds a NUL is not supported");
    return k;
}

static bool str_eq(const PyJson *v, const char *s)
{
    return is_type(v, PYJSON_STRING) && pyjson_get_strlen(v) == strlen(s) && memcmp(pyjson_get_str(v), s, strlen(s)) == 0;
}

bool mismatch_triage_truthy(const PyJson *v)
{
    if (!v) return false;
    switch (pyjson_type(v)) {
    case PYJSON_NULL: return false;
    case PYJSON_BOOL: return pyjson_get_bool(v);
    case PYJSON_INT: return pyjson_get_int(v) != 0;
    case PYJSON_FLOAT: return pyjson_get_float(v) != 0.0; /* a NaN is true */
    case PYJSON_STRING: return pyjson_get_strlen(v) != 0;
    case PYJSON_ARRAY: return pyjson_arr_len(v) != 0;
    case PYJSON_OBJECT: return pyjson_obj_len(v) != 0;
    }
    return true;
}

/* `v or {}`: v when it is true, else NULL, which stands for the empty dict. */
static const PyJson *or_empty(const PyJson *v)
{
    return mismatch_triage_truthy(v) ? v : NULL;
}

/* d.get(key), where NULL stands for an empty dict: the value or NULL for an absent key. A d that is not a dict raises the
 * AttributeError of `.get`. */
static const PyJson *dget(const PyJson *d, const char *key)
{
    if (!d) return NULL;
    if (pyjson_type(d) != PYJSON_OBJECT) mismatch_triage_raise("AttributeError", "'%s' object has no attribute 'get'", type_name(d));
    return pyjson_obj_get(d, key);
}

/* d[key], with Python's KeyError and TypeError. */
static const PyJson *subscript(const PyJson *d, const char *key)
{
    switch (d ? pyjson_type(d) : PYJSON_NULL) {
    case PYJSON_OBJECT: {
        const PyJson *v = pyjson_obj_get(d, key);
        if (!v) {
            StrBuf sb;
            sb_init(&sb);
            mismatch_triage_str_repr_sb(&sb, key, strlen(key));
            mismatch_triage_raise("KeyError", "%s", sb.s);
        }
        return v;
    }
    case PYJSON_ARRAY: mismatch_triage_raise("TypeError", "list indices must be integers or slices, not str");
    case PYJSON_STRING: mismatch_triage_raise("TypeError", "string indices must be integers, not 'str'");
    default: mismatch_triage_raise("TypeError", "'%s' object is not subscriptable", type_name(d));
    }
}

/* `needle in container` for a str needle; NULL stands for the empty str (`x or ""`). */
static bool in_op(const char *needle, const PyJson *container)
{
    if (!container) return needle[0] == '\0';
    switch (pyjson_type(container)) {
    case PYJSON_STRING: {
        const char *s = pyjson_get_str(container);
        size_t n = pyjson_get_strlen(container), m = strlen(needle);
        if (m == 0) return true;
        for (size_t i = 0; i + m <= n; i++) {
            if (memcmp(s + i, needle, m) == 0) return true;
        }
        return false;
    }
    case PYJSON_ARRAY:
        for (size_t i = 0; i < pyjson_arr_len(container); i++) {
            if (str_eq(pyjson_arr_get(container, i), needle)) return true;
        }
        return false;
    case PYJSON_OBJECT: return pyjson_obj_get(container, needle) != NULL;
    default:
        mismatch_triage_raise("TypeError", "argument of type '%s' is not a container or iterable", type_name(container));
    }
}

void mismatch_triage_str_sb(StrBuf *sb, const PyJson *v)
{
    switch (v ? pyjson_type(v) : PYJSON_NULL) {
    case PYJSON_NULL: sb_puts(sb, "None"); return;
    case PYJSON_BOOL: sb_puts(sb, pyjson_get_bool(v) ? "True" : "False"); return;
    case PYJSON_INT: sb_printf(sb, "%lld", (long long)pyjson_get_int(v)); return;
    case PYJSON_FLOAT: pyfloat_repr_sb(sb, pyjson_get_float(v)); return;
    case PYJSON_STRING: sb_puts(sb, jstr(v)); return;
    default: util_die("mismatch_triage: str() of a %s is not supported", type_name(v));
    }
}

void mismatch_triage_repr_sb(StrBuf *sb, const PyJson *v)
{
    if (is_type(v, PYJSON_STRING)) {
        mismatch_triage_str_repr_sb(sb, jstr(v), pyjson_get_strlen(v));
        return;
    }
    if (is_type(v, PYJSON_ARRAY) || is_type(v, PYJSON_OBJECT)) util_die("mismatch_triage: repr() of a %s is not supported", type_name(v));
    mismatch_triage_str_sb(sb, v);
}

size_t mismatch_triage_iter_len(const PyJson *v)
{
    switch (v ? pyjson_type(v) : PYJSON_NULL) {
    case PYJSON_ARRAY: return pyjson_arr_len(v);
    case PYJSON_OBJECT:
        if (pyjson_obj_len(v)) mismatch_triage_raise("AttributeError", "'str' object has no attribute 'get'");
        return 0;
    case PYJSON_STRING:
        if (pyjson_get_strlen(v)) mismatch_triage_raise("AttributeError", "'str' object has no attribute 'get'");
        return 0;
    default: mismatch_triage_raise("TypeError", "'%s' object is not iterable", type_name(v));
    }
}

/* ---- numbers: Python's exact int and float comparisons ---- */

/* An int as a sign and a 64-bit magnitude, so that -x and abs(x) of any int64_t are exact. */
typedef struct {
    bool is_float;
    double f;
    bool neg;     /* the int is -mag when set */
    uint64_t mag; /* never 0 when neg is set */
} Num;

static Num num_of(const PyJson *v)
{
    Num n = {false, 0.0, false, 0};
    if (pyjson_type(v) == PYJSON_FLOAT) {
        n.is_float = true;
        n.f = pyjson_get_float(v);
    } else {
        int64_t i = pyjson_get_int(v);
        n.neg = i < 0;
        n.mag = i < 0 ? (uint64_t)0 - (uint64_t)i : (uint64_t)i;
    }
    return n;
}

static Num num_neg(Num a)
{
    if (a.is_float) a.f = -a.f;
    else if (a.mag) a.neg = !a.neg;
    return a;
}

static Num num_abs(Num a)
{
    if (a.is_float) a.f = fabs(a.f);
    else a.neg = false;
    return a;
}

static int cmp_ints(bool an, uint64_t am, bool bn, uint64_t bm)
{
    if (an != bn) return an ? -1 : 1;
    if (am == bm) return 0;
    return (am < bm) != an ? -1 : 1;
}

/* An int against a finite or infinite non-NaN float, exactly. */
static int cmp_int_float(bool neg, uint64_t mag, double f)
{
    double fl;
    bool fneg;
    uint64_t fmag;
    int c;
    if (f >= 18446744073709551616.0) return -1;
    if (f <= -18446744073709551616.0) return 1;
    fl = floor(f);
    fneg = fl < 0;
    fmag = (uint64_t)fabs(fl);
    if (fmag == 0) fneg = false;
    c = cmp_ints(neg, mag, fneg, fmag);
    if (c) return c;
    return f != fl ? -1 : 0;
}

/* -1, 0 or 1, or 2 when the two are unordered (a NaN). */
static int num_cmp(Num a, Num b)
{
    if (a.is_float && isnan(a.f)) return 2;
    if (b.is_float && isnan(b.f)) return 2;
    if (a.is_float && b.is_float) return a.f < b.f ? -1 : a.f > b.f ? 1 : 0;
    if (!a.is_float && !b.is_float) return cmp_ints(a.neg, a.mag, b.neg, b.mag);
    if (!a.is_float) return cmp_int_float(a.neg, a.mag, b.f);
    return -cmp_int_float(b.neg, b.mag, a.f);
}

static void fmt_g(StrBuf *sb, const PyJson *v)
{
    /* f"{v:+g}": an int formats as the float it converts to (round half to even, as int64 to double rounds) */
    double d = pyjson_type(v) == PYJSON_FLOAT ? pyjson_get_float(v) : (double)pyjson_get_int(v);
    pyfloat_format_sb(sb, d, "+g");
}

/* ---- the module ---- */

bool mismatch_triage_is_number(const PyJson *v)
{
    return is_type(v, PYJSON_INT) || is_type(v, PYJSON_FLOAT);
}

static bool num_nonzero(const PyJson *v)
{
    return pyjson_type(v) == PYJSON_INT ? pyjson_get_int(v) != 0 : pyjson_get_float(v) != 0.0;
}

static bool list_has(const StrList *l, const char *s)
{
    for (size_t i = 0; i < l->n; i++) {
        if (!strcmp(l->v[i], s)) return true;
    }
    return false;
}

StrList mismatch_triage_number_columns(const PyJson *entry)
{
    StrList cols = {0};
    const PyJson *deltas = or_empty(dget(entry, "deltas"));
    if (!deltas) return cols;
    if (pyjson_type(deltas) != PYJSON_OBJECT) mismatch_triage_raise("AttributeError", "'%s' object has no attribute 'items'", type_name(deltas));
    for (size_t i = 0; i < pyjson_obj_len(deltas); i++) {
        const PyJson *v = pyjson_obj_val(deltas, i);
        if (mismatch_triage_is_number(v) && num_nonzero(v)) strlist_push(&cols, jkey(deltas, i));
    }
    return cols;
}

char *mismatch_triage_row_key(const PyJson *entry)
{
    StrBuf sb;
    const PyJson *c = subscript(entry, "char");
    const PyJson *m = subscript(entry, "move_id");
    sb_init(&sb);
    mismatch_triage_str_sb(&sb, c);
    sb_putc(&sb, ':');
    mismatch_triage_str_sb(&sb, m);
    return take(&sb);
}

MismatchTriageRows mismatch_triage_real_rows(const PyJson *entries)
{
    MismatchTriageRows rows = {0};
    size_t n = mismatch_triage_iter_len(entries);
    for (size_t i = 0; i < n; i++) {
        const PyJson *e = pyjson_arr_get(entries, i);
        const PyJson *ch;
        bool abyss = false;
        StrList cols;
        if (!str_eq(dget(e, "status"), "OK")) continue;
        ch = dget(e, "char");
        if (is_type(ch, PYJSON_ARRAY) || is_type(ch, PYJSON_OBJECT))
            mismatch_triage_raise("TypeError", "cannot use '%s' as a set element (unhashable type: '%s')", type_name(ch), type_name(ch));
        for (size_t k = 0; k < MISMATCH_TRIAGE_NABYSS; k++) {
            if (str_eq(ch, mismatch_triage_abyss[k])) abyss = true;
        }
        if (abyss) continue;
        cols = mismatch_triage_number_columns(e);
        if (cols.n) VEC_PUSH(&rows, e);
        strlist_free(&cols);
    }
    return rows;
}

bool mismatch_triage_normal_kind(const PyJson *entry)
{
    const PyJson *kind = dget(entry, "kind");
    return str_eq(kind, "NORM") || str_eq(kind, "CMD");
}

/* cols <= {the given names} */
static bool subset_of(const StrList *cols, const char *const *names, size_t n)
{
    for (size_t i = 0; i < cols->n; i++) {
        bool found = false;
        for (size_t k = 0; k < n; k++) {
            if (!strcmp(cols->v[i], names[k])) found = true;
        }
        if (!found) return false;
    }
    return true;
}

static const char *bucket_of(const PyJson *entry, const StrList *cols)
{
    static const char *const hit_blk[] = {"hit", "blk"};
    static const char *const st_hit_blk[] = {"st", "hit", "blk"};
    const PyJson *note = or_empty(dget(entry, "note"));
    const PyJson *kind = dget(entry, "kind");
    const PyJson *computed = or_empty(dget(entry, "computed"));
    const PyJson *deltas = or_empty(dget(entry, "deltas"));
    bool proj = str_eq(dget(computed, "act"), "-");
    if (in_op("chain", note) && mismatch_triage_normal_kind(entry)) return "chain";
    if (in_op("non_attack", note)) return "busy";
    if (subset_of(cols, hit_blk, 2)) return proj ? "adv-proj" : mismatch_triage_normal_kind(entry) ? "adv-normal" : "adv-special";
    if (proj) {
        const PyJson *st = dget(deltas, "st"), *rec = dget(deltas, "rec");
        if (mismatch_triage_is_number(st) && mismatch_triage_is_number(rec) && num_cmp(num_of(st), num_neg(num_of(rec))) == 0)
            return "proj-spawn";
        return str_eq(kind, "HYPER") ? "proj-hyper" : "proj-special";
    }
    if (str_eq(dget(computed, "rec"), "-")) return str_eq(kind, "HYPER") ? "open-hyper" : "open-special";
    if (list_has(cols, "st") && subset_of(cols, st_hit_blk, 3)) return "startup";
    if (list_has(cols, "rec") && !list_has(cols, "st") && !list_has(cols, "act")) return "recovery";
    return "mixed";
}

const char *mismatch_triage_bucket_of(const PyJson *entry)
{
    /* number_columns comes before computed.get, as in the Python: its error, if any, wins */
    StrList cols = mismatch_triage_number_columns(entry);
    const char *b = bucket_of(entry, &cols);
    strlist_free(&cols);
    return b;
}

unsigned mismatch_triage_tags_of(const PyJson *entry)
{
    unsigned tags = 0;
    const PyJson *st = dget(or_empty(dget(entry, "deltas")), "st");
    if (mismatch_triage_is_number(st)) {
        Num minus_one = {false, 0.0, true, 1};
        if (num_cmp(num_of(st), minus_one) == 0) tags |= MISMATCH_TRIAGE_TAG_ST1;
    }
    if (mismatch_triage_truthy(dget(entry, "air"))) tags |= MISMATCH_TRIAGE_TAG_AIR;
    if (mismatch_triage_truthy(dget(entry, "code_timers"))) tags |= MISMATCH_TRIAGE_TAG_TIMERS;
    return tags;
}

static int cmp_str_ptr(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

StrList mismatch_triage_ordered(const StrList *cols)
{
    StrList out = {0}, rest = {0};
    for (size_t k = 0; k < MISMATCH_TRIAGE_NCOLUMNS; k++) {
        if (list_has(cols, mismatch_triage_columns[k])) strlist_push(&out, mismatch_triage_columns[k]);
    }
    for (size_t i = 0; i < cols->n; i++) {
        bool known = false;
        for (size_t k = 0; k < MISMATCH_TRIAGE_NCOLUMNS; k++) {
            if (!strcmp(cols->v[i], mismatch_triage_columns[k])) known = true;
        }
        if (!known && !list_has(&rest, cols->v[i])) strlist_push(&rest, cols->v[i]); /* the Python's cols is a set */
    }
    if (rest.n) qsort(rest.v, rest.n, sizeof rest.v[0], cmp_str_ptr); /* strcmp orders UTF-8 by code point, as Python sorts str */
    for (size_t i = 0; i < rest.n; i++) strlist_push(&out, rest.v[i]);
    strlist_free(&rest);
    return out;
}

static void fmt_deltas_sb(StrBuf *sb, const PyJson *entry)
{
    const PyJson *d = or_empty(dget(entry, "deltas"));
    StrList nc = mismatch_triage_number_columns(entry);
    StrList cols = mismatch_triage_ordered(&nc);
    for (size_t i = 0; i < cols.n; i++) {
        if (i) sb_puts(sb, ", ");
        sb_printf(sb, "%s ", cols.v[i]);
        fmt_g(sb, subscript(d, cols.v[i]));
    }
    strlist_free(&nc);
    strlist_free(&cols);
}

char *mismatch_triage_fmt_deltas(const PyJson *entry)
{
    StrBuf sb;
    sb_init(&sb);
    fmt_deltas_sb(&sb, entry);
    return take(&sb);
}

char *mismatch_triage_fmt_values(const PyJson *values)
{
    const PyJson *v = or_empty(values);
    const PyJson *items[MISMATCH_TRIAGE_NCOLUMNS];
    StrBuf sb;
    for (size_t k = 0; k < MISMATCH_TRIAGE_NCOLUMNS; k++) items[k] = dget(v, mismatch_triage_columns[k]);
    sb_init(&sb);
    for (size_t k = 0; k < MISMATCH_TRIAGE_NCOLUMNS; k++) {
        if (items[k] && !is_type(items[k], PYJSON_STRING)) {
            sb_free(&sb);
            mismatch_triage_raise("TypeError", "sequence item %zu: expected str instance, %s found", k, type_name(items[k]));
        }
        if (k) sb_putc(&sb, '/');
        sb_puts(&sb, items[k] ? jstr(items[k]) : "-");
    }
    return take(&sb);
}

char *mismatch_triage_cell(const char *text)
{
    return util_replace(text, "|", "\\|");
}

static void ref_repr(StrBuf *sb, const char *s)
{
    mismatch_triage_str_repr_sb(sb, s, strlen(s));
}

void mismatch_triage_check_causes(const PyJson *causes)
{
    if (!is_type(causes, PYJSON_OBJECT)) mismatch_triage_raise("AttributeError", "'%s' object has no attribute 'items'", type_name(causes));
    for (size_t i = 0; i < pyjson_obj_len(causes); i++) {
        const char *key = jkey(causes, i);
        const PyJson *c = pyjson_obj_val(causes, i);
        StrBuf sb;
        sb_init(&sb);
        if (!is_type(c, PYJSON_OBJECT) || !mismatch_triage_truthy(pyjson_obj_get(c, "source"))) {
            ref_repr(&sb, key);
            mismatch_triage_raise("ValueError", "mismatch cause %s has no source", sb.s);
        }
        {
            const PyJson *kind = pyjson_obj_get(c, "kind");
            bool ok = false;
            if (!kind) {
                sb_free(&sb);
                continue;
            }
            for (size_t k = 0; k < MISMATCH_TRIAGE_NCAUSE_KINDS; k++) {
                if (str_eq(kind, mismatch_triage_cause_kinds[k])) ok = true;
            }
            if (!ok) {
                ref_repr(&sb, key);
                sb_puts(&sb, " has kind ");
                mismatch_triage_repr_sb(&sb, kind);
                mismatch_triage_raise("ValueError", "mismatch cause %s, not one of situational, residual", sb.s);
            }
        }
        sb_free(&sb);
    }
}

static bool in_causes(const PyJson *causes, const char *key)
{
    return pyjson_obj_get(causes, key) != NULL;
}

/* One table line of the ledger for the real row e. */
static void ledger_row_sb(StrBuf *sb, const PyJson *e, const PyJson *causes)
{
    char *key = mismatch_triage_row_key(e);
    StrBuf move, cause;
    const PyJson *c;
    char *cell;
    unsigned tags;
    bool first = true;
    sb_init(&move);
    sb_init(&cause);
    if (mismatch_triage_truthy(dget(e, "name")) || mismatch_triage_truthy(dget(e, "move"))) {
        const PyJson *name = dget(e, "name"), *mv = dget(e, "move");
        if (name) mismatch_triage_str_sb(&move, name);
        sb_puts(&move, ": ");
        if (mv) mismatch_triage_str_sb(&move, mv);
    }
    c = pyjson_obj_get(causes, key);
    if (c) { /* a cause is a non-empty dict: check_causes saw its source */
        const PyJson *text = pyjson_obj_get(c, "cause");
        if (text) mismatch_triage_str_sb(&cause, text);
        sb_puts(&cause, " (");
        if (mismatch_triage_truthy(pyjson_obj_get(c, "kind"))) {
            const PyJson *kind = pyjson_obj_get(c, "kind");
            if (!is_type(kind, PYJSON_STRING))
                mismatch_triage_raise("TypeError", "unsupported operand type(s) for +: '%s' and 'str'", type_name(kind));
            sb_puts(&cause, jstr(kind));
            sb_puts(&cause, ", ");
        }
        sb_putc(&cause, '`');
        mismatch_triage_str_sb(&cause, subscript(c, "source"));
        sb_puts(&cause, "`)");
    }
    sb_printf(sb, "| `%s` | ", key);
    cell = mismatch_triage_cell(move.s);
    sb_puts(sb, cell);
    free(cell);
    sb_puts(sb, " | ");
    fmt_deltas_sb(sb, e);
    sb_puts(sb, " | ");
    tags = mismatch_triage_tags_of(e);
    for (size_t t = 0; t < MISMATCH_TRIAGE_NTAGS; t++) {
        if (!(tags & (1u << t))) continue;
        if (!first) sb_puts(sb, ", ");
        sb_puts(sb, mismatch_triage_tags[t]);
        first = false;
    }
    sb_puts(sb, " | ");
    cell = mismatch_triage_cell(cause.s);
    sb_puts(sb, cell);
    free(cell);
    sb_puts(sb, " |\n");
    sb_free(&move);
    sb_free(&cause);
    free(key);
}

/* _by_bucket: the rows of each bucket, in the order of mismatch_triage_buckets. */
static void by_bucket_of(const MismatchTriageRows *rows, MismatchTriageRows by_bucket[MISMATCH_TRIAGE_NBUCKETS])
{
    memset(by_bucket, 0, MISMATCH_TRIAGE_NBUCKETS * sizeof by_bucket[0]);
    for (size_t i = 0; i < rows->n; i++) {
        const char *b = mismatch_triage_bucket_of(rows->v[i]);
        for (size_t k = 0; k < MISMATCH_TRIAGE_NBUCKETS; k++) {
            if (!strcmp(b, mismatch_triage_buckets[k])) VEC_PUSH(&by_bucket[k], rows->v[i]);
        }
    }
}

/* _bucket_sections: each bucket's heading with its count and the table of its rows, each part after a blank line. */
static void bucket_sections_sb(StrBuf *sb, const MismatchTriageRows *rows, const PyJson *causes)
{
    MismatchTriageRows by_bucket[MISMATCH_TRIAGE_NBUCKETS];
    by_bucket_of(rows, by_bucket);
    for (size_t k = 0; k < MISMATCH_TRIAGE_NBUCKETS; k++) {
        if (!by_bucket[k].n) continue;
        sb_printf(sb, "\n## %s (%zu)\n\n| Row | Move | Deltas | Tags | Cause |\n|-----|------|--------|------|-------|\n",
                  mismatch_triage_buckets[k], by_bucket[k].n);
        for (size_t i = 0; i < by_bucket[k].n; i++) ledger_row_sb(sb, by_bucket[k].v[i], causes);
    }
    for (size_t k = 0; k < MISMATCH_TRIAGE_NBUCKETS; k++) VEC_FREE(&by_bucket[k]);
}

MismatchTriageFiles mismatch_triage_ledger(const PyJson *entries, const PyJson *causes)
{
    MismatchTriageRows rows, by_bucket[MISMATCH_TRIAGE_NBUCKETS];
    MismatchTriageFiles files = {0};
    StrList keys = {0}, chars = {0};
    StrBuf sb;
    size_t explained = 0;
    StrMap row_keys, char_index;
    StrList stale = {0};
    VEC(MismatchTriageRows) groups = {0};
    mismatch_triage_check_causes(causes);
    rows = mismatch_triage_real_rows(entries);
    by_bucket_of(&rows, by_bucket);
    for (size_t i = 0; i < rows.n; i++) {
        char *key = mismatch_triage_row_key(rows.v[i]);
        if (in_causes(causes, key)) explained++;
        VEC_PUSH(&keys, key);
    }
    sb_init(&sb);
    sb_puts(&sb, "# Mismatch triage\n\n");
    sb_printf(&sb,
              "%zu real disagreement(s) in `mismatches/`: status OK, Abyss left out, and a column where both sides hold "
              "a different number. Written by `tools/c/build/mismatch_triage ledger`; the causes come from `mismatch_causes/`.\n",
              rows.n);
    sb_puts(&sb, "\n| Bucket | Rows | Explained | Open |\n|--------|-----:|----------:|-----:|\n");
    for (size_t k = 0; k < MISMATCH_TRIAGE_NBUCKETS; k++) {
        size_t n = by_bucket[k].n, x = 0;
        if (!n) continue;
        for (size_t i = 0; i < n; i++) {
            char *key = mismatch_triage_row_key(by_bucket[k].v[i]);
            if (in_causes(causes, key)) x++;
            free(key);
        }
        sb_printf(&sb, "| %s | %zu | %zu | %zu |\n", mismatch_triage_buckets[k], n, x, n - x);
    }
    sb_printf(&sb, "| total | %zu | %zu | %zu |\n", rows.n, explained, rows.n - explained);
    sb_puts(&sb, "\n| Tag | Rows |\n|-----|-----:|\n");
    for (size_t t = 0; t < MISMATCH_TRIAGE_NTAGS; t++) {
        size_t n = 0;
        for (size_t i = 0; i < rows.n; i++) {
            if (mismatch_triage_tags_of(rows.v[i]) & (1u << t)) n++;
        }
        sb_printf(&sb, "| %s | %zu |\n", mismatch_triage_tags[t], n);
    }
    /* by_char: the rows of each character, f"{e['char']}", in the order of their first row */
    smap_init(&char_index);
    for (size_t i = 0; i < rows.n; i++) {
        StrBuf ch;
        SmapVal at;
        sb_init(&ch);
        mismatch_triage_str_sb(&ch, subscript(rows.v[i], "char"));
        if (!smap_get(&char_index, ch.s, &at)) {
            MismatchTriageRows none = {0};
            at = smap_val_i((int64_t)groups.n);
            smap_set(&char_index, ch.s, at);
            VEC_PUSH(&groups, none);
            strlist_push(&chars, ch.s);
        }
        VEC_PUSH(&groups.v[at.i], rows.v[i]);
        sb_free(&ch);
    }
    sb_puts(&sb, "\n## Characters\n\n| Character | Rows | Explained | Open |\n|-----------|-----:|----------:|-----:|\n");
    {
        StrList sorted = {0};
        for (size_t i = 0; i < chars.n; i++) strlist_push(&sorted, chars.v[i]);
        if (sorted.n > 1) qsort(sorted.v, sorted.n, sizeof sorted.v[0], cmp_str_ptr);
        for (size_t i = 0; i < sorted.n; i++) {
            SmapVal at;
            const MismatchTriageRows *group;
            const PyJson *name;
            StrBuf nm, page, fname;
            char *cell;
            size_t x = 0;
            smap_get(&char_index, sorted.v[i], &at);
            group = &groups.v[at.i];
            sb_init(&nm);
            name = dget(group->v[0], "name");
            if (name) mismatch_triage_str_sb(&nm, name);
            for (size_t j = 0; j < group->n; j++) {
                char *key = mismatch_triage_row_key(group->v[j]);
                if (in_causes(causes, key)) x++;
                free(key);
            }
            cell = mismatch_triage_cell(nm.s);
            sb_printf(&sb, "| [%s (%s)](char_%s.md) | %zu | %zu | %zu |\n", cell, sorted.v[i], sorted.v[i], group->n, x, group->n - x);
            free(cell);
            sb_init(&page);
            sb_printf(&page, "# Mismatch triage: %s (%s)\n", nm.s, sorted.v[i]);
            bucket_sections_sb(&page, group, causes);
            sb_init(&fname);
            sb_printf(&fname, "char_%s.md", sorted.v[i]);
            strlist_push(&files.names, fname.s);
            VEC_PUSH(&files.texts, take(&page));
            sb_free(&fname);
            sb_free(&nm);
        }
        strlist_free(&sorted);
    }
    smap_init(&row_keys);
    for (size_t i = 0; i < keys.n; i++) smap_set(&row_keys, keys.v[i], smap_val_i(1));
    for (size_t i = 0; i < pyjson_obj_len(causes); i++) {
        const char *k = jkey(causes, i);
        if (!smap_get(&row_keys, k, NULL)) strlist_push(&stale, k);
    }
    if (stale.n) {
        qsort(stale.v, stale.n, sizeof stale.v[0], cmp_str_ptr);
        sb_puts(&sb, "\n## Causes without a real row\n\n");
        for (size_t i = 0; i < stale.n; i++) sb_printf(&sb, "- `%s`\n", stale.v[i]);
    }
    /* INDEX.md first, then the character files in id order */
    strlist_push(&files.names, "INDEX.md");
    VEC_PUSH(&files.texts, take(&sb));
    for (size_t i = files.names.n - 1; i > 0; i--) {
        char *n = files.names.v[i], *t = files.texts.v[i];
        files.names.v[i] = files.names.v[i - 1];
        files.texts.v[i] = files.texts.v[i - 1];
        files.names.v[i - 1] = n;
        files.texts.v[i - 1] = t;
    }
    for (size_t i = 0; i < groups.n; i++) VEC_FREE(&groups.v[i]);
    VEC_FREE(&groups);
    smap_free(&char_index);
    smap_free(&row_keys);
    strlist_free(&stale);
    strlist_free(&keys);
    strlist_free(&chars);
    for (size_t k = 0; k < MISMATCH_TRIAGE_NBUCKETS; k++) VEC_FREE(&by_bucket[k]);
    VEC_FREE(&rows);
    return files;
}

void mismatch_triage_files_free(MismatchTriageFiles *f)
{
    strlist_free(&f->names);
    strlist_free(&f->texts);
}

/* ---- gate ---- */

static bool allowed(const StrList *allow, const char *key)
{
    return allow && list_has(allow, key);
}

StrList mismatch_triage_gate(const PyJson *base, const PyJson *new_, const StrList *allow)
{
    StrList out = {0};
    MismatchTriageRows brows = mismatch_triage_real_rows(base), nrows;
    StrMap before, after;
    size_t n;
    smap_init(&before);
    for (size_t i = 0; i < brows.n; i++) {
        char *key = mismatch_triage_row_key(brows.v[i]);
        smap_set(&before, key, smap_val_p((void *)brows.v[i])); /* a repeated key keeps its first place and takes the last entry */
        free(key);
    }
    nrows = mismatch_triage_real_rows(new_);
    for (size_t i = 0; i < nrows.n; i++) {
        const PyJson *e = nrows.v[i];
        char *key = mismatch_triage_row_key(e);
        SmapVal ov;
        StrBuf sb;
        if (allowed(allow, key)) {
            free(key);
            continue;
        }
        sb_init(&sb);
        if (!smap_get(&before, key, &ov)) {
            sb_printf(&sb, "%s: entered the report (", key);
            fmt_deltas_sb(&sb, e);
            sb_putc(&sb, ')');
            strlist_push(&out, sb.s);
        } else {
            const PyJson *old = ov.p;
            StrList old_cols = mismatch_triage_number_columns(old);
            StrList nc = mismatch_triage_number_columns(e);
            StrList cols = mismatch_triage_ordered(&nc);
            for (size_t c = 0; c < cols.n; c++) {
                const PyJson *d = subscript(subscript(e, "deltas"), cols.v[c]);
                sb_clear(&sb);
                if (!list_has(&old_cols, cols.v[c])) {
                    sb_printf(&sb, "%s: %s differs now (", key, cols.v[c]);
                    fmt_g(&sb, d);
                    sb_putc(&sb, ')');
                    strlist_push(&out, sb.s);
                } else {
                    const PyJson *o = subscript(subscript(old, "deltas"), cols.v[c]);
                    if (num_cmp(num_abs(num_of(d)), num_abs(num_of(o))) == 1) {
                        sb_printf(&sb, "%s: %s moved further from the measurement (", key, cols.v[c]);
                        fmt_g(&sb, o);
                        sb_puts(&sb, " to ");
                        fmt_g(&sb, d);
                        sb_putc(&sb, ')');
                        strlist_push(&out, sb.s);
                    }
                }
            }
            strlist_free(&old_cols);
            strlist_free(&nc);
            strlist_free(&cols);
        }
        sb_free(&sb);
        free(key);
    }
    smap_init(&after);
    n = mismatch_triage_iter_len(new_);
    for (size_t i = 0; i < n; i++) {
        const PyJson *e = pyjson_arr_get(new_, i);
        char *key = mismatch_triage_row_key(e);
        smap_set(&after, key, smap_val_p((void *)e));
        free(key);
    }
    {
        size_t it = 0;
        const char *key;
        SmapVal ov;
        while (smap_next(&before, &it, &key, &ov)) {
            const PyJson *old = ov.p;
            SmapVal av;
            const PyJson *a = smap_get(&after, key, &av) ? av.p : NULL;
            const PyJson *deltas = or_empty(dget(or_empty(a), "deltas"));
            StrList nc, cols;
            if (allowed(allow, key)) continue;
            nc = mismatch_triage_number_columns(old);
            cols = mismatch_triage_ordered(&nc);
            for (size_t c = 0; c < cols.n; c++) {
                if (deltas && in_op(cols.v[c], deltas) && is_type(subscript(deltas, cols.v[c]), PYJSON_NULL)) {
                    StrBuf sb;
                    sb_init(&sb);
                    sb_printf(&sb, "%s: %s lost its number (", key, cols.v[c]);
                    fmt_g(&sb, subscript(subscript(old, "deltas"), cols.v[c]));
                    sb_puts(&sb, " to a blank)");
                    strlist_push(&out, sb.s);
                    sb_free(&sb);
                }
            }
            strlist_free(&nc);
            strlist_free(&cols);
        }
    }
    smap_free(&before);
    smap_free(&after);
    VEC_FREE(&brows);
    VEC_FREE(&nrows);
    return out;
}
