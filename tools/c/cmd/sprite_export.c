/* sprite_export: renders sprites of a PLxx_DAT.BIN to PNG files, for looking at them and for trying a rotation of one
 * part of a sprite (the arm of a firing pose) around a pivot, without touching the archive.
 *
 *   sprite_export --dat FILE (--spr N[,N...|A-B] | --anim GROUP:ANIM) --out DIR [--color IDX] [--scale K] [--grid N]
 *                 [--rotate-poly "x,y;x,y;..." --pivot x,y --angle DEG [--rot-mode nearest|rotsprite|both]]
 *                 [--poly-preview]
 *
 * Per sprite it writes DIR/spr_<hex4>.png at 1x and, when K > 1, DIR/spr_<hex4>_x<K>.png. --grid N draws a thin line
 * every N source pixels on the scaled copy (which is then drawn over a grey background, with the coordinates written
 * along the top and the left edge and the sprite's origin marked), so coordinates can be read off. One line per sprite
 * is printed: number, width, height, origin (the anchor, in pixels from the image's top-left corner).
 *
 * --anim GROUP:ANIM (decimal) prints the rows of that animation of the character (the sprite, duration and attack of
 * each row, from the frame data of the same archive) and takes its sprites, in row order, instead of --spr. Morrigan's
 * Soul Fist is group 21 (Char_Special), anim = the strength (see the report of the run, not this comment).
 *
 * --rotate-poly: the pixels inside the polygon (source pixels of the 1x image) are cut out (they become transparent),
 * turned around --pivot by --angle (positive = counter-clockwise on screen: the arm goes up when she faces right) and
 * drawn back over the rest. The canvas grows to keep the pixels that leave it; the new size and the origin shift are
 * printed. No colour is ever blended: each output pixel is one of the source pixels' exact RGBA values.
 *   nearest   inverse-mapped nearest neighbour.
 *   rotsprite the cut part is scaled 8x by three Scale2x (EPX) passes, rotated by nearest neighbour, then point-sampled
 *             down by 8.
 * The result is DIR/spr_<hex4>_rot<angle>_<mode>.png (and its _x<K> copy). --poly-preview writes
 * DIR/spr_<hex4>_poly_x<K>.png: the scaled picture with the polygon and the pivot drawn on it, not rotated.
 * An error prints one line to stderr and exits with status 1; a bad command line exits with status 2. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame_data.h"
#include "pl_dat.h"
#include "util.h"

static const char *const USAGE =
    "usage: sprite_export --dat FILE (--spr N[,N...|A-B] | --anim GROUP:ANIM) --out DIR [--color IDX] [--scale K] [--grid N]\n"
    "                     [--rotate-poly \"x,y;x,y;...\" --pivot x,y --angle DEG [--rot-mode nearest|rotsprite|both]]\n"
    "                     [--poly-preview]\n";

static _Noreturn void usage_error(const char *fmt, const char *arg)
{
    fputs(USAGE, stderr);
    fputs("sprite_export: error: ", stderr);
    fprintf(stderr, fmt, arg);
    fputc('\n', stderr);
    exit(2);
}

typedef struct {
    int w, h;
    uint8_t *p; /* w * h * 4 */
} Img;

typedef struct {
    double x, y;
} Pt;

static Img img_new(int w, int h)
{
    Img im;
    im.w = w;
    im.h = h;
    im.p = util_xcalloc((size_t)w * (size_t)h * 4, 1);
    return im;
}

static void img_free(Img *im)
{
    free(im->p);
    im->p = NULL;
}

static uint8_t *px_at(const Img *im, int x, int y)
{
    return im->p + ((size_t)y * (size_t)im->w + (size_t)x) * 4;
}

static bool px_eq(const uint8_t *a, const uint8_t *b)
{
    return memcmp(a, b, 4) == 0;
}

