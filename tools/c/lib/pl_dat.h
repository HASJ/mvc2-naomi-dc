/* pl_dat: the PLXX_DAT.BIN archive reader, sprite decoder (LZ + Morton 4bpp) and binary patcher,
 * ported from tools/move_editor/pl_dat.py.
 *
 * Python's bytes become pointer and length pairs. Where Python returns a new bytes object, the C
 * function returns malloc'ed memory (to free), except for the archive's own parts and cell cache,
 * which stay valid until pl_dat_close. A Python ValueError (a file that is too small) is an error
 * return with a message. Where the Python would raise IndexError or struct.error on a corrupt
 * archive the program stops with util_die. */
#ifndef MVC2TOOLS_PL_DAT_H
#define MVC2TOOLS_PL_DAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- small helpers ---- */

typedef struct {
    uint8_t r, g, b, a;
} PlRgba;

typedef struct {
    PlRgba c[16];
} PlPalLine;

/* A view of bytes (it owns nothing): ptr is NULL when len is 0. */
typedef struct {
    const uint8_t *ptr;
    size_t len;
} PlSlice;

/* pad32: a malloc'ed copy of the bytes padded with NULs to a 32-byte boundary. */
uint8_t *pl_dat_pad32(const uint8_t *data, size_t len, size_t *out_len);
/* lz_unpack: out_size bytes (zeros where the stream ends early), malloc'ed; starts at data[ofs]. */
uint8_t *pl_dat_lz_unpack(const uint8_t *data, size_t n_data, size_t ofs, size_t out_size);
/* _spread_bits: the bits of v moved to the even positions. v is not negative. */
int64_t pl_dat_spread_bits(int64_t v);
/* _twiddle_axes: the Morton column and row offsets of a cw by ch cell, cached for the process. cw and
 * ch are positive; the arrays have cw and ch entries and stay valid for the whole run. */
void pl_dat_twiddle_axes(int cw, int ch, const int32_t **tcol, const int32_t **trow);
PlRgba pl_dat_argb4444_to_rgba(int64_t word);
/* rgba_to_png_bytes: a PNG whose IDAT is a zlib stream of stored blocks (the compressed bytes differ
 * from zlib's, the pixels do not). Malloc'ed. */
uint8_t *pl_dat_rgba_to_png_bytes(int64_t width, int64_t height, const uint8_t *rgba, size_t *out_len);
uint32_t pl_dat_crc32(const uint8_t *data, size_t len);
uint32_t pl_dat_adler32(const uint8_t *data, size_t len);

typedef struct {
    int64_t width, height;
    uint8_t *rgba; /* malloc'ed, width * height * 4 bytes */
    double origin_x, origin_y;
} PlImage;

/* scale_rgba_nearest: out gets a new image (rgba malloc'ed) in every case, a copy when the scale is 1. */
void pl_dat_scale_rgba_nearest(int64_t width, int64_t height, const uint8_t *rgba, double origin_x, double origin_y, double scale_x,
                               double scale_y, PlImage *out);
void pl_image_free(PlImage *img);

/* ---- forms ---- */

enum { PL_DAT_MAX_FORMS = 4 };

typedef struct {
    int char_id;
    int col_cnt;                      /* col_cnt_tbl[char] in src/pl_data_tbl.c */
    int n_labels;                     /* labels[0] is the normal form */
    const char *labels[PL_DAT_MAX_FORMS];
    /* per form >= 1: costume colour -> line within the EF block (ef_line[form - 1]) */
    int64_t (*ef_line[PL_DAT_MAX_FORMS - 1])(int64_t color);
} PlCharForms;

enum { PL_DAT_N_FORM_PALETTES = 4 };
/* FORM_PALETTES in the Python order (Zangief, SonSon, Sakura, Jin) */
extern const PlCharForms pl_dat_form_palettes[PL_DAT_N_FORM_PALETTES];
const PlCharForms *pl_dat_char_forms(int64_t char_id); /* FORM_PALETTES.get(char_id) */
/* form_labels: the names in selector order, or none (n = 0, NULL) for a single form */
const char *const *pl_dat_form_labels(int64_t char_id, int *n);

/* ---- the archive ---- */

