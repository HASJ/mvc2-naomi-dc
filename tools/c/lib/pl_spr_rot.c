/* pl_spr_rot: see pl_spr_rot.h. The code is the one that was in cmd/sprite_export.c, on 32-bit values. */
#include "pl_spr_rot.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "util.h"

typedef struct {
    int w, h;
    uint32_t *p;
} Pix;

static Pix pix_new(int w, int h)
{
    Pix im;
    im.w = w;
    im.h = h;
    im.p = util_xcalloc((size_t)w * (size_t)h, sizeof *im.p);
    return im;
}

static void pix_free(Pix *im)
{
    free(im->p);
    im->p = NULL;
}

static uint32_t *pix_at(const Pix *im, int x, int y)
{
    return im->p + (size_t)y * (size_t)im->w + (size_t)x;
}

static bool point_in_poly(const PlPt *v, int n, double x, double y)
{
    bool in = false;
    for (int i = 0, j = n - 1; i < n; j = i++)
        if ((v[i].y > y) != (v[j].y > y) && x < (v[j].x - v[i].x) * (y - v[i].y) / (v[j].y - v[i].y) + v[i].x) in = !in;
    return in;
}

/* One Scale2x / EPX pass; neighbours outside the image are 0; a neighbour is taken only when the EPX rule says so,
 * comparing whole values. */
static Pix epx(const Pix *s)
{
    Pix d = pix_new(s->w * 2, s->h * 2);
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++) {
            uint32_t P = *pix_at(s, x, y);
            uint32_t A = y > 0 ? *pix_at(s, x, y - 1) : 0;
            uint32_t B = x + 1 < s->w ? *pix_at(s, x + 1, y) : 0;
            uint32_t C = x > 0 ? *pix_at(s, x - 1, y) : 0;
            uint32_t D = y + 1 < s->h ? *pix_at(s, x, y + 1) : 0;
            uint32_t o[4] = {P, P, P, P};
            if (C == A && C != D && A != B) o[0] = A;
            if (A == B && A != C && B != D) o[1] = B;
            if (D == C && D != B && C != A) o[2] = C;
            if (B == D && B != A && D != C) o[3] = D;
            for (int i = 0; i < 4; i++) *pix_at(&d, x * 2 + (i & 1), y * 2 + (i >> 1)) = o[i];
        }
    return d;
}

bool pl_spr_rotate_part(const uint32_t *src_p, int w, int h, uint32_t visible_mask, const PlPt *poly, int npoly, PlPt pivot,
                        double ang_deg, PlRotMode mode, PlRotResult *out, char *err, int err_size)
{
    const double th = ang_deg * 3.14159265358979323846 / 180.0;
    const double c = cos(th), s = sin(th);
    Pix src = {w, h, (uint32_t *)src_p};
    Pix base = pix_new(w, h), part = pix_new(w, h);
    double minx = 0, miny = 0, maxx = w, maxy = h; /* the generous canvas, in source coordinates */
    double bx0 = 1e30, by0 = 1e30, bx1 = -1e30, by1 = -1e30; /* the rotated part's own bounds */
    Pix big = {0, 0, NULL};
    int cut = 0, scale = mode == PL_ROT_ROTSPRITE ? 8 : 1;
    int gx0, gy0, gx1, gy1, cx0, cy0, cx1, cy1;
    Pix gen, res;

    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t p = *pix_at(&src, x, y);
            bool in = point_in_poly(poly, npoly, x + 0.5, y + 0.5);
            if (in && (p & visible_mask)) {
                *pix_at(&part, x, y) = p;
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
                *pix_at(&base, x, y) = p;
            }
        }
    if (!cut) {
        pix_free(&base);
        pix_free(&part);
        snprintf(err, (size_t)err_size, "the polygon covers no visible pixel of the sprite");
        return false;
    }
    if (bx0 < minx) minx = bx0;
    if (by0 < miny) miny = by0;
    if (bx1 > maxx) maxx = bx1;
    if (by1 > maxy) maxy = by1;
    gx0 = (int)floor(minx) - 1;
    gy0 = (int)floor(miny) - 1;
    gx1 = (int)ceil(maxx) + 1;
    gy1 = (int)ceil(maxy) + 1;

    if (mode == PL_ROT_ROTSPRITE) {
        big = part;
        part.p = NULL;
        for (int i = 0; i < 3; i++) {
            Pix up = epx(&big);
            pix_free(&big);
            big = up;
        }
    }
    gen = pix_new(gx1 - gx0, gy1 - gy0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) *pix_at(&gen, x - gx0, y - gy0) = *pix_at(&base, x, y);
    for (int Y = 0; Y < gen.h; Y++)
        for (int X = 0; X < gen.w; X++) {
            /* the sample point, in the part's own frame at `scale` times the source size: the centre of the 5th pixel of
             * the block (point sampling after the rotation) in rotsprite, the centre of the pixel otherwise */
            double fx = (X + gx0) * (double)scale + (mode == PL_ROT_ROTSPRITE ? 4.5 : 0.5);
            double fy = (Y + gy0) * (double)scale + (mode == PL_ROT_ROTSPRITE ? 4.5 : 0.5);
            double dx = fx - pivot.x * scale, dy = fy - pivot.y * scale;
            double sx = dx * c - dy * s + pivot.x * scale, sy = dx * s + dy * c + pivot.y * scale;
            int ix = (int)floor(sx), iy = (int)floor(sy);
            const Pix *from = mode == PL_ROT_ROTSPRITE ? &big : &part;
            uint32_t p;
            if (ix < 0 || iy < 0 || ix >= from->w || iy >= from->h) continue;
            p = *pix_at(from, ix, iy);
            if (p & visible_mask) *pix_at(&gen, X, Y) = p;
        }
    /* crop to the old canvas united with the visible pixels */
    cx0 = 0;
    cy0 = 0;
    cx1 = w;
    cy1 = h;
    for (int Y = 0; Y < gen.h; Y++)
        for (int X = 0; X < gen.w; X++)
            if (*pix_at(&gen, X, Y) & visible_mask) {
                if (X + gx0 < cx0) cx0 = X + gx0;
                if (Y + gy0 < cy0) cy0 = Y + gy0;
                if (X + gx0 + 1 > cx1) cx1 = X + gx0 + 1;
                if (Y + gy0 + 1 > cy1) cy1 = Y + gy0 + 1;
            }
    res = pix_new(cx1 - cx0, cy1 - cy0);
    for (int Y = 0; Y < res.h; Y++)
        for (int X = 0; X < res.w; X++) *pix_at(&res, X, Y) = *pix_at(&gen, X + cx0 - gx0, Y + cy0 - gy0);
    out->width = res.w;
    out->height = res.h;
    out->p = res.p;
    out->shift_x = -cx0;
    out->shift_y = -cy0;
    pix_free(&base);
    pix_free(&part);
    pix_free(&big);
    pix_free(&gen);
    return true;
}

void pl_spr_rot_free(PlRotResult *r)
{
    free(r->p);
    memset(r, 0, sizeof *r);
}
