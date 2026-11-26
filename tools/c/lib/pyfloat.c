/* pyfloat: Python's float conversions in C: float(str), repr(float), format(float, spec), round(float, n) and the % operator
 * on one float. See pyfloat.h for the supported forms and the differences from Python.
 *
 * The 32-bit mingw strtod rounds some doubles wrongly (a decimal 7 percent below the midpoint under a power of two reads
 * as the power of two), and printf does not round on the exact binary value everywhere. Python's float(), repr() and
 * format() do, so every conversion here uses a small big integer type and gives exact results: decimal_to_double reads
 * a decimal text, exact_digits writes every digit of a double, and round_digits rounds those digits half to even. */
#include "pyfloat.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "util.h"

/* ---- exact decimal and binary conversion ---- */

/* The text of sb as a malloc'ed string. sb_take leaves sb holding a fresh empty buffer, so it is freed here. */
static char *take_string(StrBuf *sb)
{
    char *s = sb_take(sb);
    sb_free(sb);
    return s;
}

#define BN_MAX 192
typedef struct {
    uint32_t w[BN_MAX]; /* little endian limbs */
    int n;
} Big;

static void bn_trim(Big *b)
{
    while (b->n > 0 && b->w[b->n - 1] == 0) b->n--;
}

static void bn_set_u64(Big *b, uint64_t v)
{
    b->n = 0;
    while (v) {
        b->w[b->n++] = (uint32_t)v;
        v >>= 32;
    }
}

static void bn_push(Big *b, uint32_t limb)
{
    if (b->n >= BN_MAX) util_die("pyfloat: big integer overflow");
    b->w[b->n++] = limb;
}

static void bn_mul_small(Big *b, uint32_t m, uint32_t add)
{
    uint64_t carry = add;
    for (int i = 0; i < b->n; i++) {
        uint64_t t = (uint64_t)b->w[i] * m + carry;
        b->w[i] = (uint32_t)t;
        carry = t >> 32;
    }
    if (carry) bn_push(b, (uint32_t)carry);
}

/* b *= base^e for base 10 (chunks of 10^9) or 5 (chunks of 5^13). */
static void bn_mul_pow(Big *b, uint32_t base, int e)
{
    uint32_t chunk = base == 10 ? 1000000000u : 1220703125u;
    int per = base == 10 ? 9 : 13;
    while (e >= per) {
        bn_mul_small(b, chunk, 0);
        e -= per;
    }
    uint32_t m = 1;
    for (int k = 0; k < e; k++) m *= base;
    if (m > 1) bn_mul_small(b, m, 0);
}

static int bn_bitlen(const Big *b)
{
    if (b->n == 0) return 0;
    int bits = (b->n - 1) * 32;
    uint32_t top = b->w[b->n - 1];
    while (top) {
        bits++;
        top >>= 1;
    }
    return bits;
}

static void bn_shl(Big *b, int bits)
{
    if (b->n == 0 || bits == 0) return;
    int limbs = bits / 32, rem = bits % 32;
    if (b->n + limbs + 1 > BN_MAX) util_die("pyfloat: big integer overflow");
    if (rem) {
        uint32_t carry = 0;
        for (int i = 0; i < b->n; i++) {
            uint32_t v = b->w[i];
            b->w[i] = (v << rem) | carry;
            carry = v >> (32 - rem);
        }
        if (carry) b->w[b->n++] = carry;
    }
    if (limbs) {
        memmove(b->w + limbs, b->w, (size_t)b->n * sizeof b->w[0]);
        memset(b->w, 0, (size_t)limbs * sizeof b->w[0]);
        b->n += limbs;
    }
}

static void bn_shr1(Big *b)
{
    uint32_t carry = 0;
    for (int i = b->n - 1; i >= 0; i--) {
        uint32_t v = b->w[i];
        b->w[i] = (v >> 1) | carry;
        carry = v << 31;
    }
    bn_trim(b);
}

static int bn_cmp(const Big *a, const Big *b)
{
    if (a->n != b->n) return a->n < b->n ? -1 : 1;
    for (int i = a->n - 1; i >= 0; i--) {
        if (a->w[i] != b->w[i]) return a->w[i] < b->w[i] ? -1 : 1;
    }
    return 0;
}

/* a -= b, where a >= b. */
static void bn_sub(Big *a, const Big *b)
{
    int64_t borrow = 0;
    for (int i = 0; i < a->n; i++) {
        int64_t t = (int64_t)a->w[i] - (i < b->n ? (int64_t)b->w[i] : 0) - borrow;
        borrow = t < 0;
        a->w[i] = (uint32_t)(t + (borrow ? ((int64_t)1 << 32) : 0));
    }
    bn_trim(a);
}

