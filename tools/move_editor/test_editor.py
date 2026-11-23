"""Automated verification suite for the UMvSC2 Move Property & Hitbox Editor."""

from __future__ import annotations

import re
import shutil
import struct
import sys
import tempfile
import threading
import time
import tkinter as tk
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import app as app_mod
from move_editor import backup_git, c_data, constants, move_catalog, pl_dat
from move_editor import override_edit as oe
from move_editor import editor_data as _ed
from move_editor import frame_data as fd
from move_editor import src_stage
from move_editor.src_patch import SrcPatchError
from move_editor.src_stage import SrcOp
from move_editor.app import LIVE_DIFF_BG, MoveEditorApp, find_repo_root


def pick_move(app: MoveEditorApp, **want: object) -> object:
    """Select the first Move dropdown entry whose EditorMove fields equal `want` (category=, catalog_key=, vkey=, label=)."""
    for i, (kind, em) in enumerate(app._move_dd):
        if kind == "move" and all(getattr(em, k) == v for k, v in want.items()):
            app.cb_move.current(i)
            app._on_move_selected()
            return em
    raise AssertionError(f"no Move dropdown entry for {want}")


class MoveEditorVerificationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.repo = find_repo_root()
        cls.disc = cls.repo / "ports" / "build-dist" / "disc"

    def test_01_all_59_characters_parse_and_compile(self) -> None:
        """All 59 characters must parse cleanly and match Part 5/7 byte-for-byte against PLXX_DAT.BIN."""
        # Note: pl0c, pl18, pl19, pl1a contain unreferenced Arcade ROM overread bytes at tail of C tables
        overread_chars = {0x0C, 0x18, 0x19, 0x1A}
        for cid in range(0x3B):
            d = c_data.load_character(self.repo, cid)
            self.assertGreater(len(d.actions), 0, f"pl{cid:02x} has no actions")
            self.assertEqual(len(d.hit_boxes), 256, f"pl{cid:02x} hit_boxes != 256")
            expected_prm = 32 if cid == 0x34 else 16
            self.assertEqual(len(d.spr_prm), expected_prm, f"pl{cid:02x} spr_prm count mismatch")

            dat_file = self.disc / f"PL{cid:02X}_DAT.BIN"
            if not dat_file.exists():
                continue
            arc = pl_dat.PlDatArchive(dat_file)
            p5 = pl_dat.pad32(c_data.compile_char_bin(d))
            p7 = pl_dat.pad32(c_data.compile_hit_box_bin(d.hit_boxes))
            self.assertEqual(p5, arc.parts[5], f"Part 5 (char) mismatch for pl{cid:02x}")
            self.assertEqual(p7, arc.parts[7], f"Part 7 (hit_box) mismatch for pl{cid:02x}")
            if cid not in overread_chars:
                p6 = pl_dat.pad32(c_data.compile_frame_box_bin(d.frame_boxes))
                p8 = pl_dat.pad32(c_data.compile_hit_data_bin(d.hit_data))
                self.assertEqual(p6, arc.parts[6], f"Part 6 (frame_box) mismatch for pl{cid:02x}")
                self.assertEqual(p8, arc.parts[8], f"Part 8 (hit_data) mismatch for pl{cid:02x}")

    def test_02_c_serializer_roundtrip_temp(self) -> None:
        """Serializing char/frame_box/hit/hit_dt back to C and reparsing must yield identical binary."""
        with tempfile.TemporaryDirectory() as td:
            tmp = Path(td)
            (tmp / "data").mkdir()
            (tmp / "include").mkdir()
            (tmp / "src").mkdir()
            shutil.copy2(self.repo / "include" / "pl00_def.h", tmp / "include" / "pl00_def.h")
            shutil.copy2(self.repo / "src" / "s_pl00.c", tmp / "src" / "s_pl00.c")

            for cid in (0x00, 0x03, 0x1E, 0x34, 0x3A):
                orig = c_data.load_character(self.repo, cid)
                c_data.save_char_c(tmp, orig)
                c_data.save_frame_box_c(tmp, orig)
                c_data.save_hit_c(tmp, orig)
                c_data.save_hit_dt_c(tmp, orig)
                reloaded = c_data.load_character(tmp, cid)

                self.assertEqual(
                    c_data.compile_char_bin(orig),
                    c_data.compile_char_bin(reloaded),
                    f"C roundtrip Part 5 mismatch on pl{cid:02x}",
                )
                self.assertEqual(
                    c_data.compile_frame_box_bin(orig.frame_boxes),
                    c_data.compile_frame_box_bin(reloaded.frame_boxes),
                    f"C roundtrip Part 6 mismatch on pl{cid:02x}",
                )
                self.assertEqual(
                    c_data.compile_hit_box_bin(orig.hit_boxes),
                    c_data.compile_hit_box_bin(reloaded.hit_boxes),
                    f"C roundtrip Part 7 mismatch on pl{cid:02x}",
                )
                self.assertEqual(
                    c_data.compile_hit_data_bin(orig.hit_data),
                    c_data.compile_hit_data_bin(reloaded.hit_data),
                    f"C roundtrip Part 8 mismatch on pl{cid:02x}",
                )

    def test_03_sprite_decoding_and_png(self) -> None:
        """Sprites across multiple characters must decode, composite, and encode to valid RGBA PNGs."""
        for cid, spr_no in [(0x00, 61), (0x03, 1), (0x1E, 61), (0x2C, 1), (0x34, 1), (0x3A, 1)]:
            arc = pl_dat.PlDatArchive(self.disc / f"PL{cid:02X}_DAT.BIN")
            res = arc.render_sprite(spr_no, color_idx=0, flip_h=True)
            self.assertIsNotNone(res, f"Sprite {spr_no} failed on pl{cid:02x}")
            w, h, rgba, ox, oy = res  # type: ignore[misc]
            self.assertGreater(w, 8)
            self.assertGreater(h, 8)
            self.assertEqual(len(rgba), w * h * 4)
            self.assertTrue(any(rgba[3::4]), f"Sprite {spr_no} all transparent on pl{cid:02x}")
            png = pl_dat.rgba_to_png_bytes(w, h, rgba)
            self.assertTrue(png.startswith(b"\x89PNG\r\n\x1a\n"))

    def test_04_pl_dat_patch_and_grow(self) -> None:
        """Patching PL00_DAT.BIN with an added hitbox/frame_box must preserve all other parts cleanly."""
        with tempfile.TemporaryDirectory() as td:
            dst = Path(td) / "PL00_DAT.BIN"
            shutil.copy2(self.disc / "PL00_DAT.BIN", dst)
            before = pl_dat.PlDatArchive(dst)

            d = c_data.load_character(self.repo, 0x00)
            new_hb = c_data.allocate_hit_box(d, c_data.HitBox(-50, 40, -60, 25))
            new_fb = c_data.clone_frame_box(d, 1)
            d.frame_boxes[new_fb].atck_box = new_hb
            d.hit_data[0x02].damage = 25

            pl_dat.patch_pl_dat(
                dst,
                c_data.compile_char_bin(d),
                c_data.compile_frame_box_bin(d.frame_boxes),
                c_data.compile_hit_box_bin(d.hit_boxes),
                c_data.compile_hit_data_bin(d.hit_data),
            )
            after = pl_dat.PlDatArchive(dst)
            self.assertEqual(after.offsets[0] % 32, 0)
            for idx in (0, 1, 2, 3, 4, 9, 10, 11, 12, 13, 14, 15):
                self.assertEqual(before.parts[idx], after.parts[idx], f"Part {idx} corrupted by patch")
            self.assertEqual(len(after.parts[6]), len(before.parts[6]) + 32)  # +16 bytes rounded to 32
            self.assertEqual(after.parts[8][0x02 * 28], 25)

    def test_05_backup_restore_and_git_helpers(self) -> None:
        """BackupManager must keep untouched originals + timestamped snapshots and restore cleanly."""
        with tempfile.TemporaryDirectory() as td:
            fake_repo = Path(td)
            (fake_repo / "data").mkdir(parents=True)
            (fake_repo / "src").mkdir(parents=True)
            (fake_repo / "ports" / "build-dist" / "disc").mkdir(parents=True)

            target_c = fake_repo / "data" / "hit_dt00.c"
            target_bin = fake_repo / "ports" / "build-dist" / "disc" / "PL00_DAT.BIN"
            target_c.write_text("/* original */", encoding="utf-8")
            target_bin.write_bytes(b"ORIGBIN" * 16)

            bm = backup_git.BackupManager(fake_repo)
            bm.create_snapshot(0x00, label="edit1", summary="First edit", files=[target_c, target_bin])
            target_c.write_text("/* modified1 */", encoding="utf-8")
            target_bin.write_bytes(b"MOD1BIN" * 16)
            bm.create_snapshot(0x00, label="edit2", summary="Second edit", files=[target_c, target_bin])
            target_c.write_text("/* modified2 */", encoding="utf-8")

            backups = bm.list_backups(0x00)
            self.assertEqual(len(backups), 3)  # 1 original + 2 snapshots
            orig = next(b for b in backups if b.kind == "original")
            bm.restore_backup(orig)
            self.assertEqual(target_c.read_text(encoding="utf-8"), "/* original */")
            self.assertEqual(target_bin.read_bytes(), b"ORIGBIN" * 16)

        gm = backup_git.GitManager(self.repo)
        self.assertTrue(gm.is_repo())
        st = gm.get_status()
        groups = gm.suggest_commit_groups(st, active_char_id=0x00)
        self.assertIsInstance(groups, list)

    def test_06_physics_computation(self) -> None:
        """Physics helper must match known Ryu cr.HP (0x08) and Akuma hard KD properties."""
        # Ryu cr.HP: dmg=11, BU_O|NO_VEC, pow=11, vec=0, NO_WEIGHT|BLACK_COMBO, guard=0, K_LL
        p = constants.compute_move_physics(
            damage=11,
            damage_type=constants.BU_O | constants.NO_VEC,
            atck_kind=constants.A_NOM,
            damage_kind=constants.K_LL,
            vector=0,
            power=11,
            guard_time=0,
            shc=0,
            hit_flag=constants.NO_WEIGHT | constants.BLACK_COMBO,
            whiff_gauge=8,
        )
        self.assertEqual(p.chip_damage, 0)
        self.assertEqual(p.blockstun_frames, 18)
        self.assertAlmostEqual(p.launch_angle_deg, 90.0, places=2)
        self.assertGreater(p.launch_peak_height_dots, 300.0)
        self.assertIn("Launcher", p.knockdown_label)

        # Hard knockdown + special chip + meter test
        p_hkd = constants.compute_move_physics(
            damage=16,
            damage_type=21,
            atck_kind=constants.A_SPECIAL | constants.A_HI,
            damage_kind=constants.K_M,
            vector=0x1A,
            power=8,
            guard_time=20,
            shc=12,
            hit_flag=0,
        )
        self.assertEqual(p_hkd.chip_damage, 2)
        self.assertEqual(p_hkd.blockstun_frames, 20)
        self.assertEqual(p_hkd.hit_meter_attacker, 12)
        self.assertIn("HARD Knockdown", p_hkd.knockdown_label)

    def test_07_gui_smoke_and_hitbox_drag(self) -> None:
        """Instantiate MoveEditorApp headless, switch actions/chars, step frames, edit props & drag box."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            tk_root.update_idletasks()
            app.load_char(0x1E, prompt_dirty=False)  # Akuma
            self.assertEqual(app.char_id, 0x1E)

            # Switch to a special move action
            sp_act = next(a for a in app.filtered_actions if a.group == 21)
            app._select_action(sp_act)
            app.next_tick()
            app.next_frame()
            app.prev_frame()

            # Programmatically edit a hitbox and move property without saving to repo
            app.selected_box_slot = "atck_box"
            app._add_box_to_slot()
            app._redraw_canvas()
            rect = app.box_screen_rects.get("atck_box")
            self.assertIsNotNone(rect)

            class FakeEvt:
                def __init__(self, x: float, y: float) -> None:
                    self.x = x
                    self.y = y

            x0, y0, x1, y1 = rect  # type: ignore[misc]
            app._on_canvas_lpress(FakeEvt(x1, (y0 + y1) / 2.0))
            self.assertEqual(app._drag_mode, "e")
            app._on_canvas_ldrag(FakeEvt(x1 + 15.0, (y0 + y1) / 2.0))
            app._on_canvas_lrelease(FakeEvt(x1 + 15.0, (y0 + y1) / 2.0))

            app.var_hd_damage.set(22)
            app.var_hd_special.set(True)
            app._on_hit_data_changed()
            self.assertEqual(app._current_hit_data().damage, 22)  # type: ignore[union-attr]

            app.load_char(0x34, prompt_dirty=False)  # Sentinel (32 SPR_PRM)
            self.assertEqual(app.char_id, 0x34)
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_08_strider_moves_sync_undo_discard(self) -> None:
        """Verify Strider move grouping, LP/HP version sync, Warp N/A hit data, Undo/Redo & Discard."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x05, prompt_dirty=False)  # Strider Hiryu
            self.assertIsNotNone(app.char_catalog)

            # 1. Ame no Murakumo: LP -> 0x30, HP -> 0x32
            mura = app.char_catalog.move_by_key("sp_murakumo")  # type: ignore[union-attr]
            self.assertIsNotNone(mura)
            pick_move(app, catalog_key="sp_murakumo", vkey="LP")
            self.assertEqual(app.current_atck_no, 0x30)
            hp_idx = next(i for i, v in enumerate(mura.versions) if v.key == "HP")  # type: ignore[union-attr]
            app.cb_version.current(hp_idx)
            app._on_version_selected()
            self.assertEqual(app.current_atck_no, 0x32)

            # 2. Warp: no attack hitbox -> no_active_hit_data=True
            pick_move(app, catalog_key="sp_warp", vkey="LP")
            self.assertTrue(app.no_active_hit_data)
            self.assertIn("No Attack Hitbox", app.var_hd_summary.get())

            # 3. Formation A includes projectile 23:16 and 23:35
            fa = app.char_catalog.move_by_key("sp_formation_a")  # type: ignore[union-attr]
            refs = {s.ref for s in fa.states}  # type: ignore[union-attr]
            self.assertIn((21, 17), refs)
            self.assertIn((23, 16), refs)
            self.assertIn((23, 35), refs)

            # 4. Sync from Move Hit Data (0x4c Excalibur LP) jumps to Excalibur state
            app._select_atck_no(0x4C, from_sync=False)
            self.assertIsNotNone(app.current_move)
            self.assertEqual(app.current_move.key, "sp_jexcalibur")  # type: ignore[union-attr]
            self.assertEqual(app.current_action.group, 21)  # type: ignore[union-attr]

            # 5. Undo / Redo / Discard Action
            orig_dmg = app._current_hit_data().damage  # type: ignore[union-attr]
            app.var_hd_damage.set(orig_dmg + 5)
            app._on_hit_data_changed()
            self.assertEqual(app._current_hit_data().damage, orig_dmg + 5)  # type: ignore[union-attr]
            app.undo()
            self.assertEqual(app._current_hit_data().damage, orig_dmg)  # type: ignore[union-attr]
            app.redo()
            self.assertEqual(app._current_hit_data().damage, orig_dmg + 5)  # type: ignore[union-attr]

            app.discard_selected_action()
            self.assertEqual(app._current_hit_data().damage, orig_dmg)  # type: ignore[union-attr]
            app.undo()  # Discard itself is undoable
            self.assertEqual(app._current_hit_data().damage, orig_dmg + 5)  # type: ignore[union-attr]

            # 6. Temp test patch & restore leaves PL05_DAT.BIN identical afterward
            dat_path = self.disc / "PL05_DAT.BIN"
            if dat_path.exists():
                orig_bytes = dat_path.read_bytes()
                patched, err = app._prepare_temp_test_patch(include_src_c=False)
                self.assertIsNone(err)
                self.assertEqual(patched, dat_path)
                self.assertNotEqual(dat_path.read_bytes(), orig_bytes)
                self.assertTrue(app._restore_temp_test_patch())
                self.assertEqual(dat_path.read_bytes(), orig_bytes)

            app.stop_play()
        finally:
            tk_root.destroy()

    def test_09b_redirected_normal_shows_its_chain(self) -> None:
        """Ryu's air LK plays (20, 3), not the catalog's (12, 0): the cancel summary still reads his j_lk_tbl."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            app._jump_to_state(20, 3)
            self.assertIn("Normal Chain:", app.var_cancel_status.get())
            app._jump_to_state(20, 1)  # a taunt-group animation that is no normal
            self.assertNotIn("Normal Chain:", app.var_cancel_status.get())
        finally:
            tk_root.destroy()

    def test_09_cancel_options_and_overrides(self) -> None:
        """Verify cancel status display (chain/special/hyper/jump) and custom cancel rule toggling + C roundtrip."""
        # 1. C roundtrip in temp dir
        with tempfile.TemporaryDirectory() as td:
            tmp = Path(td)
            (tmp / "src").mkdir()
            shutil.copy2(self.repo / "src" / "pl_com.c", tmp / "src" / "pl_com.c")
            rules = [c_data.CancelRule(0x05, 1, 5, 0x07, "Strider Gram")]
            self.assertTrue(c_data.save_cancel_rules(tmp, rules))
            reloaded = c_data.parse_cancel_rules(tmp)
            self.assertEqual(len(reloaded), 1)
            self.assertEqual(reloaded[0].pl_type, 0x05)
            self.assertEqual(reloaded[0].act_kind, 1)
            self.assertEqual(reloaded[0].move_id, 5)
            self.assertEqual(reloaded[0].flags, 0x07)

        # 2. GUI display & toggle
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x05, prompt_dirty=False)
            # Stand LP (7:0)
            app._jump_to_state(7, 0)
            st_txt = app.var_cancel_status.get()
            self.assertIn("Normal Chain:", st_txt)
            self.assertIn("HP", st_txt)

            # Gram (sp_gram)
            pick_move(app, catalog_key="sp_gram", vkey="LP")
            self.assertIn("Special Move", app.var_cancel_status.get())

            app.var_cancel_jump.set(True)
            app.var_cancel_special.set(True)
            app._on_cancel_changed()
            self.assertTrue(app.cancel_dirty)
            self.assertIn("Jump: Yes (Override)", app.var_cancel_status.get())
            self.assertIn("Special: Yes (Override)", app.var_cancel_status.get())

            app.undo()
            self.assertFalse(app.var_cancel_jump.get())
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_10_timing_ignores_atk_flag_and_throw_box2(self) -> None:
        """Move Editor timing and primary-state picker must ignore ATK wind-up flags and negative (0x8000) atck_box2."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x05, prompt_dirty=False)  # Strider Hiryu

            # Ame no Murakumo: 21:0 is dash (ATK flag + negative atck_box2=0x8070, no attack hitbox);
            # 21:1 is the actual slash (16F startup, 4F active, 31F recovery, 50F total).
            pick_move(app, catalog_key="sp_murakumo", vkey="LP")
            self.assertEqual((app.current_action.group, app.current_action.anim_idx), (21, 1))  # type: ignore[union-attr]
            self.assertEqual(
                app.var_timing_summary.get(),
                "Startup: 16F | Active: 4F | Recovery: 31F | Total: 50F",
            )

            # Jumping directly to 21:0 (dash with box=1, atck_box2=0x8070) must report non-attack, not 1F/26F.
            app._jump_to_state(21, 0, sync_hit=False)
            self.assertIn("Non-attack", app.var_timing_summary.get())
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_11_invuln_on_timeline_and_summary(self) -> None:
        """Ryu Shoryuken has hurtbox-free frames: cyan timeline bars and `Invuln:` in the timing summary."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)  # Ryu
            pick_move(app, catalog_key="sp_shouryu", vkey="LP")
            self.assertEqual((app.current_action.group, app.current_action.anim_idx), (21, 2))  # type: ignore[union-attr]
            self.assertIn("Invuln:1-13F", app.var_timing_summary.get())
            self.assertEqual(app._current_invuln_spans()[0], (1, 13))
            app._refresh_timeline()
            self.assertGreater(len(app.timeline.find_withtag("invuln_bar")), 0)
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_12_throw_prox_box_is_labelled_and_not_active(self) -> None:
        """Strider 21:0 (atck_box2 = 0x8070) is a throw/proximity box: labelled as such, not an active hitbox."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x05, prompt_dirty=False)  # Strider Hiryu
            app._jump_to_state(21, 0, sync_hit=False)
            app.current_frame_idx = 0
            app.current_tick_in_frame = 0
            app._sync_frame_to_ui()
            app._refresh_timeline()
            app.var_hb_slot.set("atck_box2")
            app._sync_hitbox_fields_to_ui()
            self.assertIn("THROW/PROX", app.var_hb_slot_disp.get())
            self.assertIn("not a hitbox", app.var_hb_slot_disp.get())
            self.assertIn("THROW/PROX", " ".join(app.cb_hb_slot.cget("values")))
            self.assertTrue(app.var_hb_slot_note.get())
            self.assertGreater(len(app.timeline.find_withtag("throw_bar")), 0)
            fr = app._current_frame()
            self.assertFalse(app._has_attack_hitbox(app._get_frame_box(fr.box)))  # type: ignore[union-attr]
            fills = {app.timeline.itemcget(i, "fill") for i in app.timeline.find_all() if app.timeline.type(i) == "rectangle"}
            self.assertNotIn("#d9383a", fills)  # no frame is drawn as an active (red) hitbox
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_13_spawn_checkbox_toggles_bit_0x80_and_undoes(self) -> None:
        """The spawn checkbox sets/clears ftype bit 0x80, stays in sync with the type spinbox, and undo restores it."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            app._jump_to_state(21, 2, sync_hit=False)
            fr = app._current_frame()
            orig = fr.ftype  # type: ignore[union-attr]
            self.assertFalse(app.var_fr_spawn.get() and not (orig & 0x80))
            want_on = not (orig & 0x80)
            app.var_fr_spawn.set(want_on)
            app._on_spawn_toggled()
            fr = app._current_frame()
            self.assertEqual(bool(fr.ftype & 0x80), want_on)  # type: ignore[union-attr]
            self.assertEqual(int(app.var_fr_type.get()) & 0xFF, fr.ftype)  # type: ignore[union-attr]
            self.assertEqual(fr.ftype & 0x7F, orig & 0x7F)  # type: ignore[union-attr]
            self.assertTrue(app.dirty_data)
            app._refresh_timeline()
            expected = sum(1 for f in app._current_frames() if f.ftype & 0x80)
            self.assertEqual(len(app.timeline.find_withtag("spawn_marker")), expected)
            # type spinbox -> checkbox sync
            app.var_fr_type.set(0)
            app._on_frame_fields_changed()
            self.assertFalse(app.var_fr_spawn.get())
            app.undo()
            app.undo()
            self.assertEqual(app._current_frame().ftype, orig)  # type: ignore[union-attr]
            self.assertEqual(app.var_fr_spawn.get(), bool(orig & 0x80))
            app.stop_play()
        finally:
            tk_root.destroy()

    # ------------------------------------------------------------------
    # Move dropdown (V3): the movelist page's moves, grouped by category
    # ------------------------------------------------------------------

    def _headers(self, app: MoveEditorApp) -> list:
        return [p for k, p in app._move_dd if k == "head"]

    def test_14_move_dropdown_groups_by_category_in_order(self) -> None:
        """Ryu lists his moves under category headers, in CATEGORIES order; a header is not a choice."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)  # Ryu
            heads = self._headers(app)
            self.assertEqual(heads[:6], ["Normals", "Command Normals", "Throws", "Specials", "Hypers", "Assists"])
            self.assertEqual(heads[6:], ["Other"])  # catalog moves the page does not list stay reachable, last
            values = list(app.cb_move.cget("values"))
            self.assertEqual(len(values), len(app._move_dd))
            self.assertIn("── Normals ──", values)
            # Every row of a category sits after its own header and before the next one
            seen = None
            for (kind, p) in app._move_dd:
                if kind == "head":
                    seen = p
                elif kind == "move":
                    self.assertEqual(p.category, seen)  # type: ignore[attr-defined]
            # Picking a header puts the previous selection back and changes nothing
            before = (app.current_action, app.current_editor_move, app.var_move.get())
            app.cb_move.current(next(i for i, (k, _p) in enumerate(app._move_dd) if k == "head"))
            app._on_move_selected()
            self.assertEqual((app.current_action, app.current_editor_move, app.var_move.get()), before)
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_15_unused_move_is_tagged(self) -> None:
        """Bone Wolverine's Fatal Claw (sp_fatal) is marked unused by the overrides: tagged, the others are not."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x39, prompt_dirty=False)  # Wolverine (Bone)
            values = list(app.cb_move.cget("values"))
            fatal = [v for (k, p), v in zip(app._move_dd, values) if k == "move" and p.catalog_key == "sp_fatal"]  # type: ignore[attr-defined]
            self.assertEqual(len(fatal), 1)
            self.assertIn("[UNUSED IN ENGINE]", fatal[0])
            tagged = [v for v in values if "[UNUSED IN ENGINE]" in v]
            self.assertEqual(len(tagged), sum(1 for k, p in app._move_dd if k == "move" and p.unused))  # type: ignore[attr-defined]
            self.assertLess(len(tagged), sum(1 for k, _p in app._move_dd if k == "move"))
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_16_strider_followups_between_specials_and_hypers(self) -> None:
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x05, prompt_dirty=False)  # Strider Hiryu
            heads = self._headers(app)
            self.assertEqual(heads.index("Follow-ups") - 1, heads.index("Specials"))
            self.assertEqual(heads.index("Follow-ups") + 1, heads.index("Hypers"))
            # A follow-up opens its own state, not the whole Kabe Hari Tsuki
            em = pick_move(app, category="Follow-ups", label="Wall Punch")
            self.assertEqual((app.current_action.group, app.current_action.anim_idx), em.primary_state[:2])  # type: ignore[union-attr, attr-defined]
            self.assertIs(app.current_editor_move, em)
            self.assertEqual(app.current_move.key, "sp_kabe")  # type: ignore[union-attr]
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_17_picking_a_move_opens_its_state_and_a_state_maps_back(self) -> None:
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)  # Ryu
            # A normal opens its state and has no catalog move
            em = pick_move(app, category="Normals", label="Stand LP")
            self.assertEqual((app.current_action.group, app.current_action.anim_idx), (7, 0))  # type: ignore[union-attr]
            self.assertIsNone(app.current_move)
            self.assertIn("Stand LP", app.var_move.get())
            # A special: the version dropdown keeps working, and follows the Move dropdown
            pick_move(app, catalog_key="sp_hadou", vkey="HP")
            self.assertEqual(app.current_version_key, "HP")
            self.assertEqual(app.var_version.get(), next(v.label for v in app.current_move.versions if v.key == "HP"))  # type: ignore[union-attr]
            lp = next(i for i, v in enumerate(app.current_move.versions) if v.key == "LP")  # type: ignore[union-attr]
            app.cb_version.current(lp)
            app._on_version_selected()
            self.assertEqual((app.current_editor_move.catalog_key, app.current_editor_move.vkey), ("sp_hadou", "LP"))  # type: ignore[union-attr]
            self.assertIn("Hadouken (LP)", app.var_move.get())
            # Picking a state somewhere else maps back to its move
            app._jump_to_state(7, 2)
            self.assertEqual(app.current_editor_move.label, "Stand HP")  # type: ignore[union-attr]
            app._jump_to_state(21, 3)
            self.assertEqual(app.current_editor_move.label, "Shoryuken (HP)")  # type: ignore[union-attr]
            # An assist entry opens the assist move's state, and stays selected there
            asst = pick_move(app, category="Assists", input="alpha")
            self.assertEqual((app.current_action.group, app.current_action.anim_idx), asst.primary_state[:2])  # type: ignore[union-attr, attr-defined]
            self.assertIs(app.current_editor_move, asst)
            self.assertEqual(app.current_move.key, asst.catalog_key)  # type: ignore[union-attr]
            app.stop_play()
        finally:
            tk_root.destroy()

    # ------------------------------------------------------------------
    # Live [C]omputed vs [M]easured readout (V2)
    # ------------------------------------------------------------------

    def test_18_live_readout_matches_measured_then_edit_highlights_and_undo_clears(self) -> None:
        """Ryu 2HK: [C] equals [M] (10/4/33/KD/-19), a duration edit changes [C] and highlights the column, undo clears it."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)  # Ryu
            em = pick_move(app, move_id="norm_2hk")
            app._flush_live_readout()
            self.assertIs(app.current_editor_move, em)
            want = {"st": "10", "act": "4", "rec": "33", "hit": "KD", "blk": "-19"}
            self.assertEqual(app.live_c.values(), want)  # type: ignore[union-attr]
            self.assertIsNotNone(app.live_m)
            for col, v in want.items():
                self.assertEqual(app.live_cells["C"][col].cget("text"), v)
                self.assertEqual(app.live_cells["M"][col].cget("text"), v)
                self.assertEqual(app.live_cells["C"][col].cget("bg"), app._live_default_bg)
            self.assertEqual(app.live_diff, set())
            self.assertIn("matches", app.var_live_measured.get())
            self.assertIn("setup=", app.var_live_recipe.get())
            self.assertTrue(app.var_live_props.get().startswith("Props:"))

            # An edit is recomputed after a debounce, not synchronously
            app.current_frame_idx = 0
            fr = app._current_frame()
            app.var_fr_ctr.set(fr.ctr + 3)  # type: ignore[union-attr]
            app._on_frame_fields_changed()
            self.assertIsNotNone(app._live_after_id)
            self.assertEqual(app.live_c.values(), want)  # type: ignore[union-attr]  # not recomputed yet
            app._flush_live_readout()
            self.assertIsNone(app._live_after_id)
            self.assertNotEqual(app.live_c.st, "10")  # type: ignore[union-attr]
            self.assertIn("st", app.live_diff)
            self.assertEqual(app.live_cells["C"]["st"].cget("bg"), LIVE_DIFF_BG)
            self.assertEqual(app.live_cells["M"]["st"].cget("bg"), LIVE_DIFF_BG)
            self.assertEqual(app.live_cells["M"]["st"].cget("text"), "10")  # [M] is the game's, not the edit's
            self.assertIn("differs", app.var_live_measured.get())

            app.undo()
            app._flush_live_readout()
            self.assertEqual(app.live_c.values(), want)  # type: ignore[union-attr]
            self.assertEqual(app.live_diff, set())
            self.assertEqual(app.live_cells["C"]["st"].cget("bg"), app._live_default_bg)
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_18b_live_readout_highlights_a_real_advantage_mismatch(self) -> None:
        """Ryu 5MK: [C] st/act/rec = [M] 9/10/24, but the computed advantage (-15/-20) differs from the measured -5/-10."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            pick_move(app, move_id="norm_5mk")
            app._flush_live_readout()
            self.assertEqual({k: app.live_cells["M"][k].cget("text") for k in ("st", "act", "rec", "hit", "blk")},
                             {"st": "9", "act": "10", "rec": "24", "hit": "-5", "blk": "-10"})
            self.assertEqual({k: app.live_cells["C"][k].cget("text") for k in ("st", "act", "rec")}, {"st": "9", "act": "10", "rec": "24"})
            self.assertEqual(app.live_diff, {"hit", "blk"})
            self.assertEqual(app.live_cells["C"]["hit"].cget("bg"), LIVE_DIFF_BG)
            self.assertEqual(app.live_cells["C"]["st"].cget("bg"), app._live_default_bg)
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_19_live_readout_assist_and_unmeasured(self) -> None:
        """An assist entry has no row: props only. A move without a measurement shows [M] not measured."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)  # Ryu
            pick_move(app, category="Assists", input="alpha")
            app._flush_live_readout()
            self.assertIsNone(app.live_c)
            self.assertTrue(app.var_live_props.get().startswith("Props:"))
            self.assertEqual({app.live_cells["C"][c].cget("text") for c in app.live_cells["C"]}, {"-"})
            self.assertEqual(app.live_diff, set())

            # A move picked with a measured row of a status other than OK reports the status and highlights nothing
            from move_editor import editor_data as ed

            measured = ed.load_measured(self.repo)
            skipped = next(
                (m for m in app.editor_moves if m.row is not None and (0, m.move_id) in measured and measured[(0, m.move_id)].status != "OK"),
                None,
            )
            if skipped is not None:
                pick_move(app, move_id=skipped.move_id)
                app._flush_live_readout()
                self.assertEqual(app.live_diff, set())
                self.assertIn(measured[(0, skipped.move_id)].status, app.var_live_measured.get())

            # Normals are in the measured file; a move id that is not has [M] not measured
            em = next(m for m in app.editor_moves if m.row is not None)
            em.move_id, saved = "no_such_move", em.move_id
            try:
                app.current_editor_move = em
                app._flush_live_readout()
                self.assertIn("not measured", app.var_live_measured.get())
                self.assertEqual(app.live_diff, set())
            finally:
                em.move_id = saved
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_20_live_readout_follows_hit_data_and_bounce_edits(self) -> None:
        """A hit-data edit (damage changes the move's properties / advantage inputs) recomputes the readout."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            em = pick_move(app, category="Normals", label="Stand HP")
            app._flush_live_readout()
            before = (app.live_c.values(), list(app.live_c.props))  # type: ignore[union-attr]
            hd = app.char_data.hit_data[em.atck_no]  # type: ignore[index, union-attr]
            hd.guard_time = (hd.guard_time + 6) & 0xFF
            app._push_undo()  # what every edit handler does first
            app._flush_live_readout()
            after = (app.live_c.values(), list(app.live_c.props))  # type: ignore[union-attr]
            self.assertNotEqual(before, after)
            app.stop_play()
        finally:
            tk_root.destroy()

    # ------------------------------------------------------------------
    # Assists & Timers (V4): metadata, staged source edits, Save
    # ------------------------------------------------------------------

    def _temp_repo(self, char_id: int) -> Path:
        """A scratch repo root holding the source files of one character, so a commit never touches the real src/."""
        tmp = Path(tempfile.mkdtemp(prefix="mvc2_v4_test_"))
        self.addCleanup(shutil.rmtree, tmp, True)
        for rel in src_stage.stage_files(char_id):
            if (self.repo / rel).exists():
                (tmp / rel).parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(self.repo / rel, tmp / rel)
        return tmp

    def _real_src_bytes(self, char_id: int) -> dict:
        return {rel: (self.repo / rel).read_bytes() for rel in src_stage.stage_files(char_id) if (self.repo / rel).exists()}

    def test_21_assist_and_timer_metadata_load(self) -> None:
        """parse_assist_details gives three slots for Ryu; extract_timer_durations finds the Berserker charge and
        marks a timer with several lengths as not patchable."""
        infos = fd.parse_assist_details(self.repo, 0x00)
        self.assertEqual(list(infos), ["alpha", "beta", "gamma"])
        for slot, info in infos.items():
            self.assertTrue(info.macro.startswith("pl00_sp_"), slot)
            self.assertIn(info.level, (0, 1))
            self.assertIsInstance(info.offset, int)
            self.assertTrue(info.thc_macros, slot)
        timers = fd.extract_timer_durations(self.repo, 0x07)
        self.assertIn("pl07_sp_charge", timers)
        td = timers["pl07_sp_charge"]
        self.assertTrue(td.patchable)
        self.assertGreater(td.frames, 0)
        self.assertTrue((self.repo / "src" / td.file).exists())
        unpatchable = [
            t for cid in fd.TIMER_GAUGE_SOURCES for t in fd.extract_timer_durations(self.repo, cid).values() if not t.patchable
        ]
        self.assertTrue(unpatchable, "at least one timer (Rogue's stolen powers) has no single number")

    def test_22_staged_assist_edits_change_the_view_and_undo_redo(self) -> None:
        """A strength change from the panel is staged on the mirror (real source untouched), shows in the panel, and
        Undo / Redo move it back and forth."""
        before = self._real_src_bytes(0x00)
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            self.assertEqual(set(app.assist_widgets), {"alpha", "beta", "gamma"})
            info = app.src_stage.assists()["alpha"]  # type: ignore[union-attr]
            want = 1 - info.level
            app.assist_widgets["alpha"]["level"].set("LH"[want])  # type: ignore[union-attr]
            app._assist_changed("alpha", "level")
            self.assertEqual(app.src_stage.assists()["alpha"].level, want)  # type: ignore[union-attr]
            self.assertEqual(len(app.src_stage.ops), 1)  # type: ignore[union-attr]
            self.assertTrue(app.dirty_src_c)
            self.assertEqual(app.assist_widgets["alpha"]["level"].get(), "LH"[want])  # type: ignore[union-attr]
            self.assertEqual(self._real_src_bytes(0x00), before)

            # offset and select-screen type
            app.assist_widgets["beta"]["offset"].set("77")  # type: ignore[union-attr]
            app._assist_changed("beta", "offset")
            self.assertEqual(app.src_stage.assists()["beta"].offset, 77)  # type: ignore[union-attr]
            names = app.src_stage.type_names()  # type: ignore[union-attr]
            other = next(n for n in names if n != app.src_stage.assists()["gamma"].kind)  # type: ignore[union-attr]
            app.assist_widgets["gamma"]["type"].set(other)  # type: ignore[union-attr]
            app._assist_changed("gamma", "type")
            self.assertEqual(app.src_stage.assists()["gamma"].kind, other)  # type: ignore[union-attr]
            self.assertEqual(len(app.src_stage.ops), 3)  # type: ignore[union-attr]

            app.undo()
            self.assertEqual(len(app.src_stage.ops), 2)  # type: ignore[union-attr]
            self.assertNotEqual(app.src_stage.assists()["gamma"].kind, other)  # type: ignore[union-attr]
            app.undo()
            app.undo()
            self.assertEqual(app.src_stage.ops, [])  # type: ignore[union-attr]
            self.assertEqual(app.src_stage.assists()["alpha"].level, info.level)  # type: ignore[union-attr]
            app.redo()
            self.assertEqual(app.src_stage.assists()["alpha"].level, want)  # type: ignore[union-attr]
            self.assertEqual(self._real_src_bytes(0x00), before)
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_23_refusal_text_is_shown_unchanged_and_stages_nothing(self) -> None:
        """A SrcPatchError reaches the user with str(exc) as its text; the edit is not staged and leaves no undo step."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            shown: list = []
            app._error_dialog = lambda title, msg: shown.append((title, msg))  # type: ignore[method-assign]
            app._confirm = lambda title, msg: self.fail("an offset refusal must not ask to retry")  # type: ignore[method-assign]
            with self.assertRaises(SrcPatchError) as cm:
                src_stage.run_op(app.src_stage.mirror, 0x00, SrcOp("offset", "beta", value=70000))  # type: ignore[union-attr]
            depth = len(app.undo_stack)
            self.assertFalse(app._stage_op(SrcOp("offset", "beta", value=70000)))
            self.assertEqual(shown, [("Cannot change the source", str(cm.exception))])
            self.assertEqual(app.src_stage.ops, [])  # type: ignore[union-attr]
            self.assertEqual(len(app.undo_stack), depth)
            self.assertFalse(app.dirty_src_c)
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_24_counter_that_differs_is_its_own_value(self) -> None:
        """A slot whose variable counter is another move shows editable counter widgets and edits only the counter;
        a slot whose counter follows the assist shows none."""
        cid = next(
            c for c in range(0x3B)
            if any(i.counter_differs for i in fd.parse_assist_details(self.repo, c).values())
        )
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(cid, prompt_dirty=False)
            infos = app.src_stage.assists()  # type: ignore[union-attr]
            slot = next(s for s, i in infos.items() if i.counter_differs)
            self.assertIn("cmove", app.assist_widgets[slot])
            lvl = infos[slot].counter_level
            if lvl is not None:
                app.assist_widgets[slot]["clevel"].set("LH"[1 - lvl])  # type: ignore[union-attr]
                app._assist_changed(slot, "counter_level")
                after = app.src_stage.assists()[slot]  # type: ignore[union-attr]
                self.assertEqual(after.counter_level, 1 - lvl)
                self.assertEqual(after.level, infos[slot].level)  # the assist itself is unchanged
                self.assertEqual(after.macro, infos[slot].macro)
            same = next((s for s, i in infos.items() if i.counter_macro and not i.counter_differs), None)
            if same is not None:
                self.assertNotIn("cmove", app.assist_widgets[same])
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_25_stage_preflight_backup_commit_on_a_scratch_repo(self) -> None:
        """Save's pieces: touched files are listed for the backup, preflight passes, commit writes the changed values,
        and a file changed behind the stage's back makes preflight refuse with a SrcPatchError."""
        tmp = self._temp_repo(0x00)
        stage = src_stage.SrcStage(tmp, 0x00)
        self.addCleanup(stage.close)
        orig = (tmp / "src" / "chrdef.c").read_bytes()
        stage.apply(SrcOp("offset", "beta", value=77))
        self.assertEqual(stage.backup_files(), [tmp / "src" / "chrdef.c"])
        self.assertEqual((tmp / "src" / "chrdef.c").read_bytes(), orig)  # staging wrote nothing real
        stage.preflight()
        self.assertEqual(stage.commit(), [tmp / "src" / "chrdef.c"])
        self.assertNotEqual((tmp / "src" / "chrdef.c").read_bytes(), orig)
        self.assertEqual(fd.parse_assist_details(tmp, 0x00)["beta"].offset, 77)
        stage.reset(())
        self.assertEqual(stage.ops, [])
        self.assertEqual(stage.assists()["beta"].offset, 77)  # the stage restarts from the saved files

        # the source changed since the edit was staged: the slot cannot be found any more
        stage.apply(SrcOp("offset", "alpha", value=5))
        (tmp / "src" / "chrdef.c").write_bytes(b"/* emptied */\n")
        with self.assertRaises(SrcPatchError):
            stage.preflight()

    def test_26_app_writes_staged_ops_and_timer_spinbox_stages(self) -> None:
        """A timer spinbox change is staged as one op; _write_src_stage commits to the stage's repo (a scratch copy
        here) and restarts from the saved files."""
        tmp = self._temp_repo(0x07)
        before = self._real_src_bytes(0x07)
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x07, prompt_dirty=False)
            self.assertIn("pl07_sp_charge", app.timer_vars)
            old = int(app.timer_vars["pl07_sp_charge"].get())
            app.timer_vars["pl07_sp_charge"].set(str(old + 30))
            app._timer_changed("pl07_sp_charge")
            self.assertEqual(app.src_stage.timers()["pl07_sp_charge"].frames, old + 30)  # type: ignore[union-attr]
            self.assertEqual(app.src_stage.ops[0].kind, "timer")  # type: ignore[union-attr]
            self.assertEqual(self._real_src_bytes(0x07), before)
            # point the stage at the scratch repo and write: only the scratch files change
            ops = tuple(app.src_stage.ops)  # type: ignore[union-attr]
            app.src_stage.close()  # type: ignore[union-attr]
            app.src_stage = src_stage.SrcStage(tmp, 0x07)
            app.src_stage.reset(ops)
            self.assertTrue(app._write_src_stage())
            self.assertEqual(app.src_stage.ops, [])
            self.assertEqual(fd.extract_timer_durations(tmp, 0x07)["pl07_sp_charge"].frames, old + 30)
            self.assertEqual(self._real_src_bytes(0x07), before)
            app.stop_play()
        finally:
            tk_root.destroy()


    # ---- V5: Measure & Update Movelist, Update-on-Save, Test in Game movelist page ----

    def _spin_until(self, tk_root: tk.Tk, cond, seconds: float = 10.0) -> None:
        end = time.time() + seconds
        while not cond() and time.time() < end:
            tk_root.update()
            time.sleep(0.01)
        self.assertTrue(cond(), "timed out waiting for the GUI")

    def test_27_measure_button_runs_on_a_worker_thread_and_refreshes(self) -> None:
        """The button disables while the worker runs, the status shows its latest line, a second start and the
        game-folder writers are refused meanwhile, and the end re-enables the button and refreshes [M]."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        release = threading.Event()
        calls = []

        def fake(root, cid, on_line=None, timeout=900):
            calls.append((threading.current_thread() is threading.main_thread(), cid))
            on_line("running job 3/9")
            release.wait(10)
            return True, "measured 9 jobs; char_00.ml copied"

        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            if not (self.repo / "ports" / "build-dist" / "mvc2dc.exe").exists():
                self.skipTest("ports/build-dist/mvc2dc.exe is not installed")
            shown, infos, flushed = [], [], []
            app._error_dialog = lambda title, msg: shown.append((title, msg))  # type: ignore[method-assign]
            app._confirm = lambda title, msg: self.fail("no unsaved edits: nothing to confirm")  # type: ignore[method-assign]
            real_flush = app._flush_live_readout
            app._flush_live_readout = lambda: (flushed.append(1), real_flush())  # type: ignore[method-assign]
            with mock.patch.object(_ed, "measure_and_sync", fake), mock.patch.object(
                app_mod.messagebox, "showinfo", lambda title, msg, **kw: infos.append(msg)
            ):
                app.measure_movelist()
                self.assertTrue(app._measure_running())
                self.assertEqual(str(app.btn_measure.cget("state")), "disabled")
                self._spin_until(tk_root, lambda: "running job 3/9" in app.var_status.get())
                self.assertEqual(calls, [(False, 0x00)])  # not the Tk thread

                app.measure_movelist()  # already running: no second thread
                self.assertEqual(len(calls), 1)
                app.save_all()
                app.test_in_game()
                app._on_rebuild_exe()
                self.assertEqual([t for t, _ in shown], ["Save", "Test in Game", "Rebuild EXE"])

                release.set()
                self._spin_until(tk_root, lambda: not app._measure_running() and infos)
                tk_root.update()
            self.assertEqual(str(app.btn_measure.cget("state")), "normal")
            self.assertEqual(app.btn_measure.cget("text"), "Measure & Update Movelist")
            self.assertIn("pl00 movelist updated", app.var_status.get())
            self.assertEqual(flushed, [1])
            self.assertEqual(len(infos), 1)
            app.stop_play()
        finally:
            release.set()
            tk_root.destroy()

    def test_27b_a_finished_measurement_still_counts_as_running_until_its_result_is_shown(self) -> None:
        """The worker thread can end up to 200 ms before the poll shows the result. In that gap a second measurement or a
        save must still be refused, or a second worker would race the first one's poll."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        calls = []

        def fake(root, cid, on_line=None, timeout=900):
            calls.append(cid)
            return True, "measured 9 jobs; char_00.ml copied"

        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            shown, infos = [], []
            app._error_dialog = lambda title, msg: shown.append((title, msg))  # type: ignore[method-assign]
            with mock.patch.object(_ed, "measure_and_sync", fake), mock.patch.object(
                app_mod.messagebox, "showinfo", lambda title, msg, **kw: infos.append(msg)
            ):
                app._start_measure(0x00)
                app._measure_thread.join(10)  # the worker is done; the Tk poll has not run
                self.assertFalse(app._measure_thread.is_alive())
                self.assertTrue(app._measure_running())
                app._start_measure(0x00)  # refused: still running until its result is shown
                app.save_all()
                self.assertEqual(calls, [0x00])
                self.assertEqual([t for t, _ in shown], ["Save"])

                self._spin_until(tk_root, lambda: bool(infos))
                self.assertFalse(app._measure_running())
                self.assertEqual(str(app.btn_measure.cget("state")), "normal")
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_28_measure_failure_is_shown_and_unsaved_edits_are_confirmed(self) -> None:
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            if not (self.repo / "ports" / "build-dist" / "mvc2dc.exe").exists():
                self.skipTest("ports/build-dist/mvc2dc.exe is not installed")
            shown, asked = [], []
            app._error_dialog = lambda title, msg: shown.append((title, msg))  # type: ignore[method-assign]
            app._confirm = lambda title, msg: (asked.append(title), False)[1]  # type: ignore[method-assign]
            app.dirty_data = True
            with mock.patch.object(_ed, "measure_and_sync", lambda *a, **k: self.fail("declined: must not start")):
                app.measure_movelist()
            self.assertEqual(asked, ["Unsaved changes"])
            self.assertFalse(app._measure_running())
            self.assertEqual(str(app.btn_measure.cget("state")), "normal")

            app._confirm = lambda title, msg: True  # type: ignore[method-assign]

            def boom(root, cid, on_line=None, timeout=900):
                return False, "mvc2dc.exe exited with code 3"

            with mock.patch.object(_ed, "measure_and_sync", boom):
                app.measure_movelist()
                self._spin_until(tk_root, lambda: shown)
            self.assertEqual(shown[0][0], "Measure & Update Movelist")
            self.assertIn("mvc2dc.exe exited with code 3", shown[0][1])
            self.assertIn("NOT updated", app.var_status.get())
            self.assertEqual(str(app.btn_measure.cget("state")), "normal")

            def crash(root, cid, on_line=None, timeout=900):
                raise RuntimeError("no python")

            shown.clear()
            with mock.patch.object(_ed, "measure_and_sync", crash):
                app.measure_movelist()
                self._spin_until(tk_root, lambda: shown)
            self.assertIn("RuntimeError: no python", shown[0][1])
            app.dirty_data = False
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_29_update_on_save_measures_only_when_checked_and_rebuilt(self) -> None:
        """_measure_after_save (the tail of save_all): off by default; with src/ edits not yet rebuilt it explains
        instead of measuring on a stale EXE; otherwise it starts one measurement of the saved character."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        started = []
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            app._start_measure = lambda cid: started.append(cid)  # type: ignore[method-assign]
            self.assertFalse(app.var_update_ml.get())
            app._measure_after_save(True)
            self.assertEqual(started, [])
            app.var_update_ml.set(True)
            app._measure_after_save(False)  # no PLXX_DAT.BIN installed: nothing was measured data
            self.assertEqual(started, [])
            app.dirty_src_c = True
            app.set_status("Saved.")
            app._measure_after_save(True)
            self.assertEqual(started, [])
            self.assertIn("rebuild the EXE first", app.var_status.get())
            app.dirty_src_c = False
            app._measure_after_save(True)
            self.assertEqual(started, [0x00])
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_30_test_in_game_shows_the_edited_page_and_restores_the_old_one(self) -> None:
        """Test in Game writes the edited char_XX.ml into the game folder (a scratch folder here) and puts the old
        bytes back, or removes the file when there was none."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        dat_path = self.disc / "PL00_DAT.BIN"
        if not dat_path.exists():
            self.skipTest("PL00_DAT.BIN is not installed")
        orig_bin = dat_path.read_bytes()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            with tempfile.TemporaryDirectory() as td:
                game_ml = Path(td)
                ml_path = game_ml / "char_00.ml"
                with mock.patch.object(_ed, "dist_movelist_dir", lambda root: game_ml):
                    untouched = _ed.render_temp_ml(self.repo, 0x00, app.char_data, app.char_catalog, app.bounce_rules)
                    # an edit that changes Ryu 5LP's startup
                    pick_move(app, move_id="norm_5lp")
                    app.current_frame_idx = 0
                    app.var_fr_ctr.set(app._current_frame().ctr + 3)  # type: ignore[union-attr]
                    app._on_frame_fields_changed()

                    for old in (b"old page\n", None):  # a page was installed / none was
                        if old is not None:
                            ml_path.write_bytes(old)
                        else:
                            ml_path.unlink(missing_ok=True)
                        patched, err = app._prepare_temp_test_patch(include_src_c=False)
                        self.assertIsNone(err)
                        self.assertEqual(patched, dat_path)
                        self.assertTrue(ml_path.exists())
                        edited = ml_path.read_text(encoding="utf-8")
                        self.assertNotEqual(edited, untouched)
                        self.assertNotEqual(dat_path.read_bytes(), orig_bin)
                        self.assertTrue(app._restore_temp_test_patch())
                        self.assertIsNone(app._test_ml_backup)
                        self.assertEqual(dat_path.read_bytes(), orig_bin)
                        if old is not None:
                            self.assertEqual(ml_path.read_bytes(), old)
                        else:
                            self.assertFalse(ml_path.exists())
                    # a second restore has nothing left to do
                    self.assertFalse(app._restore_temp_test_patch())
            app.stop_play()
        finally:
            if dat_path.read_bytes() != orig_bin:
                dat_path.write_bytes(orig_bin)
            tk_root.destroy()

    def test_34_test_in_game_page_shows_an_unsaved_rename_and_leaves_the_file_alone(self) -> None:
        tk_root = tk.Tk()
        tk_root.withdraw()
        dat_path = self.disc / "PL00_DAT.BIN"
        if not dat_path.exists():
            self.skipTest("PL00_DAT.BIN is not installed")
        orig_bin = dat_path.read_bytes()
        ov_file = move_catalog.override_path(0x00)
        ov_bytes = ov_file.read_bytes()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            pick_move(app, category="Specials", catalog_key="sp_hadou", vkey="LP")
            app.ov_vars["name"].set("Unsaved Fireball")
            app._override_field_edited("name")
            self.assertTrue(app._overrides_dirty())
            with tempfile.TemporaryDirectory() as td:
                with mock.patch.object(_ed, "dist_movelist_dir", lambda root: Path(td)):
                    patched, err = app._prepare_temp_test_patch(include_src_c=False)
                    self.assertIsNone(err)
                    page = (Path(td) / "char_00.ml").read_text(encoding="utf-8")
                    self.assertIn("Unsaved Fireball", page)
                    self.assertTrue(app._restore_temp_test_patch())
            self.assertEqual(ov_file.read_bytes(), ov_bytes)  # nothing was written to move_overrides/
            self.assertEqual(dat_path.read_bytes(), orig_bin)
            app.stop_play()
        finally:
            if dat_path.read_bytes() != orig_bin:
                dat_path.write_bytes(orig_bin)
            tk_root.destroy()

    def test_31_test_in_game_launches_the_dreamcast_exe(self) -> None:
        tk_root = tk.Tk()
        tk_root.withdraw()
        launched = []
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            if not (self.repo / "ports" / "build-dist" / "mvc2dc.exe").exists():
                self.skipTest("ports/build-dist/mvc2dc.exe is not installed")
            app._prepare_temp_test_patch = lambda include_src_c=True: (Path("x"), None)  # type: ignore[method-assign]

            class _Proc:
                def poll(self):
                    return 0

            def popen(cmd, cwd=None, **kw):
                launched.append((Path(cmd[0]).name, Path(cwd).name))
                return _Proc()

            with mock.patch.object(app_mod.subprocess, "Popen", popen):
                app.test_in_game()
            self.assertEqual(launched, [("mvc2dc.exe", "build-dist")])
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_32_movelist_page_panel_edits_undo_and_save(self) -> None:
        import json
        import types

        tmp = tempfile.TemporaryDirectory()
        ov_dir = Path(tmp.name)
        orig = move_catalog.override_path(0x00)
        shutil.copy2(orig, ov_dir / orig.name)
        tk_root = tk.Tk()
        tk_root.withdraw()
        backed_up = []
        try:
            with mock.patch.object(move_catalog, "OVERRIDE_DIR", ov_dir):
                app = MoveEditorApp(tk_root, self.repo)
                app.load_char(0x00, prompt_dirty=False)
                before = (ov_dir / orig.name).read_bytes()
                self.assertFalse(app._overrides_dirty())

                pick_move(app, category="Normals", move_id="norm_5lp")
                self.assertEqual(str(app.ov_widgets["name"].cget("state")), "disabled")  # a normal's name is fixed
                self.assertEqual(str(app.ov_widgets["properties"].cget("state")), "normal")

                em = pick_move(app, category="Specials", catalog_key="sp_hadou", vkey="LP")
                self.assertEqual(str(app.ov_widgets["name"].cget("state")), "normal")
                self.assertEqual(app.ov_vars["name"].get(), "Hadouken")
                undo_before = len(app.undo_stack)
                app.ov_vars["name"].set("Fireball")
                app._override_field_edited("name")
                self.assertTrue(app._overrides_dirty())
                self.assertEqual(len(app.undo_stack), undo_before + 1)
                self.assertEqual(app.overrides["moves"]["sp_hadou"]["name"], "Fireball")
                self.assertIn("Fireball (LP)", app.cb_move.cget("values")[app.cb_move.current()])  # shown at once, selection kept
                app._override_field_edited("name")  # unchanged: no second undo step
                self.assertEqual(len(app.undo_stack), undo_before + 1)

                app.ov_flags["skip"].set(True)
                app._override_flag_edited("skip")
                self.assertTrue(app.overrides["moves"]["sp_hadou"]["skip"])
                app.txt_traits.delete("1.0", "end")
                app.txt_traits.insert("1.0", "Fast\nLow health")
                app._override_traits_edited()
                self.assertEqual(app.overrides["traits"], ["Fast", "Low health"])

                app.undo()
                self.assertEqual(app.overrides.get("traits"), app._overrides_saved.get("traits"))
                app.undo()
                self.assertNotIn("skip", app.overrides["moves"]["sp_hadou"])
                app.undo()
                self.assertEqual(app.overrides["moves"]["sp_hadou"].get("name"), app._overrides_saved["moves"]["sp_hadou"].get("name"))
                self.assertFalse(app._overrides_dirty())
                self.assertEqual(app.ov_vars["name"].get(), "Hadouken")
                app.redo()
                self.assertEqual(app.overrides["moves"]["sp_hadou"]["name"], "Fireball")
                self.assertTrue(app._overrides_dirty())

                snap = types.SimpleNamespace(backup_dir=Path("backup_x"))

                def fake_snapshot(cid, label, summary, files):
                    backed_up.extend(files)
                    return snap

                app.backup_mgr.create_snapshot = fake_snapshot  # type: ignore[method-assign]
                writers = ["save_hit_c", "save_frame_box_c", "save_hit_dt_c", "save_char_c", "patch_pl_dat"]
                with mock.patch.multiple(app_mod, **{n: mock.DEFAULT for n in writers}), mock.patch.object(
                    app_mod.messagebox, "askyesno", lambda *a, **k: False
                ):
                    app.save_all()
                self.assertIn(ov_dir / orig.name, backed_up)
                self.assertFalse(app._overrides_dirty())
                saved = json.loads((ov_dir / orig.name).read_text(encoding="utf-8"))
                self.assertEqual(saved, app.overrides)
                self.assertEqual(saved["moves"]["sp_hadou"]["name"], "Fireball")
                self.assertEqual((ov_dir / orig.name).read_text(encoding="utf-8"), move_catalog.dump_overrides(saved))

                backed_up.clear()  # nothing changed since: the file and the backup list are left alone
                text = (ov_dir / orig.name).read_bytes()
                with mock.patch.multiple(app_mod, **{n: mock.DEFAULT for n in writers}), mock.patch.object(
                    app_mod.messagebox, "askyesno", lambda *a, **k: False
                ):
                    app.save_all()
                self.assertNotIn(ov_dir / orig.name, backed_up)
                self.assertEqual((ov_dir / orig.name).read_bytes(), text)
                self.assertNotEqual(text, before)  # the hand-made layout of char_00.json was rewritten once, on the first change
                app.stop_play()
        finally:
            tk_root.destroy()
            tmp.cleanup()

    def test_33_unsaved_override_edits_count_as_unsaved(self) -> None:
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)
            app.overrides["traits"] = ["Changed in memory"]
            asked = []
            with mock.patch.object(app_mod.messagebox, "askyesno", lambda t, m, **k: (asked.append(t), False)[1]):
                app.load_char(0x01)
            self.assertEqual(asked, ["Unsaved Changes"])
            self.assertEqual(app.char_id, 0x00)  # declined: still on the first character
            app.overrides = dict(app._overrides_saved)
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_35_command_normal_selects_its_hit_data(self) -> None:
        """A command normal has no catalog move and its state no atck_no candidate: the page's hit row is selected."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)  # Ryu
            app.var_sync_action_hit.set(True)
            for inp in ("6+HP", "6+HK"):  # Collarbone Breaker (20:0), Forward Heavy Kick (20:1)
                pick_move(app, category="Normals", input="5LP")
                em = pick_move(app, category="Command Normals", input=inp)
                self.assertIsNotNone(em.atck_no)
                self.assertEqual((app.current_action.group, app.current_action.anim_idx), em.states[0][:2])  # type: ignore[union-attr]
                self.assertFalse(app.no_active_hit_data, inp)
                self.assertEqual(app.current_atck_no, em.atck_no, inp)
            app.stop_play()
        finally:
            tk_root.destroy()

    def test_36_sakura_dark_palette_line_comes_from_the_ef_block(self) -> None:
        """Dark Sakura's character line is the engine's EF line: (col_cnt*128 + 0x300 + (color+20)*16) words in."""
        src = (self.repo / "src" / "pl_data_tbl.c").read_text(encoding="utf-8", errors="replace")
        tbl = re.search(r"col_cnt_tbl\[60\]\s*=\s*\{([^}]*)\}", src).group(1)  # type: ignore[union-attr]
        col_cnt = [int(v) for v in re.findall(r"\d+", tbl)]
        self.assertEqual(pl_dat.FORM_PALETTES[0x22].col_cnt, col_cnt[0x22])
        arc = pl_dat.PlDatArchive(self.disc / "PL22_DAT.BIN")
        self.assertEqual(pl_dat.form_labels(0x22), ("Sakura", "Dark Sakura"))
        self.assertEqual(pl_dat.form_labels(0x00), ())
        for color in range(6):
            words = struct.unpack_from("<16H", arc.col_adrs, (col_cnt[0x22] * 128 + 0x300 + (color + 20) * 16) * 2)
            want = [(0, 0, 0, 0)] + [pl_dat.argb4444_to_rgba(w) for w in words[1:]]
            self.assertEqual(arc.form_palette_line(1, color), want, color)
        self.assertNotEqual(arc.form_palette_line(1, 0), arc.form_palette_line(0, 0))
        self.assertEqual(arc.form_palette_line(0, 0), arc._palette_line(0, 0))

    def test_37_dark_form_replaces_only_bank_zero_and_never_effect_banks(self) -> None:
        """pl_color_set copies the EF line to line 0 only: banks 1-7 keep the costume, banks >= 8 are effect lines."""
        arc = pl_dat.PlDatArchive(self.disc / "PL22_DAT.BIN")
        for bank in (1, 5, 7, 8, 12):
            attr = bank << 4
            self.assertEqual(arc._palette_line(attr, 2, form=1), arc._palette_line(attr, 2), bank)
        self.assertEqual(arc._palette_line(0, 2, form=1), arc.form_palette_line(1, 2))
        self.assertEqual(arc._palette_line(0, 2, form=None), arc._palette_line(0, 2))

    def test_38_form_selector_exists_only_for_characters_with_forms(self) -> None:
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x00, prompt_dirty=False)  # Ryu
            self.assertEqual(app.frm_form.winfo_manager(), "")
            app.load_char(0x22, prompt_dirty=False)  # Sakura
            self.assertEqual(app.frm_form.winfo_manager(), "pack")
            self.assertEqual(tuple(app.cb_form.cget("values")), ("Sakura", "Dark Sakura"))
            self.assertEqual(app.form_idx, 0)
            app.cb_form.current(1)
            app._on_form_selected()
            self.assertEqual(app.form_idx, 1)
            app.load_char(0x00, prompt_dirty=False)
            self.assertEqual(app.form_idx, 0)
            self.assertEqual(app.frm_form.winfo_manager(), "")
        finally:
            tk_root.destroy()

    def test_39_form_selector_changes_the_rendered_sprite(self) -> None:
        tk_root = tk.Tk()
        tk_root.withdraw()
        try:
            app = MoveEditorApp(tk_root, self.repo)
            app.load_char(0x22, prompt_dirty=False)
            self.assertIsNotNone(app.pl_archive)
            arc = app.pl_archive
            seen: list[bytes] = []
            real = arc.render_sprite

            def spy(*a, **k):  # type: ignore[no-untyped-def]
                res = real(*a, **k)
                if res is not None:
                    seen.append(res[2])
                return res

            fr = app._current_frame()
            self.assertIsNotNone(fr)
            self.assertGreaterEqual(fr.spr, 0)  # type: ignore[union-attr]
            app.sprite_cache.clear()
            with mock.patch.object(arc, "render_sprite", side_effect=spy):
                app._redraw_canvas()
                self.assertEqual(len(seen), 1)
                app.cb_form.current(1)
                app._on_form_selected()  # must not reuse the normal form's cached image
                self.assertEqual(len(seen), 2)
            self.assertNotEqual(seen[0], seen[1])
            self.assertEqual(len({k[2] for k in app.sprite_cache}), 1)
        finally:
            tk_root.destroy()

    def _sakura_app(self):
        tk_root = tk.Tk()
        tk_root.withdraw()
        self.addCleanup(tk_root.destroy)
        app = MoveEditorApp(tk_root, self.repo)
        app.load_char(0x22, prompt_dirty=False)
        return app

    @staticmethod
    def _pick(app, form, key, vkey):
        em = next(m for m in app.editor_moves if m.catalog_key == key and m.vkey == vkey and m.form == form)
        app._pick_editor_move(em)
        return em

    def test_40_picking_a_dark_move_switches_the_form_selector_and_the_palette(self) -> None:
        app = self._sakura_app()
        self.assertEqual(app.form_idx, 0)
        self._pick(app, "dark", "sp_hadou@dark", "LP")  # 236+LP, states 21:45..48
        self.assertEqual(app.form_idx, 1)
        self.assertEqual(app.cb_form.current(), 1)
        arc = app.pl_archive
        seen: list = []
        real = arc.render_sprite

        def spy(*a, **k):  # type: ignore[no-untyped-def]
            seen.append(k.get("form"))
            return real(*a, **k)

        app.sprite_cache.clear()
        with mock.patch.object(arc, "render_sprite", side_effect=spy):
            app._redraw_canvas()
        self.assertEqual(seen, [1])  # the move's own state is drawn with the dark form's palette

    def test_41_picking_a_normal_move_switches_back_to_the_normal_form(self) -> None:
        app = self._sakura_app()
        self._pick(app, "dark", "sp_hadou@dark", "LP")
        self.assertEqual(app.form_idx, 1)
        self._pick(app, "normal", "sp_hadou", "LP")  # 214+LP
        self.assertEqual(app.form_idx, 0)
        self.assertEqual(app.cb_form.current(), 0)

    def test_42_a_shared_move_leaves_the_form_where_it_is_and_a_manual_pick_still_works(self) -> None:
        app = self._sakura_app()
        shared = next(m for m in app.editor_moves if m.form_index is None and m.states)
        for start in (0, 1):
            app.set_form(start)
            app._pick_editor_move(shared)
            self.assertEqual(app.form_idx, start, shared.label)
        app.cb_form.current(0)  # a manual pick after a dark move wins until the next move is selected
        self._pick(app, "dark", "sp_hadou@dark", "LP")
        app.cb_form.current(0)
        app._on_form_selected()
        self.assertEqual(app.form_idx, 0)

    def test_43_a_character_without_forms_ignores_the_form_of_a_move(self) -> None:
        tk_root = tk.Tk()
        tk_root.withdraw()
        self.addCleanup(tk_root.destroy)
        app = MoveEditorApp(tk_root, self.repo)
        app.load_char(0x00, prompt_dirty=False)
        self.assertTrue(all(m.form_index is None for m in app.editor_moves))
        app._pick_editor_move(next(m for m in app.editor_moves if m.states))
        self.assertEqual(app.form_idx, 0)


    def _select_other(self, app, key: str, form):
        """Select the catalog move `key` from the "Other" part of the Move dropdown, tagged with `form`.

        No Sakura move lands in "Other" with a form today, so the entry is tagged here (`MoveEntry.form` is what the
        catalog sets for a move of one form)."""
        idx, mv = next((i, p) for i, (k, p) in enumerate(app._move_dd) if k == "other" and p.key == key)
        with mock.patch.object(mv, "form", form):
            app.cb_move.current(idx)
            app._on_move_selected()
        return mv

    def test_44_a_dark_catalog_move_from_other_switches_the_form(self) -> None:
        app = self._sakura_app()
        self.assertEqual(app.form_idx, 0)
        mv = self._select_other(app, "sp_chouhatsu", "dark")
        self.assertIs(app.current_move, mv)
        self.assertEqual(app.form_idx, list(app.char_catalog.forms.forms).index("dark"))
        self.assertEqual(app.cb_form.current(), 1)
        self._select_other(app, "sp_snapback", "normal")  # a normal-form move switches back
        self.assertEqual((app.form_idx, app.cb_form.current()), (0, 0))

    def test_45_a_catalog_move_from_other_without_a_form_leaves_the_selector(self) -> None:
        app = self._sakura_app()
        for start in (0, 1):
            app.set_form(start)
            self._select_other(app, "sp_chouhatsu", None)
            self.assertEqual((app.form_idx, app.cb_form.current()), (start, start))


def _moves_for(repo: Path, cid: int, over: dict) -> list:
    """The movelist entries of a character as Save would write them with `over` as its override file."""
    cd = c_data.load_character(repo, cid)
    acts = [
        (a.group, a.anim_idx, a.seq_name, cd.sequences[a.seq_name].comment if a.seq_name in cd.sequences else "")
        for a in cd.actions
    ]
    cat = move_catalog.build_catalog(repo, cid, acts, overrides=over)
    return _ed.build_editor_moves(repo, cid, cd, cat, _ed.bounce_rules(repo), overrides=over)


class OverrideEditTests(unittest.TestCase):
    """override_edit.py: which place in move_overrides/char_XX.json each kind of move's fields live in."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.repo = find_repo_root()

    def _find(self, ems: list, **want: object):
        return next(m for m in ems if all(getattr(m, k) == v for k, v in want.items()))

    def test_special_name_properties_and_measure_hints(self) -> None:
        over: dict = {}
        ems = _moves_for(self.repo, 0x00, over)
        had = self._find(ems, catalog_key="sp_hadou", vkey="LP")
        f = oe.describe(had, over)
        self.assertTrue(all(f[k].enabled for k in oe.FIELDS))
        self.assertEqual(f["name"].value, "Hadouken")  # no "(LP)": the page adds the version
        self.assertTrue(oe.set_field(had, over, "name", "Fireball"))
        self.assertTrue(oe.set_field(had, over, "properties", "Foo, Bar"))
        self.assertTrue(oe.set_field(had, over, "distance", "mid"))
        self.assertTrue(oe.set_field(had, over, "setup", "air:3"))
        self.assertFalse(oe.set_field(had, over, "setup", "air:3"))  # same value: nothing changed
        self.assertEqual(
            over,
            {"moves": {"sp_hadou": {"name": "Fireball", "properties": ["Foo", "Bar"], "measure": {"LP": {"distance": "mid", "setup": "air:3"}}}}},
        )
        again = self._find(_moves_for(self.repo, 0x00, over), catalog_key="sp_hadou", vkey="LP")
        self.assertEqual(again.label, "Fireball (LP)")
        self.assertEqual(again.setup, "air:3")
        self.assertEqual(again.props[-2:], ["Foo", "Bar"])
        self.assertEqual(oe.describe(again, over)["name"].value, "Fireball")
        with self.assertRaises(ValueError):
            oe.set_field(had, over, "distance", "far")
        for field in ("name", "properties", "distance", "setup"):  # emptied fields leave nothing behind
            oe.set_field(had, over, field, "")
        self.assertEqual(over, {})

    def test_flags_write_the_move_and_clear_the_measure_entry(self) -> None:
        over = {"moves": {"sp_x": {"measure": {"*": {"non_attack": True, "setup": "left"}}}}}
        em = _ed.EditorMove("Specials", "X", "236+P", "sp_x:*", [], None, "sp_x", "*", row=_FakeRow("spec"))
        self.assertTrue(oe.describe(em, over)["non_attack"].value)  # read from the shared measure entry
        oe.set_field(em, over, "non_attack", False)
        self.assertEqual(over, {"moves": {"sp_x": {"measure": {"*": {"setup": "left"}}}}})
        oe.set_field(em, over, "skip", True)
        self.assertEqual(over["moves"]["sp_x"]["skip"], True)

    def test_normals_command_normals_throws_combos_and_assists(self) -> None:
        over: dict = {}
        ems = _moves_for(self.repo, 0x00, over)
        norm = self._find(ems, input="5LP")
        f = oe.describe(norm, over)
        self.assertEqual([k for k in oe.FIELDS if f[k].enabled], ["properties"])
        with self.assertRaises(ValueError):
            oe.set_field(norm, over, "name", "x")
        oe.set_field(norm, over, "properties", "Sweep")
        self.assertEqual(over, {"normals_extra": {"5LP": {"properties": ["Sweep"]}}})
        oe.set_field(norm, over, "properties", "")
        self.assertEqual(over, {})

        thr = self._find(ems, category="Throws")
        oe.set_field(thr, over, "name", "Grab")
        self.assertEqual(over, {"throw_names": {thr.input: "Grab"}})
        self.assertEqual(self._find(_moves_for(self.repo, 0x00, over), category="Throws", input=thr.input).label, "Grab")

        asst = self._find(ems, category="Assists")
        oe.set_field(asst, over, "name", "Dragon Punch")
        self.assertEqual(over["assists"], {asst.input: {"name": "Dragon Punch"}})
        self.assertEqual([k for k in oe.FIELDS if oe.describe(asst, over)[k].enabled], ["name"])

        over5: dict = {}
        ems5 = _moves_for(self.repo, 0x05, over5)
        combo = next((m for m in ems5 if oe._kind(m) == "combo"), None)
        if combo is not None:
            oe.set_field(combo, over5, "name", "Plasma")
            self.assertEqual(over5, {"combo_name": "Plasma"})

    def test_command_normal_from_an_override_entry_and_follow_ups(self) -> None:
        over = _mc_load(0x00)  # Ryu's file defines command_normals entries
        ems = _moves_for(self.repo, 0x00, over)
        cmd = self._find(ems, move_id="cmd_6_hp")
        f = oe.describe(cmd, over)
        self.assertTrue(f["input"].enabled and f["setup"].enabled and f["name"].enabled)
        oe.set_field(cmd, over, "name", "Renamed")
        self.assertEqual(oe._cmd_entry(cmd, over)["name"], "Renamed")

        over5 = _mc_load(0x05)  # Strider: Kabe Hari Tsuki follow-ups
        ems5 = _moves_for(self.repo, 0x05, over5)
        fu = self._find(ems5, move_id="sp_kabe>wall_dash")
        f = oe.describe(fu, over5)
        self.assertEqual({k for k in oe.FIELDS if f[k].enabled}, {"name", "properties", "input", "setup", "non_attack", "skip"})
        self.assertFalse(f["distance"].enabled)
        self.assertTrue(f["non_attack"].value)
        oe.set_field(fu, over5, "properties", "Dur:99F")
        wd = next(x for x in over5["moves"]["sp_kabe"]["followups"] if x["id"] == "wall_dash")
        self.assertEqual(wd["properties"], ["Dur:99F"])
        oe.set_field(fu, over5, "properties", "")
        wd = next(x for x in over5["moves"]["sp_kabe"]["followups"] if x["id"] == "wall_dash")
        self.assertNotIn("properties", wd)

    def test_traits(self) -> None:
        over: dict = {}
        self.assertTrue(oe.set_traits(over, "Fast\n\n  Weak to grabs \n"))
        self.assertEqual(over["traits"], ["Fast", "Weak to grabs"])
        self.assertFalse(oe.set_traits(over, "Fast\nWeak to grabs"))
        self.assertTrue(oe.set_traits(over, ""))
        self.assertEqual(over, {})


class _FakeRow:
    def __init__(self, kind: str) -> None:
        self.recipe = {"kind": kind}


def _mc_load(cid: int) -> dict:
    import copy as _copy

    return _copy.deepcopy(move_catalog.load_overrides(cid))


if __name__ == "__main__":
    unittest.main(verbosity=2)
