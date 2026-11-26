/* gen_unifont: ports/port/tools/gen_unifont.py, the overlays' glyph table from GNU Unifont (port/font).
 * Usage: gen_unifont FONT.hex.gz COMBINING.txt OUT.c
 *
 * OUT.c is the Python's, byte for byte (ASCII, LF). The gzip file is read with zlib, and the two Unicode facts the
 * Python takes from its own str and unicodedata come from GNU libunistring; both are the MSYS2 mingw32 packages,
 * linked statically. chr(cp).upper() is u16_toupper with no language (the full case mapping: a result of two
 * characters, as for U+00DF or U+1FB3, is dropped, as the Python's len(u) == 1 drops it), and
 * unicodedata.normalize('NFD', ...) is u16_normalize with UNINORM_NFD. So unifont_upper and unifont_decomp follow
 * libunistring's Unicode version (17.0 with libunistring 1.4.2 today, the Python 3.15's unicodedata 17.0.0), as the
 * Python's follow its unicodedata's. Three sources were tried on the real font: the NLS API (LCMapStringEx with
 * LCMAP_UPPERCASE and NormalizeString) maps case simply and with older data (73 pairs missing, 27 extra);
 * Windows' ICU (icu.dll, ICU 72.1, Unicode 15.1) lacks 7 pairs of Unicode 16 and 17; libunistring 1.4.2 gives the
 * Python's file. The decompositions were the same with all three.
 *
 * The usage text and the two error texts are the Python's, on stderr with exit code 1. Differences: where the Python
 * stops with a traceback (a file that cannot be opened or written, a byte that is not ASCII, a line without exactly
 * one ':', a number int() refuses, hex bytes.fromhex refuses), this program prints one "gen_unifont: ..." line and
 * exits with 1 too; a code point of the combining file outside 0..0x10FFFF is ignored (no glyph of the font can
 * look it up). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unicase.h>
#include <uninorm.h>
#include <zlib.h>

#include "util.h"

static const char usage_text[] =
    "The overlays' glyph table from GNU Unifont (port/font): gen_unifont.py FONT.hex.gz COMBINING.txt OUT.c\n"
    "\n"
    "The table (unifont.h):\n"
    "  unifont_cp[i]    the code points with a glyph, sorted (U+00A0 and up: ASCII has the 5 by 7 font)\n"
    "  unifont_info[i]  bit 0: 16 pixels wide, not 8; bits 1-3: a combining character's shift left, 4 pixels times\n"
    "                   the code less 1 (0: not combining); bits 4 and up: where its rows start in unifont_bits\n"
    "  unifont_bits     16 rows a glyph, 1 byte a row (2 when wide, the left byte first), bit 7 the left pixel\n"
    "  unifont_upper    pairs of a lower-case letter and its upper case, sorted: the 5 by 7 font is upper case "
    "only, so\n"
    "                   Latin, Greek, Cyrillic and Armenian letters are drawn in upper case too\n"
    "  unifont_decomp   a letter (sorted), its ASCII letter and one or two combining marks, 0 for none: drawn so, an\n"
    "                   accented Latin letter is as tall as the 5 by 7 font's (from Python's Unicode decompositions;\n"
    "                   a mark above is moved down to the letter, see menu_sdl.c's draw_mark)\n"
    "\n";

/* CASED: the scripts with case drawn upper case */
static const uint32_t cased[][2] = {{0x00A0, 0x058F}, {0x1E00, 0x1FFF}, {0x2C60, 0x2C7F},
                                    {0xA640, 0xA69F}, {0xA720, 0xA7FF}, {0xFF41, 0xFF5A}};

/* the horn of Vietnamese O and U sits on the letter's right side: those letters keep Unifont's glyph */
#define HORN 0x031B

static void die(const char *fmt, ...) UTIL_PRINTF(1, 2);
static void die(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(1);
}

/* ---- the Unicode data ---- */