/* b /= d in place; returns the remainder. */
static uint32_t bn_divmod_small(Big *b, uint32_t d)
{
    uint64_t rem = 0;
    for (int i = b->n - 1; i >= 0; i--) {
        uint64_t cur = (rem << 32) | b->w[i];
        b->w[i] = (uint32_t)(cur / d);
        rem = cur % d;
    }
    bn_trim(b);
    return (uint32_t)rem;
}

/* The exact value of digits (no leading zero, nd of them, nd > 0) times 10^e10, rounded half to even to a double. */
static double digits_to_double(const char *digits, int nd, int64_t e10, bool neg)
{
    double sign = neg ? -1.0 : 1.0;
    int64_t dec_exp = nd + e10; /* the value lies in [10^(dec_exp-1), 10^dec_exp) */
    if (dec_exp > 310) return sign * INFINITY;
    if (dec_exp < -330) return sign * 0.0;
    if (nd <= 15 && e10 >= -22 && e10 <= 22) {
        static const double p10[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                                     1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
        uint64_t m = 0;
        for (int k = 0; k < nd; k++) m = m * 10 + (uint64_t)(digits[k] - '0');
        double d = (double)m;
        d = e10 < 0 ? d / p10[-e10] : d * p10[e10];
        return sign * d;
    }
    Big num, den;
    num.n = 0;
    for (int k = 0; k < nd;) {
        uint32_t chunk = 0, mult = 1;
        int take = nd - k < 9 ? nd - k : 9;
        for (int j = 0; j < take; j++, k++) {
            chunk = chunk * 10 + (uint32_t)(digits[k] - '0');
            mult *= 10;
        }
        bn_mul_small(&num, mult, chunk);
    }
    bn_set_u64(&den, 1);
    if (e10 >= 0) bn_mul_pow(&num, 10, (int)e10);
    else bn_mul_pow(&den, 10, (int)-e10);
    int k = bn_bitlen(&num) - bn_bitlen(&den) - 53;
    if (k < -1074) k = -1074;
    const uint64_t two52 = (uint64_t)1 << 52, two53 = (uint64_t)1 << 53;
    uint64_t q;
    Big rem, dd;
    for (;;) {
        rem = num;
        dd = den;
        if (k >= 0) bn_shl(&dd, k);
        else bn_shl(&rem, -k);
        Big t = dd;
        bn_shl(&t, 54);
        q = 0;
        for (int bit = 54; bit >= 0; bit--) {
            if (bn_cmp(&rem, &t) >= 0) {
                bn_sub(&rem, &t);
                q |= (uint64_t)1 << bit;
            }
            bn_shr1(&t);
        }
        if (q >= two53) {
            k++;
        } else if (q < two52 && k > -1074) {
            k--;
        } else {
            break;
        }
    }
    bn_shl(&rem, 1);
    int c = bn_cmp(&rem, &dd);
    if (c > 0 || (c == 0 && (q & 1))) q++;
    return sign * ldexp((double)q, k);
}

/* The double a clean decimal text [+-]digits[.digits][e[+-]digits] stands for, s up to end (the caller has checked the
 * shape: at least one digit in the mantissa and digits after an exponent mark). */
static double decimal_to_double(const char *s, const char *end)
{
    bool neg = false;
    if (s < end && (*s == '-' || *s == '+')) {
        neg = *s == '-';
        s++;
    }
    enum { MAXD = 800 };
    char *digits = util_xmalloc((size_t)(end - s) + 2);
    int nd = 0;
    int64_t e10 = 0;
    bool sticky = false, seen_point = false;
    for (; s < end && *s != 'e' && *s != 'E'; s++) {
        if (*s == '.') {
            seen_point = true;
            continue;
        }
        if (nd == 0 && *s == '0') {
            if (seen_point) e10--;
            continue;
        }
        if (nd < MAXD) {
            digits[nd++] = *s;
            if (seen_point) e10--;
        } else {
            if (*s != '0') sticky = true;
            if (!seen_point) e10++;
        }
    }
    if (s < end) {
        int64_t ex = 0;
        bool eneg = false;
        s++;
        if (s < end && (*s == '-' || *s == '+')) {
            eneg = *s == '-';
            s++;
        }
        for (; s < end; s++) {
            if (ex < 100000000) ex = ex * 10 + (*s - '0');
        }
        e10 += eneg ? -ex : ex;
    }
    double d;
    if (nd == 0) {
        d = neg ? -0.0 : 0.0;
    } else {
        if (sticky) {
            digits[nd++] = '1';
            e10--;
        }
        d = digits_to_double(digits, nd, e10, neg);
    }
    free(digits);
    return d;
}

/* The exact decimal expansion of a positive finite double: its digits without trailing zeros in buf (at least 832 bytes), and
 * decpt, with d = 0.DIGITS * 10^decpt. Returns the digit count. */
static int exact_digits(double d, char *buf, int *decpt)
{
    uint64_t bits;
    memcpy(&bits, &d, sizeof bits);
    int be = (int)((bits >> 52) & 0x7ff);
    uint64_t m = bits & (((uint64_t)1 << 52) - 1);
    int e;
    if (be == 0) {
        e = -1074;
    } else {
        m |= (uint64_t)1 << 52;
        e = be - 1075;
    }
    Big b;
    bn_set_u64(&b, m);
    if (e >= 0) bn_shl(&b, e);
    else bn_mul_pow(&b, 5, -e);
    char rev[832];
    int len = 0;
    while (b.n) {
        uint32_t r = bn_divmod_small(&b, 1000000000u);
        for (int k = 0; k < 9; k++) {
            rev[len++] = (char)('0' + r % 10);
            r /= 10;
        }
    }
    while (len > 1 && rev[len - 1] == '0') len--;
    for (int k = 0; k < len; k++) buf[k] = rev[len - 1 - k];
    *decpt = len + (e < 0 ? e : 0);
    int n = len;
    while (n > 1 && buf[n - 1] == '0') n--;
    buf[n] = '\0';
    return n;
}

/* Does the p-digit candidate (value int(cand) * 10^(decpt - p)) read back as d? */
static bool candidate_reads_back(const char *cand, int p, int decpt, double d)
{
    return digits_to_double(cand, p, (int64_t)decpt - p, false) == d;
}

/* Try the p-digit decimals nearest to d: the correctly rounded one (half to even) first, then the one above it, which can
 * be inside the interval when d is a power of two, whose lower half interval is the narrower. True when one reads back. */
static bool try_digits(const char *ex, int n, int decpt0, double d, int p, char *out, int *decpt)
{
    if (p >= n) {
        memcpy(out, ex, (size_t)n + 1);
        *decpt = decpt0;
        return true;
    }
    memcpy(out, ex, (size_t)p);
    out[p] = '\0';
    *decpt = decpt0;
    char next = ex[p];
    bool up = next > '5' || (next == '5' && (n > p + 1 || ((ex[p - 1] - '0') & 1)));
    if (up) {
        int k = p - 1;
        while (k >= 0 && out[k] == '9') out[k--] = '0';
        if (k >= 0) {
            out[k]++;
        } else {
            out[0] = '1';
            (*decpt)++;
        }
    }
    if (candidate_reads_back(out, p, *decpt, d)) return true;
    /* the decimal above the nearest one */
    int k = p - 1;
    while (k >= 0 && out[k] == '9') out[k--] = '0';
    if (k >= 0) {
        out[k]++;
    } else {
        out[0] = '1';
        (*decpt)++;
    }
    return candidate_reads_back(out, p, *decpt, d);
}

/* The shortest digits that read back to d, and the decimal point position: d = 0.DIGITS * 10^decpt. As Python's repr
 * (David Gay's dtoa, mode 0): the fewest digits, and among those the one nearest d. Reading back is monotonic in the
 * digit count, so a binary search finds the fewest. */
static void shortest_digits(double d, char *digits, int *decpt)
{
    char ex[832], cand[832];
    int decpt0, dp;
    int n = exact_digits(d, ex, &decpt0);
    int lo = 1, hi = n < 17 ? n : 17;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (try_digits(ex, n, decpt0, d, mid, cand, &dp)) hi = mid;
        else lo = mid + 1;
    }
    if (!try_digits(ex, n, decpt0, d, lo, cand, &dp)) util_die("pyfloat: no digit string reads back as %.17g", d);
    int nd = (int)strlen(cand);
    while (nd > 1 && cand[nd - 1] == '0') nd--;
    memcpy(digits, cand, (size_t)nd);
    digits[nd] = '\0';
    *decpt = dp;
}

