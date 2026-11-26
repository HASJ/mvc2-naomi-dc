/* filter_weights: the former ports/port/tools/gen_filter_weights.py (deleted after bd9d7e3) in C. One function for each Python function, in the Python's order;
 * see filter_weights.h. */
#include "filter_weights.h"

#include <math.h>
#include <stdarg.h>
#include <string.h>

#include "pyfloat.h"
#include "pyre.h"

#define NUM_RE "[-+]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][-+]?\\d+)?"

#define H_GRID 12
#define W_GRID 12

typedef double FwGrid[H_GRID][W_GRID][4];

/* Set *err (when err is not NULL) to the formatted message and return false. */
static bool fail(char **err, const char *fmt, ...) UTIL_PRINTF(2, 3);
static bool fail(char **err, const char *fmt, ...)
{
    if (err) {
        StrBuf sb;
        va_list ap;
        sb_init(&sb);
        va_start(ap, fmt);
        sb_vprintf(&sb, fmt, ap);
        va_end(ap);
        *err = sb_take(&sb);
    }
    return false;
}

/* Python's max(a, b) and min(a, b) on floats: the first argument unless the second is greater (smaller). */
static double py_max(double a, double b)
{
    return b > a ? b : a;
}

static double py_min(double a, double b)
{
    return b < a ? b : a;
}

static int clamp_int(int v, int hi)
{
    return v < 0 ? 0 : (v > hi ? hi : v);
}

/* float(text) of a regex group: ValueError on a bad text. */
static bool group_float(const PyReMatch *m, int g, double *out, char **err)
{
    char *t = pyre_m_group(m, g);
    char *perr = NULL;
    bool ok = pyfloat_from_str(t, out, &perr);
    free(t);
    if (!ok) {
        fail(err, "ValueError: %s", perr);
        free(perr);
    }
    return ok;
}

/* The digit of a one-character group ([0-7], [0-3], [0-2]). */
static int group_digit(const PyReMatch *m, int g)
{
    return m->subject[pyre_m_start(m, g)] - '0';
}

/* struct.pack("<i", int(text)) for a group matched by -?\d+: struct.error outside int32. */
static bool group_i32(const PyReMatch *m, int g, int32_t *out, char **err)
{
    const char *p = m->subject + pyre_m_start(m, g);
    const char *end = m->subject + pyre_m_end(m, g);
    bool neg = false;
    int64_t v = 0;
    if (p < end && *p == '-') {
        neg = true;
        p++;
    }
    for (; p < end; p++) {
        v = v * 10 + (*p - '0');
        if (v > 2147483648LL) break;
    }
    if (neg) v = -v;
    if (p < end || v > 2147483647LL || v < -2147483648LL)
        return fail(err, "struct.error: 'i' format requires -2147483648 <= number <= 2147483647");
    *out = (int32_t)v;
    return true;
}

double filter_weights_int_bits_to_float(int32_t i)
{
    float f;
    memcpy(&f, &i, sizeof f);
    return (double)f;
}

/* Strict UTF-8, as Python's decoder: no overlong forms, no surrogates, nothing above U+10FFFF. The offset of the first bad
 * byte, or len when all are good. */
static size_t utf8_bad_offset(const unsigned char *s, size_t len)
{
    size_t i = 0;
    while (i < len) {
        unsigned c = s[i];
        size_t n;
        unsigned cp, min;
        if (c < 0x80) {
            i++;
            continue;
        }
        if (c >= 0xc2 && c <= 0xdf) n = 1, cp = c & 0x1f, min = 0x80;
        else if (c >= 0xe0 && c <= 0xef) n = 2, cp = c & 0x0f, min = 0x800;
        else if (c >= 0xf0 && c <= 0xf4) n = 3, cp = c & 0x07, min = 0x10000;
        else return i;
        for (size_t k = 1; k <= n; k++) {
            if (i + k >= len || (s[i + k] & 0xc0) != 0x80) return i;
            cp = (cp << 6) | (s[i + k] & 0x3f);
        }
        if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return i;
        i += n + 1;
    }
    return len;
}

