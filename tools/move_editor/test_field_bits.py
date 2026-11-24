"""Tests for the bit helpers the form handlers use to keep what a form does not show."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor.constants import GUARD_TYPE_NAMES, STRENGTH_LEVEL_NAMES
from move_editor.field_bits import (LIFT_ONLY_FIRST, catch2_lift, choice_label, lift_note, merge_bits,
                                    with_catch2_lift)


class FieldBitsTests(unittest.TestCase):
    def test_merge_bits_keeps_what_the_mask_leaves_out(self) -> None:
        self.assertEqual(merge_bits(0xFF, 0x00, 0xFE), 0x01)
        self.assertEqual(merge_bits(0x81, 0x7E, 0xFE), 0x7F)
        self.assertEqual(merge_bits(0x8060, 0x0000, 0x8000), 0x0060)

    def test_choice_label_names_a_value_or_keeps_its_number(self) -> None:
        self.assertEqual(choice_label(STRENGTH_LEVEL_NAMES, 0x10, 2), STRENGTH_LEVEL_NAMES[0x10])
        self.assertEqual(choice_label(STRENGTH_LEVEL_NAMES, 0x60, 2), "0x60: Unknown")
        self.assertEqual(choice_label(GUARD_TYPE_NAMES, 3), "3: Unknown")
        self.assertEqual(int(choice_label(STRENGTH_LEVEL_NAMES, 0x60, 2).split(":", 1)[0], 0), 0x60)

    def test_level_0x40_has_a_name(self) -> None:
        self.assertTrue(STRENGTH_LEVEL_NAMES[0x40].startswith("0x40: "))

    def test_catch2_lift_reads_and_writes_the_lift_word(self) -> None:
        self.assertIsNone(catch2_lift(0x0000))
        self.assertIsNone(catch2_lift(0x0123))          # a second catch box, not a lift
        self.assertEqual(catch2_lift(0x8060), 0x60)
        self.assertEqual(catch2_lift(0x8000), 0)
        self.assertEqual(catch2_lift(-0x7FA0), 0x60)    # 0x8060 as a signed 16-bit number
        self.assertEqual(with_catch2_lift(0x0000, 0x60), 0x8060)
        self.assertEqual(with_catch2_lift(0x8060, 0x40), 0x8040)
        self.assertEqual(with_catch2_lift(-0x7FA0, 0x40), 0x8040)
        self.assertEqual(with_catch2_lift(0x9260, 0x40), 0x9240)
        self.assertEqual(with_catch2_lift(0x0123, 0x40), 0x8040)
        self.assertEqual(with_catch2_lift(0x8060, None), 0x0000)
        self.assertEqual(with_catch2_lift(0x0123, None), 0x0123)
        self.assertEqual(with_catch2_lift(0x8060, 0x60), 0x8060)

    def test_lift_note_names_the_frames_the_game_does_not_read(self) -> None:
        self.assertEqual(LIFT_ONLY_FIRST,
                         "The game reads the lift only from the first frame of a held animation (group 16, Char_Caught).")
        self.assertEqual(lift_note(16, 0, 92), "")
        self.assertEqual(lift_note(16, 0, 255), "")
        self.assertEqual(lift_note(16, 0, 300),
                         "The game reads the lift from FrameBox row 44: it uses only the low 8 bits of the row number.")
        for group, frame_idx, row in ((16, 1, 92), (21, 0, 92), (16, 3, 300), (0, 0, 5)):
            self.assertEqual(lift_note(group, frame_idx, row), LIFT_ONLY_FIRST)


if __name__ == "__main__":
    unittest.main()