/* float.__repr__ of a finite double. */
static void repr_finite(StrBuf *sb, double d)
{
    if (d == 0) {
        sb_puts(sb, signbit(d) ? "-0.0" : "0.0");
        return;
    }
    char digits[24];
    int decpt;
    shortest_digits(fabs(d), digits, &decpt);
    int n = (int)strlen(digits);
    if (d < 0) sb_putc(sb, '-');
    if (decpt > -4 && decpt <= 16) {
        if (decpt <= 0) {
            sb_puts(sb, "0.");
            for (int k = 0; k < -decpt; k++) sb_putc(sb, '0');
            sb_puts(sb, digits);
        } else if (decpt >= n) {
            sb_puts(sb, digits);
            for (int k = 0; k < decpt - n; k++) sb_putc(sb, '0');
            sb_puts(sb, ".0");
        } else {
            sb_putn(sb, digits, (size_t)decpt);
            sb_putc(sb, '.');
            sb_puts(sb, digits + decpt);
        }
    } else {
        sb_putc(sb, digits[0]);
        if (n > 1) {
            sb_putc(sb, '.');
            sb_puts(sb, digits + 1);
        }
        int e = decpt - 1;
        sb_printf(sb, "e%c%02d", e < 0 ? '-' : '+', e < 0 ? -e : e);
    }
}

