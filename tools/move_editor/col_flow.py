"""Cells in columns that use the width, and one column when it is narrow (the inspector's merged tabs).

`ColumnFlow` is a frame that holds cells made in reading order (`cell()`); it grids them row by row, left to right, in as
many columns as fit at its width. Tk's Tab order is creation order, so the order the cells are made in is the order the
keyboard visits them and, by construction, the order they read in. The Character workspace does the same with
`char_panel.char_columns`; here the column count comes from the width of a cell instead of fixed thresholds.
"""
from __future__ import annotations

import tkinter as tk
from tkinter import ttk
from typing import List, Optional

MIN_CELL_WIDTH = 440  # the least a cell is given: a cell narrower than this wraps its text badly, so fewer columns are used


def flow_columns(width: int, cells: int, min_cell: int = MIN_CELL_WIDTH) -> int:
    """How many columns `cells` cells use at `width` pixels: as many as keep each at least `min_cell` wide, never more
    than there are cells, never fewer than one."""
    if cells <= 0:
        return 1
    return max(1, min(cells, width // max(1, min_cell)))


class ColumnFlow(ttk.Frame):
    def __init__(self, parent: tk.Misc, min_cell: int = MIN_CELL_WIDTH) -> None:
        super().__init__(parent)
        self.min_cell = min_cell
        self.cells: List[ttk.Frame] = []
        self.cols = 0
        self.pack(fill="x", anchor="n")
        self.bind("<Configure>", self._on_configure)

    def cell(self) -> ttk.Frame:
        """A new cell, after the ones made before it in reading order."""
        c = ttk.Frame(self)
        self.cells.append(c)
        self.layout(force=True)
        return c

    def width_now(self) -> int:
        w = self.winfo_width()
        return w if w > 1 else self.winfo_reqwidth()

    def layout(self, force: bool = False, width: Optional[int] = None) -> None:
        # a column is as wide as the widest cell wants to be (never less than min_cell), so the count follows the content
        want = max([self.min_cell] + [c.winfo_reqwidth() + 4 for c in self.cells])
        cols = flow_columns(self.width_now() if width is None else width, len(self.cells), want)
        if cols == self.cols and not force:
            return
        for c in self.cells:
            c.grid_forget()
        for i in range(max(self.cols, cols, 3)):
            self.columnconfigure(i, weight=1 if i < cols else 0, uniform="flowcell" if i < cols else "")
        for i, c in enumerate(self.cells):
            c.grid(row=i // cols, column=i % cols, sticky="new", padx=2)
        self.cols = cols

    def _on_configure(self, event: tk.Event) -> None:
        self.layout(width=event.width)


def wrap_rows(widths: List[int], available: int) -> List[List[int]]:
    """Item indexes in rows, in order: an item goes on the current row if it still fits, else it starts a new one (an
    item wider than the row is alone on its row). Narrow means one item per row."""
    rows: List[List[int]] = []
    used = 0
    for i, w in enumerate(widths):
        if rows and used + w <= available:
            rows[-1].append(i)
            used += w
        else:
            rows.append([i])
            used = w
    return rows


class WrapFlow(ttk.Frame):
    """Items of different widths laid out like words in a paragraph: side by side while they fit, one under the other
    when they do not. Items are made (`item(widget)`) in reading order, which is also the Tab order."""

    PAD = 4

    def __init__(self, parent: tk.Misc) -> None:
        super().__init__(parent)
        self.items: List[tk.Misc] = []
        self.rows: List[List[int]] = []
        self._pending: Optional[str] = None
        # The flow does not ask for the width of its widest row: a width that depends on how the items are arranged
        # would feed back into the arrangement (a window that shrinks to its content flips between two layouts). It
        # takes the width it is given and asks for the height of its rows, which is worked out in `layout`.
        self.grid_propagate(False)
        self.configure(width=1)
        self.bind("<Configure>", lambda e: self.layout(width=e.width))

    def add(self, widget: tk.Misc) -> tk.Misc:
        self.items.append(widget)
        self.layout()
        return widget

    def width_now(self) -> int:
        w = self.winfo_width()
        return w if w > 1 else sum(i.winfo_reqwidth() + self.PAD for i in self.items)  # not mapped yet: room for all

    def request_layout(self) -> None:
        """Lay out again once Tk has worked out the new sizes (an item folded or unfolded)."""
        if self._pending is None:
            self._pending = self.after_idle(self._do_pending)

    def _do_pending(self) -> None:
        self._pending = None
        try:
            self.layout(force=True)
        except tk.TclError:  # the window was destroyed before Tk was idle
            pass

    def layout(self, force: bool = False, width: Optional[int] = None) -> None:
        """Place the items row by row: each row shares the width out, every item keeping at least what it wants. (Placed,
        not gridded: a grid's columns are shared by all its rows, so a wide item in one row would squeeze the next.)"""
        avail = self.width_now() if width is None else width
        pad = self.PAD
        rows = wrap_rows([w.winfo_reqwidth() + pad for w in self.items], avail)
        y = 0
        for idx in rows:
            want = [self.items[i].winfo_reqwidth() + pad for i in idx]
            extra = max(0, avail - sum(want)) // len(idx)
            h = max(self.items[i].winfo_reqheight() for i in idx)
            x = 0
            for i, w in zip(idx, want):
                self.items[i].place(x=x + pad // 2, y=y, width=w - pad + extra, height=h)
                x += w + extra
            y += h + 2
        self.rows = rows
        self.configure(height=max(1, y))
