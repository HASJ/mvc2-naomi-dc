/* Tests of pl_spr_pack.c: the LZ packer, both through pl_dat_lz_unpack and through a copy of the game's lz_unpack
 * (src/pl_char.c), on synthetic buffers and on every cell of the disc's PL03_DAT.BIN (skipped when the file is absent). */
#include <stdio.h>
#include <string.h>

#include "pl_dat.h"
#include "pl_spr_pack.h"
#include "test.h"
#include "util.h"

void suite_pl_spr_pack(void);

/* src/pl_char.c lz_unpack, the same steps but for the types. */
static void game_lz_unpack(const uint8_t *src, int size, uint8_t *dst)
{
    uint8_t *end = dst + size;
    const uint8_t *p;
    int flag = 0, bit = 0;
    unsigned c;
    int n;
    do {
        if (!bit) {
            flag = *src++;
            bit = 0x80;
        }
        if (flag & bit) {
            c = *src++ & 0xff;
            n = (int)(c & 15);
            p = dst - (c >> 4) - 1;
            *dst++ = *p++;
            do {
                *dst++ = *p++;
            } while (n--);
        } else {
            *dst++ = *src++;
        }
        bit >>= 1;
    } while (dst < end);
}

/* packs, unpacks both ways and compares; returns the stream length */
static size_t round_trip(const uint8_t *data, size_t n)
{
    uint8_t *stream, *back, *game;
    size_t len = pl_spr_lz_pack(data, n, &stream);
    CHECK(stream != NULL);
    back = pl_dat_lz_unpack(stream, len, 0, n);
    CHECK_MEM_EQ(back, data, n);
    if (n) {
        /* 32 spare bytes in front (a copy never reaches them) and behind (a copy never writes there) */
        game = util_xcalloc(n + 64, 1);
        game_lz_unpack(stream, (int)n, game + 32);
        CHECK_MEM_EQ(game + 32, data, n);
        for (int i = 0; i < 32; i++) CHECK_INT_EQ(game[i], 0);
        for (int i = 0; i < 32; i++) CHECK_INT_EQ(game[32 + n + (size_t)i], 0);
        free(game);
    }
    free(back);
    free(stream);
    return len;
}

