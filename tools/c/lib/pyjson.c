/* pyjson: Python's json module in C. The scanner follows CPython's _json.c (Python 3.15), the encoder follows json.encoder,
 * so the error texts, the positions and the output bytes agree. See pyjson.h for the differences. */
#include "pyjson.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pyfloat.h"
#include "util.h"

#define MAX_DEPTH 1000

struct PyJson {
    PyJsonType type;
    bool flag; /* the value of a bool; for a float, "this is the shared NaN of a NaN literal" */
    int64_t i;
    double d;
    char *s; /* a string */
    size_t slen;
    size_t n, cap;   /* array items or object entries */
    PyJson **vals;   /* array items, or object values */
    char **keys;     /* object keys */
    size_t *klens;
    uint32_t *hashes;
    uint32_t *slots; /* object index: entry index + 1, 0 for empty */
    size_t nslots;
};

static PyJson *new_value(PyJsonType type)
{
    PyJson *v = util_xcalloc(1, sizeof *v);
    v->type = type;
    return v;
}

PyJson *pyjson_new_null(void)
{
    return new_value(PYJSON_NULL);
}

PyJson *pyjson_new_bool(bool b)
{
    PyJson *v = new_value(PYJSON_BOOL);
    v->flag = b;
    return v;
}

PyJson *pyjson_new_int(int64_t i)
{
    PyJson *v = new_value(PYJSON_INT);
    v->i = i;
    return v;
}

PyJson *pyjson_new_float(double d)
{
    PyJson *v = new_value(PYJSON_FLOAT);
    v->d = d;
    return v;
}

PyJson *pyjson_new_string(const char *s, size_t len)
{
    PyJson *v = new_value(PYJSON_STRING);
    v->s = util_xmalloc(len + 1);
    if (len) memcpy(v->s, s, len);
    v->s[len] = '\0';
    v->slen = len;
    return v;
}

PyJson *pyjson_new_cstr(const char *s)
{
    return pyjson_new_string(s, strlen(s));
}

PyJson *pyjson_new_array(void)
{
    return new_value(PYJSON_ARRAY);
}

PyJson *pyjson_new_object(void)
{
    return new_value(PYJSON_OBJECT);
}

void pyjson_free(PyJson *v)
{
    if (!v) return;
    if (v->type == PYJSON_ARRAY || v->type == PYJSON_OBJECT) {
        for (size_t k = 0; k < v->n; k++) {
            pyjson_free(v->vals[k]);
            if (v->type == PYJSON_OBJECT) free(v->keys[k]);
        }
        free(v->vals);
        free(v->keys);
        free(v->klens);
        free(v->hashes);
        free(v->slots);
    } else if (v->type == PYJSON_STRING) {
        free(v->s);
    }
    free(v);
}

PyJson *pyjson_copy(const PyJson *v)
{
    PyJson *c;
    switch (v->type) {
    case PYJSON_STRING:
        return pyjson_new_string(v->s, v->slen);
    case PYJSON_ARRAY:
        c = pyjson_new_array();
        for (size_t k = 0; k < v->n; k++) pyjson_arr_append(c, pyjson_copy(v->vals[k]));
        return c;
    case PYJSON_OBJECT:
        c = pyjson_new_object();
        for (size_t k = 0; k < v->n; k++) pyjson_obj_set_n(c, v->keys[k], v->klens[k], pyjson_copy(v->vals[k]));
        return c;
    default:
        c = new_value(v->type);
        c->flag = v->flag;
        c->i = v->i;
        c->d = v->d;
        return c;
    }
}

/* ---- getters ---- */

static void need_type(const PyJson *v, PyJsonType t, const char *what)
{
    if (v->type != t) util_die("pyjson: %s called on the wrong type", what);
}

PyJsonType pyjson_type(const PyJson *v)
{
    return v->type;
}

bool pyjson_get_bool(const PyJson *v)
{
    need_type(v, PYJSON_BOOL, "pyjson_get_bool");
    return v->flag;
}

int64_t pyjson_get_int(const PyJson *v)
{
    need_type(v, PYJSON_INT, "pyjson_get_int");
    return v->i;
}

double pyjson_get_float(const PyJson *v)
{
    need_type(v, PYJSON_FLOAT, "pyjson_get_float");
    return v->d;
}

