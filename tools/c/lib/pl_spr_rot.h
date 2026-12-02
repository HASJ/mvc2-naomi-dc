/* pl_spr_rot: cuts a polygon out of a sprite image, turns it around a pivot and draws it back over the rest, growing the
 * canvas (the code of tools/c/cmd/sprite_export.c --rotate-poly, moved here so the sprite importer uses the same one).
 *
 * The image is any 32-bit pixel values, RGBA read as a little-endian word or palette codes: no value is ever blended,
 * every output pixel is one of the input values. A pixel is visible when (value & visible_mask) is not 0 (0xff000000 for
 * RGBA, 0xffffffff for codes); invisible pixels of the output are 0. The pixels around an edge are compared as whole
 * 32-bit values. */
#ifndef MVC2TOOLS_PL_SPR_ROT_H
#define MVC2TOOLS_PL_SPR_ROT_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    double x, y;
} PlPt;

typedef enum {
    PL_ROT_NEAREST = 0,  /* inverse-mapped nearest neighbour */
    PL_ROT_ROTSPRITE = 1 /* the cut part scaled 8x by three Scale2x (EPX) passes, turned by nearest neighbour, point-sampled down by 8 */
} PlRotMode;

typedef struct {
    int width, height;
    uint32_t *p;          /* malloc'ed, width * height values; free with pl_spr_rot_free */
    int shift_x, shift_y; /* how far the old top-left moved right and down in the new canvas */
} PlRotResult;

/* pl_spr_rotate_part: poly is npoly source-pixel points (pixel (x, y) is inside when its centre is); ang_deg is
 * counter-clockwise on screen. False with a message in err when the polygon covers no visible pixel. */
bool pl_spr_rotate_part(const uint32_t *src, int w, int h, uint32_t visible_mask, const PlPt *poly, int npoly, PlPt pivot,
                        double ang_deg, PlRotMode mode, PlRotResult *out, char *err, int err_size);
void pl_spr_rot_free(PlRotResult *r);

#endif