char *filter_weights_read_text(const char *path, char **err)
{
    size_t len, bad;
    unsigned char *raw = util_read_bytes(path, &len);
    char *text;
    size_t o = 0;
    if (!raw) {
        fail(err, "FileNotFoundError: [Errno 2] No such file or directory: '%s'", path);
        return NULL;
    }
    bad = utf8_bad_offset(raw, len);
    if (bad < len) {
        fail(err, "UnicodeDecodeError: 'utf-8' codec can't decode byte 0x%02x in position %zu", raw[bad], bad);
        free(raw);
        return NULL;
    }
    if (memchr(raw, 0, len)) {
        fail(err, "%s holds a NUL byte, which the C port does not read", path);
        free(raw);
        return NULL;
    }
    text = util_xmalloc(len + 1);
    for (size_t i = 0; i < len; i++) {
        if (raw[i] == '\r') {
            text[o++] = '\n';
            if (i + 1 < len && raw[i + 1] == '\n') i++;
        } else {
            text[o++] = (char)raw[i];
        }
    }
    text[o] = '\0';
    free(raw);
    return text;
}

/* re.split(r"(?=^//!DESC )", text, flags=re.MULTILINE). */
static PyReSplit split_blocks(const char *text)
{
    return pyre_split(pyre_cached("(?=^//!DESC )", PYRE_M), text, 0);
}

bool filter_weights_parse_artcnn_text(const char *text, const char *path, FilterWeightsArtcnn *out, char **err)
{
    PyRe *bias_re = pyre_cached("V4\\s+result([0-3])\\s*=\\s*V4\\(\\s*(" NUM_RE ")\\s*,\\s*(" NUM_RE ")\\s*,\\s*(" NUM_RE
                                ")\\s*,\\s*(" NUM_RE ")\\s*\\);",
                                0);
    PyRe *l0_re = pyre_cached("result([0-3])\\s*\\+=\\s*V4\\(\\s*(" NUM_RE ")\\s*,\\s*(" NUM_RE ")\\s*,\\s*(" NUM_RE
                              ")\\s*,\\s*(" NUM_RE ")\\s*\\)\\s*\\*\\s*inp_0_([0-2])_([0-2]);",
                              0);
    PyRe *m4_re = pyre_cached("result([0-3])\\s*\\+=\\s*M4\\(\\s*([^)]+)\\)\\s*\\*\\s*inp_([0-3])_([0-2])_([0-2]);", 0);
    PyReSplit blocks = split_blocks(text);
    const char *conv[7];
    size_t nconv = 0;
    bool ok = true;

    for (size_t i = 0; i < blocks.n; i++)
        if (util_startswith(blocks.v[i], "//!DESC ArtCNN C4F16 (Conv2D")) {
            if (nconv < 7) conv[nconv] = blocks.v[i];
            nconv++;
        }
    if (nconv != 7) {
        fail(err, "ValueError: Expected 7 Conv2D blocks in %s, found %zu", path, nconv);
        pyre_split_free(&blocks);
        return false;
    }

    memset(out, 0, sizeof *out);
    for (int li = 0; li < 7 && ok; li++) {
        const char *blk = conv[li];
        FilterWeightsArtLayer *L = &out->layers[li];
        int expected_ogs = li == 6 ? 1 : 4;
        PyReIter *it = pyre_finditer(bias_re, blk, 0, PYRE_END);
        PyReMatch *m;
        while (ok && (m = pyre_iter_next(it))) {
            int og = group_digit(m, 1);
            double b[4];
            for (int g = 2; g < 6 && ok; g++) ok = group_float(m, g, &b[g - 2], err);
            if (ok) {
                if (!L->has_bias[og]) L->nbias++;
                L->has_bias[og] = true;
                memcpy(L->bias[og], b, sizeof b);
                if (li * 4 + og >= 25) ok = fail(err, "IndexError: list index out of range");
                else memcpy(out->tex[li * 4 + og][0], b, sizeof b);
            }
            pyre_match_free(m);
        }
        pyre_iter_free(it);
        if (!ok) break;
        if (L->nbias != expected_ogs) {
            ok = fail(err, "ValueError: Layer %d: expected %d biases, got %d", li, expected_ogs, L->nbias);
            break;
        }

        L->relu = strstr(blk, "max(result0, V4(0.0))") != NULL;

        if (li == 0) {
            it = pyre_finditer(l0_re, blk, 0, PYRE_END);
            while (ok && (m = pyre_iter_next(it))) {
                int og = group_digit(m, 1);
                double w[4];
                for (int g = 2; g < 6 && ok; g++) ok = group_float(m, g, &w[g - 2], err);
                if (ok) {
                    int kx = group_digit(m, 6), ky = group_digit(m, 7);
                    int k = ky * 3 + kx;
                    if (!L->has_w[og][0][kx][ky]) L->nw++;
                    L->has_w[og][0][kx][ky] = true;
                    memcpy(L->w[og][0][kx][ky], w, sizeof w);
                    memcpy(out->tex[og][1 + k], w, sizeof w);
                }
                pyre_match_free(m);
            }
            pyre_iter_free(it);
            if (ok && L->nw != 4 * 9) ok = fail(err, "ValueError: Layer 0: expected 36 terms, got %d", L->nw);
        } else {
            it = pyre_finditer(m4_re, blk, 0, PYRE_END);
            while (ok && (m = pyre_iter_next(it))) {
                int og = group_digit(m, 1);
                char *body = pyre_m_group(m, 2);
                StrList parts = util_py_split(body, ",");
                double vals[16];
                for (size_t i = 0; i < parts.n && ok; i++) {
                    char *s = util_py_strip(parts.v[i]);
                    char *perr = NULL;
                    double d;
                    if (!pyfloat_from_str(s, &d, &perr)) {
                        ok = fail(err, "ValueError: %s", perr);
                        free(perr);
                    } else if (i < 16) {
                        vals[i] = d;
                    }
                    free(s);
                }
                if (ok && parts.n != 16)
                    ok = fail(err, "ValueError: Layer %d: M4 needs 16 floats, got %zu", li, parts.n);
                if (ok) {
                    int ig = group_digit(m, 3), kx = group_digit(m, 4), ky = group_digit(m, 5);
                    int k = ky * 3 + kx;
                    int row = li * 4 + og;
                    if (!L->has_w[og][ig][kx][ky]) L->nw++;
                    L->has_w[og][ig][kx][ky] = true;
                    memcpy(L->w[og][ig][kx][ky], vals, sizeof vals);
                    /* GLSL mat4 is column-major: vals[0..3] = col0, vals[4..7] = col1, ... */
                    if (row >= 25) ok = fail(err, "IndexError: list index out of range");
                    else
                        for (int c = 0; c < 4; c++) memcpy(out->tex[row][1 + ((ig * 9 + k) * 4) + c], &vals[c * 4], 4 * sizeof(double));
                }
                strlist_free(&parts);
                free(body);
                pyre_match_free(m);
            }
            pyre_iter_free(it);
            if (ok && L->nw != expected_ogs * 4 * 9)
                ok = fail(err, "ValueError: Layer %d: expected %d M4 terms, got %d", li, expected_ogs * 4 * 9, L->nw);
        }
    }
    pyre_split_free(&blocks);
    return ok;
}

