/*
 * unifont.h  The overlays' glyphs from GNU Unifont (made by port/tools/gen_unifont.py; its notes say the format)
 */

#ifndef UNIFONT_H
#define UNIFONT_H

#include <stdint.h>

extern const uint32_t unifont_count;
extern const uint32_t unifont_upper_count;
extern const uint32_t unifont_decomp_count;
extern const uint16_t unifont_cp[];
extern const uint32_t unifont_info[];
extern const uint8_t unifont_bits[];
extern const uint16_t unifont_upper[][2];
extern const uint16_t unifont_decomp[][4];

#endif