static void write_png(const char *dir, const char *name, const Img *im)
{
    size_t n;
    uint8_t *png = pl_dat_rgba_to_png_bytes(im->w, im->h, im->p, &n);
    char *path = util_path_join(dir, name);
    if (!util_write_bytes(path, png, n)) util_die("cannot write %s", path);
    free(path);
    free(png);
}

/* ---- scaling, drawing ---- */

static Img scale_nearest(const Img *im, int k)
{
    PlImage s;
    Img o;
    pl_dat_scale_rgba_nearest(im->w, im->h, im->p, 0, 0, k, k, &s);
    o.w = (int)s.width;
    o.h = (int)s.height;
    o.p = s.rgba;
    return o;
}

static void put_over(Img *im, int x, int y, const uint8_t col[3], int alpha /* 0..255 */)
{
    uint8_t *p;
    if (x < 0 || y < 0 || x >= im->w || y >= im->h) return;
    p = px_at(im, x, y);
    for (int c = 0; c < 3; c++) p[c] = (uint8_t)((p[c] * (255 - alpha) + col[c] * alpha + 127) / 255);
}

/* Fills the transparent pixels with a grey, so a drawn overlay shows on a viewer's transparent background. */
static void flatten_on_grey(Img *im)
{
    for (int i = 0; i < im->w * im->h; i++) {
        uint8_t *p = im->p + (size_t)i * 4;
        if (p[3] == 0) {
            p[0] = p[1] = p[2] = 190;
            p[3] = 255;
        }
    }
}

static void draw_line(Img *im, double x0, double y0, double x1, double y1, const uint8_t col[3])
{
    double dx = x1 - x0, dy = y1 - y0;
    int steps = (int)(fmax(fabs(dx), fabs(dy)) + 1);
    for (int i = 0; i <= steps; i++) {
        double t = (double)i / steps;
        put_over(im, (int)floor(x0 + dx * t), (int)floor(y0 + dy * t), col, 255);
    }
}

static const char *const DIGITS[10] = {"111101101101111", "010110010010111", "111001111100111", "111001111001111", "101101111001001",
                                       "111100111001111", "111100111101111", "111001001001001", "111101111101111", "111101111001111"};

static void draw_number(Img *im, int x, int y, int v, int scale)
{
    static const uint8_t black[3] = {0, 0, 0}, white[3] = {255, 255, 255};
    char buf[16];
    int n = snprintf(buf, sizeof buf, "%d", v);
    /* a white backing, then black digits */
    for (int by = -1; by <= 5 * scale; by++)
        for (int bx = -1; bx <= n * 4 * scale; bx++) put_over(im, x + bx, y + by, white, 255);
    for (int i = 0; i < n; i++) {
        int d = buf[i] == '-' ? -1 : buf[i] - '0';
        for (int r = 0; r < 5; r++)
            for (int c = 0; c < 3; c++) {
                bool on = d < 0 ? r == 2 : DIGITS[d][r * 3 + c] == '1';
                if (!on) continue;
                for (int sy = 0; sy < scale; sy++)
                    for (int sx = 0; sx < scale; sx++) put_over(im, x + (i * 4 + c) * scale + sx, y + r * scale + sy, black, 255);
            }
    }
}

static void draw_cross(Img *im, double x, double y, int r, const uint8_t col[3])
{
    draw_line(im, x - r, y, x + r, y, col);
    draw_line(im, x, y - r, x, y + r, col);
}