bool filter_weights_parse_artcnn(const char *path, FilterWeightsArtcnn *out, char **err)
{
    char *text = filter_weights_read_text(path, err);
    bool ok;
    if (!text) return false;
    ok = filter_weights_parse_artcnn_text(text, path, out, err);
    free(text);
    return ok;
}

/* The W(i, a, b, c, d) terms of one sum: w[i] = 4 floats from the int bits; have[i] marks the keys found. */
static bool parse_w_terms(const char *part, double w[8][4], bool have[8], char **err)
{
    PyRe *w_re = pyre_cached("W\\(\\s*([0-7])\\s*,\\s*(-?\\d+)\\s*,\\s*(-?\\d+)\\s*,\\s*(-?\\d+)\\s*,\\s*(-?\\d+)\\s*\\)", 0);
    PyReIter *it = pyre_finditer(w_re, part, 0, PYRE_END);
    PyReMatch *m;
    bool ok = true;
    while (ok && (m = pyre_iter_next(it))) {
        int idx = group_digit(m, 1);
        double v[4];
        for (int k = 2; k < 6 && ok; k++) {
            int32_t bits;
            ok = group_i32(m, k, &bits, err);
            if (ok) v[k - 2] = filter_weights_int_bits_to_float(bits);
        }
        if (ok) {
            memcpy(w[idx], v, sizeof v);
            have[idx] = true;
        }
        pyre_match_free(m);
    }
    pyre_iter_free(it);
    return ok;
}

