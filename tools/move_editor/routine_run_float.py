"""Stage 4.3b of the routine run: the float32 evaluator and the landing calls (`routine_run.Hooks.expr`, `calls`,
`inert`). Stage 4.3a leaves this module a stub; the core imports it and calls `install` once."""

from __future__ import annotations

from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from .routine_run import Hooks


def install(h: "Hooks") -> None:
    """Add this stage's evaluator, calls and inert entries to `h`. Stage 4.3a adds nothing."""
    pass