void pyfloat_repr_sb(StrBuf *sb, double x)
{
    if (isnan(x)) sb_puts(sb, "nan");
    else if (isinf(x)) sb_puts(sb, x < 0 ? "-inf" : "inf");
    else repr_finite(sb, x);
}

char *pyfloat_repr(double x)
{
    StrBuf sb;
    sb_init(&sb);
    pyfloat_repr_sb(&sb, x);
    return take_string(&sb);
}

/* ---- float(str) ---- */

#include "pyfloat_uni.inc"

/* The code point at s (at most avail bytes) and its length; a byte that does not start a valid UTF-8 character is returned as
 * itself with length 1. */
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

static bool uni_is_space(uint32_t cp)
{
    for (size_t i = 0; i < sizeof uni_space / sizeof uni_space[0]; i++) {
        if (uni_space[i] == cp) return true;
    }
    return false;
}

/* The value 0 to 9 of a Unicode decimal digit above U+007F, or -1. */
static int uni_digit(uint32_t cp)
{
    for (size_t i = 0; i < sizeof uni_digit_zero / sizeof uni_digit_zero[0]; i++) {
        if (cp >= uni_digit_zero[i] && cp < uni_digit_zero[i] + 10) return (int)(cp - uni_digit_zero[i]);
    }
    return -1;
}

/* repr(str) for the error text, as Python writes it: the quote is ' unless the text holds ' and no "; backslash, the quote, \t,
 * \n and \r are escaped; other non-printable characters become \xNN, \uNNNN or \UNNNNNNNN. s is UTF-8; a byte that is not
 * valid UTF-8 is copied as it is. */
static void str_repr(StrBuf *sb, const char *s, size_t n)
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

static char *convert_error(const char *text, size_t len)
{
    StrBuf sb;
    sb_init(&sb);
    sb_puts(&sb, "could not convert string to float: ");
    str_repr(&sb, text, len);
    return take_string(&sb);
}

static bool ascii_ws(unsigned char c)
{
    return c == ' ' || (c >= 9 && c <= 13);
}

static bool ci_eq(const char *s, size_t n, const char *lit)
{
    size_t m = strlen(lit);
    if (n != m) return false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != lit[i]) return false;
    }
    return true;
}

static bool is_dig(char c)
{
    return c >= '0' && c <= '9';
}

/* Does the stripped text s (n bytes, with its underscores gone) read as a float? On success *out holds the value. */
static bool read_float_text(const char *s, size_t n, double *out)
{
    size_t i = 0;
    bool neg = false;
    if (i < n && (s[i] == '+' || s[i] == '-')) {
        neg = s[i] == '-';
        i++;
    }
    if (ci_eq(s + i, n - i, "inf") || ci_eq(s + i, n - i, "infinity")) {
        *out = neg ? -INFINITY : INFINITY;
        return true;
    }
    if (ci_eq(s + i, n - i, "nan")) {
        *out = copysign(NAN, neg ? -1.0 : 1.0); /* float("-nan") has the sign bit set */
        return true;
    }
    size_t d1 = 0, d2 = 0;
    while (i < n && is_dig(s[i])) i++, d1++;
    if (i < n && s[i] == '.') {
        i++;
        while (i < n && is_dig(s[i])) i++, d2++;
    }
    if (d1 + d2 == 0) return false;
    if (i < n && (s[i] == 'e' || s[i] == 'E')) {
        i++;
        if (i < n && (s[i] == '+' || s[i] == '-')) i++;
        size_t d3 = 0;
        while (i < n && is_dig(s[i])) i++, d3++;
        if (d3 == 0) return false;
    }
    if (i != n) return false;
    *out = decimal_to_double(s, s + n);
    return true;
}

/* float() first turns every Unicode space into " " and every Unicode decimal digit into its ASCII digit; any other non-ASCII
 * character makes the text unreadable. Returns a malloc'ed ASCII copy, or NULL for such a character. Text that is pure ASCII
 * is not copied (the caller keeps it). */
