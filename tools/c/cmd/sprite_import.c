/* sprite_import: adds sprites made from existing ones (a polygon of a sprite turned around a pivot, as sprite_export
 * --rotate-poly shows it) to a PLxx_DAT.BIN, as new cells and new sprite entries appended to parts 0 and 1.
 *
 *   sprite_import --dat IN --out OUT --recipe FILE [--verify] [--colors A,B,C]
 *
 * The recipe is a text file (see data/sprites/char_03.txt for the format). The tool first drops every cell and sprite
 * past base_cells and base_sprites (what an earlier run appended), so running it on its own output gives the same file.
 * Existing cell and sprite numbers never change (their offsets move, the tables grow); parts 2 to 15 are copied as they are.
 * The new sprite i of the recipe is sprite base_sprites + i. A turned sprite is made from the indexed image (palette bank
 * and colour index per pixel), so it follows every costume colour; its cells are squares of 8, 16 and 32 dots, one tile
 * each (lib/pl_spr_pack.c).
 *
 * --verify reads OUT back and checks (it exits with status 1 when any of it fails): the new sprites render, at each of
 * the --colors (default 0,2,5), as the RGBA rotation of the source sprite of the input file does, compared from the
 * sprite origin outwards (a pixel outside either image is transparent), with the count of differing pixels printed per
 * sprite; every old sprite renders as before at colour 0; parts 2 to 15 are the input's; the old cells and sprites are
 * the input's; every new cell passes the shape rules of sprite_tex_set; the file is under the size limit.
 * An error prints one line to stderr and exits with status 1; a bad command line exits with status 2. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pl_dat.h"
#include "pl_spr_pack.h"
#include "pl_spr_rot.h"
#include "util.h"

/* the buffer of the game for a character file is 0x145000 bytes (include/load.h PL_SPR_SET_BUFF) */
enum { MAX_FILE_SIZE = 0x140000 };

static const char *const USAGE = "usage: sprite_import --dat IN --out OUT --recipe FILE [--verify] [--colors A,B,C]\n";

static _Noreturn void usage_error(const char *msg)
{
    fputs(USAGE, stderr);
    fprintf(stderr, "sprite_import: error: %s\n", msg);
    exit(2);
}

static _Noreturn void fail(const char *fmt, ...) UTIL_PRINTF(1, 2);
static _Noreturn void fail(const char *fmt, ...)
{
    va_list ap;
    fputs("sprite_import: error: ", stderr);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(1);
}

static uint32_t rd_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static void wr_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* ---- the recipe ---- */

typedef struct {
    int source;
    double angle;
    PlRotMode mode;
    PlPt pivot;
    PlPt *poly;
    int npoly;
    char *poly_text; /* for printing */
} Item;

typedef struct {
    long base_sprites, base_cells;
    VEC(Item) items;
} Recipe;

static bool parse_pt(const char *s, PlPt *p, const char **end_out)
{
    char *end;
    p->x = strtod(s, &end);
    if (end == s || *end != ',') return false;
    s = end + 1;
    p->y = strtod(s, &end);
    if (end == s) return false;
    *end_out = end;
    return true;
}

static int parse_poly(const char *s, PlPt **out)
{
    int n = 0;
    PlPt *v = NULL;
    for (;;) {
        PlPt p;
        const char *end;
        if (!parse_pt(s, &p, &end)) return -1;
        v = util_xrealloc(v, (size_t)(n + 1) * sizeof *v);
        v[n++] = p;
        if (*end == ';') {
            s = end + 1;
            continue;
        }
        if (*end != '\0') return -1;
        break;
    }
    if (n < 3) return -1;
    *out = v;
    return n;
}