const char *pyjson_get_str(const PyJson *v)
{
    need_type(v, PYJSON_STRING, "pyjson_get_str");
    return v->s;
}

size_t pyjson_get_strlen(const PyJson *v)
{
    need_type(v, PYJSON_STRING, "pyjson_get_strlen");
    return v->slen;
}

/* ---- arrays ---- */

size_t pyjson_arr_len(const PyJson *arr)
{
    need_type(arr, PYJSON_ARRAY, "pyjson_arr_len");
    return arr->n;
}

PyJson *pyjson_arr_get(const PyJson *arr, size_t i)
{
    need_type(arr, PYJSON_ARRAY, "pyjson_arr_get");
    if (i >= arr->n) util_die("pyjson_arr_get: index %zu out of range (length %zu)", i, arr->n);
    return arr->vals[i];
}

static void grow(PyJson *c)
{
    if (c->n < c->cap) return;
    c->cap = c->cap ? c->cap * 2 : 4;
    c->vals = util_xrealloc(c->vals, c->cap * sizeof *c->vals);
    if (c->type == PYJSON_OBJECT) {
        c->keys = util_xrealloc(c->keys, c->cap * sizeof *c->keys);
        c->klens = util_xrealloc(c->klens, c->cap * sizeof *c->klens);
        c->hashes = util_xrealloc(c->hashes, c->cap * sizeof *c->hashes);
    }
}

void pyjson_arr_append(PyJson *arr, PyJson *item)
{
    need_type(arr, PYJSON_ARRAY, "pyjson_arr_append");
    grow(arr);
    arr->vals[arr->n++] = item;
}

/* ---- objects: entries in insertion order plus an open-addressing index ---- */

static uint32_t key_hash(const char *k, size_t n)
{
    uint64_t h = util_fnv1a64(k, n);
    return (uint32_t)(h ^ (h >> 32));
}

static void index_rebuild(PyJson *o, size_t want)
{
    size_t ns = 16;
    while (ns < want * 2) ns *= 2;
    free(o->slots);
    o->slots = util_xcalloc(ns, sizeof *o->slots);
    o->nslots = ns;
    for (size_t k = 0; k < o->n; k++) {
        size_t s = o->hashes[k] & (ns - 1);
        while (o->slots[s]) s = (s + 1) & (ns - 1);
        o->slots[s] = (uint32_t)(k + 1);
    }
}

/* The entry index of key, or -1. */
static long obj_find(const PyJson *o, const char *k, size_t kl, uint32_t h)
{
    if (!o->nslots) return -1;
    size_t s = h & (o->nslots - 1);
    while (o->slots[s]) {
        size_t e = o->slots[s] - 1;
        if (o->hashes[e] == h && o->klens[e] == kl && memcmp(o->keys[e], k, kl) == 0) return (long)e;
        s = (s + 1) & (o->nslots - 1);
    }
    return -1;
}

size_t pyjson_obj_len(const PyJson *obj)
{
    need_type(obj, PYJSON_OBJECT, "pyjson_obj_len");
    return obj->n;
}

void pyjson_obj_set_n(PyJson *obj, const char *key, size_t keylen, PyJson *val)
{
    need_type(obj, PYJSON_OBJECT, "pyjson_obj_set");
    uint32_t h = key_hash(key, keylen);
    long e = obj_find(obj, key, keylen, h);
    if (e >= 0) {
        pyjson_free(obj->vals[e]);
        obj->vals[e] = val;
        return;
    }
    grow(obj);
    size_t k = obj->n++;
    obj->keys[k] = util_xmalloc(keylen + 1);
    if (keylen) memcpy(obj->keys[k], key, keylen);
    obj->keys[k][keylen] = '\0';
    obj->klens[k] = keylen;
    obj->hashes[k] = h;
    obj->vals[k] = val;
    if (!obj->nslots || obj->n * 2 > obj->nslots) {
        index_rebuild(obj, obj->n);
    } else {
        size_t s = h & (obj->nslots - 1);
        while (obj->slots[s]) s = (s + 1) & (obj->nslots - 1);
        obj->slots[s] = (uint32_t)(k + 1);
    }
}