static char *transform_non_ascii(const char *text, size_t len)
{
    char *t = util_xmalloc(len + 1);
    size_t m = 0;
    for (size_t i = 0; i < len;) {
        unsigned char c = (unsigned char)text[i];
        if (c < 0x7f) {
            t[m++] = (char)c;
            i++;
            continue;
        }
        size_t l;
        uint32_t cp = utf8_decode((const unsigned char *)text + i, len - i, &l);
        i += l;
        int d;
        if (l > 1 && uni_is_space(cp)) {
            t[m++] = ' ';
        } else if (l > 1 && (d = uni_digit(cp)) >= 0) {
            t[m++] = (char)('0' + d);
        } else {
            free(t);
            return NULL;
        }
    }
    t[m] = '\0';
    return t;
}

bool pyfloat_from_str_n(const char *text, size_t len, double *out, char **err)
{
    const char *src = text;
    size_t n = len;
    char *tr = NULL;
    bool ok = true;
    for (size_t i = 0; i < len; i++) {
        if ((unsigned char)text[i] >= 0x7f) {
            tr = transform_non_ascii(text, len);
            if (tr) {
                src = tr;
                n = strlen(tr);
            } else {
                ok = false;
            }
            break;
        }
    }
    if (ok) {
        size_t b = 0, e = n;
        while (b < e && ascii_ws((unsigned char)src[b])) b++;
        while (e > b && ascii_ws((unsigned char)src[e - 1])) e--;
        const char *s = src + b;
        size_t m = e - b;
        if (memchr(s, '_', m)) {
            /* an underscore must follow a digit and precede a digit */
            char *clean = util_xmalloc(m + 1);
            size_t k = 0;
            char prev = 0;
            bool bad = false;
            for (size_t i = 0; i < m && !bad; i++) {
                if (s[i] == '_') {
                    if (!is_dig(prev)) bad = true;
                } else {
                    clean[k++] = s[i];
                    if (prev == '_' && !is_dig(s[i])) bad = true;
                }
                prev = s[i];
            }
            ok = !bad && prev != '_' && read_float_text(clean, k, out);
            free(clean);
        } else {
            ok = read_float_text(s, m, out);
        }
    }
    free(tr);
    if (!ok && err) *err = convert_error(text, len);
    return ok;
}

bool pyfloat_from_str(const char *text, double *out, char **err)
{
    return pyfloat_from_str_n(text, strlen(text), out, err);
}

/* ---- rounding the exact digits ---- */

/* Round the exact digits ex[0..n) (the value is 0.EX * 10^decpt0) so that keep digits remain, half to even on the exact value
 * (the digits are exact, so a remainder after a lone 5 means above half). keep can be zero or negative. The result has no
 * trailing zeros; it returns the digit count, 0 for a result of zero, and sets *decpt (a carry out of the top digit adds one). */
static int round_digits(const char *ex, int n, int decpt0, int keep, char *out, int *decpt)
{
    *decpt = decpt0;
    if (keep >= n) {
        memcpy(out, ex, (size_t)n);
        out[n] = '\0';
        return n;
    }
    if (keep < 0) {
        out[0] = '\0';
        return 0;
    }
    char next = ex[keep];
    bool prev_odd = keep > 0 && ((ex[keep - 1] - '0') & 1);
    bool up = next > '5' || (next == '5' && (n > keep + 1 || prev_odd));
    memcpy(out, ex, (size_t)keep);
    int count = keep;
    if (up) {
        int k = keep - 1;
        while (k >= 0 && out[k] == '9') out[k--] = '0';
        if (k >= 0) {
            out[k]++;
        } else {
            out[0] = '1';
            if (keep == 0) count = 1;
            (*decpt)++;
        }
    }
    while (count > 0 && out[count - 1] == '0') count--;
    out[count] = '\0';
    return count;
}

/* ---- the number body of format, repr and % ---- */

/* The unsigned text of the finite non-negative ax. type is 'f', 'e', 'g' or 'r' (repr digits). prec is the precision (for 'g'
 * already at least 1). alt is the # flag and add_dot0 the "at least one digit after the point" rule of an omitted type.
 * Follows format_float_short of CPython's pystrtod.c. */