static Recipe load_recipe(const char *path)
{
    Recipe r = {-1, -1, {0}};
    char *text = util_read_text(path);
    StrList lines;
    if (!text) fail("cannot read %s", path);
    lines = util_py_splitlines(text, false);
    for (size_t li = 0; li < lines.n; li++) {
        char *line = util_py_strip(lines.v[li]);
        StrList f;
        if (!line[0] || line[0] == '#') {
            free(line);
            continue;
        }
        f = util_py_split_ws(line);
        if (!strcmp(f.v[0], "base_sprites") || !strcmp(f.v[0], "base_cells")) {
            char *end;
            long v;
            if (f.n != 2) fail("%s:%zu: %s needs one number", path, li + 1, f.v[0]);
            v = strtol(f.v[1], &end, 10);
            if (*end || v < 1) fail("%s:%zu: bad number %s", path, li + 1, f.v[1]);
            if (f.v[0][5] == 's') r.base_sprites = v;
            else r.base_cells = v;
        } else if (!strcmp(f.v[0], "sprite")) {
            Item it;
            char *end;
            const char *pe;
            if (f.n != 6) fail("%s:%zu: sprite needs: source angle mode pivot polygon", path, li + 1);
            it.source = (int)strtol(f.v[1], &end, 10);
            if (*end || it.source < 0) fail("%s:%zu: bad source sprite %s", path, li + 1, f.v[1]);
            it.angle = strtod(f.v[2], &end);
            if (*end) fail("%s:%zu: bad angle %s", path, li + 1, f.v[2]);
            if (!strcmp(f.v[3], "rotsprite")) it.mode = PL_ROT_ROTSPRITE;
            else if (!strcmp(f.v[3], "nearest")) it.mode = PL_ROT_NEAREST;
            else fail("%s:%zu: mode is nearest or rotsprite, not %s", path, li + 1, f.v[3]);
            if (!parse_pt(f.v[4], &it.pivot, &pe) || *pe) fail("%s:%zu: bad pivot %s", path, li + 1, f.v[4]);
            it.npoly = parse_poly(f.v[5], &it.poly);
            if (it.npoly < 0) fail("%s:%zu: bad polygon %s", path, li + 1, f.v[5]);
            it.poly_text = util_xstrdup(f.v[5]);
            VEC_PUSH(&r.items, it);
        } else {
            fail("%s:%zu: unknown line \"%s\"", path, li + 1, f.v[0]);
        }
        strlist_free(&f);
        free(line);
    }
    strlist_free(&lines);
    free(text);
    if (r.base_sprites < 0 || r.base_cells < 0) fail("%s: base_sprites and base_cells are required", path);
    if (!r.items.n) fail("%s: no sprite line", path);
    return r;
}

/* ---- parts 0 and 1 ---- */

typedef struct {
    uint8_t *v;
    size_t n;
} Bytes;

typedef struct {
    Bytes *v; /* the new items (cells or sprite entries) */
    size_t n;
} ItemList;

/* The part with everything past `base` entries dropped and `add` appended: the table of base + add.n offsets, the data
 * of the first base entries (the old part from the end of its table up to the first dropped entry, or its end), the
 * new items. Offsets of the old entries move by the growth of the table. */
static Bytes rebuild_part(PlSlice old, long base, const ItemList *add, bool even_only, const char *what)
{
    long old_count = old.len >= 4 ? (long)(rd_u32(old.ptr) / 4) : 0;
    size_t blob_start, blob_end, new_table, total, pos;
    Bytes out;
    if (old_count < base) fail("the input has %ld %s, fewer than the recipe's base %ld", old_count, what, base);
    blob_start = (size_t)old_count * 4;
    blob_end = old_count > base ? rd_u32(old.ptr + (size_t)base * 4) : old.len;
    if (blob_end < blob_start || blob_end > old.len) fail("the %s table of the input is damaged", what);
    if (even_only && ((blob_end - blob_start) & 1)) fail("the %s data of the input has an odd length", what);
    new_table = ((size_t)base + add->n) * 4;
    total = new_table + (blob_end - blob_start);
    for (size_t i = 0; i < add->n; i++) total += add->v[i].n;
    out.v = util_xcalloc(total, 1);
    out.n = total;
    for (long i = 0; i < base; i++) {
        uint32_t o = rd_u32(old.ptr + (size_t)i * 4);
        if (o < blob_start || o > blob_end) fail("%s %ld of the input points outside its data", what, i);
        wr_u32(out.v + (size_t)i * 4, (uint32_t)(o - blob_start + new_table));
    }
    memcpy(out.v + new_table, old.ptr + blob_start, blob_end - blob_start);
    pos = new_table + (blob_end - blob_start);
    for (size_t i = 0; i < add->n; i++) {
        wr_u32(out.v + ((size_t)base + i) * 4, (uint32_t)pos);
        memcpy(out.v + pos, add->v[i].v, add->v[i].n);
        pos += add->v[i].n;
    }
    return out;
}

