/* pl_spr_import: adds sprites made from existing ones (a polygon of a sprite turned around a pivot, as sprite_export
 * --rotate-poly shows it) to a PLxx_DAT.BIN: the recipe file (data/sprites/char_XX.txt), the new parts 0 and 1 and the
 * checks of the result. What cmd/sprite_import.c does, here so that char_dat_build can call it too.
 *
 * The build drops every cell and sprite past the recipe's base_cells and base_sprites first (what an earlier build
 * appended), so building from its own output gives the same bytes. Existing cell and sprite numbers never change (their
 * offsets move, the tables grow). The new sprite i of the recipe is sprite base_sprites + i. */
#ifndef MVC2TOOLS_PL_SPR_IMPORT_H
#define MVC2TOOLS_PL_SPR_IMPORT_H

#include <stdbool.h>
#include <stdio.h>

#include "pl_dat.h"
#include "pl_spr_rot.h"
#include "util.h"

/* the buffer of the game for a character file is 0x145000 bytes (include/load.h PL_SPR_SET_BUFF) */
enum { PL_SPR_IMPORT_MAX_FILE_SIZE = 0x140000 };

typedef struct {
    int source;
    double angle;
    PlRotMode mode;
    PlPt pivot;
    PlPt *poly;
    int npoly;
    char *poly_text;
} PlSprItem;

typedef struct {
    long base_sprites, base_cells;
    VEC(PlSprItem) items;
} PlSprRecipe;

/* pl_spr_recipe_load: false with a message in err (it names the file and line) when the file is missing or wrong. */
bool pl_spr_recipe_load(const char *path, PlSprRecipe *out, char *err, size_t err_size);
void pl_spr_recipe_free(PlSprRecipe *rc);

/* The new parts 0 and 1 (malloc'ed). */
typedef struct {
    uint8_t *part0, *part1;
    size_t len0, len1;
    size_t new_cells, cell_bytes;
} PlSprParts;

/* pl_spr_import_build: the parts 0 and 1 of the archive `a` with the recipe's sprites added. When log is not NULL it gets
 * the table of the new sprites. False with a message in err when the archive has fewer sprites or cells than the recipe's
 * base, a source sprite has no image or is not an original, or a turn fails. Free with pl_spr_parts_free. */
bool pl_spr_import_build(PlDatArchive *a, const PlSprRecipe *rc, FILE *log, PlSprParts *out, char *err, size_t err_size);
void pl_spr_parts_free(PlSprParts *p);

/* pl_spr_import_assemble: the file image of `a` with its parts 0 and 1 replaced by `p` and, when repl is not NULL, every
 * part i of repl with a non-NULL ptr replacing the part i (as a PlSlice whose ptr is NULL stays as it is). Malloc'ed,
 * *out_len bytes; NULL with a message in err when the file passes PL_SPR_IMPORT_MAX_FILE_SIZE or a part is invalid. */
uint8_t *pl_spr_import_assemble(const PlDatArchive *a, const PlSprParts *p, const PlSlice repl[16], size_t *out_len, char *err,
                                size_t err_size);

/* pl_spr_import_verify: reads the output archive `b` (the file's length is out_len) back against the input `a` and checks it:
 * the new sprites render, at each of the colours, as the RGBA rotation of the source sprite of the input does, compared from
 * the sprite origin outwards (a pixel outside either image is transparent); every old sprite renders as before at colour 0;
 * parts 2 to 15 are the input's; the old cells and sprites are the input's; every new cell passes the shape rules of
 * sprite_tex_set; the file is under the size limit. The report goes to `report`. Returns the number of failed checks, or -1
 * with a message in err when a check could not run. */
int pl_spr_import_verify(PlDatArchive *a, PlDatArchive *b, size_t out_len, const PlSprRecipe *rc, const int *colors, int ncolors,
                         FILE *report, char *err, size_t err_size);

#endif