void pyjson_obj_set(PyJson *obj, const char *key, PyJson *val)
{
    pyjson_obj_set_n(obj, key, strlen(key), val);
}

PyJson *pyjson_obj_get_n(const PyJson *obj, const char *key, size_t keylen)
{
    need_type(obj, PYJSON_OBJECT, "pyjson_obj_get");
    long e = obj_find(obj, key, keylen, key_hash(key, keylen));
    return e >= 0 ? obj->vals[e] : NULL;
}

PyJson *pyjson_obj_get(const PyJson *obj, const char *key)
{
    return pyjson_obj_get_n(obj, key, strlen(key));
}

bool pyjson_obj_del(PyJson *obj, const char *key)
{
    need_type(obj, PYJSON_OBJECT, "pyjson_obj_del");
    size_t kl = strlen(key);
    long e = obj_find(obj, key, kl, key_hash(key, kl));
    if (e < 0) return false;
    pyjson_free(obj->vals[e]);
    free(obj->keys[e]);
    size_t tail = obj->n - (size_t)e - 1;
    memmove(obj->vals + e, obj->vals + e + 1, tail * sizeof *obj->vals);
    memmove(obj->keys + e, obj->keys + e + 1, tail * sizeof *obj->keys);
    memmove(obj->klens + e, obj->klens + e + 1, tail * sizeof *obj->klens);
    memmove(obj->hashes + e, obj->hashes + e + 1, tail * sizeof *obj->hashes);
    obj->n--;
    index_rebuild(obj, obj->n);
    return true;
}

const char *pyjson_obj_key(const PyJson *obj, size_t i)
{
    need_type(obj, PYJSON_OBJECT, "pyjson_obj_key");
    if (i >= obj->n) util_die("pyjson_obj_key: index %zu out of range (length %zu)", i, obj->n);
    return obj->keys[i];
}

size_t pyjson_obj_keylen(const PyJson *obj, size_t i)
{
    need_type(obj, PYJSON_OBJECT, "pyjson_obj_keylen");
    if (i >= obj->n) util_die("pyjson_obj_keylen: index %zu out of range (length %zu)", i, obj->n);
    return obj->klens[i];
}

PyJson *pyjson_obj_val(const PyJson *obj, size_t i)
{
    need_type(obj, PYJSON_OBJECT, "pyjson_obj_val");
    if (i >= obj->n) util_die("pyjson_obj_val: index %zu out of range (length %zu)", i, obj->n);
    return obj->vals[i];
}

/* ---- loads ---- */

typedef struct {
    const char *s;
    size_t len;
    bool failed;
    const char *msg;
    size_t pos; /* byte offset of the error */
    bool has_lone; /* a lone surrogate escape was seen; reported only when the text is otherwise valid */
    size_t lone_pos;
    bool has_big; /* a number past int64 was seen; reported likewise */
    size_t big_pos;
    int depth;
} Parser;

static void fail(Parser *p, const char *msg, size_t pos)
{
    if (p->failed) return;
    p->failed = true;
    p->msg = msg;
    p->pos = pos;
}

