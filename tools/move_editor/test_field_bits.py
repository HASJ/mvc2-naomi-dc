"""Tests for the bit helpers the form handlers use to keep what a form does not show."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor.constants import GUARD_TYPE_NAMES, STRENGTH_LEVEL_NAMES
from move_editor.field_bits import choice_label, merge_bits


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


if __name__ == "__main__":
    unittest.main()
