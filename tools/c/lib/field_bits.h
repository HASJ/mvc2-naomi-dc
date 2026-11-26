/* field_bits: tools/move_editor/field_bits.py, the bit helpers of the editor's form handlers, which must not lose what
 * their form does not show.
 *
 * Integers are int64_t (the Python's are unbounded; the editor's fields are 8 or 16 bits). A Python Mapping[int, str]
 * is a constants table (ConstIdName array and its length), as constants.h holds them. Same results and texts as the
 * Python. */
#ifndef MVC2TOOLS_FIELD_BITS_H
#define MVC2TOOLS_FIELD_BITS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "constants.h"

/* LIFT_ONLY_FIRST */
extern const char field_bits_lift_only_first[];

/* merge_bits: `new` inside the mask `owned`, `old` outside it. */
int64_t field_bits_merge_bits(int64_t old, int64_t new_bits, int64_t owned);
/* choice_label: names[value], or "<value>: Unknown" (decimal, or "0x" and hex with hex_digits digits when hex_digits > 0).
 * Malloc'ed. */
char *field_bits_choice_label(const ConstIdName *names, size_t n_names, int64_t value, int hex_digits);
/* catch2_lift: the lift byte of a catch_box2 word; false is None (bit 0x8000 clear). */
bool field_bits_catch2_lift(int64_t word, int64_t *lift);
/* with_catch2_lift: has_lift false is lift=None. */
int64_t field_bits_with_catch2_lift(int64_t word, bool has_lift, int64_t lift);
/* lift_note: what the editor says beside the lift ("" when the game reads it). Malloc'ed. */
char *field_bits_lift_note(int64_t group, int64_t frame_idx, int64_t box_row);

#endif