static bool is_ws(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static size_t skip_ws(const Parser *p, size_t i)
{
    while (i < p->len && is_ws(p->s[i])) i++;
    return i;
}

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Four hex digits at s[i..i+3]; -1 when one is missing or not hex. */
static long hex4(const Parser *p, size_t i)
{
    if (i + 4 > p->len) return -1;
    long c = 0;
    for (size_t k = 0; k < 4; k++) {
        int h = hex_val(p->s[i + k]);
        if (h < 0) return -1;
        c = c * 16 + h;
    }
    return c;
}

static void put_utf8(StrBuf *sb, uint32_t cp)
{
    if (cp < 0x80) {
        sb_putc(sb, (char)cp);
    } else if (cp < 0x800) {
        sb_putc(sb, (char)(0xc0 | (cp >> 6)));
        sb_putc(sb, (char)(0x80 | (cp & 0x3f)));
    } else if (cp < 0x10000) {
        sb_putc(sb, (char)(0xe0 | (cp >> 12)));
        sb_putc(sb, (char)(0x80 | ((cp >> 6) & 0x3f)));
        sb_putc(sb, (char)(0x80 | (cp & 0x3f)));
    } else {
        sb_putc(sb, (char)(0xf0 | (cp >> 18)));
        sb_putc(sb, (char)(0x80 | ((cp >> 12) & 0x3f)));
        sb_putc(sb, (char)(0x80 | ((cp >> 6) & 0x3f)));
        sb_putc(sb, (char)(0x80 | (cp & 0x3f)));
    }
}

/* scanstring_unicode: begin is the index of the opening quote. On success appends the decoded text to out and returns
 * the index after the closing quote; on failure returns 0 (a string never ends at index 0). */
static size_t scan_string(Parser *p, size_t begin, StrBuf *out)
{
    const char *s = p->s;
    size_t len = p->len, i = begin + 1;
    for (;;) {
        size_t j = i;
        while (j < len && s[j] != '"' && s[j] != '\\' && (unsigned char)s[j] >= 0x20) j++;
        sb_putn(out, s + i, j - i);
        if (j >= len) {
            fail(p, "Unterminated string starting at", begin);
            return 0;
        }
        if (s[j] == '"') return j + 1;
        if (s[j] != '\\') {
            fail(p, "Invalid control character at", j);
            return 0;
        }
        size_t k = j + 1;
        if (k >= len) {
            fail(p, "Unterminated string starting at", begin);
            return 0;
        }
        char c = s[k];
        if (c != 'u') {
            switch (c) {
            case '"': case '\\': case '/': break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            default:
                fail(p, "Invalid \\escape", j);
                return 0;
            }
            sb_putc(out, c);
            i = k + 1;
            continue;
        }
        long cp = hex4(p, k + 1);
        if (cp < 0) {
            fail(p, "Invalid \\uXXXX escape", k);
            return 0;
        }
        size_t e = k + 5;
        if (cp >= 0xd800 && cp <= 0xdbff && e + 1 < len && s[e] == '\\' && s[e + 1] == 'u') {
            long c2 = hex4(p, e + 2);
            if (c2 < 0) {
                fail(p, "Invalid \\uXXXX escape", e + 1);
                return 0;
            }
            if (c2 >= 0xdc00 && c2 <= 0xdfff) {
                cp = 0x10000 + ((cp - 0xd800) << 10) + (c2 - 0xdc00);
                e += 6;
            }
        }
        if (cp >= 0xd800 && cp <= 0xdfff) {
            if (!p->has_lone) {
                p->has_lone = true;
                p->lone_pos = j;
            }
            cp = 0xfffd;
        }
        put_utf8(out, (uint32_t)cp);
        i = e;
    }
}

static PyJson *scan_value(Parser *p, size_t idx, size_t *endp);

static PyJson *scan_object(Parser *p, size_t idx, size_t *endp)
{
    if (++p->depth > MAX_DEPTH) {
        fail(p, "maximum recursion depth exceeded while decoding a JSON object from a unicode string", idx);
        return NULL;
    }
    PyJson *obj = pyjson_new_object();
    size_t i = skip_ws(p, idx + 1);
    if (i >= p->len || p->s[i] != '}') {
        for (;;) {
            if (i >= p->len || p->s[i] != '"') {
                fail(p, "Expecting property name enclosed in double quotes", i);
                goto bad;
            }
            StrBuf key;
            sb_init(&key);
            size_t next = scan_string(p, i, &key);
            if (!next) {
                sb_free(&key);
                goto bad;
            }
            i = skip_ws(p, next);
            if (i >= p->len || p->s[i] != ':') {
                sb_free(&key);
                fail(p, "Expecting ':' delimiter", i);
                goto bad;
            }
            i = skip_ws(p, i + 1);
            PyJson *val = scan_value(p, i, &next);
            if (!val) {
                sb_free(&key);
                goto bad;
            }
            pyjson_obj_set_n(obj, key.s, key.len, val);
            sb_free(&key);
            i = skip_ws(p, next);
            if (i < p->len && p->s[i] == '}') break;
            if (i >= p->len || p->s[i] != ',') {
                fail(p, "Expecting ',' delimiter", i);
                goto bad;
            }
            size_t comma = i;
            i = skip_ws(p, i + 1);
            if (i < p->len && p->s[i] == '}') {
                fail(p, "Illegal trailing comma before end of object", comma);
                goto bad;
            }
        }
    }
    p->depth--;
    *endp = i + 1;
    return obj;
bad:
    p->depth--;
    pyjson_free(obj);
    return NULL;
}

static PyJson *scan_array(Parser *p, size_t idx, size_t *endp)
{
    if (++p->depth > MAX_DEPTH) {
        fail(p, "maximum recursion depth exceeded while decoding a JSON array from a unicode string", idx);
        return NULL;
    }
    PyJson *arr = pyjson_new_array();
    size_t i = skip_ws(p, idx + 1);
    if (i >= p->len || p->s[i] != ']') {
        for (;;) {
            size_t next;
            PyJson *val = scan_value(p, i, &next);
            if (!val) goto bad;
            pyjson_arr_append(arr, val);
            i = skip_ws(p, next);
            if (i < p->len && p->s[i] == ']') break;
            if (i >= p->len || p->s[i] != ',') {
                fail(p, "Expecting ',' delimiter", i);
                goto bad;
            }
            size_t comma = i;
            i = skip_ws(p, i + 1);
            if (i < p->len && p->s[i] == ']') {
                fail(p, "Illegal trailing comma before end of array", comma);
                goto bad;
            }
        }
    }
    p->depth--;
    *endp = i + 1;
    return arr;
bad:
    p->depth--;
    pyjson_free(arr);
    return NULL;
}

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static void note_big(Parser *p, size_t pos)
{
    if (!p->has_big) {
        p->has_big = true;
        p->big_pos = pos;
    }
}

/* _match_number_unicode */
static PyJson *scan_number(Parser *p, size_t start, size_t *endp)
{
    const char *s = p->s;
    size_t len = p->len, i = start;
    bool neg = false, is_float = false;
    if (i < len && s[i] == '-') {
        neg = true;
        i++;
    }
    if (i >= len) {
        fail(p, "Expecting value", start);
        return NULL;
    }
    size_t digits = i;
    if (s[i] >= '1' && s[i] <= '9') {
        i++;
        while (i < len && is_digit(s[i])) i++;
    } else if (s[i] == '0') {
        i++;
    } else {
        fail(p, "Expecting value", start);
        return NULL;
    }
    size_t int_end = i;
    if (i + 1 < len && s[i] == '.' && is_digit(s[i + 1])) {
        is_float = true;
        i += 2;
        while (i < len && is_digit(s[i])) i++;
    }
    if (i + 1 < len && (s[i] == 'e' || s[i] == 'E')) {
        size_t e_start = i;
        i++;
        if (i < len && (s[i] == '-' || s[i] == '+')) i++;
        size_t d0 = i;
        while (i < len && is_digit(s[i])) i++;
        if (i > d0) {
            is_float = true;
        } else {
            i = e_start;
        }
    }
    *endp = i;
    if (is_float) {
        double d;
        char *err = NULL;
        if (!pyfloat_from_str_n(s + start, i - start, &d, &err)) util_die("pyjson: %s", err);
        return pyjson_new_float(d);
    }
    /* an integer: accumulate as a negative magnitude so INT64_MIN fits */
    int64_t acc = 0;
    for (size_t k = digits; k < int_end; k++) {
        int dv = s[k] - '0';
        if (acc < (INT64_MIN + dv) / 10) {
            note_big(p, start);
            return pyjson_new_int(0);
        }
        acc = acc * 10 - dv;
    }
    if (!neg) {
        if (acc == INT64_MIN) {
            note_big(p, start);
            return pyjson_new_int(0);
        }
        acc = -acc;
    }
    return pyjson_new_int(acc);
}

static bool lit_at(const Parser *p, size_t idx, const char *lit)
{
    size_t n = strlen(lit);
    return idx + n <= p->len && memcmp(p->s + idx, lit, n) == 0;
}

static PyJson *scan_value(Parser *p, size_t idx, size_t *endp)
{
    if (idx >= p->len) {
        fail(p, "Expecting value", idx);
        return NULL;
    }
    switch (p->s[idx]) {
    case '"': {
        StrBuf sb;
        sb_init(&sb);
        size_t next = scan_string(p, idx, &sb);
        if (!next) {
            sb_free(&sb);
            return NULL;
        }
        PyJson *v = pyjson_new_string(sb.s, sb.len);
        sb_free(&sb);
        *endp = next;
        return v;
    }
    case '{':
        return scan_object(p, idx, endp);
    case '[':
        return scan_array(p, idx, endp);
    case 'n':
        if (lit_at(p, idx, "null")) {
            *endp = idx + 4;
            return pyjson_new_null();
        }
        break;
    case 't':
        if (lit_at(p, idx, "true")) {
            *endp = idx + 4;
            return pyjson_new_bool(true);
        }
        break;
    case 'f':
        if (lit_at(p, idx, "false")) {
            *endp = idx + 5;
            return pyjson_new_bool(false);
        }
        break;
    case 'N':
        if (lit_at(p, idx, "NaN")) {
            PyJson *v = pyjson_new_float(NAN);
            v->flag = true;
            *endp = idx + 3;
            return v;
        }
        break;
    case 'I':
        if (lit_at(p, idx, "Infinity")) {
            *endp = idx + 8;
            return pyjson_new_float(INFINITY);
        }
        break;
    case '-':
        if (lit_at(p, idx, "-Infinity")) {
            *endp = idx + 9;
            return pyjson_new_float(-INFINITY);
        }
        break;
    default:
        break;
    }
    return scan_number(p, idx, endp);
}

/* Is s[0..len) valid UTF-8 as Python's decoder reads it? Sets *bad to the offset of the first bad byte when not. */
static bool utf8_valid(const unsigned char *s, size_t len, size_t *bad)
{
    size_t i = 0;
    while (i < len) {
        unsigned char c = s[i];
        size_t need;
        uint32_t cp, min;
        if (c < 0x80) {
            i++;
            continue;
        } else if (c >= 0xc2 && c <= 0xdf) {
            need = 1;
            cp = c & 0x1f;
            min = 0x80;
        } else if (c >= 0xe0 && c <= 0xef) {
            need = 2;
            cp = c & 0x0f;
            min = 0x800;
        } else if (c >= 0xf0 && c <= 0xf4) {
            need = 3;
            cp = c & 0x07;
            min = 0x10000;
        } else {
            *bad = i;
            return false;
        }
        for (size_t k = 1; k <= need; k++) {
            if (i + k >= len || (s[i + k] & 0xc0) != 0x80) {
                *bad = i;
                return false;
            }
            cp = (cp << 6) | (s[i + k] & 0x3f);
        }
        if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) {
            *bad = i;
            return false;
        }
        i += need + 1;
    }
    return true;
}

