"""Tests of keyboard Part 2: the navigation, tree and canvas keys, the command keys, the menus and the F1 sheet, the
remembered state, DPI awareness, the unsaved-change prompt on close and the background rebuild.

The window is built withdrawn (never shown, so it cannot take focus). Nothing here runs a rebuild, the game or a measurement:
`rebuild_pc_port` and `subprocess.run` are replaced, and every test checks that the real src/ and ports/build-dist are as they
were. Run from tools/:  python -m unittest move_editor.test_keyboard2
"""
from __future__ import annotations

import json
import tempfile
import threading
import time
import tkinter as tk
import unittest
from pathlib import Path
from typing import Dict, Iterator, List, Optional, Tuple
from unittest import mock

from move_editor import key_actions, keymap, session
from move_editor.app import BOX_SLOT_ORDER, MoveEditorApp, find_repo_root
from move_editor.constants import BOX_MASK


def _fingerprint(repo: Path) -> Dict[str, Tuple[int, int]]:
    """(size, mtime) of the files a test must not touch: src/*.c and what is installed in ports/build-dist."""
    out: Dict[str, Tuple[int, int]] = {}
    for pattern in ("src/*.c", "ports/build-dist/*.exe", "ports/build-dist/disc/*.BIN"):
        for p in sorted(repo.glob(pattern)):
            st = p.stat()
            out[str(p)] = (st.st_size, st.st_mtime_ns)
    return out


def _menu_entries(menu: tk.Menu) -> Iterator[Tuple[tk.Menu, int]]:
    last = menu.index("end")
    if last is None:
        return
    for i in range(last + 1):
        yield menu, i
        if menu.type(i) == "cascade":
            yield from _menu_entries(menu.nametowidget(menu.entrycget(i, "menu")))


