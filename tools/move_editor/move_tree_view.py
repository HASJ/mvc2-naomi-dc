"""The move tree of the Move workspace: a search box over a ttk.Treeview of `state_groups.MoveTree` (no editor state).

Folders hold entries (a move, a group of common animations, what is left of a group); an entry holds its items (the
animations it plays and the hit rows it uses). An item another entry lists too is marked with the entries that share it.
"""
from __future__ import annotations

import tkinter as tk
from tkinter import ttk
from typing import Callable, Dict, List, Optional, Tuple

from .state_groups import Entry, Folder, Item, MoveTree
from .tooltip import PointerTip

SHARED_MARK = "⇄"  # ⇄ in front of an item another entry lists as well
PickFn = Callable[[Entry, Optional[Item]], None]


def item_terms(item: Item) -> List[str]:
    """The strings a search matches an item against: its names, `grpNN`, `GG:AA`, and the hit row in decimal and hex."""
    g, a = item.ref
    terms = [item.name, item.raw]
    if item.kind == "anim":
        terms += [f"grp{g}", f"grp{g:02d}", f"{g}:{a}", f"{g:02d}:{a:02d}", f"{g}/{a}", f"anim {a}"]
    elif item.kind == "ver":
        terms += ["version", f"version {item.name}", item.key]
    else:
        terms += [f"hit row {g}", f"row {g}", f"{g}", f"0x{g:02x}", f"{g:x}"]
    return [t.lower() for t in terms]


def entry_terms(entry: Entry) -> List[str]:
    return [t.lower() for t in (entry.name, entry.input, entry.raw) if t]


def filter_tree(tree: MoveTree, query: str) -> List[Tuple[Folder, List[Tuple[Entry, List[Item]]]]]:
    """The folders, entries and items that match `query` (all of them when it is empty). An entry whose own name, input
    or raw name matches keeps all its items; otherwise only the items that match stay."""
    q = query.strip().lower()
    out: List[Tuple[Folder, List[Tuple[Entry, List[Item]]]]] = []
    for folder in tree.folders:
        rows: List[Tuple[Entry, List[Item]]] = []
        for entry in folder.entries:
            if not q or any(q in t for t in entry_terms(entry)) or q in folder.name.lower():
                rows.append((entry, list(entry.items)))
                continue
            hits = [i for i in entry.items if any(q in t for t in item_terms(i))]
            if hits:
                rows.append((entry, hits))
        if rows:
            out.append((folder, rows))
    return out


def match_list(tree: MoveTree, query: str, limit: int = 200) -> List[Tuple[str, Entry, Optional[Item]]]:
    """What the "go to" box lists for `query`: [(label, entry, item or None), ...] in tree order, entries first, then
    the animations and hit rows that match. It reads the same fields the tree search does (`filter_tree`)."""
    out: List[Tuple[str, Entry, Optional[Item]]] = []
    for folder, rows in filter_tree(tree, query):
        for entry, items in rows:
            label = entry.name + (f"   [{entry.input}]" if entry.input else "")
            out.append((f"{folder.name}  /  {label}", entry, None))
            q = query.strip().lower()
            for item in items:
                if q and not any(q in t for t in item_terms(item)):
                    continue  # the entry matched by its own name: its items are only listed when they match too
                kind = "hit row" if item.kind == "hit" else "version" if item.kind == "ver" else "animation"
                out.append((f"{folder.name}  /  {label}  /  {kind}: {item.name}  ({item.raw})", entry, item))
            if len(out) >= limit:
                return out[:limit]
    return out[:limit]