/* "<msg>: line L column C (char N)" for a byte offset in the text. */
static char *error_text(const Parser *p, const char *msg, size_t pos)
{
    size_t chars = 0, lines = 1, last_nl = 0;
    bool have_nl = false;
    for (size_t k = 0; k < pos && k < p->len; k++) {
        unsigned char c = (unsigned char)p->s[k];
        if ((c & 0xc0) == 0x80) continue;
        if (c == '\n') {
            lines++;
            last_nl = chars;
            have_nl = true;
        }
        chars++;
    }
    size_t col = have_nl ? chars - last_nl : chars + 1;
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s: line %zu column %zu (char %zu)", msg, lines, col, chars);
    return sb_take(&sb);
}

PyJson *pyjson_loads(const char *text, size_t len, char **err)
{
    Parser p = {text, len, false, NULL, 0, false, 0, false, 0, 0};
    char *dummy;
    if (!err) err = &dummy;
    *err = NULL;
    size_t bad;
    if (!utf8_valid((const unsigned char *)text, len, &bad)) {
        StrBuf sb;
        sb_init(&sb);
        sb_printf(&sb, "Invalid UTF-8 at byte %zu", bad);
        *err = sb_take(&sb);
        return NULL;
    }
    if (len >= 3 && memcmp(text, "\xef\xbb\xbf", 3) == 0) {
        *err = error_text(&p, "Unexpected UTF-8 BOM (decode using utf-8-sig)", 0);
        return NULL;
    }
    size_t end = 0;
    PyJson *v = scan_value(&p, skip_ws(&p, 0), &end);
    if (v) {
        end = skip_ws(&p, end);
        if (end != len) {
            fail(&p, "Extra data", end);
            pyjson_free(v);
            v = NULL;
        }
    }
    if (v && p.has_big) {
        fail(&p, "Number out of int64 range", p.big_pos);
        pyjson_free(v);
        v = NULL;
    }
    if (v && p.has_lone) {
        fail(&p, "Lone surrogate escape is not supported", p.lone_pos);
        pyjson_free(v);
        v = NULL;
    }
    if (!v) *err = error_text(&p, p.msg, p.pos);
    return v;
}