/* parse_pass(blk): the 32 neurons and the sample offsets of one pass. */
static bool parse_pass(const char *blk, FilterWeightsNeuron neurons[32], double offsets[8][4][2], char **err)
{
    PyRe *ws_re = pyre_cached("WS\\(\\s*(-?\\d+)\\s*,\\s*(-?\\d+)\\s*\\)", 0);
    PyRe *line_re = pyre_cached("^sum1=.*?;sum2=.*?;WS\\([^\\)]+\\);", PYRE_M);
    PyRe *off_re = pyre_cached("samples\\[([0-7])\\]\\[([0-3])\\]\\s*=\\s*HOOKED_texOff\\(vec2\\(\\s*(" NUM_RE ")\\s*,\\s*(" NUM_RE
                               ")\\s*\\)\\)",
                               0);
    PyReFindall lines = pyre_findall(line_re, blk, 0, PYRE_END);
    bool ok = true;
    bool have_off[8][4] = {{false}};
    PyReIter *it;
    PyReMatch *m;

    if (lines.n != 32) {
        fail(err, "ValueError: Expected 32 neuron lines, got %zu", lines.n);
        pyre_findall_free(&lines);
        return false;
    }
    for (size_t n = 0; n < 32 && ok; n++) {
        const char *ln = lines.v[n];
        const char *cut = strstr(ln, ";sum2=");
        char *s1 = util_xstrndup(ln, (size_t)(cut - ln));
        const char *s2 = cut + strlen(";sum2=");
        bool have1[8] = {false}, have2[8] = {false};
        FilterWeightsNeuron *ne = &neurons[n];
        ok = parse_w_terms(s1, ne->w1, have1, err) && parse_w_terms(s2, ne->w2, have2, err);
        for (int i = 0; i < 8 && ok; i++)
            if (!have1[i] || !have2[i]) ok = fail(err, "ValueError: Missing W(0..7) terms in nnedi3 neuron line");
        if (ok) {
            PyReMatch *mws = pyre_search(ws_re, s2, 0, PYRE_END);
            if (!mws) {
                ok = fail(err, "ValueError: Missing WS(b1, b2) in nnedi3 neuron line");
            } else {
                int32_t b1, b2;
                ok = group_i32(mws, 1, &b1, err) && group_i32(mws, 2, &b2, err);
                if (ok) {
                    ne->b[0] = filter_weights_int_bits_to_float(b1);
                    ne->b[1] = filter_weights_int_bits_to_float(b2);
                    ne->b[2] = 0.0;
                    ne->b[3] = 0.0;
                }
                pyre_match_free(mws);
            }
        }
        free(s1);
    }
    pyre_findall_free(&lines);
    if (!ok) return false;

    it = pyre_finditer(off_re, blk, 0, PYRE_END);
    while (ok && (m = pyre_iter_next(it))) {
        int i = group_digit(m, 1), j = group_digit(m, 2);
        double d[2];
        for (int g = 3; g < 5 && ok; g++) {
            ok = group_float(m, g, &d[g - 3], err);
            /* int(round(x)): round half to even; infinity cannot become an int. */
            if (ok && isinf(d[g - 3])) ok = fail(err, "OverflowError: cannot convert float infinity to integer");
            if (ok) d[g - 3] = rint(d[g - 3]) + 0.0;
        }
        if (ok) {
            offsets[i][j][0] = d[0];
            offsets[i][j][1] = d[1];
            have_off[i][j] = true;
        }
        pyre_match_free(m);
    }
    pyre_iter_free(it);
    if (!ok) return false;
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 4; j++)
            if (!have_off[i][j]) return fail(err, "ValueError: Incomplete sample offsets in nnedi3 block");
    return true;
}

bool filter_weights_parse_nnedi3_text(const char *text, FilterWeightsNnedi3 *out, char **err)
{
    PyReSplit blocks = split_blocks(text);
    const char *y_blk = NULL, *x_blk = NULL;
    size_t ny = 0, nx = 0;
    bool ok;

    for (size_t i = 0; i < blocks.n; i++) {
        if (util_startswith(blocks.v[i], "//!DESC NNEDI3 (double_y")) {
            y_blk = blocks.v[i];
            ny++;
        }
        if (util_startswith(blocks.v[i], "//!DESC NNEDI3 (double_x")) {
            x_blk = blocks.v[i];
            nx++;
        }
    }
    if (ny != 1 || nx != 1) {
        fail(err, "ValueError: Expected 1 double_y and 1 double_x block, got %zu, %zu", ny, nx);
        pyre_split_free(&blocks);
        return false;
    }
    memset(out, 0, sizeof *out);
    ok = parse_pass(y_blk, out->ny, out->off_y, err) && parse_pass(x_blk, out->nx, out->off_x, err);
    pyre_split_free(&blocks);
    if (!ok) return false;

    /* off_y must be the grid dx = -3..4, dy = -1..2. */
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 4; j++)
            if (out->off_y[i][j][0] != i - 3 || out->off_y[i][j][1] != j - 1) {
                char *a = pyfloat_format(out->off_y[i][j][0], ".0f");
                char *b = pyfloat_format(out->off_y[i][j][1], ".0f");
                fail(err, "ValueError: Unexpected double_y offset at (%d,%d): (%s, %s)", i, j, a, b);
                free(a);
                free(b);
                return false;
            }

    /* Packed array [32][17][4]: x = 0..7 sum1, x = 8..15 sum2, x = 16 bias. */
    for (int n = 0; n < 32; n++) {
        memcpy(out->tex[n][0], out->ny[n].w1, sizeof out->ny[n].w1);
        memcpy(out->tex[n][8], out->ny[n].w2, sizeof out->ny[n].w2);
        memcpy(out->tex[n][16], out->ny[n].b, sizeof out->ny[n].b);
    }
    return true;
}