/* the tiles of a sprite entry as sprite_tex_set counts them (every record), or -1 when a cell is refused */
static int sprite_tiles(PlDatArchive *a, int spr)
{
    const uint8_t *e = a->spr_adrs.ptr + rd_u32(a->spr_adrs.ptr + (size_t)spr * 4);
    int cnt = rd_u16(e), total = 0;
    for (int j = 0; j < cnt; j++) {
        const uint8_t *r = e + 2 + 8 * j;
        unsigned no = rd_u16(r + 6);
        const uint8_t *h = a->cell_adrs.ptr + rd_u32(a->cell_adrs.ptr + (size_t)no * 4);
        int t = pl_spr_cell_tiles(h[2], h[3]);
        if (!t) return -1;
        total += t;
    }
    return total;
}

/* ---- the verification ---- */

static int g_failures;

static void check(bool ok, const char *fmt, ...) UTIL_PRINTF(2, 3);
static void check(bool ok, const char *fmt, ...)
{
    va_list ap;
    if (ok) return;
    g_failures++;
    fputs("FAIL: ", stdout);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    fputc('\n', stdout);
}

/* The RGBA rotation of a source sprite, the way sprite_export --rotate-poly draws it: the render_sprite image through
 * the lib's rotation on its RGBA words. */
static PlRotResult rotate_rgba(const PlImage *im, const Item *it, char *err, int err_size)
{
    PlRotResult r = {0};
    size_t n = (size_t)im->width * (size_t)im->height;
    uint32_t *px = util_xmalloc(n * 4 + 4);
    memcpy(px, im->rgba, n * 4);
    if (!pl_spr_rotate_part(px, (int)im->width, (int)im->height, 0xff000000u, it->poly, it->npoly, it->pivot, it->angle, it->mode, &r,
                            err, err_size))
        r.p = NULL;
    free(px);
    return r;
}

/* the number of pixels in which the render `im` (origin ox, oy) and the expected picture `want` (origin wx, wy) differ,
 * both read from the sprite origin outwards, a pixel outside an image being transparent */
static int64_t compare_from_origin(const PlImage *im, const uint32_t *want, int ww, int wh, double wx, double wy)
{
    int64_t differing = 0;
    int ox = (int)im->origin_x, oy = (int)im->origin_y, wox = (int)wx, woy = (int)wy;
    int u0 = -(ox > wox ? ox : wox), v0 = -(oy > woy ? oy : woy);
    int u1 = (int)im->width - ox > ww - wox ? (int)im->width - ox : ww - wox;
    int v1 = (int)im->height - oy > wh - woy ? (int)im->height - oy : wh - woy;
    for (int v = v0; v < v1; v++)
        for (int u = u0; u < u1; u++) {
            uint32_t a = 0, b = 0;
            int ix = u + ox, iy = v + oy, wx2 = u + wox, wy2 = v + woy;
            if (ix >= 0 && iy >= 0 && ix < im->width && iy < im->height) memcpy(&a, im->rgba + ((size_t)iy * (size_t)im->width + (size_t)ix) * 4, 4);
            if (wx2 >= 0 && wy2 >= 0 && wx2 < ww && wy2 < wh) b = want[(size_t)wy2 * (size_t)ww + (size_t)wx2];
            if ((a & 0xff000000u) == 0) a = 0;
            if ((b & 0xff000000u) == 0) b = 0;
            if (a != b) differing++;
        }
    return differing;
}