/* chr(cp).upper() as UTF-16: the length written in out, 0 when it does not fit */
static int uc_upper(const uint16_t *s, int n, uint16_t *out, int cap)
{
    size_t len = 0;
    uint16_t *r = u16_toupper(s, (size_t)n, NULL, NULL, NULL, &len);
    if (!r) die("gen_unifont: u16_toupper failed");
    if (len > (size_t)cap) len = 0;
    memcpy(out, r, len * sizeof *r);
    free(r);
    return (int)len;
}

/* unicodedata.normalize('NFD', chr(cp)) as UTF-16, the same way */
static int uc_nfd(const uint16_t *s, int n, uint16_t *out, int cap)
{
    size_t len = 0;
    uint16_t *r = u16_normalize(UNINORM_NFD, s, (size_t)n, NULL, &len);
    if (!r) die("gen_unifont: u16_normalize failed");
    if (len > (size_t)cap) len = 0;
    memcpy(out, r, len * sizeof *r);
    free(r);
    return (int)len;
}

/* UTF-16 to code points (a lone surrogate stays one code point, as in a Python str) */
static int to_cps(const uint16_t *w, int n, uint32_t *cps, int cap)
{
    int k = 0;
    for (int i = 0; i < n && k < cap; i++) {
        uint32_t c = w[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && w[i + 1] >= 0xDC00 && w[i + 1] < 0xE000) {
            c = 0x10000 + ((c - 0xD800) << 10) + (w[i + 1] - 0xDC00);
            i++;
        }
        cps[k++] = c;
    }
    return k;
}

/* ---- reading ---- */

/* text-mode reading with encoding='ascii': universal newlines, then the lines */
static char *ascii_text(unsigned char *b, size_t n, const char *path)
{
    char *t = malloc(n + 1);
    size_t j = 0;
    if (!t) die("gen_unifont: out of memory");
    for (size_t i = 0; i < n; i++) {
        if (b[i] > 0x7F) die("gen_unifont: %s: byte 0x%02X at %zu is not ASCII", path, b[i], i);
        if (b[i] == '\r') {
            t[j++] = '\n';
            if (i + 1 < n && b[i + 1] == '\n') i++;
        } else {
            t[j++] = (char)b[i];
        }
    }
    t[j] = 0;
    return t;
}

static bool py_space(char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r') || (c >= 0x1C && c <= 0x1F);
}

/* the next line of *p, stripped (str.strip()), in place; NULL at the end */
static char *next_line(char **p)
{
    char *s = *p, *e;
    if (!*s) return NULL;
    e = strchr(s, '\n');
    if (e) {
        *e = 0;
        *p = e + 1;
    } else {
        *p = s + strlen(s);
    }
    while (*s && py_space(*s)) s++;
    e = s + strlen(s);
    while (e > s && py_space(e[-1])) *--e = 0;
    return s;
}

/* cp_hex, rest = line.split(':') */
static char *split_colon(char *line, const char *path)
{
    char *c = strchr(line, ':');
    if (!c || strchr(c + 1, ':')) die("gen_unifont: %s: \"%s\" is not two fields split by ':'", path, line);
    *c = 0;
    return c + 1;
}