/* ---- dumps ---- */

static void put_u16(StrBuf *sb, unsigned v)
{
    sb_printf(sb, "\\u%04x", v);
}

static void put_string(StrBuf *sb, const char *s, size_t len, bool ensure_ascii)
{
    sb_putc(sb, '"');
    for (size_t i = 0; i < len;) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80) {
            i++;
            switch (c) {
            case '"': sb_puts(sb, "\\\""); break;
            case '\\': sb_puts(sb, "\\\\"); break;
            case '\n': sb_puts(sb, "\\n"); break;
            case '\r': sb_puts(sb, "\\r"); break;
            case '\t': sb_puts(sb, "\\t"); break;
            case '\b': sb_puts(sb, "\\b"); break;
            case '\f': sb_puts(sb, "\\f"); break;
            default:
                if (c < 0x20 || (ensure_ascii && c == 0x7f)) put_u16(sb, c);
                else sb_putc(sb, (char)c);
            }
            continue;
        }
        if (!ensure_ascii) {
            sb_putc(sb, (char)c);
            i++;
            continue;
        }
        size_t need = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
        uint32_t cp = c >= 0xf0 ? (c & 0x07u) : c >= 0xe0 ? (c & 0x0fu) : (c & 0x1fu);
        if (c < 0xc2 || c > 0xf4) util_die("pyjson_dumps: string is not valid UTF-8");
        for (size_t k = 1; k <= need; k++) {
            if (i + k >= len || (s[i + k] & 0xc0) != 0x80) util_die("pyjson_dumps: string is not valid UTF-8");
            cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3fu);
        }
        i += need + 1;
        if (cp >= 0x10000) {
            cp -= 0x10000;
            put_u16(sb, 0xd800 | (cp >> 10));
            put_u16(sb, 0xdc00 | (cp & 0x3ff));
        } else {
            put_u16(sb, cp);
        }
    }
    sb_putc(sb, '"');
}

