"""Tests of the V14 polish: the Character tab's columns, the collapsible frame groups, the tree's version and hit rows,
the Movelist page table, the undo that keeps the selected box and the merged inspector tabs.

The window is built withdrawn (never shown, so it cannot take focus). Nothing here rebuilds the EXE or writes
ports/build-dist or src/. Run from tools/:  python -m unittest move_editor.test_polish14
"""
from __future__ import annotations

import copy
import tkinter as tk
import unittest
from tkinter import ttk
from typing import Iterator, List, Optional

from move_editor import char_panel, session
from move_editor.app import MoveEditorApp, find_repo_root
from move_editor.state_groups import editor_key


def _walk(w: tk.Misc) -> Iterator[tk.Misc]:
    yield w
    for c in w.winfo_children():
        yield from _walk(c)


class Polish14Tests(unittest.TestCase):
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

    # -- 1. the Character tab's columns ------------------------------------------------------------------------------
    def test_char_columns_follow_the_width(self) -> None:
        f = char_panel.char_columns
        self.assertEqual([f(800), f(1099), f(1100), f(1999), f(2000), f(3000)], [1, 1, 2, 2, 3, 3])

    def _layout_at(self, width: int) -> List[tuple]:
        app = self.app
        app.char_box.winfo_width = lambda: width  # type: ignore[method-assign]
        try:
            app._char_layout()
            out = [(g.cget("text"), g.grid_info()) for g in app._char_groups]
            wide = app._char_wide.grid_info()
        finally:
            del app.char_box.winfo_width
        return out + [("wide", wide)]

    def test_char_groups_reflow_to_one_two_or_three_columns(self) -> None:
        for width, cols in ((900, 1), (1300, 2), (2400, 3)):
            rows = self._layout_at(width)
            groups, wide = rows[:-1], rows[-1][1]
            self.assertEqual(len(groups), len(self.app._char_groups))
            self.assertGreaterEqual(len(groups), 9)  # Walk, three jumps, Super Hop, Air limits, Air dash, Dash & flight, Body
            for i, (_t, info) in enumerate(groups):  # row by row, left to right
                self.assertEqual((int(info["row"]), int(info["column"])), (i // cols, i % cols), f"{width}px group {i}")
            self.assertEqual(int(wide["columnspan"]), cols)
            self.assertEqual(int(wide["column"]), 0)
            self.assertGreater(int(wide["row"]), int(groups[-1][1]["row"]), "the shared note is across the bottom")

    def test_char_groups_are_created_in_reading_order(self) -> None:
        titles = [g.cget("text") for g in self.app._char_groups]
        self.assertEqual(titles[0], "Walk")
        self.assertEqual(titles[-1], "Body")
        self.assertIn("Super jump", titles)
        self.assertEqual(self.app._char_wide.cget("text"), "Shared by every character (read-only)")
        # Tk's Tab order is creation order: the groups were created in the order they are laid out
        kids = [w for w in self.app._char_grid.winfo_children()]
        self.assertEqual(kids[: len(self.app._char_groups)], self.app._char_groups)

    # -- 2. collapsible frame groups -------------------------------------------------------------------------------
    def test_frame_groups_fold_by_click_enter_and_space(self) -> None:
        app = self.app
        self.assertEqual(sorted(app.frame_groups), ["Attack phase", "Boxes", "Look", "Signals", "Sound", "Timing"])
        g = app.frame_groups["Timing"]
        try:
            self.assertFalse(g.folded)
            self.assertEqual(g.body.winfo_manager(), "pack")
            g._click()
            self.assertTrue(g.folded)
            self.assertEqual(g.body.winfo_manager(), "")
            self.assertTrue(g.header.cget("text").startswith("▸"))
            g._key()
            self.assertFalse(g.folded)
            self.assertTrue(g.header.cget("text").startswith("▾"))
            for seq in ("<Return>", "<KP_Enter>", "<space>", "<Button-1>"):
                self.assertTrue(g.header.bind(seq), seq)
            self.assertTrue(str(g.header.cget("takefocus")) in ("1", "True", "true"))
        finally:
            g.set_folded(False, notify=False)
            app._folded_groups.discard("Timing")

    def test_folded_groups_are_remembered(self) -> None:
        app = self.app
        app.frame_groups["Sound"]._key()
        app.frame_groups["Look"]._key()
        try:
            st = app.state_snapshot()
            self.assertEqual(st["folded"], ["Look", "Sound"])
            self.assertEqual(session.clean_state(copy.deepcopy(st))["folded"], ["Look", "Sound"])
            app.set_folded_groups([])
            self.assertFalse(app.frame_groups["Sound"].folded)
            self.assertNotIn("folded", app.state_snapshot())
            app.restore_state({"folded": ["Sound", "NoSuchGroup"]})
            self.assertTrue(app.frame_groups["Sound"].folded)
            self.assertFalse(app.frame_groups["Look"].folded)
        finally:
            app.set_folded_groups([])

    def test_clean_state_drops_bad_folded_values(self) -> None:
        self.assertEqual(session.clean_state({"folded": "Timing"}).get("folded", []), [])
        self.assertEqual(session.clean_state({"folded": ["Timing", 3, "", "Timing"]})["folded"], ["Timing"])
        self.assertTrue(all(len(n) <= 40 for n in session.clean_state({"folded": ["x" * 80]}).get("folded", [])))

    # -- 3. versions and hit rows in the tree -----------------------------------------------------------------------
    def _tree_items(self, kind: str):
        t = self.app.move_tree
        return [(i, t._rows[i][1], t._rows[i][2]) for i in t.iids("item") if t._rows[i][2].kind == kind]

    def test_the_version_and_hit_row_strips_are_gone(self) -> None:
        app = self.app
        self.assertNotIsInstance(app.cb_version, ttk.Combobox)
        self.assertNotIsInstance(app.cb_atck, ttk.Combobox)
        texts = [str(w.cget("text")) for w in _walk(app.root) if isinstance(w, ttk.Label)]
        self.assertNotIn("Move Hit Data (atck_no):", texts)

    def test_a_move_with_versions_has_version_rows_that_select_them(self) -> None:
        app = self.app
        vers = [(i, e, it) for i, e, it in self._tree_items("ver") if e.key.startswith("sp_hadou@")]
        self.assertEqual([it.key for _i, _e, it in vers], ["LP", "HP"])
        iid_hp = vers[1][0]
        app.move_tree.pick(iid_hp)
        self.root.update()
        self.assertEqual(app.current_version_key, "HP")
        self.assertEqual(app.current_move.key, "sp_hadou")
        self.assertIn("Heavy Punch", app.var_version.get())
        app.move_tree.pick(vers[0][0])
        self.root.update()
        self.assertEqual(app.current_version_key, "LP")

    def test_a_hit_row_of_the_tree_selects_that_row(self) -> None:
        app = self.app
        hits = self._tree_items("hit")
        self.assertTrue(hits)
        _i, _e, it = next(h for h in hits if h[2].ref[0] != app.current_atck_no)
        app.move_tree.pick(_i)
        self.root.update()
        self.assertEqual(app.current_atck_no, it.ref[0])
        self.assertEqual(app.var_hit_row.get(), str(it.ref[0]))

    def test_the_hit_row_box_reaches_a_row_the_tree_does_not_list(self) -> None:
        app = self.app
        last = len(app.char_data.hit_data) - 1
        listed = {it.ref[0] for _i, _e, it in self._tree_items("hit")}
        target = next((n for n in range(last, -1, -1) if n not in listed), None)
        if target is None:
            target = last
        app.var_hit_row.set(str(target))
        app._on_hit_row_spin()
        self.assertEqual(app.current_atck_no, target)
        app.var_hit_row.set(str(last + 50))  # out of range: refused, the box goes back
        app._on_hit_row_spin()
        self.assertEqual(app.current_atck_no, target)
        self.assertEqual(app.var_hit_row.get(), str(target))

    def test_search_matches_version_and_hit_rows(self) -> None:
        t = self.app.move_tree
        try:
            t.var_search.set("version HP")
            self.root.update()
            kinds = {t._rows[i][2].kind for i in t.iids("item")}
            self.assertIn("ver", kinds)
            t.var_search.set("hit row")
            self.root.update()
            self.assertIn("hit", {t._rows[i][2].kind for i in t.iids("item")})
        finally:
            t.var_search.set("")
            self.root.update()

    # -- 4. the Movelist page table ---------------------------------------------------------------------------------
    def _editable_row(self, field: str):
        tbl = self.app.ml_table
        return next(r for r in tbl.rows.values() if r.editable.get(field))

    def test_the_table_lists_every_row_of_the_page(self) -> None:
        app = self.app
        self.assertEqual(len(app.ml_table.rows), len(app.editor_moves))
        keys = [r.key for r in app.ml_table.rows.values()]
        self.assertEqual(keys, [editor_key(em) for em in app.editor_moves])
        r = next(iter(app.ml_table.rows.values()))
        self.assertEqual(set(r.values), {"name", "properties", "input", "setup", "c", "m"})
        self.assertEqual(r.values["c"].count("/"), 2)

    def test_picking_a_table_row_selects_the_move_and_the_selection_follows(self) -> None:
        app = self.app
        tbl = app.ml_table
        target = [r for r in tbl.rows.values() if r.editable.get("name")][0]
        tbl.pick(target.key)
        self.root.update()
        self.assertEqual(editor_key(app.current_editor_move), target.key)
        self.assertEqual(tbl.selected_key(), target.key)
        other = [r for r in tbl.rows.values() if r.key != target.key][5]
        app._pick_editor_move(other.ref)  # the Move workspace picks: the table follows
        self.root.update()
        self.assertEqual(tbl.selected_key(), other.key)

    def test_editing_a_cell_goes_through_the_override_and_undo_path(self) -> None:
        app = self.app
        tbl = app.ml_table
        row = self._editable_row("name")
        old = row.values["name"]
        depth = len(app.undo_stack)
        self.assertTrue(tbl.begin_edit(tbl.row_iid(row.key), "name"))
        self.assertEqual(tbl.entry_text(), old)
        tbl.set_entry_text("Edited name")
        tbl.commit_edit()
        self.root.update()
        self.assertIsNone(tbl.editing)
        self.assertEqual(len(app.undo_stack), depth + 1)
        self.assertEqual(tbl.rows[tbl.row_iid(row.key)].values["name"], "Edited name")
        self.assertEqual(editor_key(app.current_editor_move), row.key, "the edit selected the move")
        self.assertEqual(app.ov_vars["name"].get(), "Edited name")
        app.undo()
        self.root.update()
        self.assertEqual(tbl.rows[tbl.row_iid(row.key)].values["name"], old)
        app.redo()
        self.assertEqual(tbl.rows[tbl.row_iid(row.key)].values["name"], "Edited name")
        app.undo()

    def test_esc_cancels_and_an_unchanged_cell_makes_no_undo_step(self) -> None:
        app = self.app
        tbl = app.ml_table
        row = self._editable_row("properties")
        iid = tbl.row_iid(row.key)
        depth = len(app.undo_stack)
        self.assertTrue(tbl.begin_edit(iid, "properties"))
        tbl.set_entry_text("Never applied")
        self.assertTrue(tbl._editor.bind("<Escape>"))
        tbl.cancel_edit()
        self.assertEqual(len(app.undo_stack), depth)
        self.assertEqual(tbl.rows[iid].values["properties"], row.values["properties"])
        self.assertTrue(tbl.begin_edit(iid, "properties"))
        tbl.commit_edit()  # nothing typed
        self.assertEqual(len(app.undo_stack), depth)
        for seq in ("<Return>", "<FocusOut>", "<Tab>"):
            tbl.begin_edit(iid, "properties")
            self.assertTrue(tbl._editor.bind(seq), seq)
            tbl.cancel_edit()

    def test_enter_on_a_row_opens_the_editor_and_a_cell_without_a_place_is_refused(self) -> None:
        app = self.app
        tbl = app.ml_table
        row = self._editable_row("name")
        tbl.view.selection_set(tbl.row_iid(row.key))
        tbl._on_enter_key()
        self.assertEqual(tbl.editing, (tbl.row_iid(row.key), "name"))
        tbl.cancel_edit()
        blocked = next((r for r in tbl.rows.values() if not r.editable.get("name")), None)
        if blocked is not None:
            self.assertFalse(tbl.begin_edit(tbl.row_iid(blocked.key), "name"))
            self.assertIsNone(tbl.editing)
            self.assertIn("no place", app.var_status.get() if hasattr(app, "var_status") else "no place")
        self.assertFalse(tbl.begin_edit(tbl.row_iid(row.key), "c"))

    def test_traits_stay_on_the_left_of_the_table(self) -> None:
        app = self.app
        app.workspaces.select(app.ws_movelist)
        self.root.update_idletasks()
        self.assertEqual(int(app.txt_traits.master.grid_info()["column"]), 0)
        self.assertEqual(int(app.ml_table.master.master.grid_info()["column"]), 1)

    # -- 5. undo keeps the selected box and frame ----------------------------------------------------------------------
    def _find_state_with_late_box(self):
        app = self.app
        for a in app.char_data.actions:
            seq = app.char_data.sequences.get(a.seq_name)
            if seq is None or len(seq.frames()) < 3:
                continue
            app._jump_to_state(a.group, a.anim_idx, sync_hit=False)
            app.current_frame_idx = 0
            app._sync_frame_to_ui()
            first = set(app._frame_slots())
            for f in range(1, len(app._current_frames())):
                app.current_frame_idx = f
                app._sync_frame_to_ui()
                extra = [s for s in app._frame_slots() if s not in first and s != "push_box"]
                if extra:
                    return a, f, extra[0]
        return None

    def test_undo_and_redo_keep_the_selected_box_and_frame(self) -> None:
        app = self.app
        found = self._find_state_with_late_box()
        self.assertIsNotNone(found, "no state has a box in a later frame that frame 0 lacks")
        a, frame, slot = found
        app._jump_to_state(a.group, a.anim_idx, sync_hit=False)
        app.current_frame_idx = frame
        app.selected_box_slot = slot
        app.var_hb_slot.set(slot)
        app._sync_frame_to_ui()
        self.assertEqual((app.current_frame_idx, app.selected_box_slot), (frame, slot))
        app._push_undo()
        app.overrides = copy.deepcopy(app.overrides)  # a step with nothing visible changed is still a step
        app.undo()
        self.root.update()
        self.assertEqual((app.current_frame_idx, app.selected_box_slot), (frame, slot), "undo")
        app.redo()
        self.root.update()
        self.assertEqual((app.current_frame_idx, app.selected_box_slot), (frame, slot), "redo")

    # -- 6. the inspector's three tabs ------------------------------------------------------------------------------
    def test_inspector_has_three_merged_tabs_with_every_old_section(self) -> None:
        app = self.app
        names = [app.insp.tab(t, "text") for t in app.insp.tabs()]
        self.assertEqual(names, ["Hit, Guard & Stun", "Knockback & Bounce", "Gauge, Cancels & Other"])
        cells = [len(f.cells) for f in app._insp_flows]
        self.assertEqual(cells, [2, 2, 3], "the old tabs are the cells: Hit | Guard & Stun, Knockback | Bounce, Gauge | Cancels | Other")
        # every field of the old tabs is still there
        widgets = {id(w) for w in _walk(app.root)}
        for attr in ("var_hd_damage", "var_hd_guard", "var_hd_power", "var_bounce_prop", "var_hd_shc", "var_cancel_jump", "var_hd_mark"):
            self.assertTrue(hasattr(app, attr), attr)
        self.assertIn(id(app.cb_kd_preset), widgets)

    def test_inspector_cells_reflow_by_width(self) -> None:
        app = self.app
        from move_editor.col_flow import MIN_CELL_WIDTH, flow_columns

        self.assertEqual([flow_columns(w, 3) for w in (300, MIN_CELL_WIDTH - 1, MIN_CELL_WIDTH, 2 * MIN_CELL_WIDTH, 3 * MIN_CELL_WIDTH, 5000)], [1, 1, 1, 2, 3, 3])
        self.assertEqual(flow_columns(5000, 2), 2)
        flow = app._insp_flows[2]
        self.root.update()
        want = max([flow.min_cell] + [c.winfo_reqwidth() + 4 for c in flow.cells])  # a column is as wide as the widest cell wants
        try:
            for width, cols in ((300, 1), (2 * want, 2), (3 * want + 50, 3), (9000, 3)):
                flow.layout(force=True, width=width)
                infos = [c.grid_info() for c in flow.cells]
                self.assertEqual([(int(i["row"]), int(i["column"])) for i in infos], [(n // cols, n % cols) for n in range(3)], width)
        finally:
            flow.layout(force=True, width=500)

    def test_inspector_cells_are_made_in_reading_order(self) -> None:
        for flow in self.app._insp_flows:
            self.assertEqual(flow.winfo_children(), flow.cells)

    def test_old_inspector_tab_names_map_to_the_merged_tabs(self) -> None:
        want = {"Hit": "Hit, Guard & Stun", "Guard & Stun": "Hit, Guard & Stun", "Knockback": "Knockback & Bounce",
                "Bounce": "Knockback & Bounce", "Gauge": "Gauge, Cancels & Other", "Cancels": "Gauge, Cancels & Other",
                "Other": "Gauge, Cancels & Other"}
        for old, new in want.items():
            self.assertEqual(session.clean_state({"inspector": old})["inspector"], new, old)
        self.assertEqual(session.clean_state({"inspector": "Knockback & Bounce"})["inspector"], "Knockback & Bounce")
        app = self.app
        try:
            app.restore_state({"inspector": "Cancels"})
            self.assertEqual(app.insp.tab(app.insp.select(), "text"), "Gauge, Cancels & Other")
            app.restore_state({"inspector": "Bounce"})
            self.assertEqual(app.insp.tab(app.insp.select(), "text"), "Knockback & Bounce")
        finally:
            app.insp.select(app.insp.tabs()[0])

    def test_ctrl_tab_cycles_the_three_tabs(self) -> None:
        app = self.app
        app.insp.select(app.insp.tabs()[0])
        seen = []
        for _ in range(4):
            app.key_inspector(1)
            seen.append(app.insp.tab(app.insp.select(), "text"))
        self.assertEqual(seen, ["Knockback & Bounce", "Gauge, Cancels & Other", "Hit, Guard & Stun", "Knockback & Bounce"])
        app.insp.select(app.insp.tabs()[0])

    # -- the boxes follow the width (the user's note, V14) ----------------------------------------------------------
    def test_wrap_rows_puts_items_side_by_side_only_while_they_fit(self) -> None:
        from move_editor.col_flow import wrap_rows

        self.assertEqual(wrap_rows([100, 100, 100], 1000), [[0, 1, 2]])
        self.assertEqual(wrap_rows([100, 100, 100], 250), [[0, 1], [2]])
        self.assertEqual(wrap_rows([100, 100, 100], 150), [[0], [1], [2]])
        self.assertEqual(wrap_rows([500, 100], 300), [[0], [1]], "an item wider than the row is alone")
        self.assertEqual(wrap_rows([], 300), [])

    def test_frame_field_groups_wrap_with_the_width_and_keep_reading_order(self) -> None:
        app = self.app
        flow = app.frame_flow
        order = ["Timing", "Look", "Boxes", "Sound", "Attack phase", "Signals"]
        self.assertEqual([g.title for g in flow.items], order)
        self.assertEqual(flow.winfo_children(), flow.items)
        try:
            flow.layout(force=True, width=100)
            self.assertEqual([len(r) for r in flow.rows], [1] * 6, "narrow: one column")
            flow.layout(force=True, width=5000)
            self.assertEqual(len(flow.rows), 1, "wide: all side by side")
            flow.layout(force=True, width=700)
            self.assertTrue(1 < len(flow.rows) < 6)
            flat = [i for r in flow.rows for i in r]
            self.assertEqual(flat, list(range(6)), "row by row, left to right is the creation (Tab) order")
            for r, idx in enumerate(flow.rows):
                xs = [int(flow.items[i].place_info()["x"]) for i in idx]
                ys = {int(flow.items[i].place_info()["y"]) for i in idx}
                self.assertEqual(xs, sorted(xs), "left to right")
                self.assertEqual(len(ys), 1, "one y a row")
            row_ys = [int(flow.items[idx[0]].place_info()["y"]) for idx in flow.rows]
            self.assertEqual(row_ys, sorted(row_ys), "rows go down")
        finally:
            flow.layout(force=True, width=100)

    def test_folding_groups_lets_more_fit_on_a_row(self) -> None:
        app = self.app
        flow = app.frame_flow
        try:
            flow.layout(force=True, width=5000)
            self.root.update()
            full = sum(w.winfo_reqwidth() + flow.PAD for w in flow.items)
            flow.layout(force=True, width=full - 20)
            unfolded_rows = len(flow.rows)
            self.assertGreater(unfolded_rows, 1)
            for g in app.frame_groups.values():
                g.set_folded(True, notify=False)
            self.root.update()
            flow.layout(force=True, width=full - 20)
            self.assertLess(len(flow.rows), unfolded_rows)
        finally:
            for g in app.frame_groups.values():
                g.set_folded(False, notify=False)
            self.root.update()
            flow.layout(force=True, width=100)

    def test_inspector_column_width_follows_the_content(self) -> None:
        from move_editor.col_flow import ColumnFlow

        f = ColumnFlow(self.app.root)
        try:
            a = f.cell()
            b = f.cell()
            tk_label = __import__("tkinter").ttk.Label
            tk_label(a, text="x" * 150).pack()  # a cell that wants about 900 px
            tk_label(b, text="y").pack()
            self.root.update()
            f.layout(force=True, width=1000)
            self.assertEqual(f.cols, 1, "a cell that is wide does not get squeezed next to another")
            for c in f.cells:
                for w in c.winfo_children():
                    w.destroy()
            tk_label(a, text="x").pack()
            self.root.update()
            f.layout(force=True, width=1000)
            self.assertEqual(f.cols, 2)
        finally:
            f.destroy()


if __name__ == "__main__":
    unittest.main()