static void verify(const char *in_path, const char *out_path, const Recipe *rc, const int *colors, int ncolors)
{
    PlDatArchive a, b;
    char err[256];
    size_t out_len = 0;
    unsigned char *out_bytes;
    if (!pl_dat_open(&a, in_path, err, sizeof err)) fail("%s", err);
    if (!pl_dat_open(&b, out_path, err, sizeof err)) fail("%s", err);
    out_bytes = util_read_bytes(out_path, &out_len);
    printf("verify:\n");

    /* the new sprites against the rotation of the source sprites */
    for (size_t i = 0; i < rc->items.n; i++) {
        const Item *it = &rc->items.v[i];
        int spr = (int)rc->base_sprites + (int)i;
        printf("  sprite %d (from %d, %g deg):", spr, it->source, it->angle);
        for (int ci = 0; ci < ncolors; ci++) {
            PlImage src, got;
            PlRotResult want;
            char rerr[160];
            if (!pl_dat_render_sprite(&a, it->source, colors[ci], false, NULL, 0, &src)) fail("verify: source sprite %d has no image", it->source);
            want = rotate_rgba(&src, it, rerr, sizeof rerr);
            if (!want.p) fail("verify: %s", rerr);
            if (!pl_dat_render_sprite(&b, spr, colors[ci], false, NULL, 0, &got)) {
                check(false, "sprite %d has no image in the output", spr);
                printf(" color %d no image", colors[ci]);
            } else {
                int64_t d = compare_from_origin(&got, want.p, want.width, want.height, src.origin_x + want.shift_x, src.origin_y + want.shift_y);
                check(d == 0, "sprite %d color %d: %lld pixels differ", spr, colors[ci], (long long)d);
                printf(" color %d: %lld differ (%lldx%lld, expected %dx%d)", colors[ci], (long long)d, (long long)got.width,
                       (long long)got.height, want.width, want.height);
                pl_image_free(&got);
            }
            pl_spr_rot_free(&want);
            pl_image_free(&src);
        }
        printf("\n");
    }

    /* the old sprites and cells */
    {
        int64_t n_old = rc->base_sprites, same = 0, bad = 0;
        for (int64_t s = 0; s < n_old; s++) {
            PlImage x, y;
            bool hx = pl_dat_render_sprite(&a, s, 0, false, NULL, 0, &x), hy = pl_dat_render_sprite(&b, s, 0, false, NULL, 0, &y);
            bool eq = hx == hy;
            if (eq && hx) {
                eq = x.width == y.width && x.height == y.height && x.origin_x == y.origin_x && x.origin_y == y.origin_y &&
                     !memcmp(x.rgba, y.rgba, (size_t)x.width * (size_t)x.height * 4);
            }
            if (hx) pl_image_free(&x);
            if (hy) pl_image_free(&y);
            if (eq) same++;
            else bad++;
        }
        check(bad == 0, "%lld old sprites render differently", (long long)bad);
        printf("  old sprites 0-%lld at colour 0: %lld identical, %lld different\n", (long long)n_old - 1, (long long)same, (long long)bad);
        check(pl_dat_spr_count(&b) == rc->base_sprites + (long)rc->items.n, "sprite count %lld", (long long)pl_dat_spr_count(&b));
        check(pl_dat_cell_count(&b) >= rc->base_cells, "cell count %lld below the base", (long long)pl_dat_cell_count(&b));
    }
    {
        int parts_same = 1;
        for (int i = 2; i < 16; i++)
            if (a.parts[i].len != b.parts[i].len || (a.parts[i].len && memcmp(a.parts[i].ptr, b.parts[i].ptr, a.parts[i].len))) {
                parts_same = 0;
                check(false, "part %d differs", i);
            }
        printf("  parts 2-15 byte-identical: %s\n", parts_same ? "yes" : "NO");
    }
    {
        /* the old cells' bytes: each old cell's header and data are the input's */
        int64_t bad = 0;
        for (long c = 0; c < rc->base_cells; c++) {
            uint32_t oa = rd_u32(a.cell_adrs.ptr + (size_t)c * 4), ob = rd_u32(b.cell_adrs.ptr + (size_t)c * 4);
            PlCell ca = pl_dat_decode_cell(&a, c), cb = pl_dat_decode_cell(&b, c);
            (void)oa;
            (void)ob;
            if (ca.w != cb.w || ca.h != cb.h || (ca.idx && memcmp(ca.idx, cb.idx, (size_t)ca.w * (size_t)ca.h))) bad++;
        }
        check(bad == 0, "%lld old cells decode differently", (long long)bad);
        printf("  old cells 0-%ld decode identically: %s\n", rc->base_cells - 1, bad ? "NO" : "yes");
    }
    {
        /* every new cell's shape, by the rules of sprite_tex_set */
        int64_t n = pl_dat_cell_count(&b), bad = 0;
        int64_t tiles_over = 0;
        for (int64_t c = rc->base_cells; c < n; c++) {
            const uint8_t *h = b.cell_adrs.ptr + rd_u32(b.cell_adrs.ptr + (size_t)c * 4);
            if (!pl_spr_cell_tiles(h[2], h[3])) bad++;
        }
        for (size_t i = 0; i < rc->items.n; i++)
            if (sprite_tiles(&b, (int)rc->base_sprites + (int)i) < 0 || sprite_tiles(&b, (int)rc->base_sprites + (int)i) > 0x180) tiles_over++;
        check(bad == 0, "%lld new cells have a shape sprite_tex_set refuses", (long long)bad);
        check(tiles_over == 0, "%lld new sprites need more than 0x180 tiles", (long long)tiles_over);
        printf("  new cells %lld-%lld: %lld refused by the shape rules; sprites over 0x180 tiles: %lld\n", (long long)rc->base_cells,
               (long long)n - 1, (long long)bad, (long long)tiles_over);
    }
    check(out_len < MAX_FILE_SIZE, "the output is %zu bytes, over the limit %d", out_len, MAX_FILE_SIZE);
    printf("  output size %zu bytes (limit %d, the game's buffer 0x145000)\n", out_len, MAX_FILE_SIZE);
    free(out_bytes);
    pl_dat_close(&a);
    pl_dat_close(&b);
    printf("verify: %s\n", g_failures ? "FAILED" : "all checks passed");
}