typedef struct {
    const char *k;
    size_t n;
    size_t idx;
} SortKey;

static int cmp_key(const void *a, const void *b)
{
    const SortKey *x = a, *y = b;
    size_t m = x->n < y->n ? x->n : y->n;
    int c = memcmp(x->k, y->k, m);
    if (c) return c;
    return x->n < y->n ? -1 : x->n > y->n ? 1 : 0;
}

static void newline_indent(StrBuf *sb, int indent, int level)
{
    sb_putc(sb, '\n');
    for (int k = 0; k < indent * level; k++) sb_putc(sb, ' ');
}

static void dump_value(StrBuf *sb, const PyJson *v, int indent, int level, bool sort_keys, bool ensure_ascii)
{
    if (level > MAX_DEPTH) util_die("pyjson_dumps: nesting deeper than %d levels", MAX_DEPTH);
    switch (v->type) {
    case PYJSON_NULL:
        sb_puts(sb, "null");
        return;
    case PYJSON_BOOL:
        sb_puts(sb, v->flag ? "true" : "false");
        return;
    case PYJSON_INT:
        sb_printf(sb, "%lld", (long long)v->i);
        return;
    case PYJSON_FLOAT:
        if (isnan(v->d)) sb_puts(sb, "NaN");
        else if (isinf(v->d)) sb_puts(sb, v->d > 0 ? "Infinity" : "-Infinity");
        else pyfloat_repr_sb(sb, v->d);
        return;
    case PYJSON_STRING:
        put_string(sb, v->s, v->slen, ensure_ascii);
        return;
    case PYJSON_ARRAY:
        if (!v->n) {
            sb_puts(sb, "[]");
            return;
        }
        sb_putc(sb, '[');
        for (size_t k = 0; k < v->n; k++) {
            if (k) sb_puts(sb, indent >= 0 ? "," : ", ");
            if (indent >= 0) newline_indent(sb, indent, level + 1);
            dump_value(sb, v->vals[k], indent, level + 1, sort_keys, ensure_ascii);
        }
        if (indent >= 0) newline_indent(sb, indent, level);
        sb_putc(sb, ']');
        return;
    case PYJSON_OBJECT: {
        if (!v->n) {
            sb_puts(sb, "{}");
            return;
        }
        SortKey *order = util_xmalloc(v->n * sizeof *order);
        for (size_t k = 0; k < v->n; k++) {
            order[k].k = v->keys[k];
            order[k].n = v->klens[k];
            order[k].idx = k;
        }
        if (sort_keys) qsort(order, v->n, sizeof *order, cmp_key);
        sb_putc(sb, '{');
        for (size_t k = 0; k < v->n; k++) {
            if (k) sb_puts(sb, indent >= 0 ? "," : ", ");
            if (indent >= 0) newline_indent(sb, indent, level + 1);
            put_string(sb, order[k].k, order[k].n, ensure_ascii);
            sb_puts(sb, ": ");
            dump_value(sb, v->vals[order[k].idx], indent, level + 1, sort_keys, ensure_ascii);
        }
        free(order);
        if (indent >= 0) newline_indent(sb, indent, level);
        sb_putc(sb, '}');
        return;
    }
    }
}