bool filter_weights_parse_nnedi3(const char *path, FilterWeightsNnedi3 *out, char **err)
{
    char *text = filter_weights_read_text(path, err);
    bool ok;
    if (!text) return false;
    ok = filter_weights_parse_nnedi3_text(text, out, err);
    free(text);
    return ok;
}

/* clamp_sample(grid, x, y) on a group grid. */
static const double *clamp_sample(FwGrid grid, int x, int y)
{
    return grid[clamp_int(y, H_GRID - 1)][clamp_int(x, W_GRID - 1)];
}

bool filter_weights_verify_artcnn(const FilterWeightsArtcnn *a, FILE *out, double *max_err_out, char **err)
{
    double luma[H_GRID][W_GRID];
    /* groups of each layer: ref[li][og] and pak[li][og] */
    FwGrid(*ref)[4] = util_xcalloc(7, sizeof *ref);
    FwGrid(*pak)[4] = util_xcalloc(7, sizeof *pak);
    double max_err = 0.0;
    char *txt;
    bool ok = true;

    for (int y = 0; y < H_GRID; y++)
        for (int x = 0; x < W_GRID; x++)
            luma[y][x] = py_min(py_max(0.1 + 0.04 * x + 0.03 * y + (x >= y ? 0.35 : 0.0), 0.0), 1.0);

    /* Direct upstream evaluation */
    for (int li = 0; li < 7; li++) {
        const FilterWeightsArtLayer *L = &a->layers[li];
        int nog = li == 6 ? 1 : 4;
        for (int y = 0; y < H_GRID; y++)
            for (int x = 0; x < W_GRID; x++)
                for (int og = 0; og < nog; og++) {
                    double res[4];
                    memcpy(res, L->bias[og], sizeof res);
                    if (li == 0) {
                        for (int ky = 0; ky < 3; ky++)
                            for (int kx = 0; kx < 3; kx++) {
                                double v = luma[clamp_int(y + ky - 1, H_GRID - 1)][clamp_int(x + kx - 1, W_GRID - 1)];
                                const double *w = L->w[og][0][kx][ky];
                                for (int c = 0; c < 4; c++) res[c] += w[c] * v;
                            }
                    } else {
                        for (int ig = 0; ig < 4; ig++)
                            for (int ky = 0; ky < 3; ky++)
                                for (int kx = 0; kx < 3; kx++) {
                                    double vec[4];
                                    const double *m;
                                    if (li == 6) {
                                        const double *pa = clamp_sample(ref[li - 1][ig], x + kx - 1, y + ky - 1);
                                        const double *pb = clamp_sample(ref[0][ig], x + kx - 1, y + ky - 1);
                                        for (int c = 0; c < 4; c++) vec[c] = pa[c] + pb[c];
                                    } else {
                                        memcpy(vec, clamp_sample(ref[li - 1][ig], x + kx - 1, y + ky - 1), sizeof vec);
                                    }
                                    m = L->w[og][ig][kx][ky];
                                    for (int r = 0; r < 4; r++)
                                        res[r] += m[0 * 4 + r] * vec[0] + m[1 * 4 + r] * vec[1] + m[2 * 4 + r] * vec[2] +
                                                  m[3 * 4 + r] * vec[3];
                                }
                    }
                    if (L->relu)
                        for (int c = 0; c < 4; c++) res[c] = py_max(res[c], 0.0);
                    memcpy(ref[li][og][y][x], res, sizeof res);
                }
    }

    /* Packed-texture evaluation (matches HLSL) */
    for (int li = 0; li < 7; li++) {
        int nog = li == 6 ? 1 : 4;
        for (int y = 0; y < H_GRID; y++)
            for (int x = 0; x < W_GRID; x++)
                for (int og = 0; og < nog; og++) {
                    int row = li * 4 + og;
                    double res[4];
                    memcpy(res, a->tex[row][0], sizeof res);
                    if (li == 0) {
                        for (int ky = 0; ky < 3; ky++)
                            for (int kx = 0; kx < 3; kx++) {
                                int k = ky * 3 + kx;
                                double v = luma[clamp_int(y + ky - 1, H_GRID - 1)][clamp_int(x + kx - 1, W_GRID - 1)];
                                const double *w = a->tex[row][1 + k];
                                for (int c = 0; c < 4; c++) res[c] += w[c] * v;
                            }
                    } else {
                        for (int ig = 0; ig < 4; ig++)
                            for (int ky = 0; ky < 3; ky++)
                                for (int kx = 0; kx < 3; kx++) {
                                    int k = ky * 3 + kx;
                                    double vec[4];
                                    int base_col = 1 + (ig * 9 + k) * 4;
                                    const double *c0 = a->tex[row][base_col + 0];
                                    const double *c1 = a->tex[row][base_col + 1];
                                    const double *c2 = a->tex[row][base_col + 2];
                                    const double *c3 = a->tex[row][base_col + 3];
                                    if (li == 6) {
                                        const double *pa = clamp_sample(pak[li - 1][ig], x + kx - 1, y + ky - 1);
                                        const double *pb = clamp_sample(pak[0][ig], x + kx - 1, y + ky - 1);
                                        for (int c = 0; c < 4; c++) vec[c] = pa[c] + pb[c];
                                    } else {
                                        memcpy(vec, clamp_sample(pak[li - 1][ig], x + kx - 1, y + ky - 1), sizeof vec);
                                    }
                                    for (int r = 0; r < 4; r++)
                                        res[r] += c0[r] * vec[0] + c1[r] * vec[1] + c2[r] * vec[2] + c3[r] * vec[3];
                                }
                    }
                    if (1 <= li && li <= 4)
                        for (int c = 0; c < 4; c++) res[c] = py_max(res[c], 0.0);
                    memcpy(pak[li][og][y][x], res, sizeof res);
                }
    }

    for (int y = 0; y < H_GRID; y++)
        for (int x = 0; x < W_GRID; x++)
            for (int c = 0; c < 4; c++) max_err = py_max(max_err, fabs(ref[6][0][y][x][c] - pak[6][0][y][x][c]));
    free(ref);
    free(pak);

    if (max_err_out) *max_err_out = max_err;
    txt = pyfloat_format(max_err, ".3e");
    if (out) fprintf(out, "[verify] ArtCNN_C4F16 max_err = %s\n", txt);
    free(txt);
    if (max_err >= 1e-5) {
        char *r = pyfloat_repr(max_err);
        ok = fail(err, "AssertionError: ArtCNN verification failed: max_err=%s", r);
        free(r);
    }
    return ok;
}

