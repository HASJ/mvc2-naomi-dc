"""A titled group whose header folds and unfolds its body (the frame fields under the canvas: Timing, Look, ...).

The header is a focusable label: a click or Enter / Space on it folds the group, and the focused header is drawn in the
accent colour so the keyboard user can see where they are. `FoldGroup.body` is the frame the fields go in.
"""
from __future__ import annotations

import tkinter as tk
from tkinter import ttk
from typing import Callable, Optional

OPEN_MARK = "▾"    # ▾
FOLDED_MARK = "▸"  # ▸


class FoldGroup(ttk.LabelFrame):
    def __init__(self, parent: tk.Misc, title: str, on_change: Optional[Callable[["FoldGroup"], None]] = None,
                 padding=(4, 1)) -> None:
        super().__init__(parent, padding=padding)
        self.title = title
        self.on_change = on_change
        self.folded = False
        self.header = ttk.Label(self, text=self._text(), style="Plain.TLabel", takefocus=True, cursor="hand2")
        self.configure(labelwidget=self.header)
        self.body = ttk.Frame(self)
        self.body.pack(fill="both", expand=True)
        # Tk keeps a master's last requested size when its last slave is forgotten, so a folded group would stay as big
        # as it was. A 1x1 stub in its place makes the group ask for just its header.
        self._stub = ttk.Frame(self, width=1, height=1)
        self.header.bind("<Button-1>", self._click)
        for seq in ("<Return>", "<KP_Enter>", "<space>"):
            self.header.bind(seq, self._key)
        self.header.bind("<FocusIn>", lambda _e: self.header.configure(style="Accent.TLabel"))
        self.header.bind("<FocusOut>", lambda _e: self.header.configure(style="Plain.TLabel"))

    def _text(self) -> str:
        return f"{FOLDED_MARK} {self.title}" if self.folded else f"{OPEN_MARK} {self.title}"

    def _click(self, _e=None) -> str:
        self.header.focus_set()
        self.toggle()
        return "break"

    def _key(self, _e=None) -> str:
        self.toggle()
        return "break"

    def toggle(self) -> None:
        self.set_folded(not self.folded)

    def set_folded(self, folded: bool, notify: bool = True) -> None:
        """Fold or unfold. `notify` calls `on_change` (the editor remembers the folded set); a restore passes False."""
        if folded == self.folded:
            return
        self.folded = folded
        if folded:
            self.body.pack_forget()
            self._stub.pack()
        else:
            self._stub.pack_forget()
            self.body.pack(fill="both", expand=True)
        self.header.configure(text=self._text())
        if notify and self.on_change is not None:
            self.on_change(self)
