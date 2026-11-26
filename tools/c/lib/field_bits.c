/* field_bits: see field_bits.h. */
#include <stdlib.h>
#include <string.h>

#include "field_bits.h"
#include "util.h"

const char field_bits_lift_only_first[] =
    "The game reads the lift only from the first frame of a held animation (group 16, Char_Caught).";

int64_t field_bits_merge_bits(int64_t old, int64_t new_bits, int64_t owned)
{
    return (new_bits & owned) | (old & ~owned);
}

/* Python's format(value, "0<width>X"): the sign counts in the width and the zeros go after it. */
static void fb_hex(StrBuf *sb, int64_t value, int width)
{
    char digits[32];
    uint64_t mag = value < 0 ? (uint64_t)0 - (uint64_t)value : (uint64_t)value;
    int n = 0, len;
    do {
        digits[n++] = "0123456789ABCDEF"[mag & 0xF];
        mag >>= 4;
    } while (mag);
    len = n + (value < 0 ? 1 : 0);
    if (value < 0) sb_putc(sb, '-');
    for (int i = len; i < width; i++) sb_putc(sb, '0');
    while (n) sb_putc(sb, digits[--n]);
}

char *field_bits_choice_label(const ConstIdName *names, size_t n_names, int64_t value, int hex_digits)
{
    StrBuf sb;
    for (size_t i = 0; i < n_names; i++)
        if (names[i].id == value) return util_xstrdup(names[i].name);
    sb_init(&sb);
    if (hex_digits > 0) {
        sb_puts(&sb, "0x");
        fb_hex(&sb, value, hex_digits);
    } else {
        sb_printf(&sb, "%lld", (long long)value);
    }
    sb_puts(&sb, ": Unknown");
    return sb_take(&sb);
}

bool field_bits_catch2_lift(int64_t word, int64_t *lift)
{
    word &= 0xFFFF;
    if (!(word & 0x8000)) return false;
    *lift = word & 0xFF;
    return true;
}

int64_t field_bits_with_catch2_lift(int64_t word, bool has_lift, int64_t lift)
{
    bool was_lift;
    int64_t keep;
    word &= 0xFFFF;
    was_lift = (word & 0x8000) != 0;
    if (!has_lift) return was_lift ? 0 : word;
    keep = was_lift ? word & 0x7F00 : 0;
    return 0x8000 | keep | (lift & 0xFF);
}

char *field_bits_lift_note(int64_t group, int64_t frame_idx, int64_t box_row)
{
    StrBuf sb;
    if (group != 16 || frame_idx != 0) return util_xstrdup(field_bits_lift_only_first);
    if (box_row > 255) {
        sb_init(&sb);
        sb_printf(&sb,
                  "The game reads the lift from FrameBox row %lld: it uses only the low 8 bits of the row number.",
                  (long long)(box_row & 0xFF));
        return sb_take(&sb);
    }
    return util_xstrdup("");
}