static void render_body(StrBuf *sb, double ax, char type, int64_t prec, bool alt, bool add_dot0, bool upper)
{
    char ex[832], dg[840];
    int decpt, nd;
    if (ax == 0) {
        dg[0] = '0';
        dg[1] = '\0';
        nd = 1;
        decpt = 1;
    } else if (type == 'r') {
        shortest_digits(ax, dg, &decpt);
        nd = (int)strlen(dg);
    } else {
        int decpt0;
        int n0 = exact_digits(ax, ex, &decpt0);
        int64_t keep = type == 'f' ? decpt0 + prec : type == 'e' ? prec + 1 : prec;
        if (keep > n0) keep = n0;
        nd = round_digits(ex, n0, decpt0, (int)keep, dg, &decpt);
    }
    bool use_exp = false;
    if (type == 'e') use_exp = true;
    else if (type == 'g') use_exp = decpt <= -4 || decpt > (add_dot0 ? prec - 1 : prec);
    else if (type == 'r') use_exp = decpt <= -4 || decpt > 16;
    if (use_exp) {
        int e = decpt - 1;
        int64_t want = type == 'e' ? prec + 1 : (type == 'g' && alt ? prec : nd);
        sb_putc(sb, nd > 0 ? dg[0] : '0');
        if (want > 1 || alt) sb_putc(sb, '.');
        for (int64_t k = 1; k < want; k++) sb_putc(sb, k < nd ? dg[k] : '0');
        sb_putc(sb, upper ? 'E' : 'e');
        sb_printf(sb, "%c%02d", e < 0 ? '-' : '+', e < 0 ? -e : e);
        return;
    }
    if (decpt <= 0) {
        sb_putc(sb, '0');
    } else {
        for (int k = 0; k < decpt; k++) sb_putc(sb, k < nd ? dg[k] : '0');
    }
    int z = decpt < 0 ? -decpt : 0;
    int first = decpt > 0 ? decpt : 0;
    int64_t natural = z + (nd > first ? nd - first : 0);
    int64_t fd;
    if (type == 'f') fd = prec;
    else if (alt && type == 'g') fd = prec - decpt;
    else fd = natural;
    if (fd < 0) fd = 0;
    if (add_dot0 && fd == 0) fd = 1;
    if (fd > 0 || alt) sb_putc(sb, '.');
    for (int64_t k = 0; k < fd; k++) {
        if (k < z) {
            sb_putc(sb, '0');
        } else {
            int64_t idx = first + (k - z);
            sb_putc(sb, idx < nd ? dg[idx] : '0');
        }
    }
}

/* ---- sign, fill and width ---- */

typedef struct {
    char fill[5]; /* one UTF-8 character */
    char align;   /* '<' '>' '^' '=' */
    char sign;    /* '-' '+' ' ' */
    bool alt, no_neg_zero;
    int64_t width;     /* -1 when absent */
    int64_t precision; /* -1 when absent */
    char type;      /* 0 when absent */
} Spec;

enum { MAX_FIELD = 100000000 };

static Spec spec_default(void)
{
    Spec sp;
    memset(&sp, 0, sizeof sp);
    sp.fill[0] = ' ';
    sp.align = '>';
    sp.sign = '-';
    sp.width = -1;
    sp.precision = -1;
    return sp;
}

/* The finished text of x under the spec: the number body with its sign, then the fill. type is e, E, f, F, g, G or r. */
static char *layout(double x, const Spec *sp, char type, bool percent, bool add_dot0, int64_t prec)
{
    bool upper = type == 'F' || type == 'E' || type == 'G';
    char kind = type == 'F' ? 'f' : type == 'E' ? 'e' : type == 'G' ? 'g' : type;
    StrBuf body, out;
    sb_init(&body);
    sb_init(&out);
    bool neg = !isnan(x) && signbit(x);
    if (isnan(x)) {
        sb_puts(&body, upper ? "NAN" : "nan");
    } else if (isinf(x)) {
        sb_puts(&body, upper ? "INF" : "inf");
    } else {
        double ax = fabs(percent ? x * 100.0 : x);
        if (kind == 'g' && prec == 0) prec = 1;
        if (isinf(ax)) { /* x * 100 overflowed */
            sb_puts(&body, "inf");
        } else {
            render_body(&body, ax, kind, prec, sp->alt, add_dot0, upper);
        }
        if (neg && sp->no_neg_zero) {
            bool zero = true;
            for (const char *c = body.s; *c && *c != 'e' && *c != 'E'; c++) {
                if (*c >= '1' && *c <= '9') zero = false;
            }
            if (zero) neg = false;
        }
    }
    if (percent) sb_putc(&body, '%');
    const char *sign = neg ? "-" : sp->sign == '+' ? "+" : sp->sign == ' ' ? " " : "";
    int64_t len = (int64_t)strlen(sign) + (int64_t)body.len;
    int64_t pad = sp->width > len ? sp->width - len : 0;
    int64_t left = 0, right = 0;
    bool between = false;
    switch (sp->align) {
    case '<': right = pad; break;
    case '^': left = pad / 2; right = pad - left; break;
    case '=': between = true; break;
    default: left = pad; break;
    }
    for (int64_t k = 0; k < left; k++) sb_puts(&out, sp->fill);
    sb_puts(&out, sign);
    if (between) {
        for (int64_t k = 0; k < pad; k++) sb_puts(&out, sp->fill);
    }
    sb_puts(&out, body.s);
    for (int64_t k = 0; k < right; k++) sb_puts(&out, sp->fill);
    sb_free(&body);
    return take_string(&out);
}