static int64_t py_int(const char *s, int base, const char *path)
{
    int64_t v;
    if (!util_py_int(s, base, &v)) die("gen_unifont: %s: invalid literal for int() with base %d: '%s'", path, base, s);
    return v;
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static unsigned char *read_gz(const char *path, size_t *len)
{
    gzFile f = gzopen(path, "rb");
    unsigned char *b = NULL;
    size_t n = 0, cap = 0;
    if (!f) die("gen_unifont: cannot open %s", path);
    for (;;) {
        int r;
        if (cap - n < 65536) {
            cap = cap ? cap * 2 : 1 << 20;
            b = realloc(b, cap);
            if (!b) die("gen_unifont: out of memory");
        }
        r = gzread(f, b + n, 65536);
        if (r < 0) {
            int e;
            die("gen_unifont: %s: %s", path, gzerror(f, &e));
        }
        if (r == 0) break;
        n += (size_t)r;
    }
    gzclose(f);
    *len = n;
    return b;
}

/* ---- the table ---- */

typedef struct {
    unsigned char *bits; /* NULL: no glyph */
    int len;             /* 16 or 32 bytes */
} Glyph;

static Glyph glyphs[0x10000];
static signed char shift[0x110000]; /* 0: not in the dict */
static bool has_shift[0x110000];

static bool glyph_of(uint32_t cp)
{
    return cp < 0x10000 && glyphs[cp].bits;
}

static void read_font(const char *path)
{
    size_t n;
    unsigned char *raw = read_gz(path, &n);
    char *text = ascii_text(raw, n, path), *p = text, *line;
    free(raw);
    while ((line = next_line(&p))) {
        char *bits;
        int64_t cp;
        size_t len;
        if (!*line) continue;
        bits = split_colon(line, path);
        cp = py_int(line, 16, path);
        len = strlen(bits);
        if (len != 32 && len != 64) die("gen_unifont: U+%04llX is not 8 or 16 pixels wide", (long long)cp);
        if (cp < 0xA0 || cp > 0xFFFF) continue;
        free(glyphs[cp].bits);
        glyphs[cp].bits = malloc(len / 2);
        if (!glyphs[cp].bits) die("gen_unifont: out of memory");
        glyphs[cp].len = (int)(len / 2);
        for (size_t i = 0; i < len; i += 2) {
            int hi = hexval(bits[i]), lo = hexval(bits[i + 1]);
            if (hi < 0 || lo < 0) die("gen_unifont: %s: U+%04llX: non-hexadecimal number found", path, (long long)cp);
            glyphs[cp].bits[i / 2] = (unsigned char)(hi << 4 | lo);
        }
    }
    free(text);
}

static void read_combining(const char *path)
{
    size_t n;
    unsigned char *raw = util_read_bytes(path, &n);
    char *text, *p, *line;
    if (!raw) die("gen_unifont: cannot open %s", path);
    text = ascii_text(raw, n, path);
    p = text;
    free(raw);
    while ((line = next_line(&p))) {
        char *off_s;
        int64_t cp, off;
        if (!*line) continue;
        off_s = split_colon(line, path);
        cp = py_int(line, 16, path);
        off = py_int(off_s, 10, path);
        if (off > 0 || off % 4 != 0 || off < -24)
            die("gen_unifont: combining U+%04llX shifted %lld", (long long)cp, (long long)off);
        if (cp >= 0 && cp < 0x110000) {
            shift[cp] = (signed char)(1 + (-off) / 4);
            has_shift[cp] = true;
        }
    }
    free(text);
}

int main(int argc, char **argv)
{
    static uint32_t cps[0x10000];
    uint32_t n_cps = 0, n_upper = 0, n_decomp = 0;
    VEC(uint64_t) info = {0};
    VEC(uint32_t) upper = {0}, decomp = {0};
    StrBuf data, out;
    FILE *f;
    if (argc != 4) {
        fputs(usage_text, stderr);
        return 1;
    }
    read_font(argv[1]);
    read_combining(argv[2]);
    sb_init(&data);
    for (uint32_t cp = 0; cp < 0x10000; cp++) {
        if (!glyphs[cp].bits) continue;
        cps[n_cps++] = cp;
        VEC_PUSH(&info,
                 ((uint64_t)data.len << 4) | ((uint64_t)(uint8_t)shift[cp] << 1) | (glyphs[cp].len == 32 ? 1u : 0u));
        for (int i = 0; i < glyphs[cp].len; i++) sb_putc(&data, (char)glyphs[cp].bits[i]);
    }
    for (size_t r = 0; r < sizeof cased / sizeof cased[0]; r++)
        for (uint32_t cp = cased[r][0]; cp <= cased[r][1]; cp++) {
            uint16_t s = (uint16_t)cp, u[8];
            uint32_t ucp[8];
            int nu = to_cps(u, uc_upper(&s, 1, u, 8), ucp, 8);
            if (nu == 1 && ucp[0] != cp && glyph_of(ucp[0]) && glyph_of(cp)) {
                VEC_PUSH(&upper, cp);
                VEC_PUSH(&upper, ucp[0]);
                n_upper++;
            }
        }
    for (uint32_t i = 0; i < n_cps; i++) {
        uint16_t s = (uint16_t)cps[i], d[16];
        uint32_t dc[16];
        int nd = to_cps(d, uc_nfd(&s, 1, d, 16), dc, 16);
        bool ok = (nd == 2 || nd == 3) && dc[0] < 0x80 && ((dc[0] | 0x20) >= 'a' && (dc[0] | 0x20) <= 'z');
        for (int k = 1; ok && k < nd; k++) ok = has_shift[dc[k]] && glyph_of(dc[k]) && dc[k] != HORN;
        if (ok) {
            VEC_PUSH(&decomp, cps[i]);
            VEC_PUSH(&decomp, dc[0]);
            VEC_PUSH(&decomp, dc[1]);
            VEC_PUSH(&decomp, nd == 3 ? dc[2] : 0);
            n_decomp++;
        }
    }
    sb_init(&out);
    sb_puts(&out, "/* made by port/tools/gen_unifont.py from GNU Unifont (port/font, SIL OFL 1.1): "
                  "not to be edited */\n");
    sb_puts(&out, "#include \"unifont.h\"\n\n");
    sb_printf(&out, "const uint32_t unifont_count = %u;\n", n_cps);
    sb_printf(&out, "const uint32_t unifont_upper_count = %u;\n", n_upper);
    sb_printf(&out, "const uint32_t unifont_decomp_count = %u;\n\n", n_decomp);
    sb_puts(&out, "const uint16_t unifont_cp[] = {\n");
    for (uint32_t i = 0; i < n_cps; i += 16) {
        sb_puts(&out, "    ");
        for (uint32_t k = i; k < n_cps && k < i + 16; k++) sb_printf(&out, "%s0x%04X", k > i ? "," : "", cps[k]);
        sb_puts(&out, ",\n");
    }
    sb_puts(&out, "};\n\nconst uint32_t unifont_info[] = {\n");
    for (size_t i = 0; i < info.n; i += 12) {
        sb_puts(&out, "    ");
        for (size_t k = i; k < info.n && k < i + 12; k++)
            sb_printf(&out, "%s0x%llX", k > i ? "," : "", (unsigned long long)info.v[k]);
        sb_puts(&out, ",\n");
    }
    sb_puts(&out, "};\n\nconst uint8_t unifont_bits[] = {\n");
    for (size_t i = 0; i < data.len; i += 32) {
        sb_puts(&out, "    ");
        for (size_t k = i; k < data.len && k < i + 32; k++)
            sb_printf(&out, "%s%u", k > i ? "," : "", (unsigned)(unsigned char)data.s[k]);
        sb_puts(&out, ",\n");
    }
    sb_puts(&out, "};\n\nconst uint16_t unifont_upper[][2] = {\n");
    for (uint32_t i = 0; i < n_upper; i += 8) {
        sb_puts(&out, "    ");
        for (uint32_t k = i; k < n_upper && k < i + 8; k++)
            sb_printf(&out, "%s{0x%04X,0x%04X}", k > i ? "," : "", upper.v[2 * k], upper.v[2 * k + 1]);
        sb_puts(&out, ",\n");
    }
    sb_puts(&out, "};\n\nconst uint16_t unifont_decomp[][4] = {\n");
    for (uint32_t i = 0; i < n_decomp; i += 6) {
        sb_puts(&out, "    ");
        for (uint32_t k = i; k < n_decomp && k < i + 6; k++) {
            const uint32_t *d = &decomp.v[4 * k];
            sb_printf(&out, "%s{0x%04X,0x%02X,0x%04X,0x%04X}", k > i ? "," : "", d[0], d[1], d[2], d[3]);
        }
        sb_puts(&out, ",\n");
    }
    sb_puts(&out, "};\n");
    f = fopen(argv[3], "wb");
    if (!f) die("gen_unifont: cannot write %s", argv[3]);
    if (fwrite(out.s, 1, out.len, f) != out.len || fclose(f) != 0) die("gen_unifont: cannot write %s", argv[3]);
    return 0;
}
