#!/usr/bin/env python3
"""The overlays' glyph table from GNU Unifont (port/font): gen_unifont.py FONT.hex.gz COMBINING.txt OUT.c

The table (unifont.h):
  unifont_cp[i]    the code points with a glyph, sorted (U+00A0 and up: ASCII has the 5 by 7 font)
  unifont_info[i]  bit 0: 16 pixels wide, not 8; bits 1-3: a combining character's shift left, 4 pixels times
                   the code less 1 (0: not combining); bits 4 and up: where its rows start in unifont_bits
  unifont_bits     16 rows a glyph, 1 byte a row (2 when wide, the left byte first), bit 7 the left pixel
  unifont_upper    pairs of a lower-case letter and its upper case, sorted: the 5 by 7 font is upper case only, so
                   Latin, Greek, Cyrillic and Armenian letters are drawn in upper case too
  unifont_decomp   a letter (sorted), its ASCII letter and one or two combining marks, 0 for none: drawn so, an
                   accented Latin letter is as tall as the 5 by 7 font's (from Python's Unicode decompositions;
                   a mark above is moved down to the letter, see menu_sdl.c's draw_mark)
"""

import gzip
import sys
import unicodedata

# the scripts with case drawn upper case: Latin, Greek, Cyrillic, Armenian, the Latin and Greek additions, fullwidth
CASED = [(0x00A0, 0x058F), (0x1E00, 0x1FFF), (0x2C60, 0x2C7F), (0xA640, 0xA69F), (0xA720, 0xA7FF), (0xFF41, 0xFF5A)]

# the horn of Vietnamese O and U sits on the letter's right side, not over it: those letters keep Unifont's glyph
HORN = 0x031B


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    font_path, comb_path, out_path = sys.argv[1:]
    glyphs = {}
    with gzip.open(font_path, 'rt', encoding='ascii') as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            cp_hex, bits = line.split(':')
            cp = int(cp_hex, 16)
            if len(bits) not in (32, 64):
                sys.exit('gen_unifont: U+%04X is not 8 or 16 pixels wide' % cp)
            if cp < 0xA0 or cp > 0xFFFF:
                continue
            glyphs[cp] = bytes.fromhex(bits)
    shift = {}
    with open(comb_path, encoding='ascii') as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            cp_hex, off = line.split(':')
            cp, off = int(cp_hex, 16), int(off)
            if off > 0 or off % 4 != 0 or off < -24:
                sys.exit('gen_unifont: combining U+%04X shifted %d' % (cp, off))
            shift[cp] = 1 + (-off) // 4
    cps = sorted(glyphs)
    info, data = [], bytearray()
    for cp in cps:
        g = glyphs[cp]
        info.append((len(data) << 4) | (shift.get(cp, 0) << 1) | (1 if len(g) == 32 else 0))
        data += g
    upper = []
    for lo, hi in CASED:
        for cp in range(lo, hi + 1):
            u = chr(cp).upper()
            if len(u) == 1 and ord(u) != cp and ord(u) in glyphs and cp in glyphs:
                upper.append((cp, ord(u)))

    decomp = []
    for cp in cps:
        d = unicodedata.normalize('NFD', chr(cp))
        if (len(d) in (2, 3) and d[0].isascii() and d[0].isalpha() and
                all(ord(m) in shift and ord(m) in glyphs and ord(m) != HORN for m in d[1:])):
            decomp.append((cp, ord(d[0]), ord(d[1]), ord(d[2]) if len(d) == 3 else 0))

    out = ['/* made by port/tools/gen_unifont.py from GNU Unifont (port/font, SIL OFL 1.1): not to be edited */',
           '#include "unifont.h"', '',
           'const uint32_t unifont_count = %d;' % len(cps),
           'const uint32_t unifont_upper_count = %d;' % len(upper),
           'const uint32_t unifont_decomp_count = %d;' % len(decomp), '',
           'const uint16_t unifont_cp[] = {']
    for i in range(0, len(cps), 16):
        out.append('    ' + ','.join('0x%04X' % c for c in cps[i:i + 16]) + ',')
    out += ['};', '', 'const uint32_t unifont_info[] = {']
    for i in range(0, len(info), 12):
        out.append('    ' + ','.join('0x%X' % v for v in info[i:i + 12]) + ',')
    out += ['};', '', 'const uint8_t unifont_bits[] = {']
    for i in range(0, len(data), 32):
        out.append('    ' + ','.join(str(b) for b in data[i:i + 32]) + ',')
    out += ['};', '', 'const uint16_t unifont_upper[][2] = {']
    for i in range(0, len(upper), 8):
        out.append('    ' + ','.join('{0x%04X,0x%04X}' % p for p in upper[i:i + 8]) + ',')
    out += ['};', '', 'const uint16_t unifont_decomp[][4] = {']
    for i in range(0, len(decomp), 6):
        out.append('    ' + ','.join('{0x%04X,0x%02X,0x%04X,0x%04X}' % d for d in decomp[i:i + 6]) + ',')
    out += ['};', '']
    with open(out_path, 'w', encoding='ascii', newline='\n') as f:
        f.write('\n'.join(out))


if __name__ == '__main__':
    main()