/* The grid on a copy scaled by k of a source image: a line every n source pixels, numbered in source pixels. */
static void draw_grid(Img *sc, int k, int n, double origin_x, double origin_y)
{
    static const uint8_t blue[3] = {0, 70, 255}, orange[3] = {255, 120, 0};
    int stride = 1;
    int spacing = n * k;
    int maxdigits = 3;
    while (stride * spacing < maxdigits * 4 * 2 + 4) stride++;
    for (int sx = 0; sx * k <= sc->w; sx += n) {
        bool major = (sx / n) % 4 == 0;
        for (int y = 0; y < sc->h; y++) put_over(sc, sx * k, y, blue, major ? 200 : 90);
    }
    for (int sy = 0; sy * k <= sc->h; sy += n) {
        bool major = (sy / n) % 4 == 0;
        for (int x = 0; x < sc->w; x++) put_over(sc, x, sy * k, blue, major ? 200 : 90);
    }
    for (int sx = 0, i = 0; sx * k < sc->w; sx += n, i++)
        if (i % stride == 0) draw_number(sc, sx * k + 2, 2, sx, 2);
    for (int sy = n, i = 1; sy * k < sc->h; sy += n, i++)
        if (i % stride == 0) draw_number(sc, 2, sy * k + 2, sy, 2);
    draw_cross(sc, origin_x * k, origin_y * k, 8, orange);
}

/* ---- the rotation ---- */

static bool point_in_poly(const Pt *v, int n, double x, double y)
{
    bool in = false;
    for (int i = 0, j = n - 1; i < n; j = i++)
        if ((v[i].y > y) != (v[j].y > y) && x < (v[j].x - v[i].x) * (y - v[i].y) / (v[j].y - v[i].y) + v[i].x) in = !in;
    return in;
}

/* One Scale2x / EPX pass; neighbours outside the image are transparent; a neighbour is taken only when the EPX rule
 * says so, comparing whole RGBA values. */
static Img epx(const Img *s)
{
    static const uint8_t zero[4] = {0, 0, 0, 0};
    Img d = img_new(s->w * 2, s->h * 2);
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++) {
            const uint8_t *P = px_at(s, x, y);
            const uint8_t *A = y > 0 ? px_at(s, x, y - 1) : zero;
            const uint8_t *B = x + 1 < s->w ? px_at(s, x + 1, y) : zero;
            const uint8_t *C = x > 0 ? px_at(s, x - 1, y) : zero;
            const uint8_t *D = y + 1 < s->h ? px_at(s, x, y + 1) : zero;
            const uint8_t *o[4] = {P, P, P, P};
            if (px_eq(C, A) && !px_eq(C, D) && !px_eq(A, B)) o[0] = A;
            if (px_eq(A, B) && !px_eq(A, C) && !px_eq(B, D)) o[1] = B;
            if (px_eq(D, C) && !px_eq(D, B) && !px_eq(C, A)) o[2] = C;
            if (px_eq(B, D) && !px_eq(B, A) && !px_eq(D, C)) o[3] = D;
            for (int i = 0; i < 4; i++) memcpy(px_at(&d, x * 2 + (i & 1), y * 2 + (i >> 1)), o[i], 4);
        }
    return d;
}

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

/* The distinct RGBA values of the visible pixels. */
static int count_colors(const Img *im)
{
    size_t n = 0;
    uint32_t *v = util_xmalloc((size_t)im->w * (size_t)im->h * 4 + 4);
    int distinct = 0;
    for (int i = 0; i < im->w * im->h; i++)
        if (im->p[(size_t)i * 4 + 3]) memcpy(&v[n++], im->p + (size_t)i * 4, 4);
    qsort(v, n, 4, cmp_u32);
    for (size_t i = 0; i < n; i++)
        if (i == 0 || v[i] != v[i - 1]) distinct++;
    free(v);
    return distinct;
}

typedef struct {
    Img img;
    int shift_x, shift_y; /* how far the old top-left moved right/down in the new canvas */
} RotResult;

/* Cuts the polygon out of src, turns it around the pivot (source pixels) by ang_deg (counter-clockwise on screen) and
 * draws it over the rest. mode 0 nearest, 1 rotsprite. */
