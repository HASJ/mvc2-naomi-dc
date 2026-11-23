"""The move tree view's rows. The window is built withdrawn (never shown, so it cannot take focus)."""
from __future__ import annotations

import tkinter as tk
import unittest

from .move_tree_view import MoveTreeView
from .test_state_groups import tree_for


class MoveTreeViewRowTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.root = tk.Tk()
        cls.root.withdraw()
        cls.view = MoveTreeView(cls.root, lambda _e, _i: None)
        cls.view.set_tree(tree_for(0x1F))
        cls.root.update()

    @classmethod
    def tearDownClass(cls) -> None:
        cls.root.destroy()

    def raw_of(self, item):
        iid = next(i for i, (kind, _e, it) in self.view._rows.items() if kind == "item" and it is item)
        return self.view.view.set(iid, "raw")

    def test_a_noted_item_shows_its_note_after_the_raw_name(self) -> None:
        noted = next(i for e in tree_for(0x1F).folder("Throws").entries if e.kind == "rest" for i in e.anims if i.note)
        items = {it.ref: it for _k, _e, it in self.view._rows.values() if it is not None and it.note}
        item = items[noted.ref]
        shown = self.raw_of(item)
        self.assertTrue(shown.startswith(item.raw), shown)
        self.assertIn(item.note, shown)

    def test_an_item_without_a_note_shows_only_its_raw_name(self) -> None:
        item = next(it for _k, _e, it in self.view._rows.values() if it is not None and not it.note and it.kind == "anim")
        self.assertEqual(self.raw_of(item), item.raw)