/* ---- format(x, spec) ---- */

static void set_error(char **err, const char *fmt, const char *a)
{
    if (!err) return;
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, fmt, a);
    *err = take_string(&sb);
}

static bool is_align(char c)
{
    return c == '<' || c == '>' || c == '=' || c == '^';
}

/* The length of the UTF-8 character at s (at most avail bytes), or 0 when s does not start a valid one. */
static size_t utf8_len_at(const char *s, size_t avail)
{
    unsigned char c = (unsigned char)s[0];
    size_t n = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0;
    if (n == 0 || n > avail) return 0;
    for (size_t i = 1; i < n; i++) {
        if (((unsigned char)s[i] & 0xc0) != 0x80) return 0;
    }
    return n;
}

/* Reads decimal digits at *p. *any tells whether there was one. Returns -1 when the number does not fit in an int64_t
 * (Python: "Too many decimal digits in format string"). */
static int64_t get_integer(const char **p, bool *any)
{
    int64_t v = 0;
    *any = false;
    while (is_dig(**p)) {
        *any = true;
        if (v > (INT64_MAX - 9) / 10) v = -1;
        else if (v >= 0) v = v * 10 + (**p - '0');
        (*p)++;
    }
    return v;
}

char *pyfloat_try_format(double x, const char *spec, char **err)
{
    Spec sp = spec_default();
    size_t total = strlen(spec);
    const char *p = spec;
    const char *end = spec + total;
    bool align_specified = false, fill_specified = false;
    size_t l0 = total > 0 ? utf8_len_at(p, total) : 0;
    if (l0 > 0 && (size_t)(end - p) > l0 && is_align(p[l0])) {
        memcpy(sp.fill, p, l0);
        sp.fill[l0] = '\0';
        sp.align = p[l0];
        align_specified = fill_specified = true;
        p += l0 + 1;
    } else if (p < end && is_align(*p)) {
        sp.align = *p;
        align_specified = true;
        p++;
    }
    if (p < end && (*p == ' ' || *p == '+' || *p == '-')) sp.sign = *p++;
    if (p < end && *p == 'z') {
        sp.no_neg_zero = true;
        p++;
    }
    if (p < end && *p == '#') {
        sp.alt = true;
        p++;
    }
    if (!fill_specified && p < end && *p == '0') {
        sp.fill[0] = '0';
        sp.fill[1] = '\0';
        if (!align_specified) sp.align = '=';
        p++;
    }
    bool any;
    int64_t v = get_integer(&p, &any);
    if (v < 0) {
        set_error(err, "%s", "Too many decimal digits in format string");
        return NULL;
    }
    if (any) sp.width = v;
    if (p < end && (*p == ',' || *p == '_')) {
        set_error(err, "pyfloat does not support the '%s' grouping option", *p == ',' ? "," : "_");
        return NULL;
    }
    if (p < end && *p == '.') {
        p++;
        v = get_integer(&p, &any);
        if (v < 0) {
            set_error(err, "%s", "Too many decimal digits in format string");
            return NULL;
        }
        if (!any) {
            set_error(err, "%s", "Format specifier missing precision");
            return NULL;
        }
        sp.precision = v;
    }
    uint32_t code = 0;
    if (p < end) {
        size_t cl;
        code = utf8_decode((const unsigned char *)p, (size_t)(end - p), &cl);
        if ((size_t)(end - p) > cl) {
            set_error(err, "Invalid format specifier '%s' for object of type 'float'", spec);
            return NULL;
        }
    }
    char type = code == 0 ? 0 : code < 0x80 ? (char)code : '\x7f';
    bool percent = false, add_dot0 = false;
    int64_t prec = sp.precision;
    switch (type) {
    case 'e': case 'E': case 'f': case 'F': case 'g': case 'G':
        if (prec < 0) prec = 6;
        break;
    case '%':
        type = 'f';
        percent = true;
        if (prec < 0) prec = 6;
        break;
    case 'n':
        set_error(err, "%s", "pyfloat does not support the 'n' format type");
        return NULL;
    case 0:
        add_dot0 = true;
        if (prec < 0) {
            type = 'r';
            prec = 0;
        } else {
            type = 'g';
        }
        break;
    default: {
        char shown[16];
        if (code > 32 && code < 128) snprintf(shown, sizeof shown, "%c", (char)code);
        else snprintf(shown, sizeof shown, "\\x%x", (unsigned)code);
        set_error(err, "Unknown format code '%s' for object of type 'float'", shown);
        return NULL;
    }
    }
    if (sp.width > MAX_FIELD || prec > MAX_FIELD) {
        set_error(err, "%s", "pyfloat: width or precision too large");
        return NULL;
    }
    return layout(x, &sp, type, percent, add_dot0, prec);
}