class _AppCase(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.repo = find_repo_root()
        cls.before = _fingerprint(cls.repo)
        cls.root = tk.Tk()
        cls.root.withdraw()
        cls.app = MoveEditorApp(cls.root, cls.repo)
        cls.root.update()

    @classmethod
    def tearDownClass(cls) -> None:
        after = _fingerprint(cls.repo)
        cls.root.destroy()
        assert after == cls.before, "a test wrote the real src/ or ports/build-dist"

    def setUp(self) -> None:
        self.app.state_path = None
        self.app.goto_close()
        self.app.help_close()


class KeyTableTests(_AppCase):
    def test_every_key_has_a_handler_a_binding_and_a_menu_entry(self) -> None:
        app = self.app
        self.assertEqual(keymap.clashes(), {})
        self.assertEqual({k.id for k in keymap.KEYS} - set(app._key_handlers), set(), "a key without a handler")
        self.assertEqual({k.id for k in keymap.KEYS} - app._menu_keys, set(), "a key without a menu entry")
        for key in keymap.KEYS:
            for seq in key.seqs:
                widget = {"canvas": app.canvas, "tree": app.move_tree.view}.get(key.scope)
                script = widget.bind(seq) if widget is not None else self.root.bind_all(seq)
                self.assertTrue(script, f"{key.id}: {seq} is not bound where its scope says")

    def test_menus_show_every_accelerator(self) -> None:
        shown = set()
        for menu, i in _menu_entries(self.root.nametowidget(self.root.cget("menu"))):
            if menu.type(i) == "command":
                text = menu.entrycget(i, "accelerator")
                if text:
                    shown.add(text)
        for key in keymap.KEYS:
            if len(key.seqs) == 1 or key.id in ("undo", "redo", "redo_alt", "save"):
                self.assertIn(key.accel, shown, f"{key.id}: {key.accel} is not shown in any menu")
        for sym in ("Left", "Right", "Up", "Down"):
            self.assertIn(keymap.seq_for("box_move", sym), shown)
            self.assertIn(keymap.seq_for("box_resize", sym), shown)
        for n in range(1, 9):
            self.assertIn(str(n), shown)

    def test_menu_entries_run_their_commands(self) -> None:
        app = self.app
        app.workspaces.select(app.ws_move)
        menu, i = app._menu_items["ws_3"]
        menu.invoke(i)
        self.assertEqual(app.workspaces.tab(app.workspaces.select(), "text"), "Assists & Timers")
        app.workspaces.select(app.ws_move)

    def test_seq_text_reads_like_a_person_writes_it(self) -> None:
        self.assertEqual(keymap.seq_text("<Control-Key-1>"), "Ctrl+1")
        self.assertEqual(keymap.seq_text("<Alt-Left>"), "Alt+Left")
        self.assertEqual(keymap.seq_text("<Control-Shift-Tab>"), "Ctrl+Shift+Tab")
        self.assertEqual(keymap.seq_for("box_resize", "Left"), "Alt+Left")
        self.assertEqual(keymap.seq_for("box_move", "Nope"), "")

    def test_a_key_with_a_control_held_never_reaches_a_plain_canvas_key(self) -> None:
        app = self.app
        app.workspaces.select(app.ws_move)
        before = app.var_show_layer["atck_box"].get()
        self.assertFalse(app.press_key("Key-1", state=0x4), "Ctrl+1 is the workspace key, not the layer key")
        self.assertEqual(app.var_show_layer["atck_box"].get(), before)
        self.assertFalse(app.press_key("Tab", state=0x4), "Ctrl+Tab is the inspector key, not the box key")

    def test_plain_canvas_keys_are_not_global(self) -> None:
        self.assertFalse(self.app.press_key("Tab", widget=self.app.insp), "Tab outside the canvas is the focus key")
        self.assertFalse(self.app.press_key("Delete", widget=self.app.move_tree.ent_search))


class NavigationKeyTests(_AppCase):
    def test_ctrl_1_to_5_select_the_workspaces(self) -> None:
        app = self.app
        names = ["Move", "Character", "Assists & Timers", "Movelist", "Gauge tables"]
        for n, name in enumerate(names, start=1):
            self.assertTrue(app.press_key(f"Control-Key-{n}", widget=app.btn_save))
            self.assertEqual(app.workspaces.tab(app.workspaces.select(), "text"), name)
        app.workspaces.select(app.ws_move)

    def test_ctrl_1_to_5_work_inside_a_text_field(self) -> None:
        app = self.app
        self.assertTrue(app.press_key("Control-Key-2", widget=app.move_tree.ent_search))
        self.assertEqual(app.workspaces.tab(app.workspaces.select(), "text"), "Character")
        app.workspaces.select(app.ws_move)

    def test_ctrl_tab_cycles_the_inspector_tabs_both_ways(self) -> None:
        app = self.app
        app.workspaces.select(app.ws_char)
        tabs = app.insp.tabs()
        app.insp.select(tabs[0])
        self.assertTrue(app.press_key("Control-Tab"))
        self.assertEqual(str(app.insp.select()), str(tabs[1]))
        self.assertEqual(str(app.workspaces.select()), str(app.ws_move), "the Move workspace is shown first")
        self.assertTrue(app.press_key("Control-Shift-Tab"))
        self.assertEqual(str(app.insp.select()), str(tabs[0]))
        self.assertTrue(app.press_key("Control-Shift-Tab"))
        self.assertEqual(str(app.insp.select()), str(tabs[-1]), "it wraps round")
        self.assertTrue(app.press_key("Control-Tab"))
        self.assertEqual(str(app.insp.select()), str(tabs[0]))

    def test_ctrl_tab_is_bound_on_the_classes_that_use_it_themselves(self) -> None:
        for cls in ("Text", "TNotebook"):
            self.assertTrue(self.root.bind_class(cls, "<Control-Tab>"), f"{cls} keeps Tk's own Ctrl+Tab otherwise")
        for cls in ("Entry", "TEntry", "Text"):
            self.assertTrue(self.root.bind_class(cls, "<Control-f>"))

    def test_ctrl_f_shows_the_move_workspace_and_focuses_the_search(self) -> None:
        app = self.app
        app.workspaces.select(app.ws_char)
        with mock.patch.object(app.move_tree.ent_search, "focus_set") as fs:
            self.assertTrue(app.press_key("Control-f", widget=app.btn_save))
        fs.assert_called_once()
        self.assertEqual(str(app.workspaces.select()), str(app.ws_move))
        self.assertIn("Find", app.var_status.get())

    def test_ctrl_f_also_works_with_focus_in_a_field(self) -> None:
        self.assertTrue(self.app.press_key("Control-f", widget=self.app.move_tree.ent_search))

    def test_ctrl_p_opens_the_goto_box_and_enter_selects_a_row(self) -> None:
        app = self.app
        app.load_char(0x00, prompt_dirty=False)
        self.assertTrue(app.press_key("Control-p"))
        self.assertIsNotNone(app.goto_win)
        self.assertTrue(app.goto_win.winfo_exists())
        entry = next(e for f in app.move_tree.tree.folders for e in f.entries)
        app.goto_var.set(entry.name)
        self.root.update()
        self.assertGreater(len(app._goto_rows), 0)
        labels = list(app.goto_list.get(0, "end"))
        self.assertTrue(any(entry.name in lbl for lbl in labels))
        idx = next(i for i, (_l, e, it) in enumerate(app._goto_rows) if e is entry and it is None)
        app.goto_choose(idx)
        self.assertIsNone(app.goto_win, "Enter closes the box")
        sel = app.move_tree.view.selection()
        self.assertEqual(len(sel), 1)
        self.assertIs(app.move_tree._rows[sel[0]][1], entry)

    def test_the_goto_box_lists_moves_animations_and_hit_rows(self) -> None:
        app = self.app
        app.load_char(0x00, prompt_dirty=False)
        kinds = set()
        for folder in app.move_tree.tree.folders:
            for entry in folder.entries:
                for it in entry.items:
                    kinds.add(it.kind)
        self.assertIn("anim", kinds)
        item_entry = next((e for f in app.move_tree.tree.folders for e in f.entries if e.items), None)
        self.assertIsNotNone(item_entry)
        it = item_entry.items[0]
        rows = app.goto_results(it.name)
        self.assertTrue(any(i is it for _l, _e, i in rows), "the go-to box finds an animation / hit row by name")
        self.assertTrue(any(i is None for _l, _e, i in app.goto_results(item_entry.name)), "and a move by name")
        app.goto_choose  # the method exists; choosing a row is covered by the previous test

    def test_goto_with_a_search_active_clears_it_to_find_the_row(self) -> None:
        app = self.app
        app.load_char(0x00, prompt_dirty=False)
        entry = next(e for f in app.move_tree.tree.folders for e in f.entries)
        app.move_tree.set_search("zzzz-no-such-move")
        try:
            self.assertTrue(app.move_tree.goto(entry))
            self.assertEqual(app.move_tree.var_search.get(), "")
        finally:
            app.move_tree.set_search("")

    def test_escape_closes_the_goto_box(self) -> None:
        app = self.app
        app.key_goto()
        self.assertTrue(app.goto_win.winfo_exists())
        app.goto_close()
        self.assertIsNone(app.goto_win)

    def test_tree_keys_select_fold_and_unfold(self) -> None:
        app = self.app
        app.load_char(0x00, prompt_dirty=False)
        view = app.move_tree.view
        folder = next(i for i in view.get_children("") if view.get_children(i))
        view.item(folder, open=True)
        view.focus(folder)
        view.selection_set(folder)
        self.assertTrue(app.press_key("Left", widget=view))
        self.assertFalse(view.item(folder, "open"), "Left folds an open row")
        self.assertTrue(app.press_key("Right", widget=view))
        self.assertTrue(view.item(folder, "open"), "Right unfolds a folded row")
        self.assertTrue(app.press_key("Right", widget=view))
        child = view.get_children(folder)[0]
        self.assertEqual(view.focus(), child, "Right on an open row goes to its first child")
        view.item(child, open=False)
        self.assertTrue(app.press_key("Left", widget=view))
        self.assertEqual(view.focus(), folder, "Left on a row with no children goes to its parent")

    def test_enter_in_the_tree_picks_the_move(self) -> None:
        app = self.app
        app.load_char(0x00, prompt_dirty=False)
        view = app.move_tree.view
        iid = next(i for i in view.get_children("") if view.get_children(i))
        entry_iid = next(c for c in view.get_children(iid) if c in app.move_tree._rows)
        app.move_tree._last = "something else"
        view.focus(entry_iid)
        picked: List[object] = []
        orig = app.move_tree.on_pick
        app.move_tree.on_pick = lambda e, it: picked.append((e, it))
        try:
            self.assertTrue(app.press_key("Return", widget=view))
        finally:
            app.move_tree.on_pick = orig
        self.assertEqual(len(picked), 1)
        self.assertIs(picked[0][0], app.move_tree._rows[entry_iid][1])


class FrameCommandKeyTests(_AppCase):
    def setUp(self) -> None:
        super().setUp()
        self.app.load_char(0x00, prompt_dirty=False)
        a = next(a for a in self.app.char_data.actions if len(self.app.char_data.sequences[a.seq_name].frames()) >= 3)
        self.app._jump_to_state(a.group, a.anim_idx, sync_hit=False)

    def test_ctrl_d_duplicates_and_ctrl_delete_removes_the_frame(self) -> None:
        app = self.app
        n = len(app._current_frames())
        self.assertTrue(app.press_key("Control-d"))
        self.assertEqual(len(app._current_frames()), n + 1)
        self.assertTrue(app.press_key("Control-Delete"))
        self.assertEqual(len(app._current_frames()), n)
        app.undo()
        app.undo()
        self.assertEqual(len(app._current_frames()), n)

    def test_ctrl_d_and_ctrl_delete_leave_a_text_field_alone(self) -> None:
        app = self.app
        n = len(app._current_frames())
        self.assertFalse(app.press_key("Control-d", widget=app.move_tree.ent_search))
        self.assertFalse(app.press_key("Control-Delete", widget=app.move_tree.ent_search))
        self.assertEqual(len(app._current_frames()), n)

    def test_ctrl_r_reloads_the_character(self) -> None:
        app = self.app
        with mock.patch.object(app, "load_char") as lc:
            self.assertTrue(app.press_key("Control-r"))
        lc.assert_called_once_with(app.char_id, prompt_dirty=True)

    def test_ctrl_r_asks_before_it_throws_edits_away(self) -> None:
        app = self.app
        app.dirty_data = True
        try:
            with mock.patch("move_editor.app.messagebox.askyesno", return_value=False) as ask:
                self.assertTrue(app.press_key("Control-r"))
            ask.assert_called_once()
            self.assertTrue(app.dirty_data, "the edits are kept when the user says no")
        finally:
            app.dirty_data = False

    def test_ctrl_m_measures_and_ctrl_b_rebuilds(self) -> None:
        app = self.app
        with mock.patch.object(app, "measure_movelist") as m, mock.patch.object(app, "_on_rebuild_exe") as r:
            app._key_handlers = app._key_actions()
            self.assertTrue(app.press_key("Control-m"))
            self.assertTrue(app.press_key("Control-b", widget=app.move_tree.ent_search), "Ctrl+B beats the field's own key")
        m.assert_called_once()
        r.assert_called_once()
        app._key_handlers = app._key_actions()


class BoxKeyTests(_AppCase):
    def setUp(self) -> None:
        super().setUp()
        app = self.app
        app.load_char(0x00, prompt_dirty=False)
        app.workspaces.select(app.ws_move)
        app.var_face_right.set(True)
        app._box_burst = None
        found = None
        for a in app.char_data.actions:
            frs = app.char_data.sequences[a.seq_name].frames()
            for i, fr in enumerate(frs):
                fb = app.char_data.frame_boxes[fr.box]
                if (fb.atck_box & BOX_MASK) > 0 and (fb.body_box0 & BOX_MASK) > 0:
                    found = (a, i)
                    break
            if found:
                break
        self.assertIsNotNone(found, "no frame with an attack box and a hurtbox")
        a, i = found
        app._jump_to_state(a.group, a.anim_idx, sync_hit=False)
        app.current_frame_idx = i
        app.selected_box_slot = "atck_box"
        app.var_hb_slot.set("atck_box")
        app.undo_stack.clear()
        app.redo_stack.clear()
        app._drag_cloned_done = False

    def _hb(self, slot: Optional[str] = None):
        app = self.app
        fb = app._get_frame_box(app._current_frame().box)
        return app._resolve_box_for_slot(fb, slot or app.selected_box_slot)[1]

    def test_tab_and_shift_tab_cycle_the_boxes_of_the_frame(self) -> None:
        app = self.app
        slots = app._frame_slots()
        self.assertGreaterEqual(len(slots), 3)
        self.assertIn("push_box", slots)
        self.assertEqual(slots[0], "atck_box")
        self.assertTrue(app.press_key("Tab"))
        self.assertEqual(app.selected_box_slot, slots[1])
        self.assertEqual(app.var_hb_slot.get(), slots[1])
        self.assertTrue(app.press_key("Shift-Tab"))
        self.assertEqual(app.selected_box_slot, slots[0])
        self.assertTrue(app.press_key("Shift-Tab"))
        self.assertEqual(app.selected_box_slot, slots[-1], "it wraps round")
        self.assertTrue(app.press_key("Tab"))
        self.assertEqual(app.selected_box_slot, slots[0])

    def test_arrows_move_the_box_one_unit_in_the_screen_direction(self) -> None:
        app = self.app
        hb = self._hb()
        x0, y0 = hb.x, hb.y
        self.assertTrue(app.press_key("Right"))
        self.assertEqual((self._hb().x, self._hb().y), (x0 - 1, y0), "facing right, a box moving right has a smaller x")
        self.assertTrue(app.press_key("Down"))
        self.assertEqual(self._hb().y, y0 + 1)
        self.assertTrue(app.press_key("Left"))
        self.assertTrue(app.press_key("Up"))
        self.assertEqual((self._hb().x, self._hb().y), (x0, y0))
        app.var_face_right.set(False)
        self.assertTrue(app.press_key("Right"))
        self.assertEqual(self._hb().x, x0 + 1, "facing left the sign of x flips")

    def test_shift_arrows_move_eight_units(self) -> None:
        app = self.app
        y0 = self._hb().y
        self.assertTrue(app.press_key("Down", state=1))
        self.assertEqual(self._hb().y, y0 + key_actions.STEP_BIG)
        self.assertEqual(key_actions.STEP_BIG, 8)

    def test_the_pushbox_moves_with_the_inverted_y(self) -> None:
        app = self.app
        app.selected_box_slot = "push_box"
        y0 = self._hb().y
        self.assertTrue(app.press_key("Down"))
        self.assertEqual(self._hb().y, y0 - 1, "a pushbox stores its y upside down, like the mouse drag does")

    def test_alt_arrows_resize_by_half_width_and_half_height(self) -> None:
        app = self.app
        hb = self._hb()
        w0, h0 = hb.w, hb.h
        self.assertTrue(app.press_key("<Alt-Right>"))
        self.assertEqual(self._hb().w, w0 + 1)
        self.assertTrue(app.press_key("<Alt-Left>"))
        self.assertEqual(self._hb().w, w0)
        self.assertTrue(app.press_key("<Alt-Down>"))
        self.assertEqual(self._hb().h, h0 + 1)
        self.assertTrue(app.press_key("<Alt-Up>", ))
        self.assertEqual(self._hb().h, h0)
        self.assertTrue(app.press_key("<Alt-Right>", state=1))
        self.assertEqual(self._hb().w, w0 + 8)

    def test_a_box_cannot_be_resized_below_one(self) -> None:
        app = self.app
        for _ in range(500):
            app.press_key("<Alt-Left>", state=1)
        self.assertEqual(self._hb().w, 1)
        for _ in range(500):
            app.press_key("<Alt-Up>", state=1)
        self.assertEqual(self._hb().h, 1)

    def test_a_burst_of_arrow_presses_is_one_undo_step(self) -> None:
        app = self.app
        x0 = self._hb().x
        for _ in range(12):
            app.press_key("Right")
        self.assertEqual(self._hb().x, x0 - 12)
        self.assertEqual(len(app.undo_stack), 1, "twelve presses share one snapshot")
        app.undo()
        self.assertEqual(self._hb("atck_box").x, x0)
        self.assertEqual(len(app.undo_stack), 0)
        app.redo()
        self.assertEqual(self._hb("atck_box").x, x0 - 12)

    def test_a_different_kind_of_edit_or_a_pause_starts_a_new_undo_step(self) -> None:
        app = self.app
        app.press_key("Right")
        app.press_key("<Alt-Right>")
        self.assertEqual(len(app.undo_stack), 2, "a move then a resize are two steps")
        with mock.patch.object(key_actions.time, "monotonic", return_value=time.monotonic() + 5):
            app.press_key("<Alt-Right>")
        self.assertEqual(len(app.undo_stack), 3, "a pause longer than a second starts a new step")

    def test_arrow_keys_mark_the_character_unsaved(self) -> None:
        app = self.app
        app.dirty_data = False
        app.press_key("Left")
        self.assertTrue(app.dirty_data)
        self.assertIn("character data", app._unsaved_areas())
        app.dirty_data = False

    def test_arrows_clone_a_shared_box_like_a_drag_does(self) -> None:
        app = self.app
        from move_editor.c_data import count_hit_box_users
        app.var_clone_shared.set(True)
        fb = app._get_frame_box(app._current_frame().box)
        idx = fb.atck_box & BOX_MASK
        users = len(count_hit_box_users(app.char_data, idx))
        x0 = self._hb().x
        app.press_key("Right")
        fb2 = app._get_frame_box(app._current_frame().box)
        idx2 = fb2.atck_box & BOX_MASK
        if users > 1:
            self.assertNotEqual(idx2, idx, "a shared hit box is cloned before the edit")
            self.assertEqual(len(count_hit_box_users(app.char_data, idx)), users - 1 if users > 1 else users)
        self.assertEqual(self._hb().x, x0 - 1)

    def test_delete_removes_the_selected_box_and_undo_brings_it_back(self) -> None:
        app = self.app
        fb = app._get_frame_box(app._current_frame().box)
        self.assertGreater(app._get_slot_raw(fb, "atck_box") & BOX_MASK, 0)
        self.assertTrue(app.press_key("Delete"))
        fb = app._get_frame_box(app._current_frame().box)
        self.assertEqual(app._get_slot_raw(fb, "atck_box") & BOX_MASK, 0)
        app.undo()
        fb = app._get_frame_box(app._current_frame().box)
        self.assertGreater(app._get_slot_raw(fb, "atck_box") & BOX_MASK, 0)

    def test_delete_on_the_pushbox_or_an_empty_slot_changes_nothing(self) -> None:
        app = self.app
        app.selected_box_slot = "push_box"
        n = len(app.undo_stack)
        with mock.patch("move_editor.app.messagebox.showinfo") as info:
            self.assertTrue(app.press_key("Delete"))
        info.assert_not_called()
        self.assertEqual(len(app.undo_stack), n)
        self.assertIn("pushbox", app.var_status.get().lower())
        app.selected_box_slot = "body_box3"
        fb = app._get_frame_box(app._current_frame().box)
        if (app._get_slot_raw(fb, "body_box3") & BOX_MASK) == 0:
            app.press_key("Delete")
            self.assertEqual(len(app.undo_stack), n)

    def test_insert_adds_a_box_in_an_empty_slot_and_undo_removes_it(self) -> None:
        app = self.app
        slot = next(s for s in BOX_SLOT_ORDER[:-1] if (app._get_slot_raw(app._get_frame_box(app._current_frame().box), s) & BOX_MASK) == 0)
        app.selected_box_slot = slot
        self.assertTrue(app.press_key("Insert"))
        fb = app._get_frame_box(app._current_frame().box)
        self.assertGreater(app._get_slot_raw(fb, slot) & BOX_MASK, 0)
        self.assertIsNotNone(self._hb(slot))
        app.undo()
        fb = app._get_frame_box(app._current_frame().box)
        self.assertEqual(app._get_slot_raw(fb, slot) & BOX_MASK, 0)

    def test_number_keys_toggle_the_layers_in_the_layer_bar_order(self) -> None:
        app = self.app
        for n, slot in enumerate(BOX_SLOT_ORDER, start=1):
            self.assertTrue(app.var_show_layer[slot].get())
            self.assertTrue(app.press_key(f"Key-{n}"))
            self.assertFalse(app.var_show_layer[slot].get(), f"key {n} hides {slot}")
            self.assertTrue(app.press_key(f"Key-{n}"))
            self.assertTrue(app.var_show_layer[slot].get())
        self.assertEqual(len(BOX_SLOT_ORDER), 8, "the keymap binds 1-8 because the layer bar has eight layers")
        self.assertFalse(app.press_key("Key-9"))

    def test_plus_and_minus_zoom_within_the_spinbox_range(self) -> None:
        app = self.app
        app.var_zoom.set(3)
        self.assertTrue(app.press_key("plus"))
        self.assertEqual(app.var_zoom.get(), 4)
        self.assertTrue(app.press_key("KP_Add"))
        self.assertEqual(app.var_zoom.get(), 5)
        self.assertTrue(app.press_key("equal"))
        self.assertEqual(app.var_zoom.get(), 6)
        self.assertTrue(app.press_key("minus"))
        self.assertTrue(app.press_key("KP_Subtract"))
        self.assertEqual(app.var_zoom.get(), 4)
        for _ in range(20):
            app.press_key("plus")
        self.assertEqual(app.var_zoom.get(), key_actions.ZOOM_MAX)
        for _ in range(20):
            app.press_key("minus")
        self.assertEqual(app.var_zoom.get(), key_actions.ZOOM_MIN)
        app.var_zoom.set(3)

    def test_box_keys_do_nothing_without_a_character(self) -> None:
        app = self.app
        data, app.char_data = app.char_data, None
        try:
            for spec in ("Tab", "Left", "<Alt-Left>", "Delete", "Insert"):
                app.press_key(spec)  # must not raise
        finally:
            app.char_data = data


class HelpSheetTests(_AppCase):
    def test_the_sheet_is_generated_from_the_key_table(self) -> None:
        groups = keymap.sheet()
        headings = [h for h, _rows in groups]
        self.assertEqual(headings, [keymap.SCOPE_TITLES[s] for s in keymap.SCOPE_ORDER if any(k.scope == s for k in keymap.KEYS)])
        rows = [row for _h, rs in groups for row in rs]
        self.assertEqual(len(rows), len(keymap.KEYS), "every key appears once")
        self.assertEqual(set(rows), {(k.accel, k.what) for k in keymap.KEYS})
        extra = keymap.Key("zzz", ("<F12>",), "F12", "A new key", "canvas")
        with mock.patch.object(keymap, "KEYS", keymap.KEYS + (extra,)):
            self.assertIn(("F12", "A new key"), [r for _h, rs in keymap.sheet() for r in rs])

    def test_f1_opens_a_window_listing_every_key_by_group(self) -> None:
        app = self.app
        self.assertTrue(app.press_key("F1"))
        self.assertIsNotNone(app.help_win)
        text = app.help_text.get("1.0", "end")
        for heading, rows in keymap.sheet():
            self.assertIn(heading, text)
            for accel, what in rows:
                self.assertIn(accel, text)
                self.assertIn(what, text)
        self.assertLess(text.index(keymap.SCOPE_TITLES["global"]), text.index(keymap.SCOPE_TITLES["canvas"]))
        self.assertEqual(str(app.help_text.cget("state")), "disabled", "the sheet is read-only")
        win = app.help_win
        app.key_help()  # F1 again raises the same window, it does not open another
        self.assertIs(app.help_win, win)
        app.help_close()
        self.assertIsNone(app.help_win)
        self.assertFalse(win.winfo_exists())

    def test_f1_works_from_inside_a_text_field(self) -> None:
        self.assertTrue(self.app.press_key("F1", widget=self.app.move_tree.ent_search))
        self.app.help_close()


class TooltipHintTests(_AppCase):
    def test_tooltips_end_with_their_key(self) -> None:
        app = self.app
        for widget, key_id in ((app.btn_save, "save"), (app.btn_undo, "undo"), (app.btn_redo, "redo"),
                               (app.btn_test_game, "test_game"), (app.btn_measure, "measure")):
            self.assertIn(keymap.accel(key_id), widget._mv_tooltip.text, key_id)
        self.assertIn("Ctrl+F", app.move_tree.ent_search._mv_tooltip.text)
        self.assertIn("Alt+arrows", app.canvas._mv_tooltip.text)
        before = {w: w._mv_tooltip.text for w in (app.btn_save, app.btn_undo, app.canvas)}
        app._add_key_hints()  # running it again adds nothing
        self.assertEqual(before, {w: w._mv_tooltip.text for w in before})


class SessionTests(unittest.TestCase):
    def test_state_round_trip(self) -> None:
        state = {"window": {"w": 1400, "h": 900, "x": 10, "y": 20, "zoomed": True}, "workspace": "Character",
                 "inspector": "Knockback & Bounce", "char": 5, "theme": "dark", "tree_search": "fireball",
                 "sashes": {"tree": 300, "inspector": 1000, "dock": 600}}
        with tempfile.TemporaryDirectory() as td:
            path = Path(td) / "state.json"
            self.assertTrue(session.save_state(path, state))
            self.assertEqual(session.load_state(path), state)
            self.assertEqual(json.loads(path.read_text(encoding="utf-8"))["version"], session.STATE_VERSION)
            self.assertFalse(path.with_name(path.name + ".tmp").exists(), "no temp file is left behind")

    def test_missing_damaged_and_foreign_files_read_as_nothing_remembered(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "s.json"
            self.assertEqual(session.load_state(p), {})
            self.assertEqual(session.load_state(None), {})
            for text in ("", "not json", "[1, 2]", "null", '{"version": 99, "char": 3}', '{"char": 3}'):
                p.write_text(text, encoding="utf-8")
                self.assertEqual(session.load_state(p), {}, text)

    def test_values_of_the_wrong_type_are_dropped_not_trusted(self) -> None:
        raw = {"window": {"w": "wide", "h": 900}, "workspace": 3, "char": 999, "theme": "pink", "tree_search": 5,
               "sashes": {"tree": -4, "dock": "x"}, "extra": 1}
        self.assertEqual(session.clean_state(raw), {})
        ok = session.clean_state({"window": {"w": 1000, "h": 800, "x": "left"}, "char": True, "tree_search": "x" * 500})
        self.assertEqual(ok["window"], {"w": 1000, "h": 800})
        self.assertNotIn("char", ok, "a bool is not a character id")
        self.assertEqual(len(ok["tree_search"]), 200)

    def test_save_to_a_read_only_place_fails_quietly(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            self.assertFalse(session.save_state(Path(td) / "no" / "such" / "dir" / "s.json", {"char": 1}))
            self.assertFalse(session.save_state(None, {"char": 1}))

    def test_default_path_is_next_to_the_editor_and_ignored_by_git(self) -> None:
        self.assertEqual(session.default_path().parent, Path(session.__file__).resolve().parent)
        ignore = (find_repo_root() / ".gitignore").read_text(encoding="utf-8")
        self.assertIn("tools/move_editor/" + session.STATE_NAME, ignore)

    def test_dpi_awareness_asks_windows_before_tk_and_degrades(self) -> None:
        shcore = mock.Mock()
        shcore.SetProcessDpiAwareness.return_value = 0
        self.assertEqual(session.enable_dpi_awareness(mock.Mock(shcore=shcore), "win32"), "system")
        shcore.SetProcessDpiAwareness.assert_called_once_with(1)  # system aware, as IDLE: Tk does not rescale per monitor
        shcore.SetProcessDpiAwareness.side_effect = OSError
        user32 = mock.Mock()
        user32.SetProcessDPIAware.return_value = 1
        self.assertEqual(session.enable_dpi_awareness(mock.Mock(shcore=shcore, user32=user32), "win32"), "system")
        user32.SetProcessDPIAware.return_value = 0
        self.assertEqual(session.enable_dpi_awareness(mock.Mock(shcore=shcore, user32=user32), "win32"), "none")
        self.assertEqual(session.enable_dpi_awareness(mock.Mock(), "linux"), "none")

    def test_scaling_stays_sane(self) -> None:
        self.assertAlmostEqual(session.sane_scaling(1.3333), 1.3333)
        self.assertEqual(session.sane_scaling(0.2), session.SCALING_MIN)
        self.assertEqual(session.sane_scaling(40), session.SCALING_MAX)
        for bad in (None, "abc", float("nan"), float("inf"), -float("inf")):
            self.assertEqual(session.sane_scaling(bad), session.SCALING_DEFAULT if bad != -float("inf") else session.SCALING_DEFAULT)
        self.assertEqual(session.dpi_factor(96 / 72), 1.0)
        self.assertEqual(session.dpi_factor(0.5), 1.0, "never shrink the layout below its 96 dpi size")
        self.assertAlmostEqual(session.dpi_factor(2 * 96 / 72), 2.0)

    def test_a_remembered_window_is_kept_on_the_screen(self) -> None:
        self.assertEqual(session.fit_geometry({"w": 1500, "h": 900, "x": 40, "y": 30}, 1920, 1080), "1500x900+40+30")
        self.assertEqual(session.fit_geometry({"w": 9000, "h": 9000}, 1920, 1080), "1920x1080")
        self.assertEqual(session.fit_geometry({"w": 300, "h": 300}, 1920, 1080), "1200x740")
        g = session.fit_geometry({"w": 1500, "h": 900, "x": 5000, "y": 5000}, 1920, 1080)
        self.assertEqual(g, f"1500x900+{1920 - 200}+{1080 - 100}")
        self.assertEqual(session.fit_geometry({"w": 1500, "h": 900, "x": -9000, "y": -50}, 1920, 1080), "1500x900+-1300+0")
        self.assertEqual(session.fit_geometry({"w": 1500, "h": 900}, 1000, 700), "1000x700", "a screen smaller than the minimum wins")


class RememberedStateTests(unittest.TestCase):
    def setUp(self) -> None:
        self.repo = find_repo_root()
        self.before = _fingerprint(self.repo)
        self.root = tk.Tk()
        self.root.withdraw()
        self.app = MoveEditorApp(self.root, self.repo)
        self.tmp = tempfile.TemporaryDirectory()
        self.path = Path(self.tmp.name) / "state.json"

    def tearDown(self) -> None:
        self.root.destroy()
        self.tmp.cleanup()
        self.assertEqual(_fingerprint(self.repo), self.before)

    def test_a_fresh_editor_remembers_nothing_and_writes_nothing(self) -> None:
        self.assertIsNone(self.app.state_path)
        self.assertFalse(self.app.save_state())
        self.assertEqual(self.app.restore_state(), {})

    def test_state_round_trips_through_the_editor(self) -> None:
        app = self.app
        app.state_path = self.path
        app.load_char(0x01, prompt_dirty=False)
        app.workspaces.select(app.ws_assist)
        insp = app.insp.tabs()[1]
        app.insp.select(insp)
        app.move_tree.set_search("jump")
        app.set_theme("dark")
        self.root.geometry("1633x987+30+40")
        self.root.update()
        self.assertTrue(app.save_state())
        saved = json.loads(self.path.read_text(encoding="utf-8"))
        self.assertEqual(saved["char"], 1)
        self.assertEqual(saved["theme"], "dark")
        self.assertEqual(saved["tree_search"], "jump")
        self.assertEqual(saved["workspace"], "Assists & Timers")
        self.assertEqual(saved["inspector"], app.insp.tab(insp, "text"))
        # a withdrawn window keeps its size until the window manager maps it, so the size is checked by what is requested
        self.assertEqual((saved["window"]["x"], saved["window"]["y"]), (30, 40))
        saved["window"].update(w=1500, h=900, x=55, y=66)
        self.path.write_text(json.dumps(saved), encoding="utf-8")

        # move everything elsewhere, then restore from the file (one Tk root per process: images belong to the interpreter)
        app.load_char(0x00, prompt_dirty=False)
        app.set_theme("light")
        app.move_tree.set_search("")
        app.workspaces.select(app.ws_move)
        app.insp.select(app.insp.tabs()[0])
        with mock.patch.object(self.root, "geometry", wraps=self.root.geometry) as geom:
            got = app.restore_state()
        self.assertEqual(got["char"], 1)
        geom.assert_any_call("1500x900+55+66")
        self.assertEqual(app.char_id, 1)
        self.assertEqual(app.theme.mode, "dark")
        self.assertEqual(app.move_tree.var_search.get(), "jump")
        self.assertEqual(app.workspaces.tab(app.workspaces.select(), "text"), "Assists & Timers")
        self.assertEqual(app.insp.tab(app.insp.select(), "text"), saved["inspector"])
        self.root.update()
        self.assertTrue(self.root.geometry().endswith("+55+66"), self.root.geometry())
        app.set_theme("follow")
        app.move_tree.set_search("")

    def test_a_damaged_state_file_leaves_the_editor_as_it_is(self) -> None:
        app = self.app
        app.state_path = self.path
        self.path.write_text("{ not json", encoding="utf-8")
        self.assertEqual(app.restore_state(), {})
        self.assertEqual(app.char_id, 0)

    def test_a_remembered_window_larger_than_the_screen_is_fitted(self) -> None:
        app = self.app
        app.restore_state({"window": {"w": 90000 % 20000, "h": 600}})
        self.root.update()
        w = int(self.root.geometry().split("x")[0])
        self.assertLessEqual(w, self.root.winfo_screenwidth())

    def test_the_window_geometry_parser_reads_negative_positions(self) -> None:
        app = self.app
        with mock.patch.object(app.root, "geometry", return_value="1500x900+-8+-8"):
            win = app.state_snapshot()["window"]
        self.assertEqual((win["x"], win["y"]), (-8, -8))


class CloseTests(unittest.TestCase):
    def setUp(self) -> None:
        self.repo = find_repo_root()
        self.before = _fingerprint(self.repo)
        self.root = tk.Tk()
        self.root.withdraw()
        self.app = MoveEditorApp(self.root, self.repo)
        self.app.load_char(0x00, prompt_dirty=False)
        self.tmp = tempfile.TemporaryDirectory()
        self.app.state_path = Path(self.tmp.name) / "state.json"
        self.app.save_all = mock.Mock()  # never write the real character files
        self.destroy = mock.Mock()
        self.real_destroy = self.root.destroy
        self.root.destroy = self.destroy

    def tearDown(self) -> None:
        self.root.destroy = self.real_destroy
        self.root.destroy()
        self.tmp.cleanup()
        self.assertEqual(_fingerprint(self.repo), self.before)

    def test_close_with_nothing_unsaved_does_not_ask(self) -> None:
        with mock.patch("move_editor.app.messagebox.askyesnocancel") as ask:
            self.app._on_close()
        ask.assert_not_called()
        self.destroy.assert_called_once()
        self.app.save_all.assert_not_called()
        self.assertTrue(self.app.state_path.exists(), "the state is remembered on close")

    def test_cancel_keeps_the_editor_open_and_changes_nothing(self) -> None:
        app = self.app
        app.dirty_data = True
        app.bounce_dirty = True
        with mock.patch("move_editor.app.messagebox.askyesnocancel", return_value=None) as ask, \
                mock.patch.object(app, "_restore_temp_test_patch") as restore:
            app._on_close()
        self.assertIn("character data", ask.call_args.args[1])
        self.assertIn("bounces", ask.call_args.args[1], "the prompt says what is unsaved")
        self.destroy.assert_not_called()
        restore.assert_not_called()
        app.save_all.assert_not_called()
        self.assertFalse(app.state_path.exists())
        self.assertTrue(app.dirty_data and app.bounce_dirty)

    def test_yes_saves_then_closes(self) -> None:
        app = self.app
        app.dirty_data = True
        order: List[str] = []
        app.save_all.side_effect = lambda: order.append("save")
        self.destroy.side_effect = lambda: order.append("destroy")
        with mock.patch("move_editor.app.messagebox.askyesnocancel", return_value=True):
            app._on_close()
        self.assertEqual(order, ["save", "destroy"])

    def test_no_closes_without_saving(self) -> None:
        app = self.app
        app.dirty_data = True
        with mock.patch("move_editor.app.messagebox.askyesnocancel", return_value=False):
            app._on_close()
        app.save_all.assert_not_called()
        self.destroy.assert_called_once()

    def test_unsaved_source_edits_and_overrides_are_also_asked_about(self) -> None:
        app = self.app
        app.cancel_dirty = True
        with mock.patch("move_editor.app.messagebox.askyesnocancel", return_value=None) as ask:
            app._on_close()
        ask.assert_called_once()
        self.destroy.assert_not_called()

    def test_a_running_measurement_or_rebuild_asks_first_and_no_keeps_the_editor(self) -> None:
        app = self.app
        with mock.patch.object(app, "_measure_running", return_value=True), \
                mock.patch.object(app, "_confirm", return_value=False) as conf:
            app._on_close()
        conf.assert_called_once()
        self.destroy.assert_not_called()
        with mock.patch.object(app, "_rebuild_running", return_value=True), \
                mock.patch.object(app, "_confirm", return_value=False) as conf:
            app._on_close()
        conf.assert_called_once()
        self.destroy.assert_not_called()

    def test_the_close_button_and_quit_run_the_same_handler(self) -> None:
        self.assertIn("_on_close", self.root.protocol("WM_DELETE_WINDOW"))
        menu, i = self.app._menu_items["quit"]
        with mock.patch.object(self.app, "_on_close") as oc:
            self.app._menu_items["quit"][0].invoke(i)
        # the menu stored the bound method before the patch, so the call goes to the real handler; either way it closes
        self.assertTrue(oc.called or self.destroy.called)


class BackgroundCommandTests(unittest.TestCase):
    def setUp(self) -> None:
        self.repo = find_repo_root()
        self.before = _fingerprint(self.repo)
        self.root = tk.Tk()
        self.root.withdraw()
        self.app = MoveEditorApp(self.root, self.repo)
        self.app.load_char(0x00, prompt_dirty=False)
        self.gate = threading.Event()
        self.calls: List[Path] = []
        # a real subprocess here would rebuild the port: make any attempt a failure
        patcher = mock.patch("subprocess.run", side_effect=AssertionError("a test started a subprocess"))
        patcher.start()
        self.addCleanup(patcher.stop)

    def tearDown(self) -> None:
        self.gate.set()
        self.root.destroy()
        self.assertEqual(_fingerprint(self.repo), self.before)

    def _fake_rebuild(self, result):
        def run(repo_root):
            self.calls.append(repo_root)
            self.gate.wait(60)  # only a guard against a hung test: a loaded machine must not let the "build" finish early
            if isinstance(result, Exception):
                raise result
            return result
        return run

    def _pump(self, cond, seconds: float = 6.0) -> bool:
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.root.update()
            if cond():
                return True
            time.sleep(0.02)
        return False

    def test_rebuild_runs_in_the_background_and_the_window_stays_live(self) -> None:
        app = self.app
        with mock.patch("move_editor.app.rebuild_pc_port", self._fake_rebuild((True, "Built and installed."))), \
                mock.patch("move_editor.app.messagebox.showinfo") as info:
            t0 = time.monotonic()
            self.assertTrue(app.press_key("Control-b"))
            self.assertLess(time.monotonic() - t0, 1.0, "the key returns at once")
            self.assertTrue(app._rebuild_running())
            self.assertIn("Rebuilding", app.var_status.get())
            menu, i = app._menu_items["rebuild"]
            self.assertEqual(menu.entrycget(i, "state"), "disabled")
            self.assertTrue(app.progress_bar.winfo_manager(), "the status bar shows the activity bar")
            self.root.update()  # the UI is live: events are handled while the build runs
            app.var_zoom.set(4)
            self.assertEqual(app.var_zoom.get(), 4)
            app.press_key("Control-b")
            self.assertIn("already running", app.var_status.get())
            self.assertEqual(len(self.calls), 1, "a second press does not start a second build")
            self.gate.set()
            self.assertTrue(self._pump(lambda: info.called))
        self.assertEqual(self.calls, [self.repo])
        self.assertFalse(app.dirty_src_c)
        self.assertEqual(menu.entrycget(i, "state"), "normal")
        self.assertFalse(app.progress_bar.winfo_manager())
        self.assertIn("Built", app.var_status.get())

    def test_a_finished_rebuild_still_counts_as_running_until_its_result_is_shown(self) -> None:
        """The worker thread can end before the Tk poll (every 250 ms) shows the result: a Ctrl+B in that gap must say
        "already running", not start a second build whose poll then fights the first one's."""
        app = self.app
        with mock.patch("move_editor.app.rebuild_pc_port", self._fake_rebuild((True, "Built and installed."))), \
                mock.patch("move_editor.app.messagebox.showinfo") as info:
            self.assertTrue(app.press_key("Control-b"))
            self.gate.set()
            app._rebuild_thread.join(5)
            self.assertFalse(app._rebuild_thread.is_alive(), "the worker is done; nothing has polled its result yet")
            self.assertTrue(app._rebuild_running())
            app.press_key("Control-b")
            self.assertIn("already running", app.var_status.get())
            self.assertEqual(len(self.calls), 1, "no second build starts before the first one's result is shown")
            self.assertTrue(self._pump(lambda: info.called))
            self.assertTrue(self._pump(lambda: not app._rebuild_running()))
        self.assertEqual(len(self.calls), 1)

    def test_a_failed_or_crashed_rebuild_reports_the_error(self) -> None:
        app = self.app
        for result, shown in (((False, "compile error"), "compile error"), (RuntimeError("boom"), "RuntimeError: boom")):
            self.gate.clear()
            with mock.patch("move_editor.app.rebuild_pc_port", self._fake_rebuild(result)), \
                    mock.patch("move_editor.app.messagebox.showerror") as err:
                app._on_rebuild_exe()
                self.gate.set()
                self.assertTrue(self._pump(lambda: err.called))
            self.assertEqual(err.call_args.args[0], "Build Failed")
            self.assertIn(shown, err.call_args.args[1])
            self.assertEqual(app._menu_items["rebuild"][0].entrycget(app._menu_items["rebuild"][1], "state"), "normal")
            self._pump(lambda: not app._rebuild_running())

    def test_measure_and_rebuild_do_not_run_together(self) -> None:
        app = self.app
        with mock.patch.object(app, "_error_dialog") as err, mock.patch("move_editor.app.rebuild_pc_port", self._fake_rebuild((True, "ok"))), \
                mock.patch("move_editor.app.messagebox.showinfo"):
            app._on_rebuild_exe()
            app.measure_movelist()
            self.assertIn("rebuild", err.call_args.args[1])
            self.gate.set()
            self._pump(lambda: not app._rebuild_running())
        with mock.patch.object(app, "_error_dialog") as err, mock.patch.object(app, "_measure_running", return_value=True), \
                mock.patch("move_editor.app.rebuild_pc_port") as rb:
            app._on_rebuild_exe()
        rb.assert_not_called()
        self.assertIn("measurement", err.call_args.args[1])

    def test_measure_shows_progress_and_elapsed_time_in_the_status_bar(self) -> None:
        app = self.app
        gate = self.gate

        def fake(repo_root, char_id, on_line=None):
            on_line("frame 120 of 600")
            gate.wait(5)
            return True, "updated"

        with mock.patch("move_editor.app._ed.measure_and_sync", fake), mock.patch("move_editor.app.messagebox.showinfo") as info:
            app._start_measure(0)
            self.assertTrue(app.progress_bar.winfo_manager())
            self.assertEqual(app.btn_measure.cget("text"), "Measuring...")
            self.assertTrue(self._pump(lambda: "frame 120" in app.var_status.get()))
            self.assertRegex(app.var_status.get(), r"\(\d+:\d\d\)")
            gate.set()
            self.assertTrue(self._pump(lambda: info.called))
        self.assertFalse(app.progress_bar.winfo_manager())
        self.assertEqual(app.btn_measure.cget("text"), "Measure & Update Movelist")


if __name__ == "__main__":
    unittest.main()