static void test_synthetic(void)
{
    static uint8_t buf[4096];
    uint32_t s = 12345;
    uint8_t *st;
    size_t len;

    CHECK_INT_EQ(pl_spr_lz_pack(buf, 0, &st), 0);
    free(st);
    buf[0] = 0x5a;
    CHECK_INT_EQ(round_trip(buf, 1), 2); /* a flag byte and the literal */

    memset(buf, 0x11, sizeof buf); /* a long run: one literal, then copies of 17 */
    CHECK(round_trip(buf, sizeof buf) < sizeof buf / 6);

    for (size_t i = 0; i < sizeof buf; i++) { /* random bytes */
        s = s * 1103515245u + 12345u;
        buf[i] = (uint8_t)(s >> 16);
    }
    round_trip(buf, sizeof buf);
    round_trip(buf, 7);
    round_trip(buf, 8);
    round_trip(buf, 9);

    /* a repeat at the largest distance (16): 16 distinct bytes, then the same 16 again */
    for (int i = 0; i < 16; i++) buf[i] = (uint8_t)(0x20 + i * 3);
    memcpy(buf + 16, buf, 16);
    round_trip(buf, 32);
    len = pl_spr_lz_pack(buf, 32, &st);
    CHECK_INT_EQ(len, 20); /* 3 flag bytes, 16 literals, 1 copy byte */
    CHECK_INT_EQ(st[19], (15 << 4) | 14); /* 16 bytes from 16 back */
    free(st);

    /* a repeat at the largest length (17), distance 1: one literal, then 17 copied */
    memset(buf, 0x77, 18);
    round_trip(buf, 18);
    len = pl_spr_lz_pack(buf, 18, &st);
    CHECK_INT_EQ(len, 3);
    CHECK_INT_EQ(st[2], 15);
    free(st);

    /* a copy that would pass the end is cut at the end */
    memset(buf, 0x33, 5);
    round_trip(buf, 5);
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void test_real_file(void)
{
    char *dir = util_path_join(test_root(), "ports/build-dist/disc");
    char *path = util_path_join(dir, "PL03_DAT.BIN");
    PlDatArchive a;
    char err[256];
    int64_t n_cells, done = 0;
    size_t orig_total = 0, packed_total = 0;
    if (!util_file_exists(path)) {
        printf("note: test_pl_spr_pack skipped the real file: no %s\n", path);
        free(path);
        free(dir);
        return;
    }
    CHECK(pl_dat_open(&a, path, err, sizeof err));
    n_cells = pl_dat_cell_count(&a);
    CHECK(n_cells > 1000);
    for (int64_t c = 0; c < n_cells; c++) {
        uint32_t co = rd32(a.cell_adrs.ptr + (size_t)c * 4);
        size_t cw, ch, size;
        uint8_t *raw;
        if (co > a.cell_adrs.len || a.cell_adrs.len - co < 4) continue;
        cw = (size_t)a.cell_adrs.ptr[co + 2] * 8;
        ch = (size_t)a.cell_adrs.ptr[co + 3] * 8;
        size = cw * ch / 2;
        if (!size) continue;
        raw = pl_dat_lz_unpack(a.cell_adrs.ptr, a.cell_adrs.len, co + 4, size);
        packed_total += round_trip(raw, size);
        orig_total += size;
        free(raw);
        done++;
    }
    printf("note: test_pl_spr_pack: %lld cells of PL03 round-tripped, %zu bytes unpacked, %zu bytes repacked (part 0 is %zu bytes)\n", (long long)done,
           orig_total, packed_total, a.cell_adrs.len);
    CHECK(done > 1000);
    pl_dat_close(&a);
    free(path);
    free(dir);
}

/* The codes of render_sprite_indexed, mapped through the palette, are render_sprite's colours. */
static void test_indexed_render(void)
{
    char *dir = util_path_join(test_root(), "ports/build-dist/disc");
    char *path = util_path_join(dir, "PL03_DAT.BIN");
    PlDatArchive a;
    char err[256];
    int64_t differing = 0, pixels = 0;
    if (!util_file_exists(path)) {
        printf("note: test_pl_spr_pack skipped the indexed render: no %s\n", path);
        free(path);
        free(dir);
        return;
    }
    CHECK(pl_dat_open(&a, path, err, sizeof err));
    for (int spr = 575; spr <= 581; spr++) {
        for (int color = 0; color < 2; color++) {
            PlImage im;
            PlIndexed ix;
            CHECK(pl_dat_render_sprite(&a, spr, color, false, NULL, 0, &im));
            CHECK(pl_dat_render_sprite_indexed(&a, spr, &ix));
            CHECK_INT_EQ(im.width, ix.width);
            CHECK_INT_EQ(im.height, ix.height);
            CHECK(im.origin_x == ix.origin_x && im.origin_y == ix.origin_y);
            if (im.width != ix.width || im.height != ix.height) continue;
            for (int64_t i = 0; i < im.width * im.height; i++) {
                PlRgba c = {0, 0, 0, 0};
                uint32_t code = ix.code[i];
                if (code) c = pl_dat_palette_line(&a, (int64_t)(code >> 4) << 4, color, true, 0)->c[code & 15];
                pixels++;
                if (memcmp(&c, im.rgba + (size_t)i * 4, 4) != 0) differing++;
            }
            pl_image_free(&im);
            pl_indexed_free(&ix);
        }
    }
    CHECK_INT_EQ(differing, 0);
    printf("note: test_pl_spr_pack: indexed render of sprites 575-581 at colours 0 and 1: %lld of %lld pixels differ\n",
           (long long)differing, (long long)pixels);
    pl_dat_close(&a);
    free(path);
    free(dir);
}

/* the shape rules accept the 8, 16 and 32 dot squares and refuse what sprite_tex_set cannot cut */
static void test_cell_shapes(void)
{
    CHECK_INT_EQ(pl_spr_cell_tiles(1, 1), 1);
    CHECK_INT_EQ(pl_spr_cell_tiles(2, 2), 1);
    CHECK_INT_EQ(pl_spr_cell_tiles(4, 4), 1);
    CHECK_INT_EQ(pl_spr_cell_tiles(8, 8), 4);   /* 64 x 64: 2 x 2 tiles of 32 */
    CHECK_INT_EQ(pl_spr_cell_tiles(2, 8), 4);   /* 16 x 64: 4 tiles of 16 */
    CHECK_INT_EQ(pl_spr_cell_tiles(8, 2), 4);   /* 64 x 16: 4 tiles of 16 */
    CHECK_INT_EQ(pl_spr_cell_tiles(1, 16), 16); /* 8 x 128: 16 tiles of 8 */
    CHECK_INT_EQ(pl_spr_cell_tiles(3, 3), 0);   /* 24 x 24: no tile size fits */
    CHECK_INT_EQ(pl_spr_cell_tiles(0, 4), 0);
    CHECK_INT_EQ(pl_spr_cell_tiles(4, 3), 0);
}

static void test_real_shapes(void)
{
    char *dir = util_path_join(test_root(), "ports/build-dist/disc");
    char *path = util_path_join(dir, "PL03_DAT.BIN");
    PlDatArchive a;
    char err[256];
    int64_t refused = 0;
    if (!util_file_exists(path)) {
        free(path);
        free(dir);
        return;
    }
    CHECK(pl_dat_open(&a, path, err, sizeof err));
    for (int64_t c = 0; c < pl_dat_cell_count(&a); c++) {
        const uint8_t *h = a.cell_adrs.ptr + rd32(a.cell_adrs.ptr + (size_t)c * 4);
        if (!pl_spr_cell_tiles(h[2], h[3])) refused++;
    }
    CHECK_INT_EQ(refused, 0); /* every cell of the real file has a shape the rules accept */
    pl_dat_close(&a);
    free(path);
    free(dir);
}

/* a random blobby image with two banks, cut into cells, written as a one-sprite archive and read back */
static void test_cut_cells(void)
{
    enum { W = 45, H = 37, OX = 7, OY = 5 };
    static uint32_t img[W * H];
    uint32_t s = 99;
    PlCellSet cs;
    uint8_t *part0, *part1, *entry, *file;
    size_t len0, len1, elen, flen = 0, pos;
    PlSlice parts[16] = {{0}};
    PlDatArchive a;
    PlIndexed ix;
    char err[256], *path;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            s = s * 1103515245u + 12345u;
            if (((x - 20) * (x - 20) + (y - 18) * (y - 18) < 300) || (x > 36 && y < 9 && (s >> 20) % 3 == 0))
                img[y * W + x] = (uint32_t)(((x > 30 ? 3 : 0) << 4) | (1 + (s >> 24) % 15));
        }
    pl_spr_cut_cells(img, W, H, &cs);
    CHECK(cs.n >= 3);
    CHECK_INT_EQ(cs.tiles, cs.n);
    for (size_t i = 0; i < cs.n; i++) CHECK_INT_EQ(pl_spr_cell_tiles(cs.v[i].size / 8, cs.v[i].size / 8), 1);

    /* part 0: the table and the cells; part 1: the table and the entry */
    len0 = 4 * cs.n;
    for (size_t i = 0; i < cs.n; i++) len0 += cs.v[i].len;
    part0 = util_xcalloc(len0, 1);
    pos = 4 * cs.n;
    for (size_t i = 0; i < cs.n; i++) {
        part0[4 * i] = (uint8_t)pos;
        part0[4 * i + 1] = (uint8_t)(pos >> 8);
        part0[4 * i + 2] = (uint8_t)(pos >> 16);
        memcpy(part0 + pos, cs.v[i].data, cs.v[i].len);
        pos += cs.v[i].len;
    }
    entry = pl_spr_sprite_entry(&cs, 0, OX, OY, &elen);
    len1 = 4 + elen;
    part1 = util_xcalloc(len1, 1);
    part1[0] = 4;
    memcpy(part1 + 4, entry, elen);
    parts[0].ptr = part0;
    parts[0].len = len0;
    parts[1].ptr = part1;
    parts[1].len = len1;
    file = pl_dat_assemble(parts, &flen, err, sizeof err);
    CHECK(file != NULL);
    CHECK_INT_EQ(flen % 32, 0);
    path = util_path_join(test_tmp(), "pl_spr_pack_cut.bin");
    CHECK(util_write_bytes(path, file, flen));
    CHECK(pl_dat_open(&a, path, err, sizeof err));
    CHECK_INT_EQ(pl_dat_cell_count(&a), (int64_t)cs.n);
    CHECK_INT_EQ(pl_dat_spr_count(&a), 1);
    CHECK(pl_dat_render_sprite_indexed(&a, 0, &ix));
    {
        int64_t bad = 0, seen = 0;
        /* every pixel of the image is where the sprite origin puts it, and the cells draw nothing else */
        for (int64_t ry = 0; ry < ix.height; ry++)
            for (int64_t rx = 0; rx < ix.width; rx++) {
                int x = (int)(rx - (int64_t)ix.origin_x) + OX, y = (int)(ry - (int64_t)ix.origin_y) + OY;
                uint32_t want = x >= 0 && y >= 0 && x < W && y < H ? img[y * W + x] : 0;
                if (ix.code[ry * ix.width + rx] != want) bad++;
                if (want) seen++;
            }
        CHECK_INT_EQ(bad, 0);
        CHECK(seen > 100);
        CHECK(ix.width >= W - 7 && ix.height >= H - 7);
    }
    pl_indexed_free(&ix);
    pl_dat_close(&a);
    pl_spr_cells_free(&cs);
    free(path);
    free(file);
    free(entry);
    free(part0);
    free(part1);
}

void suite_pl_spr_pack(void)
{
    test_synthetic();
    test_real_file();
    test_indexed_render();
    test_cell_shapes();
    test_real_shapes();
    test_cut_cells();
}
