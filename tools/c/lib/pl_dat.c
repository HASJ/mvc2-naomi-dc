/* pl_dat: see pl_dat.h. A port of tools/move_editor/pl_dat.py. */
#include "pl_dat.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "util.h"

/* ---- little-endian reads ---- */

static uint32_t rd_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

/* ---- pad32, lz_unpack, bit spreading, twiddle ---- */

uint8_t *pl_dat_pad32(const uint8_t *data, size_t len, size_t *out_len)
{
    if (len > SIZE_MAX - 31) util_die("pad32: size overflow");
    size_t rem = len % 32;
    size_t n = rem == 0 ? len : len + (32 - rem);
    uint8_t *out = util_xcalloc(n ? n : 1, 1);
    if (len) memcpy(out, data, len);
    if (out_len) *out_len = n;
    return out;
}

uint8_t *pl_dat_lz_unpack(const uint8_t *data, size_t n_data, size_t ofs, size_t out_size)
{
    uint8_t *out = util_xcalloc(out_size ? out_size : 1, 1);
    size_t dst = 0, pos = ofs;
    unsigned flag = 0, bit = 0;
    while (dst < out_size && pos < n_data) {
        if (!bit) {
            flag = data[pos++];
            bit = 0x80;
        }
        if (flag & bit) {
            unsigned c, count, back;
            int64_t src_idx;
            if (pos >= n_data) break;
            c = data[pos++];
            count = (c & 0x0F) + 2;
            back = (c >> 4) + 1;
            src_idx = (int64_t)dst - (int64_t)back;
            for (unsigned k = 0; k < count; k++) {
                if (dst >= out_size) break;
                out[dst] = (src_idx >= 0 && src_idx < (int64_t)dst) ? out[src_idx] : 0;
                dst++;
                src_idx++;
            }
        } else {
            /* Python indexes data[pos] here and raises IndexError when the flag byte was the last one */
            if (pos >= n_data) {
                free(out);
                util_die("lz_unpack: IndexError, the stream ends after a flag byte");
            }
            out[dst] = data[pos];
            dst++;
            pos++;
        }
        bit >>= 1;
    }
    return out;
}

int64_t pl_dat_spread_bits(int64_t v)
{
    int64_t i = 0;
    int k = 0;
    if (v < 0) util_die("_spread_bits: negative argument (Python would loop forever)");
    while ((v >> k) != 0) {
        if (2 * k >= 62) util_die("_spread_bits: result does not fit in 64 bits");
        i |= ((v >> k) & 1) << (2 * k);
        k++;
    }
    return i;
}

typedef struct {
    int cw, ch;
    int32_t *tcol, *trow;
} TwiddleEntry;

static VEC(TwiddleEntry) twiddle_cache;

void pl_dat_twiddle_axes(int cw, int ch, const int32_t **tcol, const int32_t **trow)
{
    TwiddleEntry e;
    int n;
    for (size_t i = 0; i < twiddle_cache.n; i++) {
        const TwiddleEntry *c = &twiddle_cache.v[i];
        if (c->cw == cw && c->ch == ch) {
            *tcol = c->tcol;
            *trow = c->trow;
            return;
        }
    }
    if (cw <= 0 || ch <= 0) util_die("_twiddle_axes: non-positive size %d x %d", cw, ch);
    n = cw < ch ? cw : ch;
    e.cw = cw;
    e.ch = ch;
    e.tcol = util_xmalloc((size_t)cw * sizeof *e.tcol);
    e.trow = util_xmalloc((size_t)ch * sizeof *e.trow);
    for (int x = 0; x < cw; x++) e.tcol[x] = (int32_t)(((cw > ch) ? (int64_t)(x / n) * n * n : 0) + (pl_dat_spread_bits(x % n) << 1));
    for (int y = 0; y < ch; y++) e.trow[y] = (int32_t)(((cw > ch) ? 0 : (int64_t)(y / n) * n * n) + pl_dat_spread_bits(y % n));
    VEC_PUSH(&twiddle_cache, e);
    *tcol = e.tcol;
    *trow = e.trow;
}

PlRgba pl_dat_argb4444_to_rgba(int64_t word)
{
    PlRgba c;
    c.a = (uint8_t)(((word >> 12) & 0xF) * 17);
    c.r = (uint8_t)(((word >> 8) & 0xF) * 17);
    c.g = (uint8_t)(((word >> 4) & 0xF) * 17);
    c.b = (uint8_t)((word & 0xF) * 17);
    return c;
}

/* ---- PNG ---- */

static uint32_t crc_table[256];
static bool crc_table_ready;

uint32_t pl_dat_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    if (!crc_table_ready) {
        for (uint32_t n = 0; n < 256; n++) {
            uint32_t c = n;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            crc_table[n] = c;
        }
        crc_table_ready = true;
    }
    for (size_t i = 0; i < len; i++) crc = crc_table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