/* ---- main ---- */

int main(int argc, char **argv)
{
    const char *in_path = NULL, *out_path = NULL, *recipe_path = NULL;
    int colors[16] = {0, 2, 5}, ncolors = 3;
    bool do_verify = false;
    PlDatArchive a;
    char err[256];
    Recipe rc;
    ItemList cells = {0}, sprites = {0};
    VEC(Bytes) cell_v = {0}, spr_v = {0};
    size_t total_cell_bytes = 0;
    long next_cell;
    Bytes new0, new1;
    PlSlice parts[16];
    size_t out_len = 0;
    uint8_t *out_bytes;
    size_t in_size = 0;

    for (int i = 1; i < argc; i++) {
        const char *o = argv[i];
        if (!strcmp(o, "-h") || !strcmp(o, "--help")) {
            fputs(USAGE, stdout);
            return 0;
        }
        if (!strcmp(o, "--verify")) {
            do_verify = true;
            continue;
        }
        if (i + 1 >= argc) usage_error("an option needs a value");
        if (!strcmp(o, "--dat")) in_path = argv[++i];
        else if (!strcmp(o, "--out")) out_path = argv[++i];
        else if (!strcmp(o, "--recipe")) recipe_path = argv[++i];
        else if (!strcmp(o, "--colors")) {
            char *p = argv[++i];
            ncolors = 0;
            while (*p) {
                char *end;
                long v = strtol(p, &end, 10);
                if (end == p || ncolors >= 16) usage_error("bad --colors");
                colors[ncolors++] = (int)v;
                p = *end == ',' ? end + 1 : end;
                if (end == p && *end) usage_error("bad --colors");
            }
            if (!ncolors) usage_error("--colors is empty");
        } else {
            usage_error("unknown option");
        }
    }
    if (!in_path || !out_path || !recipe_path) usage_error("--dat, --out and --recipe are required");

    rc = load_recipe(recipe_path);
    if (!pl_dat_open(&a, in_path, err, sizeof err)) fail("%s", err);
    {
        unsigned char *tmp = util_read_bytes(in_path, &in_size);
        free(tmp);
    }
    if (pl_dat_spr_count(&a) < rc.base_sprites || pl_dat_cell_count(&a) < rc.base_cells)
        fail("the input has %lld sprites and %lld cells, fewer than the recipe's base %ld and %ld", (long long)pl_dat_spr_count(&a),
             (long long)pl_dat_cell_count(&a), rc.base_sprites, rc.base_cells);

    next_cell = rc.base_cells;
    printf("sprite_import: %zu new sprites after sprite %ld, new cells after cell %ld\n", rc.items.n, rc.base_sprites - 1, rc.base_cells - 1);
    printf("  new  src  size     origin    cells tiles (src tiles)  packed bytes\n");
    for (size_t i = 0; i < rc.items.n; i++) {
        const Item *it = &rc.items.v[i];
        PlIndexed ix;
        PlRotResult rot;
        PlCellSet cs;
        char rerr[160];
        size_t elen, cbytes = 0;
        int src_tiles, ox, oy;
        uint8_t *entry;
        if (it->source >= rc.base_sprites) fail("source sprite %d is not an original sprite (base %ld)", it->source, rc.base_sprites);
        if (!pl_dat_render_sprite_indexed(&a, it->source, &ix)) fail("source sprite %d has no image", it->source);
        if (!pl_spr_rotate_part(ix.code, (int)ix.width, (int)ix.height, 0xffffffffu, it->poly, it->npoly, it->pivot, it->angle, it->mode, &rot, rerr,
                                (int)sizeof rerr))
            fail("sprite %d: %s", it->source, rerr);
        ox = (int)ix.origin_x + rot.shift_x;
        oy = (int)ix.origin_y + rot.shift_y;
        pl_spr_cut_cells(rot.p, rot.width, rot.height, &cs);
        if (!cs.n) fail("sprite %d: the turned image has no pixel", it->source);
        entry = pl_spr_sprite_entry(&cs, (int)next_cell, ox, oy, &elen);
        {
            Bytes e = {entry, elen};
            VEC_PUSH(&spr_v, e);
        }
        for (size_t c = 0; c < cs.n; c++) {
            Bytes cb = {cs.v[c].data, cs.v[c].len};
            VEC_PUSH(&cell_v, cb);
            cs.v[c].data = NULL; /* now owned by cell_v */
            cbytes += cb.n;
        }
        src_tiles = sprite_tiles(&a, it->source);
        printf("  %-4ld %-4d %3dx%-4d %3d,%-4d %-5zu %-5zu (%d)          %zu\n", rc.base_sprites + (long)i, it->source, rot.width,
               rot.height, ox, oy, cs.n, cs.tiles, src_tiles, cbytes);
        total_cell_bytes += cbytes;
        next_cell += (long)cs.n;
        pl_spr_cells_free(&cs);
        pl_spr_rot_free(&rot);
        pl_indexed_free(&ix);
    }
    cells.v = cell_v.v;
    cells.n = cell_v.n;
    sprites.v = spr_v.v;
    sprites.n = spr_v.n;
    new0 = rebuild_part(a.cell_adrs, rc.base_cells, &cells, false, "cells");
    new1 = rebuild_part(a.spr_adrs, rc.base_sprites, &sprites, true, "sprites");
    for (int i = 0; i < 16; i++) parts[i] = a.parts[i];
    parts[0].ptr = new0.v;
    parts[0].len = new0.n;
    parts[1].ptr = new1.v;
    parts[1].len = new1.n;
    out_bytes = pl_dat_assemble(parts, &out_len, err, sizeof err);
    if (!out_bytes) fail("%s", err);
    if (out_len > MAX_FILE_SIZE) fail("the new file would be %zu bytes, over the limit %d", out_len, MAX_FILE_SIZE);
    {
        char *dir = util_xstrdup(out_path), *cut = NULL;
        for (char *p = dir; *p; p++)
            if (*p == '/' || *p == '\\') cut = p;
        if (cut) {
            *cut = '\0';
            if (!util_mkdirs(dir)) fail("cannot create %s", dir);
        }
        free(dir);
    }
    if (!util_write_bytes(out_path, out_bytes, out_len)) fail("cannot write %s", out_path);
    printf("  %zu new cells, %zu cell bytes; file %zu -> %zu bytes (part 0 %zu -> %zu, part 1 %zu -> %zu)\n", cells.n, total_cell_bytes, in_size,
           out_len, a.parts[0].len, new0.n, a.parts[1].len, new1.n);
    free(out_bytes);
    free(new0.v);
    free(new1.v);
    pl_dat_close(&a);
    if (do_verify) {
        verify(in_path, out_path, &rc, colors, ncolors);
        return g_failures ? 1 : 0;
    }
    return 0;
}