class MoveTreeViewNoteTipTests(unittest.TestCase):
    """Hovering a row with a note shows the whole note in a tip: the raw column is 170 px wide and cuts it off."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.root = tk.Tk()
        cls.root.withdraw()
        cls.view = MoveTreeView(cls.root, lambda _e, _i: None)
        cls.view.pack(fill="both", expand=True)
        cls.view.set_tree(tree_for(0x1F))
        cls.root.update()

    @classmethod
    def tearDownClass(cls) -> None:
        cls.root.destroy()

    def setUp(self) -> None:
        self.view.row_tip.delay_ms = 0  # the tests wait for the delayed show with update()
        self.view.row_tip.hide()

    def tearDown(self) -> None:
        self.view.row_tip.hide()

    def iid_of(self, noted: bool, kind: str = "item") -> str:
        return next(i for i, (k, _e, it) in self.view._rows.items()
                    if k == kind and (it is not None and bool(it.note) == noted if kind == "item" else True))

    def hover(self, iid: str) -> None:
        """Move the pointer onto a row the way the user does: a <Motion> event at the row's place."""
        self.view.view.see(iid)
        self.root.update()
        x, y, _w, h = self.view.view.bbox(iid)
        self.view.view.event_generate("<Motion>", x=x + 5, y=y + h // 2)
        self.root.update()

    def test_hovering_a_noted_row_gives_the_whole_note(self) -> None:
        iid = self.iid_of(True)
        self.hover(iid)
        self.assertEqual(self.view.row_tip.text, self.view._rows[iid][2].note)

    def test_hovering_a_row_without_a_note_gives_none(self) -> None:
        self.hover(self.iid_of(True))
        self.hover(self.iid_of(False))
        self.assertEqual(self.view.row_tip.text, "")
        self.assertIsNone(self.view.row_tip.window)

    def test_an_entry_row_gives_none(self) -> None:
        self.hover(self.iid_of(True))
        self.hover(self.iid_of(False, kind="entry"))
        self.assertEqual(self.view.row_tip.text, "")

    def test_moving_to_another_noted_row_updates_the_text(self) -> None:
        noted = [i for i, (k, _e, it) in self.view._rows.items() if it is not None and it.note]
        a, b = next((x, y) for x in noted for y in noted if self.view._rows[x][2].note != self.view._rows[y][2].note)
        self.hover(a)
        self.hover(b)
        self.assertEqual(self.view.row_tip.text, self.view._rows[b][2].note)

    def test_the_tip_shows_the_note_after_the_delay(self) -> None:
        iid = self.iid_of(True)
        self.hover(iid)
        self.root.update()
        win = self.view.row_tip.window
        self.assertIsNotNone(win)
        label = win.winfo_children()[0]
        self.assertEqual(label.cget("text"), self.view._rows[iid][2].note)

    def test_the_tip_uses_the_theme_tip_colours(self) -> None:
        from .tooltip import TIP_COLORS, set_tip_colors
        old = dict(TIP_COLORS)
        try:
            for bg, fg in (("#ffffe6", "#1a1a1a"), ("#2b2f36", "#e6e6e6")):  # a light and a dark theme's tip roles
                set_tip_colors(bg, fg)
                self.view.row_tip.hide()
                self.hover(self.iid_of(True, "item"))
                self.root.update()
                label = self.view.row_tip.window.winfo_children()[0]
                self.assertEqual((label.cget("background"), label.cget("foreground")), (bg, fg))
        finally:
            set_tip_colors(old["bg"], old["fg"])

    def test_leaving_the_tree_hides_the_tip(self) -> None:
        self.hover(self.iid_of(True))
        self.root.update()
        self.view.view.event_generate("<Leave>")
        self.root.update()
        self.assertEqual(self.view.row_tip.text, "")
        self.assertIsNone(self.view.row_tip.window)

    def test_the_mouse_wheel_hides_the_tip(self) -> None:
        self.hover(self.iid_of(True))
        self.root.update()
        self.assertIsNotNone(self.view.row_tip.window)
        self.view.view.event_generate("<MouseWheel>", delta=-120)
        self.root.update()
        self.assertIsNone(self.view.row_tip.window)

    def test_a_scroll_of_the_tree_hides_the_tip_and_still_drives_the_scrollbar(self) -> None:
        """The tree reports every scroll (wheel, scrollbar, keyboard `see`) to its yscrollcommand."""
        self.hover(self.iid_of(True))
        self.root.update()
        self.assertIsNotNone(self.view.row_tip.window)
        self.view._on_scroll("0.25", "0.75")
        self.assertIsNone(self.view.row_tip.window)
        self.assertEqual(tuple(round(float(v), 2) for v in self.view._ys.get()), (0.25, 0.75))

    def test_a_noted_row_replaces_the_widget_wide_tip(self) -> None:
        """app.py puts a tip on the whole tree; over a row with a note only the note's tip may show."""
        from .tooltip import ToolTip
        view = MoveTreeView(self.root, lambda _e, _i: None)
        view.pack(fill="both", expand=True)
        view.set_tree(tree_for(0x1F))
        self.root.update()
        try:
            wide = ToolTip(view.view, "the whole tree", delay_ms=0)
            view.row_tip.delay_ms = 0
            view.view.event_generate("<Enter>")
            iid = next(i for i, (k, _e, it) in view._rows.items() if it is not None and it.note)
            view.view.see(iid)
            self.root.update()
            x, y, _w, h = view.view.bbox(iid)
            view.view.event_generate("<Motion>", x=x + 5, y=y + h // 2)
            self.root.update()
            self.assertIsNone(wide._win)
            self.assertIsNotNone(view.row_tip.window)
        finally:
            view.row_tip.hide()
            view.destroy()

    def test_the_note_stays_in_the_raw_column(self) -> None:
        iid = self.iid_of(True)
        self.assertIn(self.view._rows[iid][2].note, self.view.view.set(iid, "raw"))

    def test_hovering_does_not_change_the_selection(self) -> None:
        picks = []
        self.view.on_pick = lambda e, i: picks.append((e, i))
        self.view.view.selection_remove(*self.view.view.selection())
        self.hover(self.iid_of(True))
        self.assertEqual(self.view.view.selection(), ())
        self.assertEqual(picks, [])


if __name__ == "__main__":
    unittest.main()