static RotResult rotate_part(const Img *src, const Pt *poly, int npoly, Pt pivot, double ang_deg, int mode)
{
    const double th = ang_deg * 3.14159265358979323846 / 180.0;
    const double c = cos(th), s = sin(th);
    Img base = img_new(src->w, src->h), part = img_new(src->w, src->h);
    double minx = 0, miny = 0, maxx = src->w, maxy = src->h; /* the generous canvas, in source coordinates */
    double bx0 = 1e30, by0 = 1e30, bx1 = -1e30, by1 = -1e30; /* the rotated part's own bounds */
    Img big = {0, 0, NULL};
    int cut = 0, scale = mode == 1 ? 8 : 1;
    RotResult r;
    int gx0, gy0, gx1, gy1, cx0, cy0, cx1, cy1;
    Img gen;

    for (int y = 0; y < src->h; y++)
        for (int x = 0; x < src->w; x++) {
            const uint8_t *p = px_at(src, x, y);
            bool in = point_in_poly(poly, npoly, x + 0.5, y + 0.5);
            if (in && p[3]) {
                memcpy(px_at(&part, x, y), p, 4);
                cut++;
                for (int q = 0; q < 4; q++) {
                    double dx = (x + (q & 1)) - pivot.x, dy = (y + (q >> 1)) - pivot.y;
                    double rx = pivot.x + dx * c + dy * s, ry = pivot.y - dx * s + dy * c;
                    if (rx < bx0) bx0 = rx;
                    if (rx > bx1) bx1 = rx;
                    if (ry < by0) by0 = ry;
                    if (ry > by1) by1 = ry;
                }
            } else if (!in) {
                memcpy(px_at(&base, x, y), p, 4);
            }
        }
    if (!cut) util_die("the polygon covers no visible pixel of the sprite");
    if (bx0 < minx) minx = bx0;
    if (by0 < miny) miny = by0;
    if (bx1 > maxx) maxx = bx1;
    if (by1 > maxy) maxy = by1;
    gx0 = (int)floor(minx) - 1;
    gy0 = (int)floor(miny) - 1;
    gx1 = (int)ceil(maxx) + 1;
    gy1 = (int)ceil(maxy) + 1;

    if (mode == 1) {
        big = part;
        part.p = NULL;
        for (int i = 0; i < 3; i++) {
            Img up = epx(&big);
            img_free(&big);
            big = up;
        }
    }
    gen = img_new(gx1 - gx0, gy1 - gy0);
    for (int y = 0; y < src->h; y++)
        for (int x = 0; x < src->w; x++) memcpy(px_at(&gen, x - gx0, y - gy0), px_at(&base, x, y), 4);
    for (int Y = 0; Y < gen.h; Y++)
        for (int X = 0; X < gen.w; X++) {
            /* the sample point, in the part's own frame at `scale` times the source size: the centre of the 5th pixel of
             * the block (point sampling after the rotation) in rotsprite, the centre of the pixel otherwise */
            double fx = (X + gx0) * (double)scale + (mode == 1 ? 4.5 : 0.5);
            double fy = (Y + gy0) * (double)scale + (mode == 1 ? 4.5 : 0.5);
            double dx = fx - pivot.x * scale, dy = fy - pivot.y * scale;
            double sx = dx * c - dy * s + pivot.x * scale, sy = dx * s + dy * c + pivot.y * scale;
            int ix = (int)floor(sx), iy = (int)floor(sy);
            const Img *from = mode == 1 ? &big : &part;
            const uint8_t *p;
            if (ix < 0 || iy < 0 || ix >= from->w || iy >= from->h) continue;
            p = px_at(from, ix, iy);
            if (p[3]) memcpy(px_at(&gen, X, Y), p, 4);
        }
    /* crop to the old canvas united with the visible pixels */
    cx0 = 0;
    cy0 = 0;
    cx1 = src->w;
    cy1 = src->h;
    for (int Y = 0; Y < gen.h; Y++)
        for (int X = 0; X < gen.w; X++)
            if (px_at(&gen, X, Y)[3]) {
                if (X + gx0 < cx0) cx0 = X + gx0;
                if (Y + gy0 < cy0) cy0 = Y + gy0;
                if (X + gx0 + 1 > cx1) cx1 = X + gx0 + 1;
                if (Y + gy0 + 1 > cy1) cy1 = Y + gy0 + 1;
            }
    r.img = img_new(cx1 - cx0, cy1 - cy0);
    for (int Y = 0; Y < r.img.h; Y++)
        for (int X = 0; X < r.img.w; X++) memcpy(px_at(&r.img, X, Y), px_at(&gen, X + cx0 - gx0, Y + cy0 - gy0), 4);
    r.shift_x = -cx0;
    r.shift_y = -cy0;
    img_free(&base);
    img_free(&part);
    img_free(&big);
    img_free(&gen);
    return r;
}