class MoveTreeView(ttk.Frame):
    """Search box + tree. `on_pick(entry, item)` runs when the user picks a row (item is None for an entry row)."""

    def __init__(self, parent: tk.Misc, on_pick: PickFn) -> None:
        super().__init__(parent)
        self.on_pick = on_pick
        self.tree: Optional[MoveTree] = None
        self.var_search = tk.StringVar()
        self._rows: Dict[str, Tuple[str, Entry, Optional[Item]]] = {}  # iid -> (kind, entry, item)
        self._last: Optional[str] = None  # the iid already dispatched or highlighted: a repeated <<TreeviewSelect>> is not a pick
        self._after: Optional[str] = None

        bar = ttk.Frame(self)
        bar.pack(fill="x", pady=(0, 3))
        ttk.Label(bar, text="Find:").pack(side="left")
        self.ent_search = ttk.Entry(bar, textvariable=self.var_search)
        self.ent_search.pack(side="left", fill="x", expand=True, padx=(3, 0))
        self.ent_search.bind("<Escape>", lambda _e: self.var_search.set(""))
        self.var_search.trace_add("write", lambda *_a: self._schedule())

        body = ttk.Frame(self)
        body.pack(fill="both", expand=True)
        self.view = ttk.Treeview(body, columns=("raw",), show="tree headings", selectmode="browse")
        self.view.heading("#0", text="Move / animation")
        self.view.heading("raw", text="Raw name")
        self.view.column("#0", width=240, minwidth=140, stretch=True)
        self.view.column("raw", width=170, minwidth=60, stretch=False)
        ys = ttk.Scrollbar(body, orient="vertical", command=self.view.yview)
        self.view.configure(yscrollcommand=self._on_scroll)
        self._ys = ys
        self.view.pack(side="left", fill="both", expand=True)
        ys.pack(side="right", fill="y")
        self.view.tag_configure("folder", font=("Segoe UI", 9, "bold"))
        self.apply_theme(None)
        self.view.bind("<<TreeviewSelect>>", self._on_select)
        # The raw column cuts a long note off, so hovering a row with a note shows the whole note (the tip's look is tooltip.py's).
        self.row_tip = PointerTip(self.view)
        self.view.bind("<Motion>", self._on_motion, add="+")
        self.view.bind("<Leave>", lambda _e: self.row_tip.hide(), add="+")
        self.view.bind("<MouseWheel>", lambda _e: self.row_tip.hide(), add="+")
        self.status = ttk.Label(self, text="", style="Muted.TLabel")
        self.status.pack(fill="x", pady=(3, 0))

    def apply_theme(self, theme) -> None:
        """Colour the shared-item rows with the theme's muted role (the default grey before a theme exists)."""
        self.view.tag_configure("shared", foreground=theme.c["muted"] if theme is not None else "#7a8699")

    # -- the note tip --------------------------------------------------
    def _on_motion(self, event: tk.Event) -> None:
        """Show the note of the row under the pointer (none for a folder, an entry, a row without a note, or the headings)."""
        iid = self.view.identify_row(event.y)  # "" over the headings and below the last row
        row = self._rows.get(iid)
        item = row[2] if row is not None else None
        self.row_tip.point(iid, item.note if item is not None else "", event.x_root, event.y_root)

    def _on_scroll(self, first: str, last: str) -> None:
        """The tree scrolled (wheel, scrollbar, keys): the row under a tip is no longer under the pointer."""
        self._ys.set(first, last)
        self.row_tip.hide()

    # -- content -------------------------------------------------------
    def set_tree(self, tree: MoveTree) -> None:
        self.tree = tree
        self.render()

    def _schedule(self) -> None:
        if self._after is not None:
            try:
                self.after_cancel(self._after)
            except tk.TclError:
                pass
        self._after = self.after(120, self.render)

    def render(self) -> None:
        """Fill the tree from `self.tree` and the search text. The selection is not kept (it is re-set by the editor)."""
        self._after = None
        self._last = None
        self.row_tip.hide()
        self.view.delete(*self.view.get_children(""))
        self._rows.clear()
        if self.tree is None:
            return
        q = self.var_search.get().strip()
        n_entries = n_items = 0
        for fi, (folder, rows) in enumerate(filter_tree(self.tree, q)):
            fid = self.view.insert("", "end", iid=f"f{fi}", text=f"{folder.name}  ({len(rows)})", open=True, tags=("folder",))
            for ei, (entry, items) in enumerate(rows):
                n_entries += 1
                label = entry.name + (f"   [{entry.input}]" if entry.input else "")
                eid = self.view.insert(fid, "end", iid=f"f{fi}e{ei}", text=label, values=(entry.raw,), open=bool(q))
                self._rows[eid] = ("entry", entry, None)
                for ii, item in enumerate(items):
                    n_items += 1
                    text = ("hit  " if item.kind == "hit" else "version  " if item.kind == "ver" else "fx  " if item.effect else "") + item.name
                    tags: Tuple[str, ...] = ()
                    if item.shared:
                        text = f"{SHARED_MARK} {text}"
                        tags = ("shared",)
                    iid = self.view.insert(eid, "end", iid=f"f{fi}e{ei}i{ii}", text=text, values=(item.raw + (f"  ({item.note})" if item.note else ""),), tags=tags)
                    self._rows[iid] = ("item", entry, item)
        self.status.configure(text=(f"{n_entries} entries, {n_items} items" + (f" match \"{q}\"" if q else "")
                                    + f"   {SHARED_MARK} = listed by another entry too"))

    # -- the keys ------------------------------------------------------
    def focus_search(self) -> None:
        """Ctrl+F: put the cursor in the search box with its text selected."""
        self.ent_search.focus_set()
        self.ent_search.selection_range(0, "end")
        self.ent_search.icursor("end")

    def set_search(self, text: str) -> None:
        """Set the search text and show the result now (a pending delayed render is dropped)."""
        self.var_search.set(text)  # its trace queues a delayed render; the one below replaces it
        if self._after is not None:
            try:
                self.after_cancel(self._after)
            except tk.TclError:
                pass
            self._after = None
        self.render()

    def goto(self, entry: Entry, item: Optional[Item] = None) -> bool:
        """Select `entry` (or one of its items) as if it were clicked, clearing the search first when it hides the row.
        True when the row was found."""
        def locate() -> Optional[str]:
            if item is None:
                return self.find(key=entry.key)
            return self.find(kind=item.kind, ref=item.ref, prefer_entry=entry.key)
        iid = locate()
        if iid is None and self.var_search.get().strip():
            self.set_search("")
            iid = locate()
        if iid is None:
            return False
        self.view.see(iid)
        self.pick(iid)
        return True

    def pick_focused(self) -> None:
        """Enter: select the row under the cursor (a folder row folds or unfolds)."""
        iid = self.view.focus() or (self.view.selection() or [""])[0]
        if not iid:
            return
        if iid not in self._rows:
            self.view.item(iid, open=not self.view.item(iid, "open"))
            return
        self._last = None
        self.view.selection_set(iid)
        self._on_select()

    def fold(self, opened: bool) -> None:
        """Left (opened=False) folds an open row, else goes to its parent; Right unfolds a folded row, else goes to its
        first child. The Treeview's own Left / Right do the first half; this adds the second and keeps it testable."""
        iid = self.view.focus() or (self.view.selection() or [""])[0]
        if not iid:
            kids = self.view.get_children("")
            if kids:
                self._go(kids[0])
            return
        kids = self.view.get_children(iid)
        if opened:
            if kids and not self.view.item(iid, "open"):
                self.view.item(iid, open=True)
            elif kids:
                self._go(kids[0])
        else:
            if kids and self.view.item(iid, "open"):
                self.view.item(iid, open=False)
            else:
                parent = self.view.parent(iid)
                if parent:
                    self._go(parent)

    def _go(self, iid: str) -> None:
        """Move the cursor to a row (a move or item row picks it, a folder row only highlights)."""
        self.view.focus(iid)
        self.view.see(iid)
        self._last = None
        self.view.selection_set(iid)
        self._on_select()

    # -- selection -----------------------------------------------------
    def _on_select(self, _evt=None) -> None:
        sel = self.view.selection()
        if not sel:
            return
        iid = sel[0]
        if iid == self._last:  # the editor moved the highlight itself, or this pick was already handled
            return
        self._dispatch(iid)
        self._last = self.view.selection()[0] if self.view.selection() else iid

    def _dispatch(self, iid: str) -> None:
        row = self._rows.get(iid)
        if row is None:  # a folder row
            return
        _kind, entry, item = row
        self.on_pick(entry, item)

    def pick(self, iid: str) -> None:
        """Select a row as if the user clicked it (the tests use this). The queued <<TreeviewSelect>> finds it handled."""
        self._last = None
        self.view.selection_set(iid)
        self.view.focus(iid)
        self._on_select()

    def find(self, key: Optional[str] = None, kind: Optional[str] = None, ref: Optional[Tuple[int, int]] = None,
             prefer_entry: Optional[str] = None) -> Optional[str]:
        """The iid of an entry (by key), or of an item (by kind and ref; the one under `prefer_entry` first)."""
        found: Optional[str] = None
        for iid, (rk, entry, item) in self._rows.items():
            if item is None:
                if key is not None and kind is None and entry.key == key:
                    return iid
                continue
            if kind is not None and item.kind == kind and item.ref == ref:
                if prefer_entry is None or entry.key == prefer_entry:
                    return iid
                found = found or iid
        return found

    def highlight(self, iid: Optional[str]) -> None:
        """Move the highlight to `iid` without calling `on_pick`."""
        if iid is None or iid not in self._rows or self.view.selection() == (iid,):
            return
        self._last = iid
        self.view.selection_set(iid)
        self.view.see(iid)

    def iids(self, kind: str = "entry") -> List[str]:
        return [i for i, (k, _e, _it) in self._rows.items() if k == kind]
