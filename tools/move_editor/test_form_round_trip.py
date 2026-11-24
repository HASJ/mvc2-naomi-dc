"""The hit row, frame and box forms must lose no value: a form edit of a row writes back every bit it read.

Also covers the frame form's priority and shadow fields and the box bar's turned lift."""

from __future__ import annotations

import shutil
import sys
import tempfile
import tkinter as tk
from tkinter import ttk
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import c_data
from move_editor.app import MoveEditorApp, find_repo_root
from move_editor.constants import STRENGTH_LEVEL_NAMES
from move_editor.field_bits import LIFT_ONLY_FIRST, catch2_lift, with_catch2_lift


class EditorCase(unittest.TestCase):
    """One withdrawn editor for the class, with a fresh copy of Akuma's data and his first special state per test."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.repo = find_repo_root()
        cls.root = tk.Tk()
        cls.root.withdraw()
        cls.app = MoveEditorApp(cls.root, cls.repo)
        cls.root.update_idletasks()

    @classmethod
    def tearDownClass(cls) -> None:
        cls.app.stop_play()
        cls.root.destroy()

    def setUp(self) -> None:
        self.app.load_char(0x1E, prompt_dirty=False)
        self.app._select_action(next(a for a in self.app.filtered_actions if a.group == 21))
        self.app.var_clone_shared.set(False)


def save_reload(repo: Path, data: c_data.CharSourceData) -> c_data.CharSourceData:
    """Write `data` as C into a temporary tree and load it back."""
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        (tmp / "data").mkdir()
        (tmp / "include").mkdir()
        (tmp / "src").mkdir()
        shutil.copy2(repo / "include" / "pl00_def.h", tmp / "include" / "pl00_def.h")
        shutil.copy2(repo / "src" / "s_pl00.c", tmp / "src" / "s_pl00.c")
        c_data.save_char_c(tmp, data)
        c_data.save_frame_box_c(tmp, data)
        c_data.save_hit_c(tmp, data)
        c_data.save_hit_dt_c(tmp, data)
        return c_data.load_character(tmp, data.char_id)


HIT_BYTES = ("damage", "damage_type", "atck_kind", "damage_kind", "piyo", "hit_stop", "sandbag_time", "sleep_time",
             "power", "atck_range", "hit_mark", "score", "hit_se", "shc", "jug", "range_box", "range_box2", "hit_flag",
             "unk_13", "guard_time", "unk_15", "catch_ng_time", "abyss_jug", "hit_cnt", "cpu_answer_no",
             "unk_1a_0", "unk_1a_1")


class HitRowFormTests(EditorCase):
    def test_hit_row_survives_the_form_for_every_byte_value(self) -> None:
        hd = self.app._current_hit_data()
        self.assertIsNotNone(hd)
        self.assertFalse(self.app.no_active_hit_data)  # or the handler returns early and the test proves nothing
        with mock.patch.object(MoveEditorApp, "_push_undo", lambda _self: None):
            for b in range(256):
                for name in HIT_BYTES:
                    setattr(hd, name, b)
                hd.vector = b - 256 if b > 127 else b
                before = c_data.compile_hit_data_bin([hd])
                self.app._sync_hit_data_to_ui()
                self.app._on_hit_data_changed()
                self.assertEqual(c_data.compile_hit_data_bin([hd]), before, f"every byte = {b:#04x}")

    def test_a_named_level_replaces_an_unknown_label(self) -> None:
        hd = self.app._current_hit_data()
        hd.damage_kind = 0x60
        self.app._sync_hit_data_to_ui()
        self.assertEqual(self.app.var_hd_strength.get(), "0x60: Unknown")
        hd.damage_kind = 0x40
        self.app._sync_hit_data_to_ui()
        self.assertEqual(self.app.var_hd_strength.get(), STRENGTH_LEVEL_NAMES[0x40])
        hd.atck_kind = 0x03
        self.app._sync_hit_data_to_ui()
        self.assertEqual(self.app.var_hd_guard.get(), "3: Unknown")

    def test_level_0x40_survives_save_and_reload(self) -> None:
        d = c_data.load_character(self.repo, 0x00)
        d.hit_data[0].damage_kind = 0x41  # level 0x40 and an element, on Ryu's 5LP row, which never had the level
        r = save_reload(self.repo, d)
        self.assertEqual(r.hit_data[0].damage_kind, 0x41)
        self.assertEqual(c_data.compile_hit_data_bin(r.hit_data), c_data.compile_hit_data_bin(d.hit_data))


class FrameAndBoxFormTests(EditorCase):
    def test_frame_attack_byte_survives_the_form(self) -> None:
        with mock.patch.object(MoveEditorApp, "_push_undo", lambda _self: None):
            for b in range(256):
                self.app._current_frame().atck = b
                self.app._sync_frame_to_ui()
                self.app._on_frame_fields_changed()
                self.assertEqual(self.app._current_frame().atck, b, f"atck = {b:#04x}")

    def test_box_flag_words_survive_the_form(self) -> None:
        fb = self.app.char_data.frame_boxes[self.app._current_frame().box]
        with mock.patch.object(MoveEditorApp, "_push_undo", lambda _self: None):
            for hi in range(0, 0x10000, 0x2000):
                fb.atck_box2, fb.body_box3 = hi | 0x0123, hi | 0x0045
                self.app._sync_hitbox_fields_to_ui()
                self.app._on_hb_flags_changed()
                self.assertEqual((fb.atck_box2 & 0xFFFF, fb.body_box3 & 0xFFFF), (hi | 0x0123, hi | 0x0045), f"{hi:#06x}")

    def test_the_throw_box_and_body3_controls_still_apply(self) -> None:
        fb = self.app.char_data.frame_boxes[self.app._current_frame().box]
        fb.atck_box2, fb.body_box3 = 0x2123, 0x8045
        self.app._sync_hitbox_fields_to_ui()
        self.app.var_hb_throw_bit.set(True)
        self.app.var_hb_body3_type.set("0x4000 (Type 6)")
        self.app._on_hb_flags_changed()
        self.assertEqual((fb.atck_box2 & 0xFFFF, fb.body_box3 & 0xFFFF), (0xA123, 0xC045))


class FramePrioShadowTests(EditorCase):
    def test_prio_and_shadow_show_and_apply(self) -> None:
        fr = self.app._current_frame()
        fr.prio, fr.shadow = 0x90, 0xE3
        self.app._sync_frame_to_ui()
        self.assertEqual((self.app.var_fr_prio.get(), self.app.var_fr_shadow.get()), (-112, 0xE3))
        self.app.var_fr_prio.set(-128)
        self.app.var_fr_shadow.set(0xFF)
        self.app._on_frame_fields_changed()
        fr = self.app._current_frame()
        self.assertEqual((fr.prio, fr.shadow), (0x80, 0xFF))
        self.assertTrue(self.app.dirty_data)

    def test_prio_and_shadow_survive_the_form_for_every_byte_value(self) -> None:
        with mock.patch.object(MoveEditorApp, "_push_undo", lambda _self: None):
            for b in range(256):
                fr = self.app._current_frame()
                fr.prio = fr.shadow = b
                self.app._sync_frame_to_ui()
                self.app._on_frame_fields_changed()
                fr = self.app._current_frame()
                self.assertEqual((fr.prio, fr.shadow), (b, b))

    def test_prio_and_shadow_survive_save_and_reload(self) -> None:
        def frames(data: c_data.CharSourceData) -> list:
            return [it for seq in data.sequences.values() for it in seq.items
                    if isinstance(it, c_data.CGFrame) and it.kind == "CG_FRAME"]

        d = c_data.load_character(self.repo, 0x00)
        a, b = frames(d)[:2]
        a.prio, a.shadow = 0x80, 0xFF  # -128, and no shadow
        b.prio, b.shadow = 0x7F, 0x1F
        r = save_reload(self.repo, d)
        self.assertEqual([(f.prio, f.shadow) for f in frames(r)[:2]], [(0x80, 0xFF), (0x7F, 0x1F)])
        self.assertEqual(c_data.compile_char_bin(r), c_data.compile_char_bin(d))


class LiftTests(EditorCase):
    def setUp(self) -> None:
        super().setUp()
        # Akuma's first held animation, on its first frame: FrameBox row 92, a lift word (0x8060) that 3 frames share
        self.assertTrue(self.app._jump_to_state(16, 0, sync_hit=False))

    def box(self) -> c_data.FrameBox:
        return self.app.char_data.frame_boxes[self.app._current_frame().box]

    def test_lift_word_survives_the_form_and_edits_apply(self) -> None:
        fb = self.box()
        for w in (0x0000, 0x0001, 0x8000, 0x8060, 0x92FF):  # none, a second catch box, lifts
            fb.catch_box2 = w
            self.app._sync_hitbox_fields_to_ui()
            self.app._on_hb_flags_changed()
            self.assertEqual(fb.catch_box2 & 0xFFFF, w, f"{w:#06x}")
        fb.catch_box2 = 0x8060
        self.app._sync_hitbox_fields_to_ui()
        self.assertEqual((self.app.var_hb_lift_on.get(), self.app.var_hb_lift.get()), (True, 0x60))
        self.app.var_hb_lift.set(0x40)
        self.app._on_hb_flags_changed()
        self.assertEqual(self.box().catch_box2 & 0xFFFF, 0x8040)
        self.app.var_hb_lift_on.set(False)
        self.app._on_hb_flags_changed()
        self.assertEqual(self.box().catch_box2 & 0xFFFF, 0x0000)

    def test_the_note_follows_the_frame(self) -> None:
        self.app._sync_hitbox_fields_to_ui()
        self.assertEqual(self.app.var_hb_lift_note.get(), "")
        self.app._select_action(next(a for a in self.app.filtered_actions if a.group == 21))
        self.app._sync_hitbox_fields_to_ui()
        self.assertEqual(self.app.var_hb_lift_note.get(), LIFT_ONLY_FIRST)

    def test_lift_edit_undoes_and_clones_a_shared_row(self) -> None:
        self.app.var_clone_shared.set(True)
        fr = self.app._current_frame()
        old_box = fr.box
        other = next(f for seq in self.app.char_data.sequences.values() for f in seq.items
                     if isinstance(f, c_data.CGFrame) and f.kind == "CG_FRAME" and f is not fr)
        other.box = old_box  # the row is shared whatever the data says
        old_word = self.box().catch_box2
        self.app._sync_hitbox_fields_to_ui()
        self.app.var_hb_lift_on.set(True)
        self.app.var_hb_lift.set(0x7E)
        self.app._on_hb_flags_changed()
        self.assertNotEqual(self.app._current_frame().box, old_box)
        self.assertEqual(self.app.char_data.frame_boxes[old_box].catch_box2, old_word)
        self.assertEqual(self.box().catch_box2 & 0xFFFF, 0x807E)
        self.app.undo()
        self.assertEqual(self.app._current_frame().box, old_box)

    def test_lift_number_waits_for_the_box(self) -> None:
        self.app.var_clone_shared.set(True)
        fr = self.app._current_frame()
        other = next(f for seq in self.app.char_data.sequences.values() for f in seq.items
                     if isinstance(f, c_data.CGFrame) and f.kind == "CG_FRAME" and f is not fr)
        other.box = fr.box  # the row is shared whatever the data says
        self.box().catch_box2 = 0x0000
        self.app._sync_hitbox_fields_to_ui()
        self.assertFalse(self.app.var_hb_lift_on.get())
        self.app.dirty_data = False  # so that the check below shows whether the number sets it
        row = self.app._current_frame().box
        rows = len(self.app.char_data.frame_boxes)
        undo_depth = len(self.app.undo_stack)
        self.app.var_hb_lift.set(0x60)
        self.app._on_hb_lift_changed()
        self.assertEqual(self.app._current_frame().box, row)
        self.assertEqual(len(self.app.char_data.frame_boxes), rows)
        self.assertEqual(len(self.app.undo_stack), undo_depth)
        self.assertFalse(self.app.dirty_data)
        self.assertEqual(self.app.var_hb_lift.get(), 0x60)
        self.assertEqual(self.box().catch_box2 & 0xFFFF, 0x0000)
        self.app.var_hb_lift_on.set(True)
        self.app._on_hb_flags_changed()
        self.assertEqual(self.box().catch_box2 & 0xFFFF, 0x8060)

    def test_lift_spinbox_calls_the_waiting_handler(self) -> None:
        def find(widget: tk.Misc) -> list:
            found = [widget] if isinstance(widget, ttk.Spinbox) and str(widget.cget("textvariable")) == str(self.app.var_hb_lift) else []
            for child in widget.winfo_children():
                found += find(child)
            return found

        spinboxes = find(self.root)
        self.assertEqual(len(spinboxes), 1)
        sp = spinboxes[0]
        for how in ("arrow", "enter"):
            with self.subTest(how=how):
                self.app.var_clone_shared.set(True)
                fr = self.app._current_frame()
                next(f for seq in self.app.char_data.sequences.values() for f in seq.items
                     if isinstance(f, c_data.CGFrame) and f.kind == "CG_FRAME" and f is not fr).box = fr.box
                self.box().catch_box2 = 0x0000
                self.app._sync_hitbox_fields_to_ui()
                row, rows, undo_depth = fr.box, len(self.app.char_data.frame_boxes), len(self.app.undo_stack)
                self.app.var_hb_lift.set(0x61)
                if how == "arrow":  # an arrow click runs the spinbox's command
                    self.root.tk.call(str(sp.cget("command")))
                else:  # what Enter and losing the focus run (a withdrawn window has no focus to send keys to)
                    sp._mv_commit("enter")
                self.assertEqual((self.app._current_frame().box, len(self.app.char_data.frame_boxes), len(self.app.undo_stack)),
                                 (row, rows, undo_depth))
                self.assertEqual(self.box().catch_box2 & 0xFFFF, 0x0000)

    def test_lift_word_survives_save_and_reload(self) -> None:
        d = c_data.load_character(self.repo, 0x00)
        d.frame_boxes[1].catch_box2 = with_catch2_lift(d.frame_boxes[1].catch_box2, 255)  # Ryu's row 1 has no lift
        r = save_reload(self.repo, d)
        self.assertEqual(catch2_lift(r.frame_boxes[1].catch_box2), 255)
        self.assertEqual(c_data.compile_frame_box_bin(r.frame_boxes), c_data.compile_frame_box_bin(d.frame_boxes))


if __name__ == "__main__":
    unittest.main()