char *pyfloat_format(double x, const char *spec)
{
    char *err = NULL;
    char *s = pyfloat_try_format(x, spec, &err);
    if (!s) util_die("pyfloat_format: %s", err);
    return s;
}

/* ---- round(x, n) ---- */

bool pyfloat_try_round(double x, int n, double *out, char **err)
{
    if (!isfinite(x) || x == 0 || n > 323) { /* 323 is NDIGITS_MAX: nothing to round */
        *out = x;
        return true;
    }
    if (n < -308) { /* NDIGITS_MIN: 0.0 * x keeps the sign */
        *out = 0.0 * x;
        return true;
    }
    char ex[832], dg[840];
    int decpt0, decpt;
    int n0 = exact_digits(fabs(x), ex, &decpt0);
    int nd = round_digits(ex, n0, decpt0, decpt0 + n, dg, &decpt);
    double r = 0.0;
    if (nd > 0) {
        r = digits_to_double(dg, nd, (int64_t)decpt - nd, false);
        if (isinf(r)) {
            if (err) *err = util_xstrdup("rounded value too large to represent");
            return false;
        }
    }
    *out = signbit(x) ? -r : r;
    return true;
}

double pyfloat_round(double x, int n)
{
    double r;
    char *err = NULL;
    if (!pyfloat_try_round(x, n, &r, &err)) util_die("pyfloat_round: %s", err);
    return r;
}

/* ---- the % operator ---- */

static void percent_error(char **err, const char *msg)
{
    if (err) *err = util_xstrdup(msg);
}

char *pyfloat_try_percent(double x, const char *fmt, char **err)
{
    StrBuf out;
    sb_init(&out);
    int conversions = 0;
    for (const char *p = fmt; *p;) {
        if (*p != '%') {
            sb_putc(&out, *p++);
            continue;
        }
        const char *start = p++;
        if (*p == '%') {
            sb_putc(&out, '%');
            p++;
            continue;
        }
        bool left = false, zero = false;
        Spec sp = spec_default();
        for (;; p++) {
            if (*p == '-') left = true;
            else if (*p == '+') sp.sign = '+';
            else if (*p == ' ') {
                if (sp.sign != '+') sp.sign = ' ';
            } else if (*p == '0') zero = true;
            else if (*p == '#') sp.alt = true;
            else break;
        }
        bool any;
        if (*p == '*') {
            percent_error(err, "pyfloat does not support * in a % format");
            goto fail;
        }
        int64_t v = get_integer(&p, &any);
        if (v < 0 || v > MAX_FIELD) {
            percent_error(err, "width too big");
            goto fail;
        }
        if (any) sp.width = v;
        int64_t prec = 6;
        if (*p == '.') {
            p++;
            if (*p == '*') {
                percent_error(err, "pyfloat does not support * in a % format");
                goto fail;
            }
            v = get_integer(&p, &any);
            if (v < 0 || v > MAX_FIELD) {
                percent_error(err, "precision too big");
                goto fail;
            }
            prec = any ? v : 0;
        }
        while (*p == 'h' || *p == 'l' || *p == 'L') p++;
        char type = *p;
        if (type == '\0') {
            char pos[24];
            snprintf(pos, sizeof pos, "%d", (int)(start - fmt));
            set_error(err, "stray %% at position %s", pos);
            goto fail;
        }
        if (!strchr("eEfFgG", type)) {
            percent_error(err, "pyfloat supports only the e, E, f, F, g and G conversions in a % format");
            goto fail;
        }
        p++;
        if (++conversions > 1) {
            percent_error(err, "not enough arguments for format string (got 1)");
            goto fail;
        }
        if (left) {
            sp.align = '<';
        } else if (zero) {
            sp.fill[0] = '0';
            sp.align = '=';
        }
        char *piece = layout(x, &sp, type, false, false, prec);
        sb_puts(&out, piece);
        free(piece);
    }
    if (conversions == 0) {
        percent_error(err, "not all arguments converted during string formatting (required 0, got 1)");
        goto fail;
    }
    return take_string(&out);
fail:
    sb_free(&out);
    return NULL;
}

char *pyfloat_percent(double x, const char *fmt)
{
    char *err = NULL;
    char *s = pyfloat_try_percent(x, fmt, &err);
    if (!s) util_die("pyfloat_percent: %s", err);
    return s;
}

void pyfloat_format_sb(StrBuf *sb, double x, const char *spec)
{
    char *s = pyfloat_format(x, spec);
    sb_puts(sb, s);
    free(s);
}

void pyfloat_percent_sb(StrBuf *sb, double x, const char *fmt)
{
    char *s = pyfloat_percent(x, fmt);
    sb_puts(sb, s);
    free(s);
}
