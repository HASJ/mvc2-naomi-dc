"""Bit helpers for form handlers that must not lose what their form does not show."""

from __future__ import annotations

from typing import Mapping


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
