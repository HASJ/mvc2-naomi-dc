"""The keyboard commands of the move editor that are not a button's own: moving around (find, go to, workspaces,
inspector tabs), the canvas box keys, zoom and layers, and the F1 sheet. `KeyActionsMixin` is mixed into
`MoveEditorApp`; `keymap.KEYS` says which key runs which command, `MoveEditorApp._key_actions` says which method.

The box keys go through the same undo path as the mouse: one snapshot before the edit. Holding an arrow key would
fill the 60-step undo stack, so presses of the same kind on the same box within a second share one snapshot.
"""
from __future__ import annotations

import time
import tkinter as tk
from tkinter import ttk
from typing import Callable, Dict, List, Optional, Tuple

from . import keymap
from .constants import BOX_MASK
from .move_tree_view import match_list

BURST_SECONDS = 1.0  # presses closer than this on the same box are one undo step
STEP = 1  # a box key moves or resizes this many units; Shift makes it STEP_BIG
STEP_BIG = 8
ZOOM_MIN, ZOOM_MAX = 1, 8  # the Zoom spinbox's range
ARROW_DELTA = {"Left": (-1, 0), "Right": (1, 0), "Up": (0, -1), "Down": (0, 1)}  # screen direction: (dx, dy)


class KeyActionsMixin:
    """Methods use these attributes of the editor: root, workspaces, ws_* pages, insp, move_tree, canvas, theme,
    selected_box_slot, var_*, char_data, undo_stack and the `_push_undo` / `_redraw_canvas` / `set_status` helpers."""

    # -- state (set in the editor's __init__ through `_init_key_state`) ---------------------------------------------
    def _init_key_state(self) -> None:
        self._key_ctx: Tuple[str, int] = ("", 0)  # (keysym, state) of the key that is running a command
        self._box_burst: Optional[Tuple[object, float, Tuple[int, str, str]]] = None  # (undo snapshot, time, what)
        self.goto_win: Optional[tk.Toplevel] = None
        self.help_win: Optional[tk.Toplevel] = None

    def _key_shift(self) -> bool:
        return bool(self._key_ctx[1] & 0x1)

    # -- find, go to, workspaces, inspector tabs ---------------------------------------------------------------------
    def _show_move_workspace(self) -> None:
        if str(self.workspaces.select()) != str(self.ws_move):
            self.workspaces.select(self.ws_move)

    def key_find(self) -> None:
        """Ctrl+F: the move search, with its text selected."""
        self._show_move_workspace()
        self.move_tree.focus_search()
        self.set_status("Find: type to narrow the move tree, Esc clears the search.")

    def key_workspace(self, n: int) -> None:
        """Ctrl+1 .. Ctrl+5."""
        tabs = self.workspaces.tabs()
        if not 1 <= n <= len(tabs):
            return
        self.workspaces.select(tabs[n - 1])
        self.set_status(f"Workspace: {self.workspaces.tab(tabs[n - 1], 'text')}.")

    def key_inspector(self, delta: int) -> None:
        """Ctrl+Tab / Ctrl+Shift+Tab: the next / previous inspector tab (the Move workspace is shown first)."""
        self._show_move_workspace()
        tabs = self.insp.tabs()
        if not tabs:
            return
        cur = tabs.index(str(self.insp.select())) if str(self.insp.select()) in tabs else 0
        nxt = tabs[(cur + delta) % len(tabs)]
        self.insp.select(nxt)
        self.set_status(f"Inspector: {self.insp.tab(nxt, 'text')}.")

    def key_inspector_next(self) -> None:
        self.key_inspector(1)

    def key_inspector_prev(self) -> None:
        self.key_inspector(-1)

    def key_workspace_n(self, n: int) -> Callable[[], None]:
        return lambda: self.key_workspace(n)

    # -- the move tree keys -------------------------------------------------------------------------------------------
    def key_tree_pick(self) -> None:
        self.move_tree.pick_focused()

    def key_tree_fold(self) -> None:
        self.move_tree.fold(False)

    def key_tree_unfold(self) -> None:
        self.move_tree.fold(True)

    # -- Ctrl+P: go to ------------------------------------------------------------------------------------------------
    def goto_results(self, query: str) -> list:
        """What the go-to box lists for `query` (the tree search's own matching): [(label, entry, item or None), ...]."""
        tree = self.move_tree.tree
        return match_list(tree, query) if tree is not None else []

    def key_goto(self) -> None:
        """Ctrl+P: a box that lists the moves, groups, animations and hit rows matching what you type; Enter selects the
        highlighted one, Up / Down move the highlight, Esc closes."""
        if self.goto_win is not None:
            try:
                self.goto_win.deiconify()
                self.goto_win.lift()
                self.goto_entry.focus_set()
                return
            except tk.TclError:
                self.goto_win = None
        self._show_move_workspace()
        win = tk.Toplevel(self.root)
        win.title("Go to")
        win.transient(self.root)
        win.geometry("720x380")
        self.goto_win = win
        c = self.theme.c
        top = ttk.Frame(win, padding=8)
        top.pack(fill="both", expand=True)
        ttk.Label(top, text="Move, group, animation (grp06, 6:2) or hit row:").pack(anchor="w")
        var = tk.StringVar()
        self.goto_var = var
        ent = ttk.Entry(top, textvariable=var)
        ent.pack(fill="x", pady=(2, 6))
        self.goto_entry = ent
        body = ttk.Frame(top)
        body.pack(fill="both", expand=True)
        lst = tk.Listbox(body, activestyle="none", exportselection=False, bg=c["field_bg"], fg=c["field_fg"],
                         selectbackground=c["select"], selectforeground=c["select_fg"], highlightthickness=1,
                         highlightbackground=c["border"], highlightcolor=c["focus"], borderwidth=0)
        ys = ttk.Scrollbar(body, orient="vertical", command=lst.yview)
        lst.configure(yscrollcommand=ys.set)
        lst.pack(side="left", fill="both", expand=True)
        ys.pack(side="right", fill="y")
        self.goto_list = lst
        hint = ttk.Label(top, text="Enter selects, Up / Down move, Esc closes.", style="Muted.TLabel")
        hint.pack(anchor="w", pady=(4, 0))
        self._goto_rows: List[tuple] = []

        def refill(*_a) -> None:
            self._goto_rows = self.goto_results(var.get())
            lst.delete(0, "end")
            for label, _e, _i in self._goto_rows:
                lst.insert("end", label)
            if self._goto_rows:
                lst.selection_set(0)
                lst.activate(0)
            hint.configure(text=(f"{len(self._goto_rows)} match(es). " if var.get().strip() else "") + "Enter selects, Up / Down move, Esc closes.")

        def move(delta: int) -> str:
            n = lst.size()
            if n:
                cur = lst.curselection()
                i = max(0, min(n - 1, (cur[0] if cur else -1) + delta))
                lst.selection_clear(0, "end")
                lst.selection_set(i)
                lst.activate(i)
                lst.see(i)
            return "break"

        var.trace_add("write", refill)
        ent.bind("<Up>", lambda _e: move(-1))
        ent.bind("<Down>", lambda _e: move(1))
        ent.bind("<Prior>", lambda _e: move(-8))
        ent.bind("<Next>", lambda _e: move(8))
        ent.bind("<Return>", lambda _e: self.goto_choose())
        lst.bind("<Return>", lambda _e: self.goto_choose())
        lst.bind("<Double-Button-1>", lambda _e: self.goto_choose())
        for w in (win, ent, lst):
            w.bind("<Escape>", lambda _e: self.goto_close())
        win.protocol("WM_DELETE_WINDOW", self.goto_close)
        refill()
        ent.focus_set()

    def goto_choose(self, index: Optional[int] = None) -> str:
        """Enter in the go-to box: select the highlighted match (or row `index`) in the move tree and close the box."""
        if index is None:
            cur = self.goto_list.curselection()
            index = cur[0] if cur else 0
        if not 0 <= index < len(self._goto_rows):
            return "break"
        _label, entry, item = self._goto_rows[index]
        self.goto_close()
        if not self.move_tree.goto(entry, item):
            self.set_status(f"'{entry.name}' is not in the tree.")
        else:
            self.set_status(f"Went to {entry.name}" + (f" / {item.name}." if item is not None else "."))
        return "break"

    def goto_close(self) -> None:
        win, self.goto_win = self.goto_win, None
        if win is not None:
            try:
                win.destroy()
            except tk.TclError:
                pass

    # -- F1: the sheet ---------------------------------------------------------------------------------------------------
    def key_help(self) -> None:
        """F1: every shortcut, grouped by where it works. Generated from keymap.KEYS, so it cannot drift from the keys."""
        if self.help_win is not None:
            try:
                self.help_win.deiconify()
                self.help_win.lift()
                self.help_win.focus_set()
                return
            except tk.TclError:
                self.help_win = None
        win = tk.Toplevel(self.root)
        win.title("Keyboard shortcuts")
        win.transient(self.root)
        win.geometry("760x640")
        self.help_win = win
        c = self.theme.c
        frame = ttk.Frame(win, padding=6)
        frame.pack(fill="both", expand=True)
        txt = tk.Text(frame, wrap="word", font=("Segoe UI", 10), bg=c["field_bg"], fg=c["field_fg"], borderwidth=0,
                      highlightthickness=1, highlightbackground=c["border"], highlightcolor=c["focus"], padx=10, pady=8,
                      tabs=("150",), spacing1=2)
        ys = ttk.Scrollbar(frame, orient="vertical", command=txt.yview)
        txt.configure(yscrollcommand=ys.set)
        ys.pack(side="right", fill="y")
        txt.pack(side="left", fill="both", expand=True)
        txt.tag_configure("h", font=("Segoe UI", 11, "bold"), spacing1=12, spacing3=3)
        txt.tag_configure("k", font=("Consolas", 10, "bold"))
        for heading, rows in keymap.sheet():
            txt.insert("end", heading + "\n", "h")
            for accel, what in rows:
                txt.insert("end", accel, "k")
                txt.insert("end", "\t" + what + "\n")
        txt.insert("end", "\nA text or number field keeps the keys it edits with (Ctrl+Z in a text box edits the text; Home, End, Space "
                          "and the other playback keys act when focus is not in a field).\n")
        txt.configure(state="disabled")
        self.help_text = txt
        for w in (win, txt):
            w.bind("<Escape>", lambda _e: self.help_close())
            w.bind("<F1>", lambda _e: self.help_close())
        win.protocol("WM_DELETE_WINDOW", self.help_close)
        txt.focus_set()

    def help_close(self) -> None:
        win, self.help_win = self.help_win, None
        if win is not None:
            try:
                win.destroy()
            except tk.TclError:
                pass

    # -- the canvas box keys --------------------------------------------------------------------------------------------
    def _frame_slots(self) -> List[str]:
        """The slots that hold a box on the current frame, in the layer bar's order (the pushbox always does)."""
        fr = self._current_frame()
        if not fr or not self.char_data:
            return []
        fb = self._get_frame_box(fr.box)
        from .app import BOX_SLOT_ORDER  # lazily: app imports this module
        return [s for s in BOX_SLOT_ORDER if s == "push_box" or (self._get_slot_raw(fb, s) & BOX_MASK) > 0]

    def key_box_cycle(self, delta: int) -> None:
        """Tab / Shift+Tab: the next / previous box of the frame becomes the selected one."""
        slots = self._frame_slots()
        if not slots:
            return
        cur = slots.index(self.selected_box_slot) if self.selected_box_slot in slots else (-1 if delta > 0 else 0)
        slot = slots[(cur + delta) % len(slots)]
        self.selected_box_slot = slot
        self.var_hb_slot.set(slot)
        self._sync_hitbox_fields_to_ui()
        self._redraw_canvas()
        fr = self._current_frame()
        idx, _hb = self._resolve_box_for_slot(self._get_frame_box(fr.box), slot)
        self.set_status(f"Selected {slot} (HitBox #{idx}); box {slots.index(slot) + 1} of {len(slots)}.")

    def key_box_next(self) -> None:
        self.key_box_cycle(1)

    def key_box_prev(self) -> None:
        self.key_box_cycle(-1)

    def _box_undo(self, what: str) -> None:
        """One undo snapshot for a burst of presses of the same kind on the same box."""
        now = time.monotonic()
        key = (self.current_frame_idx, self.selected_box_slot, what)
        b = self._box_burst
        top = self.undo_stack[-1] if self.undo_stack else None
        if b is not None and top is not None and top is b[0] and b[2] == key and now - b[1] < BURST_SECONDS:
            self._box_burst = (b[0], now, key)
            return
        self._push_undo()
        self._box_burst = (self.undo_stack[-1] if self.undo_stack else None, now, key)

    def _nudge_box(self, dx: int, dy: int, dw: int, dh: int, what: str) -> bool:
        """Move (dx, dy: screen units, +x right, +y down) or resize (dw, dh: half-width and half-height) the selected box.
        A shared box is cloned first when "Clone Shared on Edit" is on, like a drag. False when there is nothing to edit."""
        fr = self._current_frame()
        if not fr or not self.char_data:
            return False
        slot = self.selected_box_slot
        fb = self._get_frame_box(fr.box)
        idx, hb = self._resolve_box_for_slot(fb, slot)
        if hb is None or idx <= 0:
            self.set_status(f"{slot} has no box on this frame: Insert adds one.")
            return False
        self._box_undo(what)
        self._drag_cloned_done = False
        self._ensure_unshared_for_drag()
        self._drag_cloned_done = False
        fr = self._current_frame()
        fb = self._get_frame_box(fr.box)
        idx, hb = self._resolve_box_for_slot(fb, slot)
        face_right = bool(self.var_face_right.get())
        if dx:
            hb.x += -dx if face_right else dx
        if dy:
            hb.y += -dy if slot == "push_box" else dy
        if dw:
            hb.w = max(1, hb.w + dw)
        if dh:
            hb.h = max(1, hb.h + dh)
        self.dirty_data = True
        self._sync_hitbox_fields_to_ui()
        self._redraw_canvas()
        self.set_status(f"{slot} (HitBox #{idx}): x {hb.x}, y {hb.y}, half-width {hb.w}, half-height {hb.h}.")
        return True

    def key_box_move(self) -> None:
        """Arrow keys: move the selected box 1 unit (Shift: 8) in the direction of the arrow on the screen."""
        d = ARROW_DELTA.get(self._key_ctx[0])
        if d is None:
            return
        n = STEP_BIG if self._key_shift() else STEP
        self._nudge_box(d[0] * n, d[1] * n, 0, 0, "move")

    def key_box_resize(self) -> None:
        """Alt+arrows: Right / Left widen / narrow the selected box and Down / Up make it taller / shorter, 1 unit of
        half-width or half-height (Shift: 8), like dragging an edge but keeping the box centred."""
        d = ARROW_DELTA.get(self._key_ctx[0])
        if d is None:
            return
        n = STEP_BIG if self._key_shift() else STEP
        self._nudge_box(0, 0, d[0] * n, d[1] * n, "resize")

    def key_box_delete(self) -> None:
        """Delete: take the selected box off the frame's slot (the box row stays in the file, as the Remove button does)."""
        if self.selected_box_slot == "push_box":
            self.set_status("The pushbox cannot be removed; set its width and height to 0 if needed.")
            return
        fr = self._current_frame()
        if not fr or not self.char_data:
            return
        fb = self._get_frame_box(fr.box)
        if (self._get_slot_raw(fb, self.selected_box_slot) & BOX_MASK) == 0:
            self.set_status(f"{self.selected_box_slot} has no box on this frame.")
            return
        self._remove_box_from_slot()

    def key_box_add(self) -> None:
        """Insert: a new default box in the selected slot (it replaces the slot's box, as the Add button does)."""
        if self.selected_box_slot == "push_box":
            self.set_status("The pushbox always exists; edit its numbers or move it with the arrows.")
            return
        self._add_box_to_slot()

    def toggle_layer(self, n: int) -> None:
        """Show or hide layer `n` (1 to 8), numbered in the order of the layer bar."""
        from .app import BOX_SLOT_ORDER
        if not 1 <= n <= len(BOX_SLOT_ORDER):
            return
        slot = BOX_SLOT_ORDER[n - 1]
        var = self.var_show_layer[slot]
        var.set(not var.get())
        self._redraw_canvas()
        self.set_status(f"Layer {n} ({slot}): {'shown' if var.get() else 'hidden'}.")

    def key_layer(self) -> None:
        """1 to 8: show or hide that layer."""
        k = self._key_ctx[0]
        if k.isdigit():
            self.toggle_layer(int(k))

    def _zoom(self, delta: int) -> None:
        z = max(ZOOM_MIN, min(ZOOM_MAX, int(self.var_zoom.get() or 3) + delta))
        self.var_zoom.set(z)
        self._redraw_canvas()
        self.set_status(f"Zoom {z}.")

    def key_zoom_in(self) -> None:
        self._zoom(1)

    def key_zoom_out(self) -> None:
        self._zoom(-1)

    # -- the tooltips end with their key ------------------------------------------------------------------------------
    def _add_key_hints(self) -> None:
        """Add "Key: ..." to the tooltip of each control that has a shortcut (once; not when the text already names it)."""
        hints: Dict[object, str] = {
            self.btn_undo: keymap.accel("undo"),
            self.btn_redo: keymap.accel("redo"),
            self.btn_save: keymap.accel("save"),
            self.btn_test_game: keymap.accel("test_game"),
            self.btn_measure: keymap.accel("measure"),
            self.move_tree.ent_search: keymap.accel("find") + " (Ctrl+P: go to)",
            self.move_tree.view: "Enter selects, Left / Right fold",
            self.canvas: "Tab / Shift+Tab select a box, arrows move it (Shift: 8), Alt+arrows resize, Delete removes, "
                         "Insert adds, 1-8 layers, + / - zoom",
        }
        for widget, hint in hints.items():
            tip = getattr(widget, "_mv_tooltip", None)
            if tip is None or not hint or "Key: " in tip.text:
                continue
            if hint in tip.text:
                continue
            tip.text = tip.text.rstrip() + f"\nKey: {hint}"