/* ---- command line ---- */

static bool parse_pt(const char *s, Pt *p)
{
    char *end;
    p->x = strtod(s, &end);
    if (end == s || *end != ',') return false;
    s = end + 1;
    p->y = strtod(s, &end);
    return end != s && (*end == '\0' || *end == ';');
}

static int parse_poly(const char *s, Pt **out)
{
    int n = 0;
    Pt *v = NULL;
    while (*s) {
        Pt p;
        const char *semi;
        if (!parse_pt(s, &p)) usage_error("bad polygon near \"%s\"", s);
        v = util_xrealloc(v, (size_t)(n + 1) * sizeof *v);
        v[n++] = p;
        semi = strchr(s, ';');
        if (!semi) break;
        s = semi + 1;
    }
    if (n < 3) usage_error("%s", "the polygon needs at least 3 points");
    *out = v;
    return n;
}

static int parse_sprites(const char *s, int **out)
{
    int n = 0;
    int *v = NULL;
    while (*s) {
        char *end;
        long a = strtol(s, &end, 0), b;
        if (end == s || a < 0) usage_error("bad sprite list near \"%s\"", s);
        b = a;
        if (*end == '-') {
            s = end + 1;
            b = strtol(s, &end, 0);
            if (end == s || b < a) usage_error("bad sprite range near \"%s\"", s);
        }
        for (long i = a; i <= b; i++) {
            v = util_xrealloc(v, (size_t)(n + 1) * sizeof *v);
            v[n++] = (int)i;
        }
        if (*end == ',') s = end + 1;
        else if (*end == '\0') break;
        else usage_error("bad sprite list near \"%s\"", end);
    }
    if (!n) usage_error("%s", "--spr is empty");
    *out = v;
    return n;
}

/* --anim G:A: prints the rows of an animation (group, anim) and returns its sprite numbers in row order (a sprite shown
 * by several rows appears once per row). */
static int list_anim(const char *dat, int char_id, int group, int anim, int **out)
{
    FdPlDatCharData d;
    char *err = NULL, *disc = util_xstrdup(dat), *cut = NULL;
    const FdFrames *fr;
    int n = 0;
    for (char *p = disc; *p; p++)
        if (*p == '/' || *p == '\\') cut = p;
    if (cut) *cut = '\0';
    else strcpy(disc, ".");
    if (frame_data_load_char_binary(".", char_id, disc, &d, &err) != FD_OK) util_die("cannot load the frame data: %s", err);
    fr = frame_data_frames(&d, group, anim);
    *out = util_xmalloc((fr->n + 1) * sizeof **out);
    printf("anim group %d anim %d: %d rows\n", group, anim, (int)fr->n);
    for (size_t i = 0; i < fr->n; i++) {
        const CGFrame *f = &fr->v[i];
        printf("  row %2d: spr %lld (0x%llx) ctr %lld end %lld ftype %lld atck %lld box %lld flag1 %lld prm %lld se %lld\n", (int)i,
               (long long)f->spr, (long long)f->spr, (long long)f->ctr, (long long)f->end, (long long)f->ftype,
               (long long)f->atck, (long long)f->box, (long long)f->flag1, (long long)f->prm, (long long)f->se);
        if (f->spr >= 0) (*out)[n++] = (int)f->spr;
    }
    frame_data_free(&d);
    free(disc);
    return n;
}

