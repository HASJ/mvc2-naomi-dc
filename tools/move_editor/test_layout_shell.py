"""Tests of the editor's shell (layout C): the workspaces, the move tree, the theme and the keyboard.

The window is built withdrawn (never shown, so it cannot take focus), as the other editor tests do.
Run from tools/:  python -m unittest move_editor.test_layout_shell
"""
from __future__ import annotations

import re
import tkinter as tk
import unittest
from pathlib import Path
from tkinter import ttk
from typing import Iterator, List

from move_editor import keymap
from move_editor.app import MoveEditorApp, find_repo_root


def _walk(w: tk.Misc) -> Iterator[tk.Misc]:
    yield w
    for c in w.winfo_children():
        yield from _walk(c)


def _first_multi_frame_action(app: MoveEditorApp):
    for a in app.char_data.actions:
        seq = app.char_data.sequences.get(a.seq_name)
        if seq is not None and len(seq.frames()) >= 3:
            return a
    raise AssertionError("no action with three frames")


class LayoutShellTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.repo = find_repo_root()
        cls.root = tk.Tk()
        cls.root.withdraw()
        cls.app = MoveEditorApp(cls.root, cls.repo)
        cls.root.update()

    @classmethod
    def tearDownClass(cls) -> None:
        cls.root.destroy()

    def setUp(self) -> None:
        self.app.load_char(0x00, prompt_dirty=False)
        self.root.update()

    # -- structure -------------------------------------------------------------------------------------------------
    def test_five_workspaces(self) -> None:
        tabs = [self.app.workspaces.tab(t, "text") for t in self.app.workspaces.tabs()]
        self.assertEqual(tabs, ["Move", "Character", "Assists & Timers", "Movelist", "Gauge tables"])
        self.assertEqual(len(self.app.workspace_pages), 5)

    def test_inspector_tabs(self) -> None:
        names = [self.app.insp.tab(t, "text") for t in self.app.insp.tabs()]
        self.assertEqual(names, ["Hit", "Guard & Stun", "Knockback", "Bounce", "Gauge", "Cancels", "Other"])

    def test_menus_hold_the_toolbar_commands(self) -> None:
        menubar = self.root.nametowidget(self.root.cget("menu"))
        labels = [menubar.entrycget(i, "label") for i in range(menubar.index("end") + 1)]
        self.assertEqual(labels, ["File", "Edit", "Build", "View", "Box", "Help"])

    def test_no_hard_coded_grey_left(self) -> None:
        src = (Path(__file__).parent / "app.py").read_text(encoding="utf-8")
        self.assertNotIn("#555555", src)

    def test_keymap_has_no_clashes(self) -> None:
        self.assertEqual(keymap.clashes(), {})

    # -- the move tree ---------------------------------------------------------------------------------------------
    def test_picking_a_tree_item_selects_that_state(self) -> None:
        app = self.app
        iid = None
        for i in app.move_tree.iids("item"):
            row = app.move_tree._rows[i]
            if row[2].kind == "anim":
                iid = i
                ref = row[2].ref
                break
        self.assertIsNotNone(iid, "the tree has no animation item")
        app.move_tree.pick(iid)
        self.root.update()
        self.assertEqual((app.current_action.group, app.current_action.anim_idx), tuple(ref))

    def test_tree_search_narrows(self) -> None:
        tree = self.app.move_tree
        before = len(tree.iids("entry"))
        tree.var_search.set("zzzz-no-such-move")
        tree.render()  # the box renders after a short delay; render now
        try:
            self.assertLess(len(tree.iids("entry")), before)
        finally:
            tree.var_search.set("")
            tree.render()
        self.assertEqual(len(tree.iids("entry")), before)

    # -- the theme -------------------------------------------------------------------------------------------------
    def test_theme_switches_both_ways(self) -> None:
        app = self.app
        app.set_theme("light")
        self.root.update()
        light = dict(app.theme.c)
        self.assertFalse(app.theme.dark)
        self.assertEqual(app.canvas.cget("bg"), light["canvas_bg"])
        self.assertEqual(app.timeline.cget("bg"), light["tl_bg"])
        app.set_theme("dark")
        self.root.update()
        dark = dict(app.theme.c)
        self.assertTrue(app.theme.dark)
        self.assertNotEqual(light["bg"], dark["bg"])
        self.assertEqual(app.canvas.cget("bg"), dark["canvas_bg"])
        self.assertEqual(app.timeline.cget("bg"), dark["tl_bg"])
        self.assertEqual(app.txt_traits.cget("bg"), dark["field_bg"])
        app.set_theme("light")
        self.root.update()
        self.assertEqual(app.canvas.cget("bg"), light["canvas_bg"])
        app.set_theme("follow")

    # -- the keyboard ----------------------------------------------------------------------------------------------
    def _check_reading_order(self, label: str, box: tk.Misc) -> int:
        """Tab goes by widget creation order (depth first): the widgets that take Tab must come top to bottom, and left to
        right inside a row. Returns how many widgets were checked."""
        focusable = [w for w in _walk(box) if self._takes_tab(w)]
        rows: List[List[int]] = []
        for w in focusable:
            y, x = w.winfo_rooty(), w.winfo_rootx()
            if (y, x) == (0, 0):
                continue  # the drawing canvas: a withdrawn window gives it no position; its place is checked by index
            if rows and abs(rows[-1][0] - y) <= 8:
                rows[-1].append(x)
            else:
                rows.append([y, x])
        ys = [r[0] for r in rows]
        self.assertEqual(ys, sorted(ys), f"{label}: Tab leaves a row and goes back up")
        for r in rows:
            self.assertEqual(r[1:], sorted(r[1:]), f"{label}: Tab goes right to left inside a row (y={r[0]})")
        return len(focusable)

    def test_tab_order_of_each_pane_follows_reading_order(self) -> None:
        app = self.app
        app.workspaces.select(app.ws_move)
        self.root.update_idletasks()
        self.root.update()
        counts = {}
        for name, box, _target in app._panes():
            if name == "inspector":
                n = 0
                for tab in app.insp.tabs():
                    app.insp.select(tab)
                    self.root.update_idletasks()
                    n += self._check_reading_order(f"inspector / {app.insp.tab(tab, 'text')}", self.root.nametowidget(tab))
                counts[name] = n
            elif name == "timeline":  # the player and frame fields on the left, the move timeline on the right: two columns
                counts[name] = sum(self._check_reading_order(f"timeline / {c}", c) for c in box.winfo_children())
            else:
                counts[name] = self._check_reading_order(name, box)
        order = [w for w in _walk(app._pane_centre) if self._takes_tab(w)]
        self.assertIn(app.canvas, order)
        at = order.index(app.canvas)
        self.assertTrue(0 < at < len(order) - 1, "the canvas is first or last: it should sit between the toggles and the box editor")
        self.assertEqual(order[at - 1].winfo_class(), "TCheckbutton")  # the last layer toggle
        self.assertIn(order[at + 1].winfo_class(), ("TCombobox", "TSpinbox"))  # the first field of the box editor
        for name, n in counts.items():
            self.assertGreaterEqual(n, 2, f"the {name} pane has {n} Tab stops: the check saw nothing")

    @staticmethod
    def _takes_tab(w: tk.Misc) -> bool:
        try:
            if w.winfo_class() in ("Frame", "TFrame", "Labelframe", "TLabelframe", "Label", "TLabel", "TNotebook",
                                   "TPanedwindow", "Panedwindow", "Scrollbar", "TScrollbar", "Canvas"):
                if w.winfo_class() != "Canvas" or str(w.cget("takefocus")) in ("0", ""):
                    return False
            return bool(w.winfo_manager()) and str(w.cget("takefocus")) != "0" and w.winfo_width() > 1
        except (tk.TclError, AttributeError):
            return False

    def test_f6_cycles_the_four_panes(self) -> None:
        app = self.app
        app.workspaces.select(app.ws_move)
        # a withdrawn window has no focus, so test the order the panes are cycled in rather than the live focus
        self.assertEqual([n for n, _b, _t in app._panes()], ["tree", "canvas", "inspector", "timeline"])
        self.assertTrue(app.press_key("F6"))
        self.assertTrue(app.press_key("Shift-F6"))

    def _frame_spin(self) -> ttk.Spinbox:
        app = self.app
        for w in _walk(app._pane_dock):
            if isinstance(w, ttk.Spinbox) and str(w.cget("textvariable")) == str(app.var_fr_ctr):
                return w
        raise AssertionError("no Duration spinbox")

    def test_frame_field_applies_on_focus_loss(self) -> None:
        app = self.app
        a = _first_multi_frame_action(app)
        app._jump_to_state(a.group, a.anim_idx, sync_hit=False)
        self.root.update()
        sp = self._frame_spin()
        fr = app._current_frame()
        new = (fr.ctr % 100) + 5
        sp.event_generate("<FocusIn>")
        app.var_fr_ctr.set(new)
        sp.event_generate("<FocusOut>")
        self.root.update()
        self.assertEqual(app._current_frame().ctr, new & 0xFF)

    def test_unusable_frame_value_turns_the_field_red(self) -> None:
        app = self.app
        a = _first_multi_frame_action(app)
        app._jump_to_state(a.group, a.anim_idx, sync_hit=False)
        sp = self._frame_spin()
        before = app._current_frame().ctr
        sp.event_generate("<FocusIn>")
        sp.delete(0, "end")
        sp.insert(0, "banana")
        sp._mv_commit("return")  # a key event goes to the focused widget, and a withdrawn window has none
        self.root.update()
        self.assertTrue(sp.instate(["invalid"]))
        self.assertIn("banana", app.var_status.get())
        self.assertEqual(app._current_frame().ctr, before)
        sp.insert(0, "")
        app.var_fr_ctr.set(before)
        sp._mv_commit("return")
        self.assertFalse(sp.instate(["invalid"]), "a usable value clears the red state")

    def test_ctrl_z_in_the_traits_box_does_not_run_the_editors_undo(self) -> None:
        app = self.app
        ran: List[str] = []
        real = app._key_handlers["undo"]
        app._key_handlers["undo"] = lambda: ran.append("undo")
        try:
            self.assertFalse(app.press_key("Control-z", widget=app.txt_traits))
            self.assertEqual(ran, [])
            self.assertTrue(app.press_key("Control-z", widget=app.canvas))
            self.assertEqual(ran, ["undo"])
            self.assertFalse(app.press_key("Control-y", widget=app.txt_traits))
        finally:
            app._key_handlers["undo"] = real

    def test_playback_keys_move_the_frame(self) -> None:
        app = self.app
        a = _first_multi_frame_action(app)
        app._jump_to_state(a.group, a.anim_idx, sync_hit=False)
        n = len(app._current_frames())
        app.press_key("Home")
        self.assertEqual(app.current_frame_idx, 0)
        app.press_key("period")
        self.assertEqual(app.current_frame_idx, 1)
        app.press_key("comma")
        self.assertEqual(app.current_frame_idx, 0)
        app.press_key("End")
        self.assertEqual(app.current_frame_idx, n - 1)
        app.press_key("space")
        self.assertTrue(app.is_playing)
        app.press_key("space")
        self.assertFalse(app.is_playing)

    def test_playback_keys_leave_a_number_field_alone(self) -> None:
        app = self.app
        a = _first_multi_frame_action(app)
        app._jump_to_state(a.group, a.anim_idx, sync_hit=False)
        app.press_key("Home")
        self.assertFalse(app.press_key("period", widget=self._frame_spin()))
        self.assertEqual(app.current_frame_idx, 0)

    def test_bracket_keys_step_the_state(self) -> None:
        app = self.app
        # a move with at least two states
        pick = None
        for i in app.move_tree.iids("item"):
            ent, item = app.move_tree._rows[i][1], app.move_tree._rows[i][2]
            if item.kind == "anim" and sum(1 for it in ent.items if it.kind == "anim") >= 2:
                pick = i
                break
        self.assertIsNotNone(pick, "no move with two animations")
        app.move_tree.pick(pick)
        self.root.update()
        start = (app.current_action.group, app.current_action.anim_idx)
        moved = False
        for key in ("bracketright", "bracketleft"):
            app.press_key(key)
            now = (app.current_action.group, app.current_action.anim_idx)
            moved = moved or now != start
        self.assertTrue(moved, "[ and ] did not change the state")


if __name__ == "__main__":
    unittest.main()