typedef struct {
    int w, h;
    const uint8_t *idx; /* w * h palette indices; NULL when w and h are 0 */
} PlCell;

typedef struct {
    char *path;
    bool has_char_id;
    int char_id; /* from the file name PLxx_DAT.BIN; valid when has_char_id */
    uint8_t *raw;
    size_t raw_len;
    uint32_t offsets[16];
    PlSlice parts[16];
    PlSlice cell_adrs, spr_adrs, col_adrs; /* parts 0, 1 and 2 */
    PlPalLine *palettes;
    size_t n_palettes;
    /* the decode_cell cache, filled on demand: one slot per cell */
    struct PlCellSlot *cell_cache;
    size_t n_cell_cache;
} PlDatArchive;

/* PlDatArchive(path). False with a message in err when the file cannot be read or is shorter than 64 bytes. */
bool pl_dat_open(PlDatArchive *a, const char *path, char *err, size_t err_size);
void pl_dat_close(PlDatArchive *a);
/* Frees the decoded cells (the cache grows with every cell drawn); a later decode makes them again. Every PlCell result an earlier
 * call gave is invalid after it. */
void pl_dat_cell_cache_free(PlDatArchive *a);
/* The name test of the constructor: re.fullmatch(r"PL([0-9A-F]{2})_DAT\.BIN", name, re.IGNORECASE); the id. */
bool pl_dat_parse_name(const char *name, int *char_id);
int64_t pl_dat_cell_count(const PlDatArchive *a);
int64_t pl_dat_spr_count(const PlDatArchive *a);
/* decode_cell: (0, 0, NULL) for a cell number out of range or a degenerate cell. */
PlCell pl_dat_decode_cell(PlDatArchive *a, int64_t cell_no);
/* form_palette_line: form 0 is Python's None or 0. Returns a line inside the archive, or a static zero line. */
const PlPalLine *pl_dat_form_palette_line(const PlDatArchive *a, int64_t form, int64_t color_idx);
/* _palette_line */
const PlPalLine *pl_dat_palette_line(const PlDatArchive *a, int64_t attr, int64_t color_idx, bool spr_flag, int64_t form);
/* render_sprite: false for Python's None. spr_prm is NULL or 8 values; form 0 means no form. On true
 * the image's rgba is malloc'ed (free with pl_image_free). */
bool pl_dat_render_sprite(PlDatArchive *a, int64_t spr_no, int64_t color_idx, bool flip_h, const int64_t *spr_prm, int64_t form,
                          PlImage *out);

/* The same image as render_sprite makes (before any zoom or flip), as codes instead of colours: 0 is transparent, else
 * (palette bank << 4) | colour index, the bank being (attr & 0x3ff) >> 4 of the cell that drew the pixel and the colour
 * index its 4-bit value (never 0). A later cell overwrites an earlier one wherever its index is not 0. The origin is
 * the one render_sprite reports. */
typedef struct {
    int64_t width, height;
    uint32_t *code; /* malloc'ed, width * height codes */
    double origin_x, origin_y;
} PlIndexed;

/* render_sprite_indexed: false for Python's None (the sprites render_sprite gives none for). On true free with pl_indexed_free. */
bool pl_dat_render_sprite_indexed(PlDatArchive *a, int64_t spr_no, PlIndexed *out);
void pl_indexed_free(PlIndexed *img);

/* pl_dat_assemble: the file image of the 16 parts (what patch_pl_dat writes): every part padded to 32 bytes from offset
 * 0x40 on, the header offsets rebuilt, parts 4, 14 and 15 left at offset 0 when empty. Malloc'ed, *out_len bytes; NULL
 * with a message in err when a part is invalid or the file would pass 4 GiB. */
uint8_t *pl_dat_assemble(const PlSlice parts[16], size_t *out_len, char *err, size_t err_size);

/* patch_pl_dat: replaces parts 5..8 and rebuilds the header offsets, writing a .BIN.tmp beside the
 * target and then replacing the target (out_path NULL writes bin_path). Returns the length written, or -1
 * with a message in err. */
int64_t pl_dat_patch_pl_dat(const char *bin_path, PlSlice part5, PlSlice part6, PlSlice part7, PlSlice part8, const char *out_path,
                           char *err,
                           size_t err_size);

#endif