static void write_scaled(const char *dir, const char *stem, const Img *im, int k, int grid, double ox, double oy)
{
    char name[160];
    Img sc;
    if (k <= 1) return;
    sc = scale_nearest(im, k);
    if (grid > 0) {
        flatten_on_grey(&sc);
        draw_grid(&sc, k, grid, ox, oy);
    }
    snprintf(name, sizeof name, "%s_x%d.png", stem, k);
    write_png(dir, name, &sc);
    img_free(&sc);
}

int main(int argc, char **argv)
{
    const char *dat = NULL, *spr_arg = NULL, *anim_arg = NULL, *out_dir = NULL, *poly_arg = NULL, *pivot_arg = NULL;
    const char *mode_arg = "nearest";
    int color = 0, scale = 1, grid = 0;
    double angle = 0;
    bool have_angle = false, poly_preview = false;
    int *sprs, nspr, npoly = 0;
    Pt *poly = NULL, pivot = {0, 0};
    PlDatArchive a;
    char err[256];

    for (int i = 1; i < argc; i++) {
        const char *o = argv[i];
        if (!strcmp(o, "-h") || !strcmp(o, "--help")) {
            fputs(USAGE, stdout);
            return 0;
        }
        if (!strcmp(o, "--poly-preview")) {
            poly_preview = true;
            continue;
        }
        if (i + 1 >= argc) usage_error("%s needs a value", o);
        if (!strcmp(o, "--dat")) dat = argv[++i];
        else if (!strcmp(o, "--spr")) spr_arg = argv[++i];
        else if (!strcmp(o, "--anim")) anim_arg = argv[++i];
        else if (!strcmp(o, "--out")) out_dir = argv[++i];
        else if (!strcmp(o, "--color")) color = atoi(argv[++i]);
        else if (!strcmp(o, "--scale")) scale = atoi(argv[++i]);
        else if (!strcmp(o, "--grid")) grid = atoi(argv[++i]);
        else if (!strcmp(o, "--rotate-poly")) poly_arg = argv[++i];
        else if (!strcmp(o, "--pivot")) pivot_arg = argv[++i];
        else if (!strcmp(o, "--angle")) {
            angle = atof(argv[++i]);
            have_angle = true;
        } else if (!strcmp(o, "--rot-mode")) mode_arg = argv[++i];
        else usage_error("unknown option %s", o);
    }
    if (!dat || (!spr_arg && !anim_arg) || !out_dir) usage_error("%s", "--dat, --out and --spr or --anim are required");
    if (scale < 1 || scale > 32) usage_error("%s", "--scale is 1 to 32");
    if (grid < 0) usage_error("%s", "--grid is not negative");
    if (grid > 0 && scale < 2) {
        scale = 4;
        fprintf(stderr, "sprite_export: --grid needs a scaled copy; using --scale 4\n");
    }
    if (strcmp(mode_arg, "nearest") && strcmp(mode_arg, "rotsprite") && strcmp(mode_arg, "both"))
        usage_error("unknown --rot-mode %s", mode_arg);
    if (poly_arg) {
        npoly = parse_poly(poly_arg, &poly);
        if (pivot_arg && !parse_pt(pivot_arg, &pivot)) usage_error("bad --pivot %s", pivot_arg);
        if (!poly_preview && (!pivot_arg || !have_angle)) usage_error("%s", "--rotate-poly needs --pivot and --angle");
    } else if (poly_preview || pivot_arg || have_angle) {
        usage_error("%s", "--poly-preview, --pivot and --angle need --rotate-poly");
    }
    if (!util_mkdirs(out_dir)) util_die("cannot create %s", out_dir);
    if (!pl_dat_open(&a, dat, err, sizeof err)) util_die("%s", err);
    if (anim_arg) {
        int g, an;
        if (sscanf(anim_arg, "%d:%d", &g, &an) != 2) usage_error("bad --anim %s (GROUP:ANIM)", anim_arg);
        if (!a.has_char_id) usage_error("%s", "--anim needs a file named PLxx_DAT.BIN");
        nspr = list_anim(dat, a.char_id, g, an, &sprs);
        if (!nspr) util_die("the animation has no sprite");
    } else {
        nspr = parse_sprites(spr_arg, &sprs);
    }

    for (int si = 0; si < nspr; si++) {
        PlImage im;
        Img src;
        char stem[96];
        bool seen = false;
        for (int j = 0; j < si; j++)
            if (sprs[j] == sprs[si]) seen = true;
        if (seen) continue;
        if (!pl_dat_render_sprite(&a, sprs[si], color, false, NULL, 0, &im)) {
            printf("spr %d: no image\n", sprs[si]);
            continue;
        }
        src.w = (int)im.width;
        src.h = (int)im.height;
        src.p = im.rgba;
        printf("spr %d (0x%04x): %dx%d origin %g,%g colors %d\n", sprs[si], sprs[si], src.w, src.h, im.origin_x, im.origin_y,
               count_colors(&src));
        snprintf(stem, sizeof stem, "spr_%04x", sprs[si]);
        {
            char name[128];
            snprintf(name, sizeof name, "%s.png", stem);
            write_png(out_dir, name, &src);
        }
        write_scaled(out_dir, stem, &src, scale, grid, im.origin_x, im.origin_y);

        if (poly_preview) {
            static const uint8_t red[3] = {255, 0, 0}, green[3] = {0, 170, 0};
            char name[128];
            int k = scale > 1 ? scale : 4;
            Img sc = scale_nearest(&src, k);
            flatten_on_grey(&sc);
            if (grid > 0) draw_grid(&sc, k, grid, im.origin_x, im.origin_y);
            for (int i = 0; i < npoly; i++) {
                const Pt *p = &poly[i], *q = &poly[(i + 1) % npoly];
                draw_line(&sc, p->x * k, p->y * k, q->x * k, q->y * k, red);
                draw_cross(&sc, p->x * k, p->y * k, 3, red);
            }
            if (pivot_arg) draw_cross(&sc, pivot.x * k, pivot.y * k, 10, green);
            snprintf(name, sizeof name, "%s_poly_x%d.png", stem, k);
            write_png(out_dir, name, &sc);
            img_free(&sc);
        }
        if (poly_arg && have_angle) {
            int before = count_colors(&src);
            for (int m = 0; m < 2; m++) {
                RotResult r;
                char rstem[128], name[160];
                const char *mn = m ? "rotsprite" : "nearest";
                int after;
                if (strcmp(mode_arg, "both") && strcmp(mode_arg, mn)) continue;
                r = rotate_part(&src, poly, npoly, pivot, angle, m);
                snprintf(rstem, sizeof rstem, "%s_rot%g_%s", stem, angle, mn);
                snprintf(name, sizeof name, "%s.png", rstem);
                write_png(out_dir, name, &r.img);
                write_scaled(out_dir, rstem, &r.img, scale, grid, im.origin_x + r.shift_x, im.origin_y + r.shift_y);
                after = count_colors(&r.img);
                printf("  %s: canvas %dx%d (was %dx%d), origin moved by %d,%d to %g,%g, colors before %d after %d%s\n", mn, r.img.w,
                       r.img.h, src.w, src.h, r.shift_x, r.shift_y, im.origin_x + r.shift_x, im.origin_y + r.shift_y, before,
                       after, after > before ? " (MORE THAN BEFORE)" : "");
                img_free(&r.img);
            }
        }
        pl_image_free(&im);
    }
    pl_dat_close(&a);
    free(sprs);
    free(poly);
    return 0;
}