/* sum() of 32 floats as CPython 3.12+ adds them (started from the int 0): Neumaier's compensated sum. */
static double py_sum(const double *v, size_t n)
{
    double f = 0.0 + v[0];
    double c = 0.0;
    for (size_t i = 1; i < n; i++) {
        double x = v[i];
        double t = f + x;
        if (fabs(f) >= fabs(x)) c += (f - t) + x;
        else c += (x - t) + f;
        f = t;
    }
    if (c != 0.0 && isfinite(c)) f += c;
    return f;
}

bool filter_weights_eval_nnedi3(double samples[8][4], const FilterWeightsNeuron neurons[32], double *result, char **err)
{
    double flat[32], sq[32];
    double s_sum, s_sumsq, mstd0, mstd1, mstd2, wsum = 0.0, vsum = 0.0, outv;
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 4; j++) {
            flat[i * 4 + j] = samples[i][j];
            sq[i * 4 + j] = samples[i][j] * samples[i][j];
        }
    s_sum = py_sum(flat, 32);
    s_sumsq = py_sum(sq, 32);
    mstd0 = s_sum / 32.0;
    mstd1 = s_sumsq / 32.0 - mstd0 * mstd0;
    mstd2 = mstd1 >= 1.192092896e-7 ? (1.0 / sqrt(mstd1)) : 0.0;
    mstd1 *= mstd2;

    for (int n = 0; n < 32; n++) {
        const FilterWeightsNeuron *ne = &neurons[n];
        double sum1 = 0.0, sum2 = 0.0, arg;
        for (int i = 0; i < 8; i++) {
            const double *s = samples[i];
            sum1 += ne->w1[i][0] * s[0] + ne->w1[i][1] * s[1] + ne->w1[i][2] * s[2] + ne->w1[i][3] * s[3];
            sum2 += ne->w2[i][0] * s[0] + ne->w2[i][1] * s[1] + ne->w2[i][2] * s[2] + ne->w2[i][3] * s[3];
        }
        arg = sum1 * mstd2 + ne->b[0];
        sum1 = exp(arg);
        /* math.exp raises OverflowError where a finite argument gives infinity. */
        if (isinf(sum1) && isfinite(arg)) return fail(err, "OverflowError: math range error");
        sum2 = sum2 * mstd2 + ne->b[1];
        wsum += sum1;
        vsum += sum1 * (sum2 / (1.0 + fabs(sum2)));
    }
    if (wsum == 0.0) return fail(err, "ZeroDivisionError: division by zero");
    outv = 5.0 * vsum / wsum * mstd1;
    outv = mstd0 + outv;
    *result = py_min(py_max(outv, 0.0), 1.0);
    return true;
}

