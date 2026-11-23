"""The Movelist workspace's table: every row of the character's movelist page, edited in place.

A `ttk.Treeview` with one parent per section (Normals, Specials, ...) and one row per move of the page. Double-click a
cell (or press Enter on a row; F2 and Enter edit the cell last clicked) and an entry opens over it: Enter or leaving the
entry applies, Esc cancels, Tab applies and moves to the next editable cell of the row. The table holds no editor state:
`MovelistTable.set_rows` takes `MlRow`s, picking a row calls `on_pick(row)`, an edit calls `on_edit(row, field, text)`
and a cell the move has no place for calls `on_blocked(row, field)`.
"""
from __future__ import annotations

import tkinter as tk
from dataclasses import dataclass, field
from tkinter import ttk
from typing import Callable, Dict, List, Optional, Tuple

# (id, heading, width, stretch, editable); the tree column (#0) is the page's input and is read-only.
COLUMNS: Tuple[Tuple[str, str, int, bool, bool], ...] = (
    ("name", "Name", 190, True, True),
    ("properties", "Properties", 230, True, True),
    ("input", "Measure input", 110, False, True),
    ("setup", "Setup", 150, False, True),
    ("c", "[C] st/act/rec", 110, False, False),
    ("m", "[M]", 90, False, False),
)
EDITABLE = tuple(c[0] for c in COLUMNS if c[4])


@dataclass
class MlRow:
    key: str  # the entry's key (`state_groups.editor_key`)
    section: str  # "Normals", "Specials", ...
    page_input: str  # the move's command as the page prints it
    values: Dict[str, str]  # name / properties / input / setup / c / m, as shown
    editable: Dict[str, bool] = field(default_factory=dict)  # per editable field: whether this kind of move has a place for it
    ref: object = None  # the caller's own object for the row (the EditorMove)

    def signature(self) -> tuple:
        return (self.key, self.section, self.page_input, tuple(sorted(self.values.items())), tuple(sorted(self.editable.items())))


