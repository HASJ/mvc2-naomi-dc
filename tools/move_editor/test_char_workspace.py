"""Tests of the Character workspace (char_panel.py) on a character's properties (char_props.py).

The window is built withdrawn (never shown, so it cannot take focus). Nothing here writes to the repository's src/:
Save is tried on a scratch copy of the files.
Run from tools/:  python -m unittest move_editor.test_char_workspace
"""
from __future__ import annotations

import shutil
import tempfile
import tkinter as tk
import unittest
from pathlib import Path
from tkinter import ttk
from unittest import mock

from move_editor import char_props, src_stage
from move_editor.app import MoveEditorApp, find_repo_root
from move_editor.src_stage import SrcOp
from move_editor.tooltip import has_tooltip


def _walk(w):
    yield w
    for c in w.winfo_children():
        yield from _walk(c)


class CharacterWorkspaceTests(unittest.TestCase):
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
        self.before = self._src_bytes(0x00)

    def tearDown(self) -> None:
        self.assertEqual(self._src_bytes(0x00), self.before, "a test changed the real src/")

    def _src_bytes(self, cid: int) -> dict:
        return {rel: (self.repo / rel).read_bytes() for rel in src_stage.stage_files(cid) if (self.repo / rel).exists()}

    def _type(self, ident: str, value, how: str = "enter") -> None:
        f = self.app.char_fields[ident]
        f["var"].set(str(value))
        f["widget"]._mv_commit(how)
        self.root.update()

    def _scratch_repo(self, cid: int) -> Path:
        tmp = Path(tempfile.mkdtemp(prefix="mvc2_charws_"))
        self.addCleanup(shutil.rmtree, tmp, True)
        for rel in src_stage.stage_files(cid):
            if (self.repo / rel).exists():
                (tmp / rel).parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(self.repo / rel, tmp / rel)
        return tmp

    # -- what the page shows ----------------------------------------------------------------------------------------
    def test_fields_show_ryus_values(self) -> None:
        cp = char_props.read_character(self.repo, 0x00)
        self.assertGreater(len(self.app.char_fields), 60)
        for p in cp.props:
            f = self.app.char_fields.get(p.id)
            if p.used or p.id.startswith(("walk", "jump", "sjump", "airjump_n", "weight", "size", "gauge", "armor")):
                self.assertIsNotNone(f, p.id)
                self.assertEqual(f["var"].get(), str(p.value), p.id)
        self.assertEqual(self.app.char_fields["walk_fwd"]["var"].get(), "1024")
        self.assertEqual(self.app.char_fields["jump_neutral_rise"]["var"].get(), "2432")
        self.assertEqual(self.app.char_fields["weight"]["var"].get(), "3")
        self.assertEqual(self.app.char_fields["def_rate"]["var"].get(), "32")

    def test_groups_are_on_the_page(self) -> None:
        titles = {str(w.cget("text")) for w in _walk(self.app.char_box) if isinstance(w, ttk.LabelFrame)}
        for want in ("Walk", "Jump", "Super jump", "Air jump", "Super Hop", "Air limits", "Air dash", "Dash & flight", "Body"):
            self.assertIn(want, titles)
        self.assertTrue(any("Shared by every character" in t for t in titles))

    def test_air_dash_columns_follow_the_family(self) -> None:
        labels = {str(w.cget("text")) for w in _walk(self.app.char_box) if isinstance(w, ttk.Label)}
        self.assertIn("Air dash: hop-back speed", labels)
        self.assertIn("Air dash: rise speed", labels)  # the default take-off does not read it: shown, not editable
        self.assertTrue(any(t.startswith("0  (not read") for t in labels))
        self.assertNotIn("airdash_3", self.app.char_fields)
        self.app.load_char(0x35, prompt_dirty=False)  # Blackheart: sideways speed, rise speed and gravity are read
        self.root.update()
        labels = {str(w.cget("text")) for w in _walk(self.app.char_box) if isinstance(w, ttk.Label)}
        self.assertIn("Air dash: sideways speed", labels)
        self.assertIn("Air dash: gravity", labels)
        self.assertNotIn("airdash_2", self.app.char_fields)  # Blackheart does not read the frames column
        self.assertIn("airdash_3", self.app.char_fields)

    def test_own_routine_character_shows_constants_and_file_lines(self) -> None:
        self.app.load_char(0x0C, prompt_dirty=False)  # one of the seven characters with an air dash routine of their own
        self.root.update()
        cp = char_props.read_character(self.repo, 0x0C)
        self.assertEqual(cp.air_dash_family, "own")
        texts = " ".join(str(w.cget("text")) for w in _walk(self.app.char_box) if isinstance(w, ttk.Label))
        self.assertIn("runs its own air dash routine", texts)
        self.assertNotIn("airdash_0", self.app.char_fields)
        self.assertIn("src/s_pl0c.c:", texts)
        const = next(c for c in cp.constants if c.group == "Dash")
        self.assertIn(const.id, self.app.char_fields)

    def test_every_widget_has_a_tooltip_and_the_game_ones_say_read_by(self) -> None:
        for w in _walk(self.app.char_box):
            if isinstance(w, (ttk.Label, ttk.Spinbox, ttk.Entry)):
                self.assertTrue(has_tooltip(w), f"{type(w).__name__} {w.cget('text') if isinstance(w, ttk.Label) else ''}")
        for ident, f in self.app.char_fields.items():
            self.assertIn("Read by:", f["widget"]._mv_tooltip.text, ident)

    def test_shared_multipliers_are_read_only_with_a_note(self) -> None:
        labels = [w for w in _walk(self.app.char_box) if isinstance(w, ttk.Label) and "Speed-up multipliers" in str(w.cget("text"))]
        self.assertEqual(len(labels), 1)
        self.assertIn("src/pl_sub.c:787", str(labels[0].cget("text")))
        self.assertIn("Read by:", labels[0]._mv_tooltip.text)

    # -- editing ------------------------------------------------------------------------------------------------------
    def test_an_edit_stages_a_prop_op_and_counts_as_unsaved(self) -> None:
        app = self.app
        self.assertEqual(app.var_sb_dirty.get(), "No unsaved changes")
        self._type("walk_fwd", 1100)
        self.assertEqual(list(app.src_stage.ops), [SrcOp("prop", "walk_fwd", value=1100)])
        self.assertEqual(app.src_stage.properties().get("walk_fwd").value, 1100)
        self.assertEqual(app.char_fields["walk_fwd"]["var"].get(), "1100")
        self.assertTrue(app.dirty_src_c)
        self.assertIn("Unsaved: 1 (character properties", app.var_sb_dirty.get())

    def test_super_hop_fields_stage_edits_and_refuse_out_of_range_values(self) -> None:
        app = self.app
        self.assertEqual(app.char_fields["hop_min"]["var"].get(), "7168")
        self.assertEqual(app.char_fields["hop_stop"]["var"].get(), "5")
        self.assertIn("28", app.char_fields["hop_min"]["equiv"].cget("text"))  # 7168 / 256 dots above the floor
        self._type("hop_stop", 12)
        self._type("hop_min", 5120)
        self.assertEqual(list(app.src_stage.ops), [SrcOp("prop", "hop_stop", value=12), SrcOp("prop", "hop_min", value=5120)])
        for ident, text in (("hop_stop", 0), ("hop_stop", 64), ("hop_min", -1)):
            self._type(ident, text)
            self.assertTrue(app.char_fields[ident]["widget"].instate(["invalid"]), f"{ident}={text}")
        self.assertEqual(len(app.src_stage.ops), 2)

    def test_super_hop_steering_and_limits_show_values_and_support_undo(self) -> None:
        app = self.app
        cp = char_props.read_character(self.repo, 0x00)
        ids = [f"hopctrl_{direction}_{stick}" for stick in ("fwd", "back")
               for direction in ("neutral", "fwd", "back")]
        ids += [f"{prefix}_{bound}" for prefix in ("hoplim", "hoplim_up") for bound in ("min", "max")]
        for ident in ids:
            field = app.char_fields[ident]
            prop = cp.get(ident)
            self.assertEqual(field["var"].get(), str(prop.value), ident)
            self.assertEqual(float(field["widget"].cget("from")), prop.lo, ident)
            self.assertEqual(float(field["widget"].cget("to")), prop.hi, ident)
            self.assertIn(prop.unit, field["widget"]._mv_tooltip.text, ident)
        group = app.char_fields["hop_min"]["widget"].master
        widgets = [w for w in group.winfo_children() if isinstance(w, ttk.Spinbox)]
        expected = [app.char_fields[ident]["widget"] for ident in ["hop_min", "hop_stop", *ids]]
        self.assertEqual(widgets, expected)  # each field appears once, in keyboard traversal order
        labels = {str(w.cget("text")) for w in group.winfo_children() if isinstance(w, ttk.Label)}
        self.assertTrue({"Normal", "Sped up", "Toward", "Away"} <= labels)
        ident = "hopctrl_fwd_back"
        old = cp.get(ident).value
        self._type(ident, old + 1)
        self.assertEqual(list(app.src_stage.ops), [SrcOp("prop", ident, value=old + 1)])
        app.undo()
        self.root.update()
        self.assertEqual(app.src_stage.ops, [])
        self.assertEqual(app.char_fields[ident]["var"].get(), str(old))

    def test_the_same_value_stages_nothing(self) -> None:
        self._type("walk_fwd", 1024)
        self.assertEqual(self.app.src_stage.ops, [])

    def test_a_bad_value_turns_the_field_red_and_stages_nothing(self) -> None:
        for text in ("abc", "99999999"):
            self._type("weight", text)
            sp = self.app.char_fields["weight"]["widget"]
            self.assertTrue(sp.instate(["invalid"]), text)
            self.assertEqual(self.app.src_stage.ops, [])
        self.assertIn("Weight", self.app.var_status.get())

    def test_escape_puts_the_old_value_back_and_shift_arrows_step_ten(self) -> None:
        f = self.app.char_fields["gauge"]
        sp = f["widget"]
        sp._mv_focus_in()  # the handlers the bindings run (a withdrawn window has no focus for key events)
        f["var"].set("40")
        sp._mv_escape()
        self.assertEqual(f["var"].get(), "32")
        sp._mv_step(10)  # Shift+Up
        self.root.update()
        self.assertEqual(self.app.src_stage.properties().get("gauge").value, 42)
        sp._mv_step(-10)  # Shift+Down
        self.assertEqual(self.app.src_stage.properties().get("gauge").value, 32)

    def test_peak_and_air_time_follow_the_fields_as_typed(self) -> None:
        app = self.app
        var = app.char_jump_text[("jump", "neutral")]
        peak, frame, air = char_props.simulate_jump(2432, -108)
        self.assertIn(f"peak {peak:.1f}", var.get())
        self.assertIn(f"{air} frames in the air", var.get())
        app.char_fields["jump_neutral_rise"]["var"].set("3000")  # typed, not applied yet
        peak2, _f, air2 = char_props.simulate_jump(3000, -108)
        self.assertGreater(peak2, peak)
        self.assertIn(f"peak {peak2:.1f}", var.get())
        self.assertIn(f"{air2} frames", var.get())
        self.assertEqual(app.src_stage.ops, [])
        app.char_fields["jump_neutral_rise"]["var"].set("junk")
        self.assertEqual(var.get(), "-")
        # the super jump uses the gravity after the top
        sv = app.char_jump_text[("sjump", "neutral")]
        before = sv.get()
        app.char_fields["sjfall"]["var"].set("-40")
        self.assertNotEqual(sv.get(), before)
        self.assertIn(f"peak {char_props.simulate_jump(4096, -100, -40)[0]:.1f}", sv.get())

    def test_an_edit_moves_the_peak_and_undo_puts_everything_back(self) -> None:
        app = self.app
        var = app.char_jump_text[("jump", "back")]
        old = var.get()
        self._type("jump_back_rise", 3200)
        self.assertNotEqual(var.get(), old)
        self.assertEqual(app.src_stage.properties().jumps[2].peak, char_props.simulate_jump(3200, -108)[0])
        app.undo()
        self.root.update()
        self.assertEqual(app.src_stage.ops, [])
        self.assertEqual(app.char_fields["jump_back_rise"]["var"].get(), "2560")
        self.assertEqual(var.get(), old)
        self.assertEqual(app.var_sb_dirty.get(), "No unsaved changes")
        app.redo()
        self.root.update()
        self.assertEqual(app.char_fields["jump_back_rise"]["var"].get(), "3200")
        self.assertIn("character properties", app.var_sb_dirty.get())

    def test_a_constant_edit_is_staged_on_its_line(self) -> None:
        app = self.app
        cp = char_props.read_character(self.repo, 0x00)
        speed = next(c for c in cp.constants if c.id.endswith(":spd.x") and "dash_start" in c.name)
        frames = next(c for c in cp.constants if c.kind == "frames")
        self._type(speed.id, "9.5")
        self.assertEqual(app.src_stage.ops[-1], SrcOp("prop", speed.id, value=9.5))
        self.assertEqual(app.src_stage.properties().constant(speed.id).value, 9.5)
        self._type(frames.id, 30)
        self.assertEqual(app.src_stage.properties().constant(frames.id).value, 30)
        self.assertEqual(len(app.src_stage.ops), 2)
        self._type(speed.id, "-1")  # a speed is a size: the sign stays as it is
        self.assertTrue(app.char_fields[speed.id]["widget"].instate(["invalid"]))
        self.assertEqual(len(app.src_stage.ops), 2)

    # -- Save and switching ---------------------------------------------------------------------------------------------
    def test_save_writes_the_right_line_of_a_scratch_copy(self) -> None:
        app = self.app
        tmp = self._scratch_repo(0x00)
        self._type("walk_fwd", 1100)
        self._type("size_top", 100)
        ops = tuple(app.src_stage.ops)
        app.src_stage.close()
        app.src_stage = src_stage.SrcStage(tmp, 0x00)
        app.src_stage.reset(ops)
        self.assertTrue(app._write_src_stage())
        self.assertEqual(app.src_stage.ops, [])
        cp = char_props.read_character(tmp, 0x00)
        self.assertEqual(cp.get("walk_fwd").value, 1100)
        self.assertEqual(cp.get("size_top").value, 100)
        changed = []
        for rel in ("src/chrmove.c", "src/chrdef.c"):
            a = (self.repo / rel).read_text(encoding="utf-8", errors="replace").splitlines()
            b = (tmp / rel).read_text(encoding="utf-8", errors="replace").splitlines()
            self.assertEqual(len(a), len(b), rel)
            changed += [(rel, i + 1) for i, (x, y) in enumerate(zip(a, b)) if x != y]
        self.assertEqual(len(changed), 2, changed)  # one number in each table, no other line
        self.assertEqual(app.char_fields["walk_fwd"]["var"].get(), "1100")
        self.assertEqual(app.var_sb_dirty.get().split(" (")[0], "Unsaved: 1" if app.dirty_src_c else "No unsaved changes")

    def test_switching_character_asks_first_when_a_property_is_staged(self) -> None:
        app = self.app
        self._type("walk_fwd", 1100)
        with mock.patch("move_editor.app.messagebox.askyesno", return_value=False) as ask:
            app.load_char(0x01)
        ask.assert_called_once()
        self.assertEqual(app.char_id, 0x00)
        self.assertEqual(app.char_fields["walk_fwd"]["var"].get(), "1100")
        with mock.patch("move_editor.app.messagebox.askyesno", return_value=True):
            app.load_char(0x01)
        self.root.update()
        self.assertEqual(app.char_id, 0x01)
        self.assertEqual(app.src_stage.ops, [])
        cp = char_props.read_character(self.repo, 0x01)
        self.assertEqual(app.char_fields["walk_fwd"]["var"].get(), str(cp.get("walk_fwd").value))
        app.load_char(0x00, prompt_dirty=False)


if __name__ == "__main__":
    unittest.main()
