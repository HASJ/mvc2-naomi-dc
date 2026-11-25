/* The pldat dump: pldat/PLXX.txt for each PL??_DAT.BIN in <root>/ports/build-dist/disc (XX in upper-case hex),
 * restricted to the ids of --chars when given. Plain text, \n line ends, one item per line.
 *
 * The sample step K comes from the environment variable MVC2_DUMP_SAMPLE (default 4): cells and sprites are
 * decoded for every K-th number. reader_dump has no option for it. Byte buffers print as their length and
 * their FNV-1a 64 (16 hex digits), doubles as %.6f, a colour as rrggbbaa in hex and a palette line as its 16
 * colours separated by blanks.
 *
 *   # pldat dump of PLXX_DAT.BIN, sample step K
 *   size <file size>
 *   char_id <2 hex digits>
 *   offsets <16 decimal header offsets>
 *   part <n> <length> <fnv>                      n = 0..15
 *   cell_count <n>
 *   spr_count <n>
 *   palettes <n>
 *   pal <n> <16 colours>                         every palette line
 *   cell <no> <w> <h> <length> <fnv>             no = -1, 0, K, 2K, ... and cell_count (decode_cell)
 *   spr <no> color=<c> flip=<0|1> prm=<->|<8 values separated by commas> form=<f> <w> <h> <fnv> <origin_x> <origin_y>
 *   spr <no> ... none                            the same head and "none" where render_sprite gives None
 *                                                no = -1, 0, K, ..., spr_count and 0x8000; for each no:
 *                                                (color 0, no flip, no prm, form 0), (color 3, flip,
 *                                                (1500, 800, 0, 0, 0, 1, 0, 0), form 0), (color 5, no flip,
 *                                                (700, 1000, 0, 0, 0, 0, 0, 0), form 0) and, for a character in
 *                                                FORM_PALETTES, color 2 with each form 0..labels
 *   formpal <form> <color> <16 colours>          form_palette_line, form 0..max(labels, 1), color 0..5
 *   palline <attr> 7 <flag 0|1> <form> <16 colours>
 *                                                _palette_line for banks 0..19 (attr = bank << 4), spr_flag 1 and
 *                                                0, form 0 and 1, color 7
 *   patch <length> <fnv of the file>             patch_pl_dat with parts 5 to 8 of the archive, written to
 *                                                <out>/../tmp/PLXX_patched_c.BIN (handoff/out gives handoff/tmp)
 *   patch_grow <length> <fnv of the file>        the same with 16 bytes (i * 7 + 3 & 255) appended to part 6,
 *                                                written to PLXX_grown_c.BIN
 *
 * The Python side is handoff/py/reader_dump_pldat.py (it writes the *_py.BIN files). */
#include "dump.h"

#include <stdio.h>
#include <string.h>

#include "pl_dat.h"
#include "pyfloat.h"
#include "util.h"

static void put_line_hex(StrBuf *o, const PlPalLine *line)
{
    for (int i = 0; i < 16; i++) sb_printf(o, "%s%02x%02x%02x%02x", i ? " " : "", line->c[i].r, line->c[i].g, line->c[i].b, line->c[i].a);
}

static void put_fnv(StrBuf *o, const void *data, size_t len)
{
    sb_printf(o, "%016llx", (unsigned long long)util_fnv1a64(data, len));
}

static void dump_spr(StrBuf *o, PlDatArchive *arc, int64_t no, int64_t color, bool flip, const int64_t *prm, int64_t form)
{
    PlImage img;
    sb_printf(o, "spr %lld color=%lld flip=%d prm=", (long long)no, (long long)color, flip ? 1 : 0);
    if (!prm) {
        sb_puts(o, "-");
    } else {
        for (int i = 0; i < 8; i++) sb_printf(o, "%s%lld", i ? "," : "", (long long)prm[i]);
    }
    sb_printf(o, " form=%lld", (long long)form);
    if (!pl_dat_render_sprite(arc, no, color, flip, prm, form, &img)) {
        sb_puts(o, " none\n");
        return;
    }
    sb_printf(o, " %lld %lld ", (long long)img.width, (long long)img.height);
    put_fnv(o, img.rgba, (size_t)(img.width * img.height * 4));
    sb_putc(o, ' ');
    pyfloat_percent_sb(o, img.origin_x, "%.6f");
    sb_putc(o, ' ');
    pyfloat_percent_sb(o, img.origin_y, "%.6f");
    sb_putc(o, '\n');
    pl_image_free(&img);
}