uint32_t pl_dat_adler32(const uint8_t *data, size_t len)
{
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < len; i++) {
        a = (a + data[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

typedef VEC(uint8_t) ByteVec;

/* Match the editor's 64 MiB RGBA pixel budget before any allocation or multiplication. */
#define PL_DAT_MAX_PIXELS INT64_C(16777216)

static bool rgba_size(int64_t w, int64_t h, size_t *bytes)
{
    if (w < 0 || h < 0 || w > PL_DAT_MAX_PIXELS || h > PL_DAT_MAX_PIXELS ||
        (h != 0 && w > PL_DAT_MAX_PIXELS / h)) return false;
    *bytes = (size_t)w * (size_t)h * 4;
    return true;
}

static bool scaled_size(int64_t w, int64_t h, double sx, double sy, int64_t *nw, int64_t *nh, size_t *bytes)
{
    double x = rint((double)w * sx), y = rint((double)h * sy);
    if (!isfinite(x) || !isfinite(y) || x > PL_DAT_MAX_PIXELS || y > PL_DAT_MAX_PIXELS) return false;
    *nw = x < 1 ? 1 : (int64_t)x;
    *nh = y < 1 ? 1 : (int64_t)y;
    return rgba_size(*nw, *nh, bytes);
}

static void bv_put(ByteVec *v, const void *data, size_t n)
{
    const uint8_t *p = data;
    for (size_t i = 0; i < n; i++) VEC_PUSH(v, p[i]);
}

static void bv_be32(ByteVec *v, uint32_t x)
{
    uint8_t b[4] = {(uint8_t)(x >> 24), (uint8_t)(x >> 16), (uint8_t)(x >> 8), (uint8_t)x};
    bv_put(v, b, 4);
}

/* A PNG chunk: length, tag, payload, CRC-32 of tag and payload. */
static void png_chunk(ByteVec *out, const char *tag, const uint8_t *payload, size_t len)
{
    ByteVec body = {0};
    bv_put(&body, tag, 4);
    bv_put(&body, payload, len);
    bv_be32(out, (uint32_t)len);
    bv_put(out, body.v, body.n);
    bv_be32(out, pl_dat_crc32(body.v, body.n));
    VEC_FREE(&body);
}

uint8_t *pl_dat_rgba_to_png_bytes(int64_t width, int64_t height, const uint8_t *rgba, size_t *out_len)
{
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    ByteVec out = {0}, raw = {0}, idat = {0}, ihdr = {0};
    size_t stride, pos, bytes;
    uint8_t *res;
    if (width < 0 || height < 0) util_die("rgba_to_png_bytes: negative size %lld x %lld", (long long)width, (long long)height);
    if (!rgba_size(width, height, &bytes)) util_die("rgba_to_png_bytes: image too large");
    stride = (size_t)width * 4;
    /* each scanline is prefixed with the PNG filter byte 0 */
    for (int64_t y = 0; y < height; y++) {
        VEC_PUSH(&raw, 0);
        if (stride) bv_put(&raw, rgba + (size_t)y * stride, stride);
    }
    bv_be32(&ihdr, (uint32_t)width);
    bv_be32(&ihdr, (uint32_t)height);
    {
        static const uint8_t tail[5] = {8, 6, 0, 0, 0};
        bv_put(&ihdr, tail, 5);
    }
    /* a zlib stream of stored deflate blocks: header, blocks of at most 65535 bytes, Adler-32 */
    VEC_PUSH(&idat, 0x78);
    VEC_PUSH(&idat, 0x01);
    pos = 0;
    do {
        size_t n = raw.n - pos;
        bool final;
        if (n > 65535) n = 65535;
        final = pos + n == raw.n;
        VEC_PUSH(&idat, final ? 1 : 0);
        VEC_PUSH(&idat, (uint8_t)(n & 0xFF));
        VEC_PUSH(&idat, (uint8_t)(n >> 8));
        VEC_PUSH(&idat, (uint8_t)(~n & 0xFF));
        VEC_PUSH(&idat, (uint8_t)((~n >> 8) & 0xFF));
        if (n) bv_put(&idat, raw.v + pos, n);
        pos += n;
    } while (pos < raw.n);
    bv_be32(&idat, pl_dat_adler32(raw.v, raw.n));

    bv_put(&out, sig, 8);
    png_chunk(&out, "IHDR", ihdr.v, ihdr.n);
    png_chunk(&out, "IDAT", idat.v, idat.n);
    png_chunk(&out, "IEND", NULL, 0);
    res = util_xmalloc(out.n);
    memcpy(res, out.v, out.n);
    *out_len = out.n;
    VEC_FREE(&out);
    VEC_FREE(&raw);
    VEC_FREE(&idat);
    VEC_FREE(&ihdr);
    return res;
}

/* ---- scaling ---- */

void pl_image_free(PlImage *img)
{
    free(img->rgba);
    img->rgba = NULL;
}

static void image_copy(int64_t width, int64_t height, const uint8_t *rgba, double ox, double oy, PlImage *out)
{
    size_t n = 0;
    if (width > 0 && height > 0 && !rgba_size(width, height, &n)) util_die("image_copy: image too large");
    out->width = width;
    out->height = height;
    out->rgba = util_xmalloc(n ? n : 1);
    if (n) memcpy(out->rgba, rgba, n);
    out->origin_x = ox;
    out->origin_y = oy;
}

void pl_dat_scale_rgba_nearest(int64_t width, int64_t height, const uint8_t *rgba, double origin_x, double origin_y, double scale_x,
                               double scale_y, PlImage *out)
{
    int64_t new_w, new_h;
    size_t row_stride, out_stride, bytes;
    int64_t *src_xs;
    if (width <= 0 || height <= 0 || (fabs(scale_x - 1.0) < 1e-6 && fabs(scale_y - 1.0) < 1e-6)) {
        image_copy(width, height, rgba, origin_x, origin_y, out);
        return;
    }
    if (!rgba_size(width, height, &bytes) || !scaled_size(width, height, scale_x, scale_y, &new_w, &new_h, &bytes))
        util_die("scale_rgba_nearest: invalid or oversized image");
    out->width = new_w;
    out->height = new_h;
    out->rgba = util_xcalloc(bytes, 1);
    row_stride = (size_t)width * 4;
    out_stride = (size_t)new_w * 4;
    src_xs = util_xmalloc((size_t)new_w * sizeof *src_xs);
    for (int64_t nx = 0; nx < new_w; nx++) {
        int64_t sx = (int64_t)((double)(nx * width) / (double)new_w);
        if (sx > width - 1) sx = width - 1;
        src_xs[nx] = sx * 4;
    }
    for (int64_t ny = 0; ny < new_h; ny++) {
        int64_t sy = (int64_t)((double)(ny * height) / (double)new_h);
        size_t src_row_base, dst_row_base;
        if (sy > height - 1) sy = height - 1;
        src_row_base = (size_t)sy * row_stride;
        dst_row_base = (size_t)ny * out_stride;
        for (int64_t nx = 0; nx < new_w; nx++) memcpy(out->rgba + dst_row_base + (size_t)nx * 4, rgba + src_row_base + (size_t)src_xs[nx], 4);
    }
    free(src_xs);
    out->origin_x = origin_x * scale_x;
    out->origin_y = origin_y * scale_y;
}

/* ---- forms ---- */

/* The ef_line lambdas of the Python. */
static int64_t ef_zangief(int64_t c) { return c + 8; }
static int64_t ef_sonson(int64_t c) { return c + 6; }
static int64_t ef_sakura(int64_t c) { return c + 20; }
static int64_t ef_jin(int64_t c) { return c * 6; }

/* PL_ZANGIEF: armor_flag (Mecha Zangief), EF + (pl_color + 8) * 16. PL_SONSON: armor_flag (the giant of En'Ou), EF +
 * (pl_color + 6) * 16. PL_SAKURA: obj_flag (dark form), EF + (pl_color + 20) * 16. PL_JIN: burning_flag (Saotome
 * Shine), EF + pl_color * 6 * 16. */
const PlCharForms pl_dat_form_palettes[PL_DAT_N_FORM_PALETTES] = {
    {0x01, 1, 2, {"Zangief", "Mecha Zangief"}, {ef_zangief}},
    {0x14, 1, 2, {"SonSon", "Giant SonSon"}, {ef_sonson}},
    {0x22, 1, 2, {"Sakura", "Dark Sakura"}, {ef_sakura}},
    {0x37, 1, 2, {"Jin", "Burning Jin"}, {ef_jin}},
};

const PlCharForms *pl_dat_char_forms(int64_t char_id)
{
    for (size_t i = 0; i < PL_DAT_N_FORM_PALETTES; i++)
        if (pl_dat_form_palettes[i].char_id == char_id) return &pl_dat_form_palettes[i];
    return NULL;
}

const char *const *pl_dat_form_labels(int64_t char_id, int *n)
{
    const PlCharForms *cf = pl_dat_char_forms(char_id);
    if (!cf) {
        if (n) *n = 0;
        return NULL;
    }
    if (n) *n = cf->n_labels;
    return cf->labels;
}

/* ---- the archive ---- */

typedef struct PlCellSlot {
    bool done;
    int w, h;
    uint8_t *idx;
} PlCellSlot;

static const PlPalLine zero_line; /* 16 x (0, 0, 0, 0) */

/* The part that starts at offsets[i]: it ends at the smallest later offset above its start (or the end of the file). */
static PlSlice slice_part(const uint8_t *raw, size_t n, const uint32_t *offsets, int i)
{
    PlSlice s = {NULL, 0};
    size_t start = offsets[i], end = n;
    if (start == 0 || start >= n) return s;
    for (int j = i + 1; j < 16; j++)
        if (offsets[j] > start && offsets[j] < end) end = offsets[j];
    s.ptr = raw + start;
    s.len = end - start;
    return s;
}

static void set_err(char *err, size_t err_size, const char *fmt, ...) UTIL_PRINTF(3, 4);
static void set_err(char *err, size_t err_size, const char *fmt, ...)
{
    va_list ap;
    if (!err || !err_size) return;
    va_start(ap, fmt);
    vsnprintf(err, err_size, fmt, ap);
    va_end(ap);
}

/* The last component of a path, split at / or \ . */
static const char *path_name(const char *path)
{
    const char *name = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\') name = p + 1;
    return name;
}

static int upper_ascii(int c)
{
    return (c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c;
}

/* re.fullmatch(r"PL([0-9A-F]{2})_DAT\.BIN", path.name, re.IGNORECASE): twelve characters, the letters
 * ASCII and caseless, the two group characters hexadecimal digits of either case. */
bool pl_dat_parse_name(const char *name, int *char_id)
{
    static const char tail[] = "_DAT.BIN";
    int v = 0;
    if (strlen(name) != 12) return false;
    if (upper_ascii(name[0]) != 'P' || upper_ascii(name[1]) != 'L') return false;
    for (int i = 2; i < 4; i++) {
        int c = upper_ascii(name[i]), d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return false;
        v = v * 16 + d;
    }
    for (int i = 0; i < 8; i++)
        if (upper_ascii(name[4 + i]) != tail[i]) return false;
    if (char_id) *char_id = v;
    return true;
}

bool pl_dat_open(PlDatArchive *a, const char *path, char *err, size_t err_size)
{
    size_t n_words;
    memset(a, 0, sizeof *a);
    a->path = util_xstrdup(path);
    a->has_char_id = pl_dat_parse_name(path_name(path), &a->char_id);
    a->raw = util_read_bytes(path, &a->raw_len);
    if (!a->raw) {
        set_err(err, err_size, "cannot read %s", path);
        free(a->path);
        memset(a, 0, sizeof *a);
        return false;
    }
    if (a->raw_len < 64) {
        set_err(err, err_size, "%s is too small (%zu bytes)", path, a->raw_len);
        free(a->raw);
        free(a->path);
        memset(a, 0, sizeof *a);
        return false;
    }
    for (int i = 0; i < 16; i++) a->offsets[i] = rd_u32(a->raw + 4 * i);
    for (int i = 0; i < 16; i++) a->parts[i] = slice_part(a->raw, a->raw_len, a->offsets, i);
    a->cell_adrs = a->parts[0];
    a->spr_adrs = a->parts[1];
    a->col_adrs = a->parts[2];

    /* _parse_palettes: lines of 16 colours, colour 0 of each transparent */
    n_words = a->col_adrs.len / 2;
    a->n_palettes = (n_words + 15) / 16;
    a->palettes = util_xcalloc(a->n_palettes ? a->n_palettes : 1, sizeof *a->palettes);
    for (size_t base = 0, line = 0; base < n_words; base += 16, line++) {
        for (size_t idx = 0; idx < 16; idx++) {
            PlRgba rgba = {0, 0, 0, 0};
            if (base + idx < n_words) rgba = pl_dat_argb4444_to_rgba(rd_u16(a->col_adrs.ptr + 2 * (base + idx)));
            if (idx == 0) {
                rgba.r = rgba.g = rgba.b = rgba.a = 0;
            }
            a->palettes[line].c[idx] = rgba;
        }
    }
    return true;
}

void pl_dat_cell_cache_free(PlDatArchive *a)
{
    for (size_t i = 0; i < a->n_cell_cache; i++) free(a->cell_cache[i].idx);
    free(a->cell_cache);
    a->cell_cache = NULL;
    a->n_cell_cache = 0;
}

void pl_dat_close(PlDatArchive *a)
{
    for (size_t i = 0; i < a->n_cell_cache; i++) free(a->cell_cache[i].idx);
    free(a->cell_cache);
    free(a->palettes);
    free(a->raw);
    free(a->path);
    memset(a, 0, sizeof *a);
}

int64_t pl_dat_cell_count(const PlDatArchive *a)
{
    if (a->cell_adrs.len < 4) return 0;
    uint32_t end = rd_u32(a->cell_adrs.ptr);
    return end <= a->cell_adrs.len ? end / 4 : 0;
}

int64_t pl_dat_spr_count(const PlDatArchive *a)
{
    if (a->spr_adrs.len < 4) return 0;
    uint32_t end = rd_u32(a->spr_adrs.ptr);
    return end <= a->spr_adrs.len ? end / 4 : 0;
}

PlCell pl_dat_decode_cell(PlDatArchive *a, int64_t cell_no)
{
    PlCell none = {0, 0, NULL};
    PlCell res;
    int64_t max_cells = pl_dat_cell_count(a);
    size_t co;
    const uint8_t *hdr;
    int w_draw, h_draw, cw, ch;
    uint8_t *raw, *out;
    const int32_t *tcol, *trow;
    PlCellSlot *slot;
    if (cell_no >= 0 && (uint64_t)cell_no < a->n_cell_cache && a->cell_cache[cell_no].done) {
        slot = &a->cell_cache[cell_no];
        res.w = slot->w;
        res.h = slot->h;
        res.idx = slot->idx;
        return res;
    }
    if (cell_no < 0 || cell_no >= max_cells) return none;
    if ((uint64_t)cell_no * 4 + 4 > a->cell_adrs.len) util_die("decode_cell: struct.error, cell %lld is past the cell table", (long long)cell_no);
    co = rd_u32(a->cell_adrs.ptr + (size_t)cell_no * 4);
    if (co > a->cell_adrs.len || a->cell_adrs.len - co < 4) return none;
    hdr = a->cell_adrs.ptr + co;
    w_draw = hdr[0] * 8;
    h_draw = hdr[1] * 8;
    cw = hdr[2] * 8;
    ch = hdr[3] * 8;
    if (cw == 0 || ch == 0 || w_draw == 0 || h_draw == 0) return none;
    raw = pl_dat_lz_unpack(a->cell_adrs.ptr, a->cell_adrs.len, co + 4, ((size_t)cw * (size_t)ch) >> 1);
    pl_dat_twiddle_axes(cw, ch, &tcol, &trow);
    out = util_xcalloc((size_t)w_draw * (size_t)h_draw, 1);
    for (int dy = 0; dy < h_draw; dy++) {
        int tex_y = ch - 1 - dy;
        int r;
        size_t row_ofs;
        if (tex_y < 0 || tex_y >= ch) continue;
        r = trow[tex_y];
        row_ofs = (size_t)dy * (size_t)w_draw;
        for (int dx = 0; dx < w_draw; dx++) {
            int k;
            if (dx >= cw) continue;
            k = tcol[dx] + r;
            if ((size_t)(k >> 1) >= (((size_t)cw * (size_t)ch) >> 1)) {
                free(raw);
                free(out);
                util_die("decode_cell: IndexError, twiddle offset %d is past the cell data", k);
            }
            out[row_ofs + (size_t)dx] = (uint8_t)((raw[k >> 1] >> ((k & 1) * 4)) & 0x0F);
        }
    }
    free(raw);
    if (a->n_cell_cache == 0) {
        a->cell_cache = util_xcalloc((size_t)max_cells, sizeof *a->cell_cache);
        a->n_cell_cache = (size_t)max_cells;
    }
    slot = &a->cell_cache[cell_no];
    slot->done = true;
    slot->w = w_draw;
    slot->h = h_draw;
    slot->idx = out;
    res.w = w_draw;
    res.h = h_draw;
    res.idx = out;
    return res;
}

const PlPalLine *pl_dat_form_palette_line(const PlDatArchive *a, int64_t form, int64_t color_idx)
{
    const PlCharForms *cf = a->has_char_id ? pl_dat_char_forms(a->char_id) : NULL;
    int64_t color = util_py_mod(color_idx, 6);
    int64_t idx;
    if (cf == NULL || form == 0 || form >= cf->n_labels) {
        idx = color * 8;
    } else {
        if (form < 0) util_die("form_palette_line: IndexError, form %lld", (long long)form);
        idx = 48 + 8 * (int64_t)cf->col_cnt + cf->ef_line[form - 1](color);
    }
    if (idx >= 0 && idx < (int64_t)a->n_palettes) return &a->palettes[idx];
    return a->n_palettes ? &a->palettes[0] : &zero_line;
}

const PlPalLine *pl_dat_palette_line(const PlDatArchive *a, int64_t attr, int64_t color_idx, bool spr_flag, int64_t form)
{
    int64_t bank = (attr & 0x03FF) >> 4;
    int64_t idx;
    if (form && spr_flag && bank == 0) return pl_dat_form_palette_line(a, form, color_idx);
    if (spr_flag && bank < 8) {
        idx = util_py_mod(color_idx, 6) * 8 + bank;
    } else if (bank >= 8) {
        /* effect palettes start after the 6 character costumes (6 * 8 = 48 lines) */
        idx = 48 + (bank - 8);
        if (idx >= (int64_t)a->n_palettes) idx = bank;
    } else {
        idx = bank;
    }
    if (idx >= 0 && idx < (int64_t)a->n_palettes) return &a->palettes[idx];
    return a->n_palettes ? &a->palettes[0] : &zero_line;
}

typedef struct {
    int64_t x0, y0;
    int w, h;
    const uint8_t *idx;
    bool flip_h, flip_v;
    unsigned attr;
} Placed;

/* The cells of one sprite, placed on a canvas whose top-left corner is (min_x, min_y) in the sprite's own coordinates. */
typedef struct {
    VEC(Placed) cells;
    int64_t min_x, min_y, width, height;
} PlacedSet;

/* collect_placed: the first half of render_sprite, shared with the indexed render. False for Python's None. */
static bool collect_placed(PlDatArchive *a, int64_t spr_no, PlacedSet *ps)
{
    int64_t real_no, max_spr;
    size_t so, bytes;
    unsigned cnt;
    int64_t ox = 0, oy = 0;
    VEC(Placed) placed = {0};
    int64_t min_x = 1000000000, min_y = 1000000000, max_x = -1000000000, max_y = -1000000000;
    int64_t width, height;
    memset(ps, 0, sizeof *ps);
    if (spr_no < 0) return false;
    real_no = spr_no & 0x7FFF;
    max_spr = pl_dat_spr_count(a);
    if (real_no >= max_spr) return false;
    if ((uint64_t)real_no * 4 + 4 > a->spr_adrs.len) util_die("render_sprite: struct.error, sprite %lld is past the sprite table", (long long)real_no);
    so = rd_u32(a->spr_adrs.ptr + (size_t)real_no * 4);
    if (so > a->spr_adrs.len || a->spr_adrs.len - so < 2) return false;
    cnt = rd_u16(a->spr_adrs.ptr + so);
    if (cnt == 0 || cnt > 512) return false;

    for (unsigned j = 0; j < cnt && j < (a->spr_adrs.len - so - 2) / 8; j++) {
        size_t rec_ofs = so + 2 + (size_t)j * 8;
        const uint8_t *rec;
        int px, py;
        unsigned attr, cno;
        PlCell cell;
        Placed p;
        rec = a->spr_adrs.ptr + rec_ofs;
        px = (int16_t)rd_u16(rec);
        py = (int16_t)rd_u16(rec + 2);
        attr = rd_u16(rec + 4);
        cno = rd_u16(rec + 6);
        ox -= px;
        oy -= py;
        cell = pl_dat_decode_cell(a, cno);
        if (cell.w <= 0 || cell.h <= 0) continue;
        p.x0 = ox;
        p.y0 = oy;
        p.w = cell.w;
        p.h = cell.h;
        p.idx = cell.idx;
        p.flip_h = (attr & 0x8000) != 0;
        p.flip_v = (attr & 0x4000) != 0;
        p.attr = attr;
        VEC_PUSH(&placed, p);
        if (ox < min_x) min_x = ox;
        if (oy < min_y) min_y = oy;
        if (ox + cell.w > max_x) max_x = ox + cell.w;
        if (oy + cell.h > max_y) max_y = oy + cell.h;
    }
    if (placed.n == 0) {
        VEC_FREE(&placed);
        return false;
    }
    width = max_x - min_x;
    height = max_y - min_y;
    if (!rgba_size(width, height, &bytes) || !bytes) {
        VEC_FREE(&placed);
        return false;
    }
    ps->cells.v = placed.v;
    ps->cells.n = placed.n;
    ps->cells.cap = placed.cap;
    ps->min_x = min_x;
    ps->min_y = min_y;
    ps->width = width;
    ps->height = height;
    return true;
}

bool pl_dat_render_sprite_indexed(PlDatArchive *a, int64_t spr_no, PlIndexed *out)
{
    PlacedSet ps;
    uint32_t *buf;
    if (!collect_placed(a, spr_no, &ps)) return false;
    buf = util_xcalloc((size_t)ps.width * (size_t)ps.height, sizeof *buf);
    for (size_t i = 0; i < ps.cells.n; i++) {
        const Placed *p = &ps.cells.v[i];
        uint32_t bank = (p->attr & 0x3FF) >> 4;
        for (int dy = 0; dy < p->h; dy++) {
            int sy = p->flip_v ? (p->h - 1 - dy) : dy;
            size_t src_row = (size_t)sy * (size_t)p->w;
            size_t dst_row = (size_t)((p->y0 - ps.min_y) + dy) * (size_t)ps.width;
            for (int dx = 0; dx < p->w; dx++) {
                int sx = p->flip_h ? (p->w - 1 - dx) : dx;
                unsigned cidx = p->idx[src_row + (size_t)sx];
                if (cidx == 0) continue;
                /* The first part of the list wins an overlap, as in the game: sprite_put (src/sprite.c) draws every part at one z with
                 * spr_attr 0x400 or 0x1400, depth RD_GREATER (ports/port/nl/nl_sprite.c), so a later part fails the test. */
                if (buf[dst_row + (size_t)((p->x0 - ps.min_x) + dx)]) continue;
                buf[dst_row + (size_t)((p->x0 - ps.min_x) + dx)] = (bank << 4) | cidx;
            }
        }
    }
    VEC_FREE(&ps.cells);
    out->width = ps.width;
    out->height = ps.height;
    out->code = buf;
    out->origin_x = (double)(-ps.min_x);
    out->origin_y = (double)(-ps.min_y);
    return true;
}

void pl_indexed_free(PlIndexed *img)
{
    free(img->code);
    memset(img, 0, sizeof *img);
}

bool pl_dat_render_sprite(PlDatArchive *a, int64_t spr_no, int64_t color_idx, bool flip_h, const int64_t *spr_prm, int64_t form,
                          PlImage *out)
{
    PlacedSet ps;
    size_t bytes;
    int64_t width, height, min_x, min_y;
    uint8_t *buf;
    double origin_x, origin_y;
    PlImage cur;
    if (!collect_placed(a, spr_no, &ps)) return false;
    width = ps.width;
    height = ps.height;
    min_x = ps.min_x;
    min_y = ps.min_y;
    if (!rgba_size(width, height, &bytes)) util_die("render_sprite: image too large");
    buf = util_xcalloc(bytes, 1);
    for (size_t i = 0; i < ps.cells.n; i++) {
        const Placed *p = &ps.cells.v[i];
        const PlPalLine *pal = pl_dat_palette_line(a, p->attr, color_idx, true, form);
        for (int dy = 0; dy < p->h; dy++) {
            int sy = p->flip_v ? (p->h - 1 - dy) : dy;
            size_t src_row = (size_t)sy * (size_t)p->w;
            int64_t dst_y = (p->y0 - min_y) + dy;
            size_t dst_row = (size_t)dst_y * (size_t)width;
            for (int dx = 0; dx < p->w; dx++) {
                int sx = p->flip_h ? (p->w - 1 - dx) : dx;
                unsigned cidx = p->idx[src_row + (size_t)sx];
                PlRgba c;
                size_t d4;
                if (cidx == 0) continue;
                c = pal->c[cidx];
                if (c.a == 0) continue;
                d4 = (dst_row + (size_t)((p->x0 - min_x) + dx)) * 4;
                /* the first part wins an overlap (see pl_dat_render_sprite_indexed) */
                if (buf[d4 + 3]) continue;
                buf[d4] = c.r;
                buf[d4 + 1] = c.g;
                buf[d4 + 2] = c.b;
                buf[d4 + 3] = c.a;
            }
        }
    }
    VEC_FREE(&ps.cells);

    origin_x = (double)(-min_x);
    origin_y = (double)(-min_y);
    cur.width = width;
    cur.height = height;
    cur.rgba = buf;
    cur.origin_x = origin_x;
    cur.origin_y = origin_y;

    /* SPR_PRM zoom and flip, if present */
    if (spr_prm != NULL) {
        int64_t zm_x = spr_prm[0], zm_y = spr_prm[1], prm_flip = spr_prm[5];
        double sx, sy;
        if (prm_flip & 1) flip_h = !flip_h;
        sx = zm_x > 0 ? ((double)zm_x / 1000.0) : 1.0;
        sy = zm_y > 0 ? ((double)zm_y / 1000.0) : 1.0;
        if (sx != 1.0 || sy != 1.0) {
            PlImage scaled;
            int64_t nw, nh;
            if (!scaled_size(cur.width, cur.height, sx, sy, &nw, &nh, &bytes)) {
                pl_image_free(&cur);
                return false;
            }
            pl_dat_scale_rgba_nearest(cur.width, cur.height, cur.rgba, cur.origin_x, cur.origin_y, sx, sy, &scaled);
            pl_image_free(&cur);
            cur = scaled;
        }
    }

    if (flip_h) {
        uint8_t *mirrored = util_xcalloc((size_t)cur.width * (size_t)cur.height * 4, 1);
        size_t row_stride = (size_t)cur.width * 4;
        for (int64_t y = 0; y < cur.height; y++) {
            size_t rb = (size_t)y * row_stride;
            for (int64_t x = 0; x < cur.width; x++) {
                int64_t mx = cur.width - 1 - x;
                memcpy(mirrored + rb + (size_t)mx * 4, cur.rgba + rb + (size_t)x * 4, 4);
            }
        }
        free(cur.rgba);
        cur.rgba = mirrored;
        cur.origin_x = (double)cur.width - cur.origin_x;
    }
    *out = cur;
    return true;
}

/* ---- patch_pl_dat ---- */

/* Path.with_suffix(".BIN.tmp"): the last suffix of the name, a dot that is neither first nor last, is replaced. */
static char *tmp_path_for(const char *target)
{
    const char *name = path_name(target);
    size_t name_len = strlen(name);
    const char *dot = strrchr(name, '.');
    size_t keep = name_len;
    StrBuf sb;
    if (dot && dot > name && (size_t)(dot - name) < name_len - 1) keep = (size_t)(dot - name);
    sb_init(&sb);
    sb_putn(&sb, target, (size_t)(name - target) + keep);
    sb_puts(&sb, ".BIN.tmp");
    return sb_take(&sb);
}

uint8_t *pl_dat_assemble(const PlSlice parts[16], size_t *out_len, char *err, size_t err_size)
{
    size_t padded_len[16] = {0};
    uint32_t out_offsets[16] = {0};
    uint8_t *result;
    size_t cursor;
    /* Every part is padded to 32 bytes as it is written (pad32 is idempotent, so this is what the Python's
     * new_parts padding of parts 5 to 13 followed by the loop's pad32 gives). Parts 4, 14 and 15 are NULL (0)
     * unless non-empty. */
    cursor = 0x40;
    for (int i = 0; i < 16; i++) {
        if ((i == 4 || i >= 14) && parts[i].len == 0) {
            out_offsets[i] = 0;
            continue;
        }
        /* Validate every part and the total before allocating or reading any
         * replacement bytes. The format stores 32-bit offsets. */
        if ((parts[i].len && !parts[i].ptr) || parts[i].len > UINT32_MAX - 31u) {
            set_err(err, err_size, "DAT part %d has an invalid size", i);
            return NULL;
        }
        uint64_t padded = ((uint64_t)parts[i].len + 31u) & ~UINT64_C(31);
        if (padded > UINT32_MAX - cursor || padded > SIZE_MAX - cursor) {
            set_err(err, err_size, "DAT reconstruction exceeds the offset range at part %d", i);
            return NULL;
        }
        out_offsets[i] = (uint32_t)cursor;
        padded_len[i] = (size_t)padded;
        cursor += padded_len[i];
    }
    result = util_xcalloc(cursor, 1);
    for (int i = 0; i < 16; i++) {
        uint8_t le[4] = {(uint8_t)out_offsets[i], (uint8_t)(out_offsets[i] >> 8), (uint8_t)(out_offsets[i] >> 16),
                         (uint8_t)(out_offsets[i] >> 24)};
        memcpy(result + 4 * i, le, 4);
    }
    for (int i = 0; i < 16; i++) {
        if (parts[i].len) memcpy(result + out_offsets[i], parts[i].ptr, parts[i].len);
    }
    *out_len = cursor;
    return result;
}

int64_t pl_dat_patch_pl_dat(const char *bin_path, PlSlice part5, PlSlice part6, PlSlice part7, PlSlice part8, const char *out_path,
                           char *err, size_t err_size)
{
    size_t n;
    unsigned char *raw = util_read_bytes(bin_path, &n);
    uint32_t offsets[16];
    PlSlice given[16];
    uint8_t *result;
    size_t cursor;
    const char *target = out_path ? out_path : bin_path;
    char *tmp;
    if (!raw) {
        set_err(err, err_size, "cannot read %s", bin_path);
        return -1;
    }
    if (n < 64) {
        set_err(err, err_size, "%s is too small (%zu bytes) for the 16 header offsets", bin_path, n);
        free(raw);
        return -1;
    }
    /* A damaged header is not an empty part. Refuse rather than silently
     * dropping data that this patch was not asked to change. Zero offsets,
     * repeated boundaries and empty parts at EOF are legal. */
    uint32_t previous = 64;
    for (int i = 0; i < 16; i++) {
        offsets[i] = rd_u32(raw + 4 * i);
        if (!offsets[i]) continue;
        if (offsets[i] < previous || offsets[i] > n) {
            set_err(err, err_size, "%s has an invalid DAT part offset at index %d", bin_path, i);
            free(raw);
            return -1;
        }
        previous = offsets[i];
    }
    for (int i = 0; i < 16; i++) given[i] = slice_part(raw, n, offsets, i);
    given[5] = part5;
    given[6] = part6;
    given[7] = part7;
    given[8] = part8;

    result = pl_dat_assemble(given, &cursor, err, err_size);
    free(raw);
    if (!result) return -1;

    tmp = tmp_path_for(target);
    if (!util_write_bytes(tmp, result, cursor)) {
        set_err(err, err_size, "cannot write %s", tmp);
        free(tmp);
        free(result);
        return -1;
    }
    if (!MoveFileExA(tmp, target, MOVEFILE_REPLACE_EXISTING)) {
        set_err(err, err_size, "cannot replace %s with %s (error %lu)", target, tmp, (unsigned long)GetLastError());
        free(tmp);
        free(result);
        return -1;
    }
    free(tmp);
    {
        free(result);
        return (int64_t)cursor;
    }
}