bool filter_weights_verify_nnedi3(const FilterWeightsNnedi3 *nn, FILE *out, double *max_err_y_out, double *max_err_x_out,
                                  char **err)
{
    double img[H_GRID][W_GRID];
    FilterWeightsNeuron pak[32];
    double max_err_y = 0.0, max_err_x = 0.0;
    char *ty, *tx;

    for (int y = 0; y < H_GRID; y++)
        for (int x = 0; x < W_GRID; x++)
            img[y][x] = py_min(py_max(0.15 + 0.05 * x + 0.02 * y + (x + y > 10 ? 0.3 : 0.0), 0.0), 1.0);

    for (int n = 0; n < 32; n++) {
        memcpy(pak[n].w1, nn->tex[n][0], sizeof pak[n].w1);
        memcpy(pak[n].w2, nn->tex[n][8], sizeof pak[n].w2);
        memcpy(pak[n].b, nn->tex[n][16], sizeof pak[n].b);
    }

#define AT_D(xd, yd) img[(int)py_min(py_max((yd), 0.0), H_GRID - 1.0)][(int)py_min(py_max((xd), 0.0), W_GRID - 1.0)]
    for (int y = 2; y < H_GRID - 2; y++)
        for (int x = 4; x < W_GRID - 4; x++) {
            double s_ref[8][4], s_pak[8][4], r1, r2;
            for (int i = 0; i < 8; i++)
                for (int j = 0; j < 4; j++) {
                    s_ref[i][j] = AT_D(x + nn->off_y[i][j][0], y + nn->off_y[i][j][1]);
                    s_pak[i][j] = AT_D((double)(x + i - 3), (double)(y + j - 1));
                }
            if (!filter_weights_eval_nnedi3(s_ref, nn->ny, &r1, err) || !filter_weights_eval_nnedi3(s_pak, pak, &r2, err))
                return false;
            max_err_y = py_max(max_err_y, fabs(r1 - r2));
        }

    /* double_x: the double_y window with (dx, dy) swapped, evaluated on tex, gives upstream double_x's output. */
    for (int y = 4; y < H_GRID - 4; y++)
        for (int x = 2; x < W_GRID - 2; x++) {
            double s_ref[8][4], s_pak[8][4], r1, r2;
            for (int i = 0; i < 8; i++)
                for (int j = 0; j < 4; j++) {
                    s_ref[i][j] = AT_D(x + nn->off_x[i][j][0], y + nn->off_x[i][j][1]);
                    s_pak[i][j] = AT_D((double)(x + j - 1), (double)(y + i - 3));
                }
            if (!filter_weights_eval_nnedi3(s_ref, nn->nx, &r1, err) || !filter_weights_eval_nnedi3(s_pak, pak, &r2, err))
                return false;
            max_err_x = py_max(max_err_x, fabs(r1 - r2));
        }
#undef AT_D

    if (max_err_y_out) *max_err_y_out = max_err_y;
    if (max_err_x_out) *max_err_x_out = max_err_x;
    ty = pyfloat_format(max_err_y, ".3e");
    tx = pyfloat_format(max_err_x, ".3e");
    if (out) fprintf(out, "[verify] NNEDI3_nns32 max_err_y = %s, max_err_x = %s\n", ty, tx);
    free(ty);
    free(tx);
    if (max_err_y >= 1e-5 || max_err_x >= 1e-5) {
        char *ry = pyfloat_repr(max_err_y), *rx = pyfloat_repr(max_err_x);
        fail(err, "AssertionError: NNEDI3 verification failed: max_err_y=%s, max_err_x=%s", ry, rx);
        free(ry);
        free(rx);
        return false;
    }
    return true;
}

