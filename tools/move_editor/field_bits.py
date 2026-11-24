"""Bit helpers for form handlers that must not lose what their form does not show."""

from __future__ import annotations

from typing import Mapping, Optional


def merge_bits(old: int, new: int, owned: int) -> int:
    """`new` inside the mask `owned`, `old` outside it."""
    return (new & owned) | (old & ~owned)


def choice_label(names: Mapping[int, str], value: int, hex_digits: int = 0) -> str:
    """`names[value]`, or "<value>: Unknown" (decimal, or hex with `hex_digits` digits) so the number stays readable."""
    if value in names:
        return names[value]
    if hex_digits > 0:
        return f"0x{value:0{hex_digits}X}: Unknown"
    return f"{value}: Unknown"


LIFT_ONLY_FIRST = "The game reads the lift only from the first frame of a held animation (group 16, Char_Caught)."


def catch2_lift(word: int) -> Optional[int]:
    """The lift byte of a `catch_box2` word, or None when bit 0x8000 is clear (the word is 0 or a second catch box)."""
    word &= 0xFFFF
    if not word & 0x8000:
        return None
    return word & 0xFF


def with_catch2_lift(word: int, lift: Optional[int]) -> int:
    """`word`, unsigned, with the lift set. A number sets bit 0x8000 and the low byte, and keeps bits 0x7F00 only when
    the word already was a lift word. None turns a lift word into 0 and leaves any other word as it is."""
    word &= 0xFFFF
    was_lift = bool(word & 0x8000)
    if lift is None:
        return 0 if was_lift else word
    keep = word & 0x7F00 if was_lift else 0
    return 0x8000 | keep | (lift & 0xFF)


def lift_note(group: int, frame_idx: int, box_row: int) -> str:
    """What the editor says beside the lift: the game reads it only from frame 0 of group 16, through the low 8 bits
    of that frame's FrameBox row number."""
    if group != 16 or frame_idx != 0:
        return LIFT_ONLY_FIRST
    if box_row > 255:
        return (f"The game reads the lift from FrameBox row {box_row & 0xFF}: "
                "it uses only the low 8 bits of the row number.")
    return ""
