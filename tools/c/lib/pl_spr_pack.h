/* pl_spr_pack: the packer of the game's byte LZ (the format src/pl_char.c lz_unpack and pl_dat_lz_unpack read), and
 * the builder that turns an indexed sprite image into cells and one sprite entry of a PLxx_DAT.BIN.
 *
 * The LZ stream: a flag byte, then for each of its bits from the top one item; a 0 bit is a literal byte, a 1 bit is a
 * byte c that copies ((c & 15) + 2) bytes from ((c >> 4) + 1) bytes back, one byte at a time (so a copy may overlap its
 * own output). A new flag byte starts every 8 items. There is no end marker: the reader stops at the size it was given.
 *
 * A cell (part 0 of the archive): 4 header bytes, the draw width and height then the texture width and height, each in
 * units of 8 dots, then the LZ stream of the texture: w * h / 2 bytes, two 4-bit colour indices per byte (the even
 * texel in the low nibble), the texels in Morton order and the rows from the bottom. The cells built here are squares of
 * 8, 16 or 32 dots whose draw size is their texture size, so each is exactly one tile of sprite_tex_set. A sprite
 * entry (part 1): a u16 count, then per cell 8 bytes: x, y (s16, each the previous cell's position minus this one's, the
 * first against 0, so the position is the negated running sum), the attr (the palette bank << 4) and the cell number. */
#ifndef MVC2TOOLS_PL_SPR_PACK_H
#define MVC2TOOLS_PL_SPR_PACK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { PL_SPR_LZ_MAX_BACK = 16, PL_SPR_LZ_MIN_LEN = 2, PL_SPR_LZ_MAX_LEN = 17 };

/* pl_spr_lz_pack: packs n bytes (a greedy longest match, never reaching back before the first byte or past the last).
 * Returns the stream's length (0 for n == 0) and the malloc'ed stream in *out (never NULL). */
size_t pl_spr_lz_pack(const uint8_t *data, size_t n, uint8_t **out);

/* pl_spr_cell_tiles: the tiles sprite_tex_set cuts a cell with a texture of tex_w by tex_h (units of 8 dots) into, or 0
 * when its rules (the tile size from the smaller side, the number of tiles across or down, the position tables) refuse
 * the shape. */
int pl_spr_cell_tiles(int tex_w, int tex_h);

typedef struct {
    int x, y;      /* the top-left corner in image pixels (may lie outside the image) */
    int size;      /* 8, 16 or 32 dots */
    int bank;      /* palette bank, (attr & 0x3ff) >> 4 */
    uint8_t *data; /* malloc'ed: the 4 header bytes and the LZ stream */
    size_t len;
} PlNewCell;

typedef struct {
    PlNewCell *v;
    size_t n;
    size_t tiles; /* the tiles the cells use in sprite_tex_set */
    size_t bytes; /* the bytes of all cells, headers included */
} PlCellSet;

/* pl_spr_cut_cells: cells that draw every non-0 code of the w by h image (code = (bank << 4) | colour index) back in place.
 * One layer per bank; each layer is covered by 8, 16 and 32 dot squares on the 8-dot grid, taking the grid offset that
 * needs the fewest cells, a greedy choice of the square that covers most still-uncovered pixels (the smaller square on
 * a tie) every time. An image without pixels gives no cells. */
void pl_spr_cut_cells(const uint32_t *code, int w, int h, PlCellSet *out);
void pl_spr_cells_free(PlCellSet *cs);

/* pl_spr_sprite_entry: the bytes of the sprite entry (malloc'ed, *len bytes) whose cells are numbered first_cell and on,
 * for an image whose origin is at (origin_x, origin_y). */
uint8_t *pl_spr_sprite_entry(const PlCellSet *cs, int first_cell, int origin_x, int origin_y, size_t *len);

#endif