char *filter_weights_fmt_f(double x)
{
    StrBuf sb;
    char *s = pyfloat_format(x, ".9g");
    sb_init(&sb);
    sb_puts(&sb, s);
    if (!strchr(s, '.') && !strchr(s, 'e') && !strchr(s, 'E')) sb_puts(&sb, ".0");
    sb_putc(&sb, 'f');
    free(s);
    return sb_take(&sb);
}

/* One packed table: rows of elems float4 values, four per line. */
static void put_table(StrBuf *sb, const double *tex, int rows, int elems)
{
    for (int r = 0; r < rows; r++) {
        sb_puts(sb, "    {\n");
        for (int i = 0; i < elems; i += 4) {
            sb_puts(sb, "        ");
            for (int e = i; e < i + 4 && e < elems; e++) {
                const double *v = tex + ((size_t)r * (size_t)elems + (size_t)e) * 4;
                if (e > i) sb_puts(sb, ", ");
                sb_putc(sb, '{');
                for (int c = 0; c < 4; c++) {
                    char *f = filter_weights_fmt_f(v[c]);
                    if (c) sb_putc(sb, ',');
                    sb_puts(sb, f);
                    free(f);
                }
                sb_putc(sb, '}');
            }
            sb_puts(sb, i + 4 < elems ? ",\n" : "\n");
        }
        sb_puts(sb, r < rows - 1 ? "    },\n" : "    }\n");
    }
}

char *filter_weights_header_text(const FilterWeightsArtcnn *a, const FilterWeightsNnedi3 *n)
{
    StrBuf sb;
    sb_init(&sb);
    sb_puts(&sb,
            "/* Auto-generated by tools/c/build/gen_filter_weights -- DO NOT EDIT */\n"
            "/*\n"
            " * ArtCNN C4F16 weights from Artoriuz/ArtCNN (MIT License).\n"
            " * NNEDI3 nns32 win8x4 weights from mpv-prescalers / nnedi3 (LGPLv3).\n"
            " */\n"
            "#ifndef RD_GPU_WEIGHTS_H\n"
            "#define RD_GPU_WEIGHTS_H\n"
            "\n"
            "/* [25][145][4]: layers 0..5 x 4 output groups + layer 6 x 1 output group;\n"
            " * x=0: bias4; layer 0 puts k=0..8 at x=1..9; layers 1..6 put M4 cols 0..3\n"
            " * for input group ig (0..3), kernel k (0..8) at x = 1 + (ig*9 + k)*4 + col. */\n"
            "static const float artcnn_c4f16_tex[25][145][4] = {\n");
    put_table(&sb, &a->tex[0][0][0], 25, 145);
    sb_puts(&sb,
            "};\n"
            "\n"
            "/* [32][17][4]: 32 neurons; x=0..7 sum1 weights, x=8..15 sum2 weights, x=16 (b1, b2, 0, 0). */\n"
            "static const float nnedi3_nns32_tex[32][17][4] = {\n");
    put_table(&sb, &n->tex[0][0][0], 32, 17);
    sb_puts(&sb,
            "};\n"
            "\n"
            "#endif /* RD_GPU_WEIGHTS_H */\n");
    return sb_take(&sb);
}

bool filter_weights_write_header(const FilterWeightsArtcnn *a, const FilterWeightsNnedi3 *n, const char *out_path, FILE *out,
                                 char **err)
{
    char *text = filter_weights_header_text(a, n);
    size_t len = strlen(text);
    bool ok = util_write_bytes(out_path, text, len);
    free(text);
    if (!ok) return fail(err, "FileNotFoundError: [Errno 2] No such file or directory: '%s'", out_path);
    if (out) fprintf(out, "[gen] Wrote %s (%zu bytes)\n", out_path, len);
    return true;
}
