"""Stage 4.3c of the routine run: the walk of the work lists, the effects a move spawns and the shot's box tick
(`routine_run.Hooks.after_fighter`, `on_spawn`, `result`). Stage 4.3a leaves this module a stub; the core imports it and
calls `install` once, after the float stage."""

from __future__ import annotations

from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from .routine_run import Hooks


def install(h: "Hooks") -> None:
    """Add this stage's hooks and inert entries to `h`. Stage 4.3a adds nothing."""
    pass