static bool wanted(const char *chars, int id)
{
    StrList l;
    bool ok = false;
    if (!chars) return true;
    l = util_py_split(chars, ",");
    for (size_t i = 0; i < l.n; i++) {
        int64_t v;
        if (util_py_int(l.v[i], 16, &v) && v == id) ok = true;
    }
    strlist_free(&l);
    return ok;
}

/* the directory of out_dir plus "tmp": handoff/out gives handoff/tmp */
static char *tmp_dir_of(const char *out_dir)
{
    char *d = util_xstrdup(out_dir);
    size_t n = strlen(d);
    char *cut, *res;
    while (n > 0 && (d[n - 1] == '/' || d[n - 1] == '\\')) d[--n] = '\0';
    cut = strrchr(d, '/');
    if (strrchr(d, '\\') > cut) cut = strrchr(d, '\\');
    if (cut) {
        *cut = '\0';
        res = util_path_join(d, "tmp");
    } else res = util_xstrdup("tmp");
    free(d);
    return res;
}

static int dump_one(const DumpOpts *opts, const char *path, int64_t k, const char *out_dir, const char *tmp_dir)
{
    PlDatArchive arc;
    char err[256];
    StrBuf o;
    int cid;
    int64_t cc, sc;
    const PlCharForms *cf;
    int nlabels = 0;
    char *name, *file;
    int rc = 0;
    static const int64_t PRM1[8] = {1500, 800, 0, 0, 0, 1, 0, 0};
    static const int64_t PRM2[8] = {700, 1000, 0, 0, 0, 0, 0, 0};
    (void)opts;
    if (!pl_dat_open(&arc, path, err, sizeof err)) {
        fprintf(stderr, "pldat: %s\n", err);
        return 1;
    }
    if (!arc.has_char_id || !wanted(opts->chars, arc.char_id)) {
        pl_dat_close(&arc);
        return 0;
    }
    cid = arc.char_id;
    sb_init(&o);
    sb_printf(&o, "# pldat dump of PL%02X_DAT.BIN, sample step %lld\n", cid, (long long)k);
    sb_printf(&o, "size %zu\n", arc.raw_len);
    sb_printf(&o, "char_id %02x\n", cid);
    sb_puts(&o, "offsets");
    for (int i = 0; i < 16; i++) sb_printf(&o, " %lu", (unsigned long)arc.offsets[i]);
    sb_putc(&o, '\n');
    for (int i = 0; i < 16; i++) {
        sb_printf(&o, "part %d %zu ", i, arc.parts[i].len);
        put_fnv(&o, arc.parts[i].ptr, arc.parts[i].len);
        sb_putc(&o, '\n');
    }
    cc = pl_dat_cell_count(&arc);
    sc = pl_dat_spr_count(&arc);
    sb_printf(&o, "cell_count %lld\n", (long long)cc);
    sb_printf(&o, "spr_count %lld\n", (long long)sc);
    sb_printf(&o, "palettes %zu\n", arc.n_palettes);
    for (size_t n = 0; n < arc.n_palettes; n++) {
        sb_printf(&o, "pal %zu ", n);
        put_line_hex(&o, &arc.palettes[n]);
        sb_putc(&o, '\n');
    }
    {
        /* no = -1, 0, K, 2K, ... below cell_count, then cell_count */
        VEC(int64_t) nos = {0};
        VEC_PUSH(&nos, -1);
        for (int64_t no = 0; no < cc; no += k) VEC_PUSH(&nos, no);
        VEC_PUSH(&nos, cc);
        for (size_t i = 0; i < nos.n; i++) {
            PlCell c = pl_dat_decode_cell(&arc, nos.v[i]);
            sb_printf(&o, "cell %lld %d %d %zu ", (long long)nos.v[i], c.w, c.h, (size_t)(c.w * c.h));
            put_fnv(&o, c.idx, (size_t)(c.w * c.h));
            sb_putc(&o, '\n');
        }
        VEC_FREE(&nos);
    }
    cf = pl_dat_char_forms(cid);
    pl_dat_form_labels(cid, &nlabels);
    {
        /* no = -1, 0, K, 2K, ... below spr_count, then spr_count and 0x8000 */
        VEC(int64_t) nos = {0};
        VEC_PUSH(&nos, -1);
        for (int64_t no = 0; no < sc; no += k) VEC_PUSH(&nos, no);
        VEC_PUSH(&nos, sc);
        VEC_PUSH(&nos, 0x8000);
        for (size_t i = 0; i < nos.n; i++) {
            int64_t no = nos.v[i];
            dump_spr(&o, &arc, no, 0, false, NULL, 0);
            dump_spr(&o, &arc, no, 3, true, PRM1, 0);
            dump_spr(&o, &arc, no, 5, false, PRM2, 0);
            if (cf) {
                for (int form = 0; form <= nlabels; form++) dump_spr(&o, &arc, no, 2, false, NULL, form);
            }
        }
        VEC_FREE(&nos);
    }
    for (int form = 0; form <= (nlabels > 1 ? nlabels : 1); form++) {
        for (int color = 0; color < 6; color++) {
            sb_printf(&o, "formpal %d %d ", form, color);
            put_line_hex(&o, pl_dat_form_palette_line(&arc, form, color));
            sb_putc(&o, '\n');
        }
    }
    for (int bank = 0; bank < 20; bank++) {
        for (int flag = 1; flag >= 0; flag--) {
            for (int form = 0; form < 2; form++) {
                sb_printf(&o, "palline %d 7 %d %d ", bank << 4, flag, form);
                put_line_hex(&o, pl_dat_palette_line(&arc, bank << 4, 7, flag != 0, form));
                sb_putc(&o, '\n');
            }
        }
    }
    {
        static const char *const kinds[2][2] = {{"patch", "patched"}, {"patch_grow", "grown"}};
        for (int g = 0; g < 2; g++) {
            uint8_t grow[16];
            uint8_t *p6 = NULL;
            PlSlice part6 = arc.parts[6];
            char *bin, *outp;
            unsigned char *bytes;
            size_t blen;
            int64_t n;
            if (g) {
                for (int i = 0; i < 16; i++) grow[i] = (uint8_t)((i * 7 + 3) & 0xFF);
                p6 = util_xmalloc(part6.len + 16);
                if (part6.len) memcpy(p6, part6.ptr, part6.len);
                memcpy(p6 + part6.len, grow, 16);
                part6.ptr = p6;
                part6.len += 16;
            }
            {
                StrBuf nb;
                sb_init(&nb);
                sb_printf(&nb, "PL%02X_%s_c.BIN", cid, kinds[g][1]);
                bin = sb_take(&nb);
            }
            outp = util_path_join(tmp_dir, bin);
            n = pl_dat_patch_pl_dat(path, arc.parts[5], part6, arc.parts[7], arc.parts[8], outp, err, sizeof err);
            if (n < 0) {
                fprintf(stderr, "pldat: %s\n", err);
                rc = 1;
            } else {
                bytes = util_read_bytes(outp, &blen);
                sb_printf(&o, "%s %lld ", kinds[g][0], (long long)n);
                put_fnv(&o, bytes, bytes ? blen : 0);
                sb_putc(&o, '\n');
                free(bytes);
            }
            free(outp);
            free(bin);
            free(p6);
        }
    }
    {
        StrBuf nb;
        sb_init(&nb);
        sb_printf(&nb, "PL%02X.txt", cid);
        name = sb_take(&nb);
    }
    file = util_path_join(out_dir, name);
    if (!util_write_bytes(file, o.s, o.len)) {
        fprintf(stderr, "cannot write %s\n", file);
        rc = 1;
    }
    free(file);
    free(name);
    sb_free(&o);
    pl_dat_close(&arc);
    return rc;
}

int dump_pldat(const DumpOpts *opts)
{
    const char *env = getenv("MVC2_DUMP_SAMPLE");
    int64_t k = 4;
    char *disc = util_path_join(opts->root, "ports/build-dist/disc");
    char *out_dir = util_path_join(opts->out_dir, "pldat");
    char *tmp_dir = tmp_dir_of(opts->out_dir);
    StrList files;
    int rc = 0;
    if (env && !util_py_int(env, 10, &k)) util_die("MVC2_DUMP_SAMPLE is not an integer: %s", env);
    if (k < 1) util_die("MVC2_DUMP_SAMPLE must be at least 1");
    if (!util_mkdirs(out_dir)) util_die("cannot create %s", out_dir);
    if (!util_mkdirs(tmp_dir)) util_die("cannot create %s", tmp_dir);
    files = util_list_dir(disc, "PL??_DAT.BIN");
    for (size_t i = 0; i < files.n; i++) {
        char *path = util_path_join(disc, files.v[i]);
        rc |= dump_one(opts, path, k, out_dir, tmp_dir);
        free(path);
    }
    strlist_free(&files);
    free(tmp_dir);
    free(out_dir);
    free(disc);
    return rc;
}
