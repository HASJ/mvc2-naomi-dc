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


if __name__ == "__main__":
    unittest.main()