char *pyjson_dumps(const PyJson *v, int indent, bool sort_keys, bool ensure_ascii)
{
    StrBuf sb;
    sb_init(&sb);
    dump_value(&sb, v, indent < 0 ? -1 : indent, 0, sort_keys, ensure_ascii);
    return sb_take(&sb);
}

/* ---- equality ---- */

static bool is_numeric(const PyJson *v)
{
    return v->type == PYJSON_BOOL || v->type == PYJSON_INT || v->type == PYJSON_FLOAT;
}

/* int == float, exactly, as Python compares them. */
static bool int_eq_float(int64_t i, double d)
{
    if (!(d >= -9223372036854775808.0 && d < 9223372036854775808.0)) return false;
    if (d != floor(d)) return false;
    return (int64_t)d == i;
}

static bool numeric_eq(const PyJson *a, const PyJson *b)
{
    bool af = a->type == PYJSON_FLOAT, bf = b->type == PYJSON_FLOAT;
    int64_t ai = a->type == PYJSON_BOOL ? (a->flag ? 1 : 0) : a->i;
    int64_t bi = b->type == PYJSON_BOOL ? (b->flag ? 1 : 0) : b->i;
    if (af && bf) return a->d == b->d;
    if (af) return int_eq_float(bi, a->d);
    if (bf) return int_eq_float(ai, b->d);
    return ai == bi;
}

static bool equal_value(const PyJson *a, const PyJson *b);

/* PyObject_RichCompareBool: the identity shortcut, then ==. */
static bool equal_elem(const PyJson *a, const PyJson *b)
{
    if (a == b) return true;
    if (a->type == PYJSON_FLOAT && b->type == PYJSON_FLOAT && a->flag && b->flag) return true;
    return equal_value(a, b);
}

static bool equal_value(const PyJson *a, const PyJson *b)
{
    if (is_numeric(a) && is_numeric(b)) return numeric_eq(a, b);
    if (a->type != b->type) return false;
    switch (a->type) {
    case PYJSON_NULL:
        return true;
    case PYJSON_STRING:
        return a->slen == b->slen && memcmp(a->s, b->s, a->slen) == 0;
    case PYJSON_ARRAY:
        if (a->n != b->n) return false;
        for (size_t k = 0; k < a->n; k++) {
            if (!equal_elem(a->vals[k], b->vals[k])) return false;
        }
        return true;
    case PYJSON_OBJECT:
        if (a->n != b->n) return false;
        for (size_t k = 0; k < a->n; k++) {
            PyJson *other = pyjson_obj_get_n(b, a->keys[k], a->klens[k]);
            if (!other || !equal_elem(a->vals[k], other)) return false;
        }
        return true;
    default:
        return false;
    }
}

bool pyjson_equal(const PyJson *a, const PyJson *b)
{
    return equal_value(a, b);
}