class MovelistTable(ttk.Frame):
    def __init__(
        self,
        parent: tk.Misc,
        on_pick: Callable[[MlRow], None],
        on_edit: Callable[[MlRow, str, str], None],
        on_blocked: Optional[Callable[[MlRow, str], None]] = None,
    ) -> None:
        super().__init__(parent)
        self.on_pick, self.on_edit, self.on_blocked = on_pick, on_edit, on_blocked
        self.rows: Dict[str, MlRow] = {}  # iid -> row
        self._sig: List[tuple] = []
        self._sections: Dict[str, str] = {}  # section -> parent iid
        self._syncing = False
        self._editor: Optional[ttk.Entry] = None
        self._edit_target: Optional[Tuple[str, str]] = None
        self._closing = False
        self._col = "name"  # the cell Enter / F2 edit: the one last clicked
        self.view = ttk.Treeview(self, columns=[c[0] for c in COLUMNS], show="tree headings", selectmode="browse", height=14)
        self.view.heading("#0", text="Input")
        self.view.column("#0", width=150, minwidth=90, stretch=False)
        for cid, text, width, stretch, _ed in COLUMNS:
            self.view.heading(cid, text=text)
            self.view.column(cid, width=width, minwidth=50, stretch=stretch, anchor="w")
        sb = ttk.Scrollbar(self, orient="vertical", command=self.view.yview)
        self.view.configure(yscrollcommand=sb.set)
        self.view.pack(side="left", fill="both", expand=True)
        sb.pack(side="right", fill="y")
        self.view.bind("<<TreeviewSelect>>", self._on_select)
        self.view.bind("<Double-1>", self._on_double)
        self.view.bind("<Button-1>", self._on_click, add="+")
        for seq in ("<Return>", "<KP_Enter>", "<F2>"):
            self.view.bind(seq, self._on_enter_key)

    # ---- rows ---------------------------------------------------------------------------------------------------

    def set_rows(self, rows: List[MlRow]) -> None:
        """Show these rows. The same rows with other values update in place (the selection and scroll stay); another set
        of rows is built again."""
        sig = [r.key for r in rows]
        if sig == [r.key for r in self.rows.values()] and self.rows:
            self.cancel_edit()
            for iid, r in zip(list(self.rows), rows):
                self.rows[iid] = r
                self.view.item(iid, text=r.page_input, values=self._cells(r))
            return
        self.cancel_edit()
        self._syncing = True
        try:
            sel = self.selected_key()
            self.view.delete(*self.view.get_children(""))
            self.rows, self._sections = {}, {}
            for i, r in enumerate(rows):
                parent = self._sections.get(r.section)
                if parent is None:
                    parent = self.view.insert("", "end", iid=f"sec{len(self._sections)}", text=r.section, open=True)
                    self._sections[r.section] = parent
                iid = f"row{i}"
                self.view.insert(parent, "end", iid=iid, text=r.page_input, values=self._cells(r))
                self.rows[iid] = r
            if sel is not None:
                self.select_key(sel, scroll=False)
        finally:
            self._syncing = False

    @staticmethod
    def _cells(r: MlRow) -> List[str]:
        return [r.values.get(c[0], "") for c in COLUMNS]

    def row_iid(self, key: str) -> Optional[str]:
        return next((iid for iid, r in self.rows.items() if r.key == key), None)

    def selected_key(self) -> Optional[str]:
        sel = self.view.selection()
        r = self.rows.get(sel[0]) if sel else None
        return r.key if r else None

    def select_key(self, key: Optional[str], scroll: bool = True) -> None:
        """Select the row of this key without picking it (the editor already has the move)."""
        iid = self.row_iid(key) if key else None
        self._syncing = True
        try:
            if iid is None:
                self.view.selection_set(())
            elif self.view.selection() != (iid,):
                self.view.selection_set(iid)
            if iid is not None and scroll:
                self.view.see(iid)
        finally:
            self._syncing = False

    def _on_select(self, _e=None) -> None:
        """A row was picked. A <<TreeviewSelect>> that `select_key` queued arrives here too: `on_pick` ignores a move
        that is already the selected one."""
        if self._syncing:
            return
        sel = self.view.selection()
        r = self.rows.get(sel[0]) if sel else None
        if r is not None:
            self.on_pick(r)

    def pick(self, key: str) -> None:
        """Select a row as if the user clicked it (the tests use this)."""
        iid = self.row_iid(key)
        if iid is None:
            return
        self._syncing = True
        try:
            self.view.selection_set(iid)
            self.view.see(iid)
        finally:
            self._syncing = False
        self.on_pick(self.rows[iid])

    # ---- editing ------------------------------------------------------------------------------------------------

    def _on_click(self, event: tk.Event) -> None:
        col = self._column_at(event.x)
        if col is not None:
            self._col = col

    def _column_at(self, x: int) -> Optional[str]:
        c = self.view.identify_column(x)
        if not c.startswith("#") or c == "#0":
            return None
        i = int(c[1:]) - 1
        return COLUMNS[i][0] if 0 <= i < len(COLUMNS) else None

    def _on_double(self, event: tk.Event) -> Optional[str]:
        if self.view.identify_region(event.x, event.y) != "cell":
            return None
        iid = self.view.identify_row(event.y)
        col = self._column_at(event.x)
        if iid in self.rows and col is not None:
            self.begin_edit(iid, col)
            return "break"
        return None

    def _on_enter_key(self, _e=None) -> str:
        sel = self.view.selection()
        if sel and sel[0] in self.rows:
            self.begin_edit(sel[0], self._col if self._col in EDITABLE else "name")
        return "break"

    def begin_edit(self, iid: str, col: str) -> bool:
        """Open the entry over the cell. False (and `on_blocked`) when the cell is read-only or the move has no place for it."""
        self.cancel_edit()
        r = self.rows.get(iid)
        if r is None or col not in COLUMNS_BY_ID:
            return False
        self._col = col if col in EDITABLE else self._col
        if col not in EDITABLE or not r.editable.get(col, False):
            if self.on_blocked is not None:
                self.on_blocked(r, col)
            return False
        self.view.selection_set(iid)  # picks the row (the Move workspace follows) before the entry opens
        self.view.see(iid)
        self.update_idletasks()
        x, y, w, h = self.view.bbox(iid, col) or (0, 0, 120, 22)  # no box while the window is not on screen: the logic still runs
        var = tk.StringVar(value=r.values.get(col, ""))
        ent = ttk.Entry(self.view, textvariable=var)
        ent.place(x=x, y=y, width=w, height=h)
        ent.var = var  # type: ignore[attr-defined]
        ent.original = var.get()  # type: ignore[attr-defined]
        ent.focus_set()
        ent.selection_range(0, "end")
        ent.icursor("end")
        ent.bind("<Return>", lambda _e: self._finish(True, advance=False))
        ent.bind("<KP_Enter>", lambda _e: self._finish(True, advance=False))
        ent.bind("<Escape>", lambda _e: self._finish(False))
        ent.bind("<Tab>", lambda _e: self._finish(True, advance=True))
        ent.bind("<FocusOut>", lambda _e: self._finish(True, advance=False))
        self._editor, self._edit_target = ent, (iid, col)
        return True

    @property
    def editing(self) -> Optional[Tuple[str, str]]:
        return self._edit_target if self._editor is not None else None

    def entry_text(self) -> str:
        return self._editor.var.get() if self._editor is not None else ""  # type: ignore[attr-defined]

    def set_entry_text(self, text: str) -> None:
        if self._editor is not None:
            self._editor.var.set(text)  # type: ignore[attr-defined]

    def cancel_edit(self) -> None:
        self._finish(False)

    def commit_edit(self) -> None:
        self._finish(True)

    def _finish(self, apply: bool, advance: bool = False) -> str:
        ent, target = self._editor, self._edit_target
        if ent is None or target is None or self._closing:
            return "break"
        self._closing = True
        try:
            text = ent.var.get()  # type: ignore[attr-defined]
            original = ent.original  # type: ignore[attr-defined]
            self._editor, self._edit_target = None, None
            ent.place_forget()
            ent.destroy()
            self.view.focus_set()
        finally:
            self._closing = False
        iid, col = target
        r = self.rows.get(iid)
        if apply and r is not None and text != original:
            self.on_edit(r, col, text)
        if advance and r is not None:
            nxt = self._next_editable(iid, col)
            if nxt is not None:
                self.after_idle(lambda: self.begin_edit(self.row_iid(r.key) or iid, nxt))
        return "break"

    def _next_editable(self, iid: str, col: str) -> Optional[str]:
        r = self.rows.get(iid)
        if r is None:
            return None
        order = [c for c in EDITABLE if r.editable.get(c, False)]
        if col in order and order.index(col) + 1 < len(order):
            return order[order.index(col) + 1]
        return None


COLUMNS_BY_ID = {c[0]: c for c in COLUMNS}
