"""Tests for the binary frame-data engine (move_editor/frame_data.py) and the movelist generator (gen_movelists.py).

Run from the repository root or from tools/:

    python -m unittest tools/test_movelists.py -v
    python -m unittest test_movelists -v

Tests that need the disc's PLXX_DAT.BIN files (ports/build-dist/disc) skip themselves when the folder is missing.
"""

from __future__ import annotations

import json
import re
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

TOOLS = Path(__file__).resolve().parent
REPO = TOOLS.parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

import gen_movelists as gm  # noqa: E402
import measure_movelists as mm  # noqa: E402
from move_editor import csrc, frame_data as fd, move_catalog as mc  # noqa: E402
from move_editor.c_data import CGFrame, FrameBox, HitData  # noqa: E402

DISC = fd.default_disc_dir(REPO)
HAVE_DISC = (DISC / "PL00_DAT.BIN").exists()
need_disc = unittest.skipUnless(HAVE_DISC, "ports/build-dist/disc is not available")


def frame(ctr: int = 1, box: int = 0, ftype: int = 0, atck: int = 0, end: int = 0) -> CGFrame:
    return CGFrame(0, ftype, ctr, end, 0, 0, 0, atck, 0, 0, 0, 0, 0, 0, box)


def boxes(active_rows=()):
    """Frame boxes where only the rows in `active_rows` carry an attack box."""
    out = [FrameBox() for _ in range(8)]
    for r in active_rows:
        out[r].atck_box = 1
    return out


class SequenceTimingTests(unittest.TestCase):
    def test_single_hit(self):
        # 3 start-up ticks, 2 active, 4 recovery
        frs = [frame(3), frame(2, box=1), frame(4)]
        t = fd.compute_sequence_timing(frs, boxes([1]), count_atk_flag=False)
        self.assertEqual((t.startup, t.active, t.active_hits, t.recovery, t.total), (4, 2, 2, 4, 9))
        self.assertEqual(t.hit_tick, 4)
        self.assertEqual(t.remaining, 6)
        self.assertEqual(t.active_gaps, 0)

    def test_multi_hit_with_gap(self):
        frs = [frame(2), frame(1, box=1), frame(2), frame(1, box=1), frame(3)]
        t = fd.compute_sequence_timing(frs, boxes([1]), count_atk_flag=False)
        self.assertEqual(t.startup, 3)
        self.assertEqual(t.active, 4)  # first to last active frame
        self.assertEqual(t.active_hits, 2)
        self.assertEqual(t.active_gaps, 2)
        self.assertEqual(t.run_count, 2)
        self.assertEqual(t.hit_tick, 6)  # the last run decides the advantage
        self.assertEqual(t.recovery, 3)

    def test_hold_sentinel_and_zero_ctr(self):
        frs = [frame(255), frame(0, box=1), frame(2, box=1)]
        t = fd.compute_sequence_timing(frs, boxes([1]), hold_dur=30, count_atk_flag=False)
        self.assertTrue(t.hold_before_active)
        self.assertTrue(t.has_hold)
        self.assertEqual(t.startup, 31)
        self.assertEqual(t.active, 2)

    def test_zero_rows_do_not_create_or_split_active_runs(self):
        frs = [frame(2), frame(0, box=1, atck=0x80), frame(2, box=1),
               frame(0), frame(2, box=1), frame(0, box=1), frame(3)]
        for count_flag in (False, True):
            t = fd.compute_sequence_timing(frs, boxes([1]), count_atk_flag=count_flag)
            self.assertEqual((t.startup, t.active, t.active_hits, t.recovery, t.hit_tick, t.run_count),
                             (3, 4, 4, 3, 3, 1))
        t = fd.compute_sequence_timing([frame(0, box=1, atck=0x80)], boxes([1]))
        self.assertFalse(t.is_attack)

    def test_zero_rows_in_character_animations(self):
        for cid, state, expected in ((0x1d, (12, 0), (3, 8)),
                                     (0x23, (10, 0), (6, 8)),
                                     (0x0b, (7, 4), (14, 32))):
            with self.subTest(cid=cid):
                data = fd._from_source(REPO, cid)
                t = fd.compute_sequence_timing(data.frames(*state), data.frame_boxes, count_atk_flag=False)
                self.assertEqual((t.startup, t.recovery), expected)

    def test_non_attack(self):
        t = fd.compute_sequence_timing([frame(4), frame(4)], boxes(), count_atk_flag=False)
        self.assertFalse(t.is_attack)
        self.assertIsNone(t.startup)
        self.assertEqual(t.total, 8)

    def test_atk_flag_only_in_gui_mode(self):
        # ATK (0x80) marks start-up frames too, so the generator ignores it and the GUI counts it
        frs = [frame(2, atck=0x80), frame(1, box=1)]
        gen = fd.compute_sequence_timing(frs, boxes([1]), count_atk_flag=False)
        gui = fd.compute_sequence_timing(frs, boxes([1]), count_atk_flag=True)
        self.assertEqual(gen.startup, 3)
        self.assertEqual(gui.startup, 1)

    def test_format_signed(self):
        self.assertEqual(fd.format_signed(0), "+0")
        self.assertEqual(fd.format_signed(5), "+5")
        self.assertEqual(fd.format_signed(-3), "-3")


@need_disc
class BinaryLoaderTests(unittest.TestCase):
    def check_char(self, cid: int):
        b = fd.load_char_binary(REPO, cid)
        self.assertEqual(b.source, "binary")
        s = fd._from_source(REPO, cid)
        for key, sf in s.anims.items():
            self.assertIn(key, b.anims, f"{cid:02x} {key} missing from the binary")
            want = [f.to_bytes() for f in sf]
            got = [f.to_bytes() for f in b.anims[key]]
            self.assertEqual(got[: len(want)], want, f"{cid:02x} {key}")
        # the last rows of a part can differ (padding); compare the rest
        n = max(0, len(s.frame_boxes) - 4)
        self.assertEqual([x.to_bytes() for x in b.frame_boxes[:n]], [x.to_bytes() for x in s.frame_boxes[:n]])
        return b, s

    def test_ryu(self):
        b, _ = self.check_char(0x00)
        self.assertEqual(len(b.hit_data), 128)
        dur = fd.damage_durations(b)
        self.assertEqual([dur[0], dur[1], dur[2]], [11, 18, 24])  # reference hitstun of the three ground hit levels

    def test_strider(self):
        self.check_char(0x05)

    def test_akuma(self):
        self.check_char(0x1E)

    def test_sentinel_larger_spr_prm(self):
        # Sentinel's spr_prm table is 512 bytes, so every group offset shifts; the sequences must still match
        self.check_char(0x34)

    def test_ryu_known_numbers(self):
        b = fd.load_char_binary(REPO, 0)
        t = fd.compute_sequence_timing(b.anims[(7, 0)], b.frame_boxes, count_atk_flag=False)
        self.assertEqual((t.startup, t.active, t.recovery), (4, 3, 8))
        adv = fd.compute_advantage(t, b.hit(0), fd.damage_durations(b))
        self.assertEqual((adv.on_hit, adv.on_block), ("+4", "+3"))  # the hit's +1 is dm_zuri_move's init tick, +3 the hit stop's ticks the animation steps on

    def test_missing_disc_falls_back_to_source(self):
        with tempfile.TemporaryDirectory() as d:
            data = fd.load_char_binary(REPO, 0, Path(d))
        self.assertNotEqual(data.source, "binary")
        self.assertTrue(data.has_anim(7, 0))


class OverrideCompatibilityTests(unittest.TestCase):
    def test_char05_override_still_loads(self):
        over = mc.load_overrides(0x05)
        self.assertIn("moves", over)
        cat = mc.build_catalog(REPO, 0x05)
        self.assertTrue(any(m.key == "sp_warp" for m in cat.moves))

    def test_unknown_override_keys_are_ignored_by_the_catalog(self):
        extended = {"full_page": True, "traits": ["x"], "assists": {}, "command_normals": [], "normals_extra": {}}
        with mock.patch.object(mc, "load_overrides", return_value=extended):
            cat = mc.build_catalog(REPO, 0x00)
        self.assertTrue(cat.moves)


@need_disc
class GeneratorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name)
        cls.rc = gm.main(["--out-root", str(cls.out)])
        cls.outs = gm.Outputs.under(cls.out)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_all_characters_written(self):
        self.assertEqual(self.rc, 0)
        self.assertEqual(len(list(self.outs.ml_dir.glob("char_*.ml"))), 59)
        self.assertEqual(len(list(self.outs.docs_dir.glob("char_*.txt"))), 59)
        self.assertTrue((self.outs.docs_dir / "INDEX.md").exists())

    def test_ml_structure(self):
        lines = (self.outs.ml_dir / "char_00.ml").read_text(encoding="utf-8").splitlines()
        self.assertEqual(lines[0], gm.ML_MAGIC)
        self.assertTrue(lines[1].startswith("CHAR\t00\tRyu\t"))
        moves = [l.split("\t") for l in lines if l.startswith("MOVE")]
        self.assertTrue(all(len(m) == 11 for m in moves))
        lp = next(m for m in moves if m[2] == "Stand LP")
        self.assertEqual(lp[1:10], ["NORM", "Stand LP", "5LP", "4", "3", "8", "+4", "+3", "C"])

    def test_check_passes(self):
        self.assertEqual(gm.main(["--out-root", str(self.out), "--check"]), 0)

    def test_check_detects_damage(self):
        with tempfile.TemporaryDirectory() as d:
            gm.main(["--chars", "00", "--out-root", d])
            p = Path(d) / "ports/port/dist/movelists/char_00.ml"
            p.write_text(p.read_text(encoding="utf-8").replace("\tC\t", "\tZ\t", 1), encoding="utf-8")
            self.assertEqual(gm.main(["--chars", "00", "--out-root", d, "--check"]), 1)

    def test_jobs_manifest(self):
        text = gm.read_jobs(self.outs.jobs).splitlines()
        self.assertEqual(text[0], gm.JOB_MAGIC)
        self.assertEqual(sum(1 for l in text if l.startswith("CHAR\t")), 59)
        jobs = [l.split("\t") for l in text if l.startswith("JOB")]
        self.assertTrue(all(len(j) == 6 for j in jobs))
        first = next(j for j in jobs if j[1] == "norm_5lp")
        self.assertEqual(first[2:], ["NORM", "5LP", "auto", "close"])
        low = next(j for j in jobs if j[1] == "norm_2lk")
        self.assertEqual(low[4], "crouch")
        jump = next(j for j in jobs if j[1] == "norm_jlp")
        self.assertIn("air:12", jump[5])

    def test_move_ids_unique_per_character(self):
        cur, seen = None, set()
        for l in gm.read_jobs(self.outs.jobs).splitlines():
            f = l.split("\t")
            if f[0] == "CHAR":
                cur, seen = f[1], set()
            elif f[0] == "JOB":
                self.assertNotIn(f[1], seen, f"duplicate {f[1]} in {cur}")
                seen.add(f[1])

    def test_every_character_has_normals(self):
        for p in self.outs.ml_dir.glob("char_*.ml"):
            rows = [l for l in p.read_text(encoding="utf-8").splitlines() if l.startswith("MOVE\tNORM")]
            self.assertGreaterEqual(len(rows), 18, p.name)

    def test_assists_present_for_ryu(self):
        lines = (self.outs.ml_dir / "char_00.ml").read_text(encoding="utf-8").splitlines()
        assists = [l.split("\t") for l in lines if l.startswith("ASSIST")]
        self.assertEqual([a[1] for a in assists], ["alpha", "beta", "gamma"])
        self.assertEqual(assists[0][2], "Shoryuken (H)")
        self.assertEqual(len(assists[0]), 6)
        self.assertEqual(assists[0][3], "Anti-air")
        self.assertEqual(assists[0][4], "Shinkuu Hadouken")
        self.assertIn("Pos:-48", assists[0][5])

    def test_subset_run(self):
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(gm.main(["--chars", "05,1e", "--out-root", d]), 0)
            self.assertEqual(len(list((Path(d) / "ports/port/dist/movelists").glob("*.ml"))), 2)

    def test_extended_override_fields(self):
        extended = {
            "full_page": True,
            "traits": ["Test trait"],
            "assists": {"alpha": {"name": "Custom Alpha", "type": "Anti-air"}},
            "command_normals": [
                {
                    "key": "cmd_test",
                    "name": "Test Overhead",
                    "command": "6+HP",
                    "state": "7:2",
                    "atck_no": "0x02",
                    "properties": ["Overhead"],
                    "measure": {"input": "6+HP", "distance": "close"},
                }
            ],
            "normals_extra": {"2HK": {"properties": ["Sweep"]}},
        }
        with mock.patch.object(mc, "load_overrides", return_value=extended):
            with tempfile.TemporaryDirectory() as d:
                gm.main(["--chars", "00", "--out-root", d])
                text = (Path(d) / "ports/port/dist/movelists/char_00.ml").read_text(encoding="utf-8")
                jobs = gm.read_jobs(Path(d) / "tools/movelist_measure_jobs")
        self.assertIn("CHAR\t00\tRyu\tfull", text)
        self.assertIn("TRAIT\tTest trait", text)
        self.assertIn("ASSIST\talpha\tCustom Alpha\tAnti-air", text)
        self.assertIn("MOVE\tCMD\tTest Overhead\t6+HP", text)
        self.assertRegex(text, r"MOVE\tNORM\tCrouch HK\t2HK\t[^\n]*Low,Sweep")
        self.assertIn("JOB\tcmd_test\tCMD\t6+HP\tstand\tclose", jobs)


@need_disc
class TimerAndAssistTests(unittest.TestCase):
    """Timer_Gauge_Set durations, the rich assist data and the Dhalsim teleport (p5-3)."""

    @classmethod
    def setUpClass(cls):
        cls.ml = {}
        for p in (REPO / "ports/port/dist/movelists").glob("char_*.ml"):
            cls.ml[int(p.stem[5:], 16)] = [l.split("\t") for l in p.read_text(encoding="utf-8").splitlines()]

    def moves(self, cid, sec=None):
        return [l for l in self.ml[cid] if l[0] == "MOVE" and (sec is None or l[1] == sec)]

    def assists(self, cid):
        return [l for l in self.ml[cid] if l[0] == "ASSIST"]

    def test_timer_durations_from_source(self):
        want = {
            0x05: ("pl05_sp_ouroboros", "Dur:240F"),
            0x07: ("pl07_sp_charge", "Dur:480F"),
            0x39: ("pl39_sp_charge", "Dur:480F"),
            0x12: ("pl12_sp_field", "Dur:600F"),
            0x14: ("pl14_sp_enou", "Dur:240F"),
            0x1C: ("pl1c_sp_drill", "Dur:180F"),
            0x1D: ("pl1d_sp_drill", "Dur:180F"),
            0x31: ("pl31_sp_metamor", "Dur:420F"),
            0x32: ("pl32_sp_armor", "Dur:600F"),
            0x13: ("pl13_sp_power", "Dur:300F"),
            0x15: ("pl15_sp_bite", "Dur:360F"),
            0x2D: ("pl2d_sp_chaos", "Dur:500F"),
            0x2F: ("pl2f_sp_elem_k", "Dur:1152F"),
            0x3A: ("pl3a_sp_king", "Dur:600F"),
        }
        for cid, (macro, label) in want.items():
            d = fd.extract_timer_durations(REPO, cid)
            self.assertEqual(d[macro].label, label, hex(cid))
        rogue = fd.extract_timer_durations(REPO, 0x0A)["pl0a_sp_drain"]
        self.assertGreater(rogue.frames_max, rogue.frames)

    def test_durations_in_move_properties(self):
        for cid, name, label in (
            (0x05, "Ouroboros", "Dur:240F"),
            (0x07, "Berserker Charge", "Dur:480F"),
            (0x12, "Plasma Field", "Dur:600F"),
            (0x32, "Super Armor", "Dur:600F"),
        ):
            rows = [m for m in self.moves(cid) if m[2] == name]
            self.assertTrue(rows, (cid, name))
            self.assertIn(label, rows[0][10], (cid, name))

    def test_duration_override(self):
        extended = {"moves": {"sp_ouroboros": {"duration": 123}}}
        real = mc.load_overrides
        with mock.patch.object(mc, "load_overrides", side_effect=lambda c: {**real(c), **extended} if c == 5 else real(c)):
            with tempfile.TemporaryDirectory() as d:
                gm.main(["--chars", "05", "--out-root", d])
                text = (Path(d) / "ports/port/dist/movelists/char_05.ml").read_text(encoding="utf-8")
        self.assertIn("Dur:123F", text)
        self.assertNotIn("Dur:240F", text)

    def test_buff_assist_durations(self):
        self.assertIn("Dur:300F", self.assists(0x13)[2][5])  # Ruby Heart gamma
        self.assertIn("Dur:360F", self.assists(0x15)[0][5])  # Amingo
        self.assertRegex(self.assists(0x0A)[2][5], r"Dur:\d+-\d+F")  # Rogue

    def test_rich_assists_for_every_playable_character(self):
        playable = [c for c in self.ml if c not in (0x19, 0x1A)]  # the second and third Abyss stages have no assists
        self.assertEqual(len(playable), 57)
        for cid in playable:
            rows = self.assists(cid)
            self.assertEqual([a[1] for a in rows], ["alpha", "beta", "gamma"], hex(cid))
            for a in rows:
                self.assertEqual(len(a), 6, (hex(cid), a))
                self.assertNotIn(a[2], ("", "-"), (hex(cid), a))
                self.assertNotIn(a[3], ("", "-"), (hex(cid), a))  # type
                self.assertNotIn(a[4], ("", "-"), (hex(cid), a))  # THC hyper
                self.assertRegex(a[5], r"Pos:[+-]\d+", (hex(cid), a))

    def test_assist_details(self):
        ryu = self.assists(0)
        self.assertEqual([a[3] for a in ryu], ["Anti-air", "Projectile", "Expansion"])
        self.assertEqual(ryu[1][4], "Shinkuu Hadouken")
        self.assertIn("Pos:+80", ryu[1][5])
        silver = self.assists(0x2F)
        self.assertIn("Homuraken", silver[2][4])  # one slot, three element hypers
        self.assertTrue(self.assists(0x0A)[0][4])  # Rogue's table-form unison

    def test_assist_table_in_docs(self):
        text = (REPO / "docs/movelists/char_00_ryu.txt").read_text(encoding="utf-8")
        self.assertIn("Slot  | Assist", text)
        self.assertIn("THC Hyper", text)

    def test_dhalsim_teleport_keeps_all_four_commands(self):
        tele = [m for m in self.moves(0x25) if "Teleport" in m[2]]
        self.assertTrue(tele)
        for m in tele:
            self.assertEqual(m[3], "623/421+PP/KK")

    def test_check_passes(self):
        self.assertEqual(gm.main(["--check"]), 0)


@need_disc
class PlainNormalPickTests(unittest.TestCase):
    """A character's code can play another animation than the catalog's group 7..12 / level row for a plain normal
    (Ryu's air LK, MK and MP are group 20): the catalog follows the code (`fd.extract_plain_normals`)."""

    @classmethod
    def setUpClass(cls):
        cls.bounce = mc_bounce = gm.c_data.parse_bounce_rules(REPO)
        cls.ref_damage = fd.damage_durations(fd.load_char_binary(REPO, 0, DISC))
        cls.rows = {}
        for cid in (0x00, 0x05):
            data = fd.load_char_binary(REPO, cid, DISC)
            cls.rows[cid] = {r.move_id: r for r in gm.build_normals(data, cls.ref_damage, mc_bounce, {}, fd.extract_plain_normals(REPO, cid))}

    def test_ryu_picks_follow_the_code(self):
        plain = fd.extract_plain_normals(REPO, 0x00)
        self.assertEqual(plain[(12, 0)][:2], (20, 3))  # j.LK
        self.assertEqual(plain[(12, 1)][:2], (20, 4))  # j.MK
        self.assertEqual(plain[(11, 1)][:2], (20, 2))  # j.MP

    def test_hood_jump_punch_uses_offset_in_shared_tail(self):
        plain = fd.extract_plain_normals(REPO, 0x1f)
        self.assertEqual(plain[(11, 2)], (11, 5, 'ATCK_JUMP_HP', 14))

    def test_ryu_air_kicks_use_the_animation_the_game_plays(self):
        jlk, jmk = self.rows[0x00]["norm_jlk"], self.rows[0x00]["norm_jmk"]
        self.assertEqual((jlk.states[0][:2], jlk.st), ((20, 3), "8"))
        self.assertEqual((jmk.states[0][:2], jmk.st), ((20, 4), "10"))

    def test_ryu_unredirected_normals_keep_their_group(self):
        r = self.rows[0x00]["norm_5lp"]
        self.assertEqual((r.states[0][:2], r.st), ((7, 0), "4"))

    def test_character_without_redirects_is_unchanged(self):
        plain = fd.extract_plain_normals(REPO, 0x05)
        for (fgrp, case), pick in plain.items():
            self.assertEqual(pick[:2], (fgrp, case), f"Strider {fgrp},{case}")
        for row in self.rows[0x05].values():
            group, anim = row.states[0][:2]
            self.assertIn(group, (7, 8, 9, 10, 11, 12), row.move_id)
            self.assertEqual(anim, "LMH".index(row.name[-2]), row.move_id)


@need_disc
class HitstunInitTickTests(unittest.TestCase):
    """A ground hit stuns for the Char_Damage animation plus the init tick of `dm_zuri_move` (`pl_dm.c:259-265`);
    block stun has no such tick. The expected numbers are what the training mode measured on these rows."""

    @classmethod
    def setUpClass(cls):
        cls.data0 = fd.load_char_binary(REPO, 0, DISC)
        cls.ref_damage = fd.damage_durations(cls.data0)
        bounce = gm.c_data.parse_bounce_rules(REPO)
        cls.rows = {}
        for cid in (0x00, 0x01, 0x02):
            data = fd.load_char_binary(REPO, cid, DISC)
            plain = gm.build_normals(data, cls.ref_damage, bounce, {}, fd.extract_plain_normals(REPO, cid))
            cmds = gm.build_command_normals(data, cls.ref_damage, bounce, {}, fd.extract_command_normals(REPO, cid))
            cls.rows[cid] = {r.move_id: r for r in plain + cmds}

    def test_hit_includes_the_init_tick(self):
        # Ryu 5HP, Zangief 2LP (a crouching normal), Guile 6+HP (a command normal)
        for cid, move_id, hit in ((0x00, "norm_5hp", "+6"), (0x01, "norm_2lp", "+4"), (0x02, "cmd_6_hp", "-6")):
            with self.subTest(move_id=move_id):
                self.assertEqual(self.rows[cid][move_id].hit, hit)

    def test_block_has_no_init_tick(self):
        for cid, move_id, blk in ((0x00, "norm_5hp", "-1"), (0x01, "norm_2lp", "+3"), (0x02, "cmd_6_hp", "-13")):
            with self.subTest(move_id=move_id):
                self.assertEqual(self.rows[cid][move_id].blk, blk)

    def test_the_tick_is_added_to_the_animation_duration_only_for_the_dm_zuri_kinds(self):
        self.assertEqual(fd.DM_ZURI_INIT_TICKS, {0: 1, 13: 1})
        t = fd.compute_sequence_timing(self.data0.anims[(7, 0)], self.data0.frame_boxes, count_atk_flag=False)
        adv = fd.compute_advantage(t, self.data0.hit(0), self.ref_damage)
        self.assertEqual((adv.hitstun, adv.reaction), (self.ref_damage[0] + 1, None))
        self.assertEqual(fd.damage_durations(self.data0)[0], self.ref_damage[0])  # the table keeps the animation's own length


class ProjectileSpawnTickTests(unittest.TestCase):
    """The tick a projectile move spawns its shot on: the frame whose `type` is the code the character's routine reads."""

    @staticmethod
    def _data(fighter_types, shot_len=4):
        def frame(ftype, ctr):
            return CGFrame(0, ftype, ctr, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
        anims = {(21, 0): [frame(t, c) for t, c in fighter_types], (23, 1): [frame(0, shot_len)]}
        return fd.PlDatCharData(0, "source", [], [], {}, anims, [FrameBox()], [])

    def _spawn(self, fighter_types):
        data = self._data(fighter_types)
        t = fd.compute_move_timing(data, [(21, 0, False), (23, 1, True)], has_hit=True)
        self.assertTrue(t.projectile)
        return t.startup

    def test_a_0x80_frame_is_the_spawn(self):
        self.assertEqual(self._spawn([(0, 1), (0, 4), (0x80, 1), (0, 6)]), 6)  # Ryu: 1 + 4 + 1 ticks, then the frame

    def test_another_nonzero_type_spawns_when_there_is_no_0x80(self):
        self.assertEqual(self._spawn([(0, 4), (0, 6), (0, 4), (1, 3), (0, 3)]), 15)  # Morrigan's Soul Fist: type 1

    def test_a_0x80_frame_wins_over_an_earlier_other_type(self):
        self.assertEqual(self._spawn([(0, 2), (3, 2), (0, 2), (0x80, 2), (0, 5)]), 7)

    def test_no_signal_at_all_leaves_the_spawn_on_tick_one(self):
        self.assertEqual(self._spawn([(0, 4), (0, 6)]), 1)


class SpawnHintTests(unittest.TestCase):
    """What the character's code adds to the spawn tick: the init routine's step, the flag the routine tests, a
    signal other than the frame's `type`, and a delay the code adds (a counter or the next call)."""

    @staticmethod
    def _frame(ftype, ctr, rival=0):
        return CGFrame(0, ftype, ctr, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, rival, 0)

    def _timing(self, frames, hint, shot_len=4):
        anims = {(21, 0): frames, (23, 1): [self._frame(0, shot_len)]}
        data = fd.PlDatCharData(0, "source", [], [], {}, anims, [FrameBox()], [])
        t = fd.compute_move_timing(data, [(21, 0, False), (23, 1, True)], has_hit=True, spawn=hint)
        self.assertTrue(t.projectile)
        return t

    def test_a_stepping_init_reaches_every_frame_one_call_sooner(self):
        frames = [self._frame(0, 5), self._frame(0x80, 3), self._frame(0, 4)]
        self.assertEqual(self._timing(frames, fd.SpawnHint()).startup, 6)
        t = self._timing(frames, fd.SpawnHint(step=1, flagged=True))
        self.assertEqual((t.startup, t.total), (5, 11))  # the animation is one call shorter too
        self.assertEqual(t.recovery, 6)  # the recovery is the same

    def test_a_step_is_left_out_when_no_flag_was_seen(self):
        frames = [self._frame(0, 5), self._frame(0x80, 3), self._frame(0, 4)]
        self.assertEqual(self._timing(frames, fd.SpawnHint(step=1)).startup, 6)

    def test_frame_zero_is_seen_from_the_second_call_unless_the_init_stepped(self):
        frames = [self._frame(1, 3), self._frame(0, 3)]
        self.assertEqual(self._timing(frames, fd.SpawnHint()).startup, 2)  # Felicia: help_wait looks at call 1
        self.assertEqual(self._timing(frames, fd.SpawnHint(step=1, flagged=True)).startup, 1)

    def test_a_flag_tested_before_the_move_is_seen_a_call_later(self):
        frames = [self._frame(0, 5), self._frame(1, 3), self._frame(0, 4)]
        self.assertEqual(self._timing(frames, fd.SpawnHint(late=1, flagged=True)).startup, 7)
        self.assertEqual(self._timing(frames, fd.SpawnHint(step=1, late=1, flagged=True)).startup, 6)  # Ice Avalanche

    def test_the_rival_bits_are_the_signal_when_no_frame_has_a_type(self):
        frames = [self._frame(0, 4, 0x0200), self._frame(0, 5, 0x0100), self._frame(0, 3)]
        self.assertEqual(self._timing(frames, fd.SpawnHint(rival=0x0100, flagged=True)).startup, 5)  # Chun-Li's Kikou Ken
        self.assertEqual(self._timing(frames, fd.SpawnHint()).startup, 1)

    def test_a_type_wins_over_the_rival_bits(self):
        frames = [self._frame(0, 4, 0x0100), self._frame(1, 5)]
        self.assertEqual(self._timing(frames, fd.SpawnHint(rival=0x0100, flagged=True)).startup, 5)

    def test_a_type_mask_picks_the_frame_with_those_bits(self):
        # the routine tests `cg_type & 0x10`: a frame with 0x80 is not the one it waits for
        frames = [self._frame(0x80, 4), self._frame(0x10, 5), self._frame(0, 3)]
        self.assertEqual(self._timing(frames, fd.SpawnHint(flagged=True)).startup, 2)  # no mask: the 0x80 frame wins
        self.assertEqual(self._timing(frames, fd.SpawnHint(flagged=True, type_mask=0x10)).startup, 5)
        self.assertEqual(self._timing(frames, fd.SpawnHint(flagged=True, type_mask=0x80)).startup, 2)

    def test_a_type_mask_keeps_the_step_and_the_late_call_on_the_frame_it_found(self):
        frames = [self._frame(0x80, 4), self._frame(0x11, 5), self._frame(0, 3)]
        self.assertEqual(self._timing(frames, fd.SpawnHint(step=1, flagged=True, type_mask=0x10)).startup, 5 - 1)
        self.assertEqual(self._timing(frames, fd.SpawnHint(late=1, flagged=True, type_mask=0x10)).startup, 5 + 1)

    def test_a_type_mask_no_frame_has_is_not_trusted(self):
        # no fighter frame has bit 0x10: the code's test is not about these frames, so the hint is as if not flagged
        frames = [self._frame(0, 4), self._frame(0x81, 5), self._frame(0, 3)]
        plain = self._timing(frames, fd.SpawnHint())
        for hint in (
            fd.SpawnHint(step=1, late=1, flagged=True, type_mask=0x10),
            fd.SpawnHint(step=1, late=1, flagged=True, type_mask=0x40),
        ):
            t = self._timing(frames, hint)
            self.assertEqual((t.startup, t.total, t.recovery), (plain.startup, plain.total, plain.recovery))
            self.assertEqual(t.chain_note, plain.chain_note)

    def test_a_type_mask_of_a_frame_without_duration_does_not_count(self):
        frames = [self._frame(0x10, 0), self._frame(0, 4), self._frame(0x10, 3)]
        self.assertEqual(self._timing(frames, fd.SpawnHint(flagged=True, type_mask=0x10)).startup, 5)

    def test_signal_type_after_first_skips_the_duration_code(self):
        frames = [self._frame(7, 2), self._frame(0, 6), self._frame(1, 3), self._frame(0, 3)]
        hint = fd.SpawnHint(step=1, signal="type_after_first", delay=1)
        self.assertEqual(self._timing(frames, hint).startup, 9 - 1 + 1)  # War Machine's Shoulder Cannon: the second type at tick 9, less the step, plus the next call

    def test_signal_end_waits_for_the_end_of_the_first_animation(self):
        frames = [self._frame(0, 10), self._frame(0, 14)]
        self.assertEqual(self._timing(frames, fd.SpawnHint(signal="end")).startup, 25)
        self.assertEqual(self._timing(frames, fd.SpawnHint(signal="end", step=1)).startup, 24)  # Magneto's Shockwave

    def test_signal_init_is_tick_one(self):
        frames = [self._frame(0, 10), self._frame(0x80, 4)]
        self.assertEqual(self._timing(frames, fd.SpawnHint(signal="init")).startup, 1)

    def test_signal_rival_uses_only_the_rival_bits_and_the_delay_is_added(self):
        frames = [self._frame(1, 4, 0x0000), self._frame(0, 6, 0x0500)]
        t = self._timing(frames, fd.SpawnHint(signal="rival", rival=0x0100, delay=40))
        self.assertEqual(t.startup, 5 + 40)

    def test_an_attack_row_takes_the_step_off_its_start_up_but_not_its_recovery(self):
        anims = {(21, 0): [frame(3), frame(2, box=1), frame(4)]}
        data = fd.PlDatCharData(0, "source", [], [], {}, anims, boxes([1]), [])
        base = fd.compute_move_timing(data, [(21, 0, False)])
        stepped = fd.compute_move_timing(data, [(21, 0, False)], spawn=fd.SpawnHint(step=1))
        self.assertEqual((base.startup, base.recovery, base.total), (4, 4, 9))
        self.assertEqual((stepped.startup, stepped.recovery, stepped.total), (3, 4, 8))
        self.assertEqual(stepped.remaining, base.remaining)  # the advantage does not move

    def test_a_start_up_of_one_is_not_stepped_to_zero(self):
        anims = {(21, 0): [frame(2, box=1), frame(4)]}
        data = fd.PlDatCharData(0, "source", [], [], {}, anims, boxes([1]), [])
        self.assertEqual(fd.compute_move_timing(data, [(21, 0, False)], spawn=fd.SpawnHint(step=1)).startup, 1)

    def test_a_quiet_state_gives_its_tick_to_the_attack_only_when_the_animation_ends_into_it(self):
        anims = {(21, 0): [frame(4)], (21, 1): [frame(2, box=1), frame(3)]}
        data = fd.PlDatCharData(0, "source", [], [], {}, anims, boxes([1]), [])
        states = [(21, 0, False), (21, 1, False)]
        by_end = fd.compute_move_timing(data, states, spawn=fd.SpawnHint(step=1, end_entered=((21, 1),)))
        by_code = fd.compute_move_timing(data, states, spawn=fd.SpawnHint(step=1))  # a timer or a speed enters it
        self.assertEqual((by_end.startup, by_end.total), (4, 8))
        self.assertEqual((by_code.startup, by_code.total), (5, 9))

    def test_an_attack_on_frame_zero_is_active_one_tick_less_when_the_init_stepped(self):
        # the box of frame 0 is row 0 (an attack box), so the attack starts on tick 1: `_first_tick_spent` takes its
        # `startup == 1` branch, where the start-up stays and the active ticks lose the one the init spent
        anims = {(21, 0): [frame(3, box=0), frame(4, box=1)]}
        data = fd.PlDatCharData(0, "source", [], [], {}, anims, boxes([0]), [])
        base = fd.compute_move_timing(data, [(21, 0, False)])
        stepped = fd.compute_move_timing(data, [(21, 0, False)], spawn=fd.SpawnHint(step=1))
        self.assertEqual((base.startup, base.active, base.total), (1, 3, 7))
        self.assertEqual((stepped.startup, stepped.active, stepped.total), (1, 2, 6))

    def test_a_quiet_frame_before_the_attack_loses_the_tick_in_the_start_up(self):
        anims = {(21, 0): [frame(3, box=1), frame(4, box=0)]}
        data = fd.PlDatCharData(0, "source", [], [], {}, anims, boxes([0]), [])
        base = fd.compute_move_timing(data, [(21, 0, False)])
        stepped = fd.compute_move_timing(data, [(21, 0, False)], spawn=fd.SpawnHint(step=1))
        self.assertEqual((base.startup, stepped.startup), (4, 3))

    def test_a_projectile_whose_own_init_steps_starts_one_call_sooner(self):
        # the shot's init runs pl_char_move in the call that sets it (s_pl13.c Sublimation, shl13_00.c:169-170,1056)
        anims = {(21, 0): [frame(5), frame(3, ftype=0x80), frame(4)], (23, 1): [frame(3), frame(2, box=1)]}
        data = fd.PlDatCharData(0, "source", [], [], {}, anims, boxes([1]), [])
        states = [(21, 0, False), (23, 1, True)]
        plain = fd.compute_move_timing(data, states, has_hit=True, spawn=fd.SpawnHint(step=1, flagged=True))
        stepped = fd.compute_move_timing(
            data, states, has_hit=True, spawn=fd.SpawnHint(step=1, flagged=True, eff_step=((23, 1, 1),))
        )
        self.assertEqual((plain.startup, stepped.startup), (8, 7))


class SpawnFlagSourceTests(unittest.TestCase):
    """`code_timing.spawn_flag` reads the flag a move's routine tests before it sets the shot."""

    def _flag(self, cid, setter):
        from move_editor import code_timing as ct, move_catalog as mc
        src = mc._load_src(REPO / "src" / f"s_pl{cid:02x}.c")
        if src is None:
            self.skipTest("source not present")
        return ct.spawn_flag(src.funcs, setter)

    def test_rival_bit_flags(self):
        for cid, setter, func, mask in ((0x1B, "kikou_init", "kikou_move", 0x0100), (0x21, "sonic_init", "sonic_move", 0x0100), (0x26, "field_init", "field_move", 0xFF00)):
            with self.subTest(setter=setter):
                f = self._flag(cid, setter)
                self.assertEqual((f.kind, f.func, f.mask), ("rival", func, mask))

    def test_a_type_test_before_the_move_is_late(self):
        self.assertTrue(self._flag(0x09, "avalanche_init").late)  # s_pl09.c:1005 tests cg_type, then runs pl_char_move
        self.assertTrue(self._flag(0x03, "soul_init").late)  # s_pl03.c:1481
        self.assertFalse(self._flag(0x10, "kobun_init").late)  # s_pl10.c:1778 runs pl_char_move first

    def test_timer_and_animation_end_spawns(self):
        # Unibeam's shot leaves when timer0 runs out (src/s_pl33.c:1337-1343).
        self.assertIsNone(self._flag(0x33, "unibeam_init"))
        # Sentinel Force sets its shot when pl_char_move returns < 0 (src/s_pl34.c:1327-1331), the call after the
        # last line of animation (21, 22) runs out. That is a flag of kind "end", with no bit or value to match.
        # force_init runs force_move in the call that sets the animation (src/s_pl34.c:1319-1321), so the spawn
        # comes on call 10 of the 2+4+4 ticks, the measured startup of 34:sp_force:* (tools/movelist_measured/char_34.txt).
        f = self._flag(0x34, "force_init")
        self.assertEqual((f.kind, f.func, f.mask, f.value, f.late), ("end", "force_move", 0, None, False))


class HitStopProgressTests(unittest.TestCase):
    """During hit stop `pl_frame_jump` (`pl_sub.c:1591-1613`) runs the attacker's animation on every row whose prm has
    bit 7 set: a 0x80 row steps once per tick, a 0x8N row reloads the row N - 1 rows above it, and a row with bit 6 jumps
    forward. The ticks it steps are ticks the attacker no longer has to recover. These cases give `hit_stop_gain` rows
    without the Part 5 image, so a jump that lands where the rows have no row (back before row 0, or forward, which in the
    data lands on the next animation's first row past the 4-byte loop word) is refused, and the animation stands where it
    was before that tick. `move_editor.test_frame_data.FrameJumpTests` covers the jumps with the image."""

    @staticmethod
    def rows(*spec):
        return tuple((dur, prm, 0) for dur, prm in spec)

    def test_a_frame_without_prm_0x80_stands_still(self):
        rows = self.rows((3, 0x00), (4, 0x00), (5, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 1, 10), 0)

    def test_prm_0x80_steps_the_frame_once_per_stop_tick(self):
        rows = self.rows((3, 0x00), (6, 0x80), (5, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 1, 2), 2)
        self.assertEqual(fd.hit_stop_gain(rows, 1, 0), 0)

    def test_it_runs_on_into_the_next_frame_and_stops_where_bit_7_is_clear(self):
        # 2 ticks left in the hit frame, then a plain frame: only 2 ticks advance
        rows = self.rows((2, 0x80), (4, 0x00), (5, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 0, 10), 2)

    def test_a_next_frame_with_bit_7_set_goes_on(self):
        rows = self.rows((2, 0x80), (3, 0x80), (5, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 0, 4), 4)

    def test_a_jump_back_before_row_0_stands_still_without_the_image(self):
        # 0x81 reloads its own row with ctr + 1 and steps: it holds the row at its full ticks, so only row 0's 2 ticks step.
        # 0x82 on row 0 jumps back before row 0, where the rows have no row: the fallback refuses it and stands still.
        rows = self.rows((2, 0x80), (5, 0x81), (4, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 0, 10), 2)
        rows = self.rows((2, 0x82), (4, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 0, 10), 0)

    def test_a_forward_jump_stands_still_without_the_image(self):
        # 0xD0 jumps 64 bytes on from row 1, which is not a whole row: the fallback refuses it and row 1 stands at 3 left
        rows = self.rows((2, 0x80), (3, 0xD0), (4, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 0, 10), 2)

    def test_the_next_frame_with_the_same_prm_goes_on(self):
        rows = self.rows((2, 0x80), (3, 0x80), (4, 0x81), (4, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 0, 10), 5)

    def test_an_unmodelled_jump_changes_nothing(self):
        rows = ((2, 0x80, 0x80), (4, 0x00, 0))  # the end flag goes to loop_ofs, which the table does not hold
        self.assertEqual(fd.hit_stop_gain(rows, 0, 5), 0)

    def test_a_prm_the_editor_saved_as_a_signed_byte_steps_the_same(self):
        # the editor's Save writes the byte signed (`c_data.py:1656`), so a saved character's source holds -128 where the
        # disc file's reader gives 0x80: Juggernaut's kicks lost their gain in the editor after his save
        rows = self.rows((3, 0x00), (6, -128), (5, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 1, 2), 2)
        rows = self.rows((2, -128), (5, -127), (4, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 0, 10), 2)

    @need_disc
    def test_the_gain_reaches_the_advantage(self):
        data = fd.load_char_binary(REPO, 0, DISC)
        frames = data.anims[(7, 2)]
        t = fd.compute_sequence_timing(frames, data.frame_boxes, count_atk_flag=False)
        self.assertEqual(len(t.rows), len(frames))
        self.assertTrue(0 <= t.hit_row < len(t.rows))
        hit = data.hit(0)
        gain = fd.hit_stop_gain(t.rows, t.hit_row, hit.hit_stop)
        with_gain = fd.compute_advantage(t, hit, fd.damage_durations(data))
        t.rows = ()
        without = fd.compute_advantage(t, hit, fd.damage_durations(data))
        self.assertEqual(int(with_gain.on_block) - int(without.on_block), gain)
        self.assertEqual(int(with_gain.on_hit) - int(without.on_hit), gain)


class MergeMeasuredTests(unittest.TestCase):
    def run_merge(self, result_lines):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        res = Path(d.name) / "measured.txt"
        res.write_text(gm.RES_MAGIC + "\n" + "\n".join(result_lines) + "\n", encoding="utf-8")
        out = Path(d.name) / "out"
        self.assertEqual(gm.main(["--chars", "00", "--out-root", str(out), "--merge-measured", str(res)]), 0)
        return out

    def test_overlay_and_mismatch_report(self):
        # norm_5lp matches the computed 4/3/8/+4/+3; norm_5mp differs; norm_5hp could not hit
        out = self.run_merge(
            [
                "RES\t00\tnorm_5lp\tOK\t4\t3\t3\t8\t+4\t+3\t",
                "RES\t00\tnorm_5mp\tOK\t7\t6\t6\t16\t-3\t-8\t",
                "RES\t00\tnorm_5hp\tNO_HIT\t\t\t\t\t\t\tdummy out of range",
            ]
        )
        text = (out / "ports/port/dist/movelists/char_00.ml").read_text(encoding="utf-8")
        rows = {l.split("\t")[2]: l.split("\t") for l in text.splitlines() if l.startswith("MOVE")}
        self.assertEqual(rows["Stand LP"][9], "M")
        self.assertEqual(rows["Stand MP"][9], "M")
        self.assertEqual(rows["Stand MP"][4], "7")
        self.assertEqual(rows["Stand HP"][9], "C")  # a failed measurement keeps the computed values
        self.assertEqual(rows["Stand LK"][9], "C")
        data = json.loads((out / "docs/movelists/mismatches/char_00.json").read_text(encoding="utf-8"))
        ids = {e["move_id"]: e for e in data}
        self.assertNotIn("norm_5lp", ids)
        self.assertIn("norm_5mp", ids)
        self.assertEqual(ids["norm_5mp"]["deltas"]["st"], 1)
        self.assertEqual(ids["norm_5hp"]["status"], "NO_HIT")
        md = (out / "docs/movelists/mismatches/char_00.md").read_text(encoding="utf-8")
        self.assertIn("Stand MP", md)
        self.assertIn("(char_00.md)", (out / "docs/movelists/mismatches/INDEX.md").read_text(encoding="utf-8"))
        self.assertEqual(gm.main(["--chars", "00", "--out-root", str(out), "--check"]), 0)

    def test_every_entry_names_its_kind_and_air(self):
        # the triage tool (`tools/c/build/mismatch_triage`) buckets a row by its page section and whether it starts in the air
        out = self.run_merge(
            [
                "RES\t00\tnorm_5mp\tOK\t7\t6\t6\t16\t-3\t-8\t",
                "RES\t00\tnorm_jlk\tOK\t99\t3\t3\t0\t+3\t+1\t",
                "RES\t00\tnorm_5hp\tNO_HIT\t\t\t\t\t\t\tdummy out of range",
            ]
        )
        data = json.loads((out / "docs/movelists/mismatches/char_00.json").read_text(encoding="utf-8"))
        self.assertTrue(data)
        for e in data:
            self.assertIn(e["kind"], {"NORM", "CMD", "SPEC", "HYPER"})
            self.assertIsInstance(e["air"], bool)
        ids = {e["move_id"]: e for e in data}
        self.assertTrue(ids["norm_jlk"]["air"])
        self.assertFalse(ids["norm_5mp"]["air"])

    def test_bad_header_is_rejected(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "m.txt"
            p.write_text("nope\n", encoding="utf-8")
            with self.assertRaises(ValueError):
                gm.parse_measured(p)


class AirborneAdvantageMergeTests(unittest.TestCase):
    """An airborne move's computed hit/blk is "-" by design: the page shows the measured number, and only a difference in
    st/act/rec (or in a column the generator did fill) is a mismatch."""

    @staticmethod
    def merge(row_values, measured_values, adv_dash=("hit", "blk"), note=""):
        row = gm.Row("Normals", "Jump LK", "j.LK", move_id="norm_jlk", src="C", adv_dash=adv_dash, **row_values)
        page = gm.CharPage(0, "Ryu", rows=[row])
        st, act, rec, hit, blk = measured_values
        res = gm.Measured(0, "norm_jlk", "OK", st, act, "-", rec, hit, blk, note)
        return row, gm.merge_measured([page], [res])

    def test_a_box_that_lasts_until_the_landing_lists_no_active_frames(self):
        # the harness saw the box on the frame before the landing: the generator's 3 is a lower bound, the measured 20 an arc
        row, mismatches = self.merge(
            dict(st="10", act="3", rec="-"), ("10", "20", "0", "+18", "+13"), adv_dash=("rec", "hit", "blk"), note="keep_act,keep_rec,until_land"
        )
        self.assertEqual(mismatches, [])
        self.assertEqual((row.act, row.rec), ("-", "-"))

    def test_a_box_cut_by_the_landing_without_the_flag_keeps_its_active_frames(self):
        row, mismatches = self.merge(dict(st="10", act="3", rec="-"), ("10", "3", "0", "+18", "+13"), adv_dash=("rec", "hit", "blk"), note="keep_rec")
        self.assertEqual(mismatches, [])
        self.assertEqual(row.act, "3")

    def test_a_dash_column_is_not_a_mismatch_and_shows_the_measured_number(self):
        row, mismatches = self.merge(dict(st="5", act="4", rec="9"), ("5", "4", "9", "+3", "+1"))
        self.assertEqual(mismatches, [])
        self.assertEqual((row.src, row.hit, row.blk), ("M", "+3", "+1"))

    def test_a_row_that_differs_elsewhere_stays_a_mismatch_without_the_dash_deltas(self):
        row, mismatches = self.merge(dict(st="5", act="4", rec="9"), ("5", "4", "12", "+3", "+1"))
        self.assertEqual(len(mismatches), 1)
        self.assertEqual(mismatches[0]["deltas"], {"rec": 3})
        self.assertEqual((row.rec, row.hit, row.blk), ("12", "+3", "+1"))

    def test_a_ground_move_with_a_dash_still_counts(self):
        _, mismatches = self.merge(dict(st="5", act="4", rec="9"), ("5", "4", "9", "+3", "+1"), adv_dash=())
        self.assertEqual(mismatches[0]["deltas"], {"hit": None, "blk": None})

    def test_a_filled_column_is_still_compared(self):
        # an airborne move that knocks down: the hit column is its reaction, only blk is "-" by design
        _, mismatches = self.merge(dict(st="5", act="4", rec="9", hit="KD"), ("5", "4", "9", "HKD", "+1"), adv_dash=("blk",))
        self.assertEqual(mismatches[0]["deltas"], {"hit": None})

    def test_a_rec_dash_is_not_a_mismatch_and_shows_the_measured_number(self):
        # the animation ends on an active frame: the generator lists no recovery, the measurement counts the landing
        row, mismatches = self.merge(dict(st="5", act="4", rec="-"), ("5", "4", "0", "+3", "+1"), adv_dash=("rec", "hit", "blk"))
        self.assertEqual(mismatches, [])
        self.assertEqual((row.src, row.rec), ("M", "0"))

    def test_a_rec_dash_does_not_hide_a_difference_in_another_column(self):
        _, mismatches = self.merge(dict(st="5", act="4", rec="-"), ("5", "6", "7", "+3", "+1"), adv_dash=("rec", "hit", "blk"))
        self.assertEqual(mismatches[0]["deltas"], {"act": 2})

    def test_a_rec_the_generator_filled_is_still_compared(self):
        _, mismatches = self.merge(dict(st="5", act="4", rec="9"), ("5", "4", "12", "+3", "+1"), adv_dash=("rec", "hit", "blk"))
        self.assertEqual(mismatches[0]["deltas"], {"rec": 3})

    @need_disc
    def test_the_generator_dashes_rec_when_the_animation_ends_on_an_active_frame(self):
        data = fd.load_char_binary(REPO, 0, DISC)
        ref_damage = fd.damage_durations(data)
        bounce = gm.c_data.parse_bounce_rules(REPO)
        rows = {r.move_id: r for r in gm.build_normals(data, ref_damage, bounce, {}, fd.extract_plain_normals(REPO, 0))}
        self.assertEqual(rows["norm_jlk"].rec, "-")
        self.assertEqual(rows["norm_jlk"].adv_dash, ("rec", "hit", "blk"))
        self.assertNotIn("rec", rows["norm_5lp"].adv_dash)

    @need_disc
    def test_the_generator_marks_airborne_rows_only(self):
        data = fd.load_char_binary(REPO, 0, DISC)
        ref_damage = fd.damage_durations(data)
        bounce = gm.c_data.parse_bounce_rules(REPO)
        rows = {r.move_id: r for r in gm.build_normals(data, ref_damage, bounce, {}, fd.extract_plain_normals(REPO, 0))}
        self.assertIn("hit", rows["norm_jlk"].adv_dash)
        self.assertEqual(rows["norm_5lp"].adv_dash, ())


class NonAttackBusyTimeTests(unittest.TestCase):
    """A move without a hitbox is listed as the time P1 is busy: the length of its one animation (the training mode
    measured these numbers). A move of several states keeps the sum of them until one state per version is chosen."""

    @classmethod
    def setUpClass(cls):
        data0 = fd.load_char_binary(REPO, 0, DISC)
        ref_damage = fd.damage_durations(data0)
        bounce = gm.c_data.parse_bounce_rules(REPO)
        cls.rows = {}
        for cid in (0x03, 0x04, 0x05, 0x13, 0x2B):
            page = gm.build_page(REPO, cid, DISC, bounce_rules=bounce, ref_damage=ref_damage)
            cls.rows[cid] = {r.move_id: r for r in page.rows}

    def test_a_forced_move_with_one_animation_lists_its_whole_length(self):
        # Anakaris Royal Judgement: no timing was found (rec "-"), the animation is 59 and 91 frames long
        for move_id, rec in (("sp_judgement:LK", "59"), ("sp_judgement:HK", "91")):
            with self.subTest(move_id=move_id):
                self.assertEqual(self.rows[0x04][move_id].rec, rec)

    def test_the_start_up_frame_is_not_taken_off(self):
        # Strider Formation B, Ruby Fantome, Sabretooth Birdie: the attack path listed the length minus the start-up frame
        for cid, move_id, rec in ((0x05, "sp_formation_b:LP", "36"), (0x13, "sp_fantome:LK", "41"), (0x2B, "sp_birdie:LK", "52")):
            with self.subTest(move_id=move_id):
                self.assertEqual(self.rows[cid][move_id].rec, rec)
                self.assertEqual(self.rows[cid][move_id].computed["rec"], rec)

    def test_states_one_routine_chooses_between_count_once(self):
        # Anakaris Mummy Drop: `mummy_init` starts one of two 56-frame animations (21,9 / 21,14), not both
        for move_id in ("sp_mummy:LP", "sp_mummy:HP"):
            with self.subTest(move_id=move_id):
                self.assertEqual(self.rows[0x04][move_id].rec, "56")

    def test_states_of_different_routines_are_still_summed(self):
        # stages played one after the other keep the sum: Vector Drain is init 4 + move 28 (M 32)
        self.assertEqual(self.rows[0x03]["sp_vector:*"].rec, "32")


class BusyTimerExtraTests(unittest.TestCase):
    """`busy_timer` (override field): ticks a code timer holds a move beyond its listed states."""

    class Data:
        """Two animations: 21:1 lasts 10 ticks, 21:2 lasts 7 ticks."""

        frame_boxes = boxes()

        def frames(self, g, a):
            return {(21, 1): [frame(ctr=10)], (21, 2): [frame(ctr=7)]}[(g, a)]

    STATES = [(21, 1, False), (21, 2, False)]

    def extra(self, bt, summed=False, states=None):
        return gm.busy_timer_extra(self.Data(), self.STATES if states is None else states, bt, summed=summed)

    def test_no_field_adds_nothing(self):
        self.assertEqual(self.extra(None), 0)
        self.assertEqual(self.extra({}), 0)

    def test_a_timer_that_starts_when_the_states_end_adds_all_its_ticks(self):
        # Bison warp: warp_wait counts timer0 = 20 with --timer0 < 0 after the vanish animation ends (s_pl26.c:1591,1605)
        self.assertEqual(self.extra({"ticks": 21}), 21)

    def test_a_timer_started_by_a_mark_overlaps_the_rest_of_the_animation(self):
        # the timer starts at tick 4 of the 10-tick state, so 6 of its ticks lie inside the animation
        self.assertEqual(self.extra({"ticks": 20, "state": "21:1", "from": 4}), 14)
        # no `from`: it starts when the animation ends
        self.assertEqual(self.extra({"ticks": 20, "state": "21:1"}), 20)

    def test_a_timer_that_ends_before_the_animation_shortens_the_move(self):
        # Hood Tell Me: a 21-tick timer in a longer state (s_pl1f.c:2328,2350)
        self.assertEqual(self.extra({"ticks": 3, "state": "21:1", "from": 0}), -7)

    def test_a_state_that_is_not_in_the_move_overlaps_nothing(self):
        self.assertEqual(self.extra({"ticks": 20, "state": "21:2", "from": 0}, states=[(21, 1, False)]), 20)

    def test_then_adds_the_end_states_only_when_the_move_is_not_summed(self):
        bt = {"ticks": 20, "state": "21:1", "from": 4, "then": ["21:2"]}
        self.assertEqual(self.extra(bt), 14 + 7)
        self.assertEqual(self.extra(bt, summed=True), 14)

    def test_an_effect_state_is_not_counted_as_overlap(self):
        self.assertEqual(self.extra({"ticks": 20, "state": "21:1", "from": 4}, states=[(21, 1, True)]), 20)


@need_disc
class InitStepBusyTimeTests(unittest.TestCase):
    """An init routine that runs `pl_char_move` in the call that sets the animation spends the animation's first tick
    there, so the busy time is one call less than the animation's length (the training mode measured 44, 14, 27, 37,
    24, 13, 10 and 62). An init that returns after `pl_char_set` keeps the full length."""

    @classmethod
    def setUpClass(cls):
        data0 = fd.load_char_binary(REPO, 0, DISC)
        ref_damage = fd.damage_durations(data0)
        bounce = gm.c_data.parse_bounce_rules(REPO)
        cls.rows = {}
        for cid in (0x09, 0x0F, 0x1C, 0x1D, 0x2C, 0x2E, 0x33, 0x3A, 0x04, 0x05):
            page = gm.build_page(REPO, cid, DISC, bounce_rules=bounce, ref_damage=ref_damage)
            cls.rows[cid] = {r.move_id: r for r in page.rows}

    def test_a_stepping_init_takes_one_call_off(self):
        for cid, move_id, rec in (
            (0x09, "sp_fist:LP", "44"),  # s_pl09.c fist_init
            (0x0F, "sp_fly:*", "14"),
            (0x1C, "sp_item_sel:LK", "27"),
            (0x1D, "sp_item_sel:LK", "37"),
            (0x2C, "sp_fly:*", "24"),
            (0x2E, "sp_fly:*", "13"),
            (0x33, "sp_fly:*", "10"),
            (0x3A, "sp_plane:L", "62"),
        ):
            with self.subTest(cid=cid, move_id=move_id):
                self.assertEqual(self.rows[cid][move_id].rec, rec)

    def test_a_returning_init_keeps_the_full_length(self):
        for cid, move_id, rec in ((0x04, "sp_judgement:LK", "59"), (0x04, "sp_mummy:LP", "56"), (0x05, "sp_formation_b:LP", "36")):
            with self.subTest(move_id=move_id):
                self.assertEqual(self.rows[cid][move_id].rec, rec)

    def test_the_step_is_read_from_the_source_of_the_repo_root(self):
        self.assertTrue(gm.SRC_ROOT.joinpath("src", "s_pl09.c").exists())


@need_disc
class SpawnFlagValueTests(unittest.TestCase):
    """`gen_movelists.spawn_hint_for` carries a single-value flag test (`cg_type == N`) to the timing model."""

    def test_a_flag_compared_with_a_value_reaches_the_hint(self):
        from unittest import mock
        from move_editor import code_timing as ct

        data = fd.load_char_binary(REPO, 0x1B, DISC)
        states = [(21, 0, False)]
        routines = {(21, 0): ("kikou_init", "kikou_move")}  # s_pl1b.c: kikou_move tests a rival bit before the shot
        self.assertTrue(gm.spawn_hint_for(data, states, routines).flagged)
        compared = ct.SpawnFlag("type", 0, False, 1, "kikou_move", 3)  # as for `if( pl_w->cg_type == 3 )`
        with mock.patch.object(gm.code_timing, "spawn_flag", return_value=compared):
            hint = gm.spawn_hint_for(data, states, routines)
        self.assertTrue(hint.flagged)
        self.assertEqual((hint.flag_field, hint.flag_value), ("type", 3))

    def test_single_value_and_extended_spawn_flags_match_measured_startups(self):
        # Item 2: `13:sp_rafale:*` (`s_pl13.c:1625`, `cg_type == 112` before `pl_char_move`),
        # Item 5: `0c:sp_webthrow:LP/HP` (`s_pl0c.c:1815`, `cg_flag1`), `0e:sp_webthrow:LP` (`s_pl0e.c:1134`, `cg_prm`),
        # `07:sp_barrage:LP/HP` (`s_pl07.c:1880`, `pl_char_move < 0`), `1f:sp_missile_j:LP/HP` (`s_pl1f.c:2272-2294`).
        from move_editor import c_data

        ref = fd.damage_durations(fd.load_char_binary(REPO, 0, DISC))
        bounces = c_data.parse_bounce_rules(REPO)
        cases = (
            (0x13, "sp_rafale:*", "15"),
            (0x0C, "sp_webthrow:LP", "25"),
            (0x0C, "sp_webthrow:HP", "20"),
            (0x0E, "sp_webthrow:LP", "23"),
            (0x07, "sp_barrage:LP", "8"),
            (0x07, "sp_barrage:HP", "16"),
            (0x1F, "sp_missile_j:LP", "23"),
            (0x1F, "sp_missile_j:HP", "23"),
        )
        pages = {}
        for cid, move_id, want_st in cases:
            if cid not in pages:
                page = gm.build_page(REPO, cid, DISC, ref_damage=ref, bounce_rules=bounces)
                pages[cid] = {r.move_id: r for r in page.rows}
            with self.subTest(char=f"{cid:02x}", move=move_id):
                self.assertEqual(pages[cid][move_id].computed["st"], want_st)


@need_disc
class SpawnFlagMaskHintTests(unittest.TestCase):
    """`gen_movelists.spawn_hint_for` hands the tested bits of a `type` flag to the timing model."""

    def test_the_mask_of_a_type_flag_reaches_the_hint(self):
        from unittest import mock
        from move_editor import code_timing as ct

        data = fd.load_char_binary(REPO, 0x1B, DISC)
        states = [(21, 0, False)]
        routines = {(21, 0): ("kikou_init", "kikou_move")}
        for kind, mask, want_type_mask, want_rival in (("type", 0x10, 0x10, 0), ("type", 0, 0, 0), ("rival", 0x0100, 0, 0x0100)):
            flag = ct.SpawnFlag(kind, mask, False, 1, "kikou_move")
            with mock.patch.object(gm.code_timing, "spawn_flag", return_value=flag):
                hint = gm.spawn_hint_for(data, states, routines)
            self.assertTrue(hint.flagged)
            self.assertEqual((hint.type_mask, hint.rival), (want_type_mask, want_rival), kind)


@need_disc
class EndEnteredTests(unittest.TestCase):
    """`gen_movelists.end_entered_of`: the states a move's code enters because the animation before them ran out."""

    def _entered(self, cid, states, routines):
        return gm.end_entered_of(fd.load_char_binary(REPO, cid, DISC), states, routines)

    def test_captain_americas_hyper_start_is_not_read_and_comes_from_the_override(self):
        # s_pl0b.c:2681-2715: hcharge_init runs hcharge_wait, which moves on only when pl_char_move < 0, by one stage or
        # by two (the shield): the reader does not tell which, so the state comes from the move's `spawn` override
        states = [(22, 12, False), (22, 9, False)]
        routines = {(22, 12): ("hcharge_init",), (22, 9): ("hcharge_start",)}
        self.assertEqual(self._entered(0x0B, states, routines), ())
        data = fd.load_char_binary(REPO, 0x0B, DISC)
        hint = gm.spawn_hint_for(data, states, routines, {"end_entered": ["22:9"], "source": "s_pl0b.c:2688"})
        self.assertEqual(hint.end_entered, ((22, 9),))

    def test_bisons_head_press_rises_on_its_speed_not_at_the_end(self):
        # s_pl26.c head_rise sets animation 21:8 when spd.y turns negative
        states = [(21, 7, False), (21, 8, False)]
        routines = {(21, 7): ("head_init",), (21, 8): ("head_rise",)}
        self.assertEqual(self._entered(0x26, states, routines), ())

    def test_nothing_is_entered_without_the_character_data(self):
        self.assertEqual(gm.end_entered_of(None, [], {}), ())


@need_disc
class SpawnRowsTests(unittest.TestCase):
    """The projectile rows whose spawn tick no frame `type` gives: the generated start-up equals the measured one."""

    ROWS = (
        (0x1B, "sp_kikou:*", "22"),  # s_pl1b.c:1217 rival bit 0
        (0x21, "sp_sonic:*", "9"),  # s_pl21.c:1093 rival bit 0
        (0x26, "sp_field:*", "45"),  # s_pl26.c:2621 + shl26_00.c:233,261
        (0x20, "sp_help:*", "2"),  # frame 0's type, seen from the second call
        (0x2C, "sp_shock:*", "24"),  # s_pl2c.c:926 end of 22:0, init steps
        (0x2E, "sp_cannon:LP", "15"),
        (0x2E, "sp_cannon:HP", "22"),
        (0x2E, "sp_ccannon:LK", "14"),
        (0x2E, "sp_ccannon:HK", "17"),
        (0x2F, "sp_shuriken:*", "14"),
        (0x30, "sp_strike:LK", "14"),  # the row splits by version since bb178b9 (hit rows 57 and 58 differ)
        (0x30, "sp_strike:HK", "14"),
        (0x33, "sp_unibeam:LP", "18"),
        (0x33, "sp_unibeam:HP", "25"),
        (0x34, "sp_force:*", "10"),
        (0x3A, "sp_engo:*", "1"),
        (0x13, "sp_sublimation:*", "34"),  # s_pl13.c:1549 tests the flag before the move, shl13_00.c:169-170 steps the effect
        (0x0B, "sp_hcharge:*", "24"),  # s_pl0b.c:2681: the wait ends into the attack state, the init steps
        (0x0B, "sp_hstars:*", "12"),
        (0x0B, "sp_justice:*", "28"),
        (0x26, "sp_head:*", "21"),  # s_pl26.c head_rise: 21:8 is entered on the speed, so the step is not passed on
        (0x2E, "sp_repulsor:LP", "7"),
        (0x2E, "sp_repulsor:HP", "11"),
    )

    @classmethod
    def setUpClass(cls):
        data0 = fd.load_char_binary(REPO, 0, DISC)
        ref_damage = fd.damage_durations(data0)
        bounce = gm.c_data.parse_bounce_rules(REPO)
        cls.rows = {}
        for cid in {r[0] for r in cls.ROWS}:
            page = gm.build_page(REPO, cid, DISC, bounce_rules=bounce, ref_damage=ref_damage)
            cls.rows[cid] = {r.move_id: r for r in page.rows}

    def test_start_up_equals_the_measured_one(self):
        for cid, move_id, st in self.ROWS:
            with self.subTest(char=cid, move_id=move_id):
                self.assertEqual(self.rows[cid][move_id].st, st)

    def test_every_spawn_override_cites_its_source(self):
        import json
        found = 0
        for path in sorted((REPO / "tools" / "move_editor" / "move_overrides").glob("char_*.json")):
            for key, mo in (json.loads(path.read_text(encoding="utf-8")).get("moves") or {}).items():
                if "spawn" in mo:
                    found += 1
                    with self.subTest(path=path.name, move=key):
                        # the fighter's routine, or the shot's own file for a hit row the shot takes (`spawn.atck_no`, 6ad5fd9)
                        self.assertRegex(mo["spawn"].get("source", ""), r"(?:s_pl[0-9a-f]{2}|(?:shl|pls)[0-9a-f]{2}_[0-9a-f]{2})\.c:\d+")
        self.assertGreater(found, 0)

    def test_a_spawn_override_without_a_source_is_refused(self):
        with self.assertRaises(ValueError):
            gm.spawn_hint_for(None, [], {}, {"signal": "end"})


@need_disc
class BusyTimerRowTests(unittest.TestCase):
    """The rows whose override reads a code timer: the values the training mode measured (movelist_measured/)."""

    @classmethod
    def setUpClass(cls):
        data0 = fd.load_char_binary(REPO, 0, DISC)
        ref_damage = fd.damage_durations(data0)
        bounce = gm.c_data.parse_bounce_rules(REPO)
        cls.rows = {}
        for cid in (0x01, 0x04, 0x1F, 0x22, 0x25, 0x26, 0x29, 0x2F, 0x31, 0x36):
            page = gm.build_page(REPO, cid, DISC, bounce_rules=bounce, ref_damage=ref_damage)
            cls.rows[cid] = {r.move_id: r for r in page.rows}

    def test_rows_land_on_the_measured_busy_time(self):
        # (character, row, rec measured in game, code evidence)
        for cid, move_id, rec in (
            (0x26, "sp_warp:L", "73"),        # s_pl26.c:1591,1605
            (0x25, "sp_teleport:L", "92"),    # s_pl25.c:1686,1713
            (0x01, "sp_iron:*", "88"),        # the super freeze (`super_freeze_ticks`, hyper_ef.c:71,84), no override
            (0x04, "sp_cobras:*", "224"),     # likewise
            (0x22, "sp_dark:*", "81"),        # likewise
            (0x31, "sp_power:*", "81"),       # likewise
            (0x29, "sp_powerup:*", "50"),     # s_pl29.c:977,990 pw_timer = 50
            (0x1F, "sp_tellme:*", "30"),      # s_pl1f.c:2328,2350: the timer cuts the state short
            (0x22, "sp_hadou@dark:LP", "53"),  # s_pl22.c:86,1806,1826
        ):
            with self.subTest(move_id=move_id):
                self.assertEqual(self.rows[cid][move_id].computed["rec"], rec)

    def test_the_mark_started_timers_are_within_a_frame(self):
        # Quake LP measured rec 46, Reality rec 176 (the timer starts on an animation mark, s_pl29.c:782, s_pl36.c:932)
        # Reality: the shot's own init steps (`eff_step`), so it appears a tick sooner (start-up 16, measured 16). The
        # harness counts the shot's hit as one active tick, which the computed row (no hitbox of its own) keeps inside the
        # recovery: the computed 16 + 177 is the measured 16 + 1 + 176, so the recovery differs by that one tick.
        for cid, move_id, rec in ((0x29, "sp_quake:LP", 46), (0x36, "sp_reality:*", 176)):
            with self.subTest(move_id=move_id):
                self.assertLessEqual(abs(int(self.rows[cid][move_id].computed["rec"]) - rec), 1)

    def test_a_mark_started_timer_starts_on_the_pass_that_loads_the_marked_frame(self):
        # `pl_char_move` loads the frame with `ftype` 1 and the routine sets the timer in that same pass (s_pl36.c:926-932,
        # s_pl23.c:2122-2126, s_pl29.c:775-782), and the first count is the next pass: `from` is the sum of the `ctr` of the
        # frames before the marked one, not through it. Measured: Zenten 104 = 44 + 60, Quake LP 46, Reality 16 + 1 + 176 = 12 + 181.
        checked = 0
        for path in sorted((TOOLS / "move_editor" / "move_overrides").glob("char_*.json")):
            cid = int(path.stem.split("_")[1], 16)
            over = json.loads(path.read_text(encoding="utf-8"))
            for move_id, mv in (over.get("moves") or {}).items():
                for ver, v in ((mv.get("measure") or {}).items()):
                    bt = v.get("busy_timer") or {}
                    if not bt.get("state") or not bt.get("from"):
                        continue
                    g, a = (int(x) for x in bt["state"].split(":")[:2])
                    frames = fd.load_char_binary(REPO, cid, DISC).frames(g, a)
                    starts, t = [], 0
                    for f in frames:
                        if f.ftype:
                            starts.append(t)
                        t += f.ctr
                    with self.subTest(char=cid, move=move_id, version=ver):
                        self.assertIn(bt["from"], starts)
                    checked += 1
        self.assertGreaterEqual(checked, 7)

    def test_a_non_attack_hyper_that_calls_the_flash_carries_the_freeze(self):
        # the routines call `pl_hyper_start` / `pl_hyper_flash` (s_pl01.c:3804, s_pl04.c:1623, s_pl22.c:1115, s_pl31.c:1497)
        for cid, move_id in ((0x01, "sp_iron:*"), (0x04, "sp_cobras:*"), (0x22, "sp_dark:*"), (0x31, "sp_power:*")):
            with self.subTest(move_id=move_id):
                self.assertEqual(self.rows[cid][move_id].recipe["freeze"], gm.super_freeze_ticks(REPO))
                self.assertTrue(self.rows[cid][move_id].non_attack)
        # Silver Samurai's Bushin (hyper) never calls it (`bushin_init`, `bushin_move`, `bushin_end`, s_pl2f.c:1147-1190), so the
        # catalog does not mark it, and a row's freeze follows that mark (CommandGrabFreezeTests). Its command `com_bushin`
        # (s_pl2f.c:80) is read by no check routine, so it has no page row since 3409ff4 (UnreadCommandRowTests)
        bushin = {m.key: m for m in mc.build_catalog(REPO, 0x2F).moves}["sp_bushin"]
        self.assertEqual(bushin.kind, "Hyper")
        self.assertFalse(bushin.super_freeze)
        self.assertNotIn("sp_bushin:*", self.rows[0x2F])

    def test_the_super_freeze_is_read_from_the_source(self):
        self.assertEqual(gm.super_freeze_ticks(REPO), 45)  # `timer0 = 44` in hyper_ef_nml_init (hyper_ef.c:71), plus its first pass
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "src").mkdir()
            (Path(tmp) / "src" / "hyper_ef.c").write_text("static void hyper_ef_nml_init( PLAYER_WORK *ew )\n{\n\tew->timer0 = 9 ;\n}\n", encoding="utf-8")
            self.assertEqual(gm.super_freeze_ticks(Path(tmp)), 10)
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "src").mkdir()
            (Path(tmp) / "src" / "hyper_ef.c").write_text("void other( void ){}\n", encoding="utf-8")
            with self.assertRaises(ValueError):
                gm.super_freeze_ticks(Path(tmp))

    def test_the_catalog_marks_the_moves_that_call_the_flash(self):
        by_key = {m.key: m for m in mc.build_catalog(REPO, 0x01).moves}
        self.assertTrue(by_key["sp_iron"].super_freeze)
        self.assertFalse(by_key["sp_lariat"].super_freeze)

    def test_the_override_files_carry_a_valid_timer_with_a_source_that_exists(self):
        checked = {"busy_timer": 0, "loops": 0}
        validate = {"busy_timer": gm.validate_busy_timer, "loops": gm.validate_loops}
        for path in (REPO / "tools/move_editor/move_overrides").glob("char_*.json"):
            for key, mv in (json.loads(path.read_text(encoding="utf-8")).get("moves") or {}).items():
                for ver, ov in (mv.get("measure") or {}).items():
                    for field in ("busy_timer", "loops"):
                        entry = ov.get(field) if isinstance(ov, dict) else None
                        if entry is None:
                            continue
                        checked[field] += 1
                        with self.subTest(file=path.name, move=key, version=ver, field=field):
                            validate[field](entry, path.name)
                            # `s_plXX.c:1,2,3; hyper_ef.c:4`: every cited line lies inside its file
                            for part in entry["source"].split(";"):
                                name, _, lines = part.strip().partition(":")
                                text = (REPO / "src" / name).read_text(encoding="utf-8", errors="replace").splitlines()
                                for n in lines.split(","):
                                    n = re.sub(r"\s*\(.*$", "", n)  # a note after the last number: `1433 (timer0 = 1)`
                                    self.assertTrue(1 <= int(n) <= len(text), f"{part}: line {n} is outside {name}")
        self.assertGreater(checked["busy_timer"], 0)
        self.assertGreater(checked["loops"], 0)  # Akuma's Tatsumaki


class BusyTimerCallSiteTests(unittest.TestCase):
    """`busy_timer` and the super freeze through `fill_timing`, `force_non_attack` and `refill` (made-up data, no disc)."""

    SRC = "s_pl00.c:1"

    def make_data(self):
        return fd.PlDatCharData(
            char_id=0, source="binary", spr_prm=[], char_tbl=[], group_tables={},
            anims={
                (21, 1): [frame(5), frame(3, box=1), frame(2)],  # an attack: start-up 6, 3 active, 2 recovery, 10 ticks
                (21, 2): [frame(7)],                             # no hitbox, 7 ticks
                (21, 3): [frame(5), frame(3, box=1)],            # an attack that ends on an active frame
                (22, 1): [frame(10)],                            # no hitbox, 10 ticks
                (22, 2): [frame(7)],                             # no hitbox, 7 ticks
            },
            frame_boxes=boxes([1]), hit_data=[HitData(damage=10)],
        )

    def fill(self, states, atck_no=None, bt=None, freeze=0):
        row = gm.Row("SPEC", "Test", "236P")
        gm.fill_timing(row, self.make_data(), [(g, a, False) for g, a in states], atck_no, False, {}, [], busy_timer=bt, freeze=freeze)
        return row

    def bt(self, **kw):
        return dict({"ticks": 20, "source": self.SRC}, **kw)

    def test_a_hitbox_without_a_hit_row_counts_its_then_states_once(self):
        # the move has a hitbox but no hit row, so it is timed as a move with no hitbox: every state added up (10 + 7 ticks),
        # and `then` (21:2, already in that sum) adds nothing; the timer starts 4 ticks into the 10-tick state
        row = self.fill([(21, 1), (21, 2)], None, self.bt(state="21:1", then=["21:2"], **{"from": 4}))
        self.assertTrue(row.non_attack)
        self.assertEqual(row.rec, str(10 + 7 + (20 - 6)))

    def test_a_timer_that_ends_in_the_recovery_shortens_it(self):
        base = self.fill([(21, 1)], 0)
        self.assertEqual((base.st, base.act, base.rec), ("6", "3", "2"))
        row = self.fill([(21, 1)], 0, self.bt(ticks=9, state="21:1", **{"from": 0}))  # ends 1 tick early
        self.assertEqual(row.rec, "1")

    def test_a_timer_that_ends_inside_the_active_frames_leaves_no_negative_recovery(self):
        row = self.fill([(21, 1)], 0, self.bt(ticks=3, state="21:1", **{"from": 0}))  # 7 ticks early: more than the recovery
        self.assertEqual(row.rec, "0")
        self.assertEqual(row.adv_dash, ())
        self.assertFalse([n for n in row.notes if "later state" in n], "the timer ended the move: no later state continues it")
        self.assertEqual(row.blk, self.fill([(21, 1)], 0, self.bt(ticks=3, state="21:1", **{"from": 0})).blk)
        self.assertNotEqual(row.blk, "-")  # an advantage was computed from the clamped recovery

    def test_an_animation_that_ends_on_an_active_frame_still_continues_in_a_later_state(self):
        row = self.fill([(21, 3)], 0)
        self.assertEqual(row.rec, "-")
        self.assertEqual(row.adv_dash, ("rec",))
        self.assertTrue([n for n in row.notes if "later state" in n])

    def test_the_freeze_is_added_to_a_move_with_no_hitbox(self):
        self.assertEqual(self.fill([(22, 1), (22, 2)]).rec, "17")
        self.assertEqual(self.fill([(22, 1), (22, 2)], freeze=45).rec, "62")
        self.assertEqual(self.fill([(22, 1), (22, 2)], bt=self.bt(ticks=5), freeze=45).rec, "67")

    def test_the_freeze_is_not_added_to_an_attack(self):
        # an attacking hyper's recovery starts after the freeze
        self.assertEqual(self.fill([(21, 1)], 0, freeze=45).rec, self.fill([(21, 1)], 0).rec)

    def test_force_non_attack_of_one_animation_adds_the_timer_and_the_freeze_once(self):
        data = self.make_data()
        for states, atck in (([(22, 1)], None), ([(21, 1)], 0)):  # the no-hitbox path and the attack path both end the same way
            with self.subTest(states=states):
                bt = self.bt(ticks=5)
                row = self.fill(states, atck, bt, freeze=45)
                gm.force_non_attack(row, data, bt, 45)
                self.assertEqual(row.rec, str(10 + 5 + 45))
                self.assertTrue(row.non_attack)

    def test_force_non_attack_of_several_states_lists_no_recovery_in_place_of_the_busy_time(self):
        data = self.make_data()
        states = [(21, 1), (21, 2)]  # two animations of the fighter: which of them play depends on the version
        plain = self.fill(states, 0)
        gm.force_non_attack(plain, data)
        self.assertEqual(plain.rec, "-")  # no timer: the attack path's recovery (2) is not the busy time either
        row = self.fill(states, 0, self.bt(ticks=5))
        self.assertEqual(row.rec, "7")  # recovery 2 + the timer's 5, said by the attack path
        gm.force_non_attack(row, data, self.bt(ticks=5))
        self.assertEqual(row.rec, "-")

    def test_refill_replays_the_timer_and_the_freeze(self):
        data = self.make_data()
        states = [(22, 1), (22, 2)]
        bt = self.bt(ticks=5)
        row = self.fill(states, None, bt, freeze=45)
        row.recipe = {"kind": "spec", "air": False, "extra": [], "busy_timer": bt, "freeze": 45}
        again = gm.refill(row, data, {}, [])
        self.assertEqual((again.rec, again.non_attack), (row.rec, True))
        self.assertEqual(again.rec, "67")
        # an override that makes a one-animation move non-attack goes through `force_non_attack` with the same numbers
        one = self.fill([(21, 1)], 0, bt, freeze=45)
        one.recipe = {"kind": "spec", "air": False, "extra": [], "busy_timer": bt, "freeze": 45, "non_attack_ov": True}
        self.assertEqual(gm.refill(one, data, {}, []).rec, "60")

    def test_a_malformed_timer_names_the_file_and_the_move(self):
        good = {"ticks": 21, "state": "21:9", "from": 13, "then": ["21:3"], "source": self.SRC}
        gm.validate_busy_timer(good, "char_36.json")
        for name, bad in (
            ("state as a number", dict(good, state=21)),
            ("state without a colon", dict(good, state="21")),
            ("then as a string", dict(good, then="21:3")),
            ("a then entry that is not a state", dict(good, then=["21:3", 4])),
            ("from as null", dict(good, **{"from": None})),
            ("a negative from", dict(good, **{"from": -2})),
            ("from without a state", {"ticks": 21, "from": 3, "source": self.SRC}),
            ("ticks as text", dict(good, ticks="21")),
            ("ticks as a flag", dict(good, ticks=True)),
            ("no ticks", {"source": self.SRC}),
            ("a negative ticks", dict(good, ticks=-1)),
            ("an unknown field", dict(good, tick=21)),
            ("no source", {"ticks": 21}),
            ("an empty source", dict(good, source=" ")),
            ("not an object", [21]),
        ):
            with self.subTest(name):
                over = {"moves": {"sp_reality": {"measure": {"*": {"busy_timer": bad}}}}}
                with self.assertRaises(ValueError) as cm:
                    gm.validate_busy_timers(over, 0x36)
                self.assertIn("char_36.json", str(cm.exception))
                self.assertIn("sp_reality", str(cm.exception))
        gm.validate_busy_timers({"moves": {"sp_reality": {"measure": {"*": {"busy_timer": good}}}}}, 0x36)

    @need_disc
    def test_build_page_stops_on_a_malformed_timer(self):
        over = mc.load_overrides(0x36)
        over["moves"]["sp_reality"]["measure"]["*"]["busy_timer"]["from"] = None
        data0 = fd.load_char_binary(REPO, 0, DISC)
        with self.assertRaises(ValueError) as cm:
            gm.build_page(REPO, 0x36, DISC, bounce_rules=gm.c_data.parse_bounce_rules(REPO), ref_damage=fd.damage_durations(data0), overrides=over)
        self.assertIn("char_36.json", str(cm.exception))
        self.assertIn("sp_reality", str(cm.exception))


class LoopsTests(unittest.TestCase):
    """The override field `loops`: a spin the code plays a counted number of times (Akuma's Tatsumaki, `s_pl1e.c:1421,1431-1433`)."""

    SRC = "s_pl1e.c:1421"

    def make_data(self):
        return fd.PlDatCharData(
            char_id=0, source="binary", spr_prm=[], char_tbl=[], group_tables={},
            anims={
                (21, 1): [frame(2), frame(2, box=1), frame(3), frame(3)],  # the rise: start-up 3, active 3-4, 10 ticks
                (21, 2): [frame(2, box=1), frame(3), frame(4)],            # the spin: 9 ticks, 2 of them active, the first two
                (21, 3): [frame(12)],                                      # the end of the move: 12 ticks
                (22, 1): [frame(10)],                                      # no hitbox
            },
            frame_boxes=boxes([1]), hit_data=[HitData(damage=10)],
        )

    def lp(self, **kw):
        return dict({"state": "21:2", "count": 2, "enter": 9, "then": "21:3", "source": self.SRC}, **kw)

    def fill(self, loops, states=((21, 1), (21, 2), (21, 3)), atck_no=0):
        row = gm.Row("SPEC", "Test", "214K")
        gm.fill_timing(row, self.make_data(), [(g, a, False) for g, a in states], atck_no, False, {}, [], loops=loops)
        return row

    def test_without_loops_the_primary_state_alone_is_timed(self):
        row = self.fill(None)
        self.assertEqual((row.st, row.act, row.rec), ("3", "2", "6"))

    def test_the_spin_is_played_count_times(self):
        row = self.fill(self.lp())
        # active ticks 3-4, then the passes start on tick 10 and 19; the last active tick is the 2nd of the last pass (tick 20)
        self.assertEqual((row.st, row.act), ("3", "18(6)"))
        self.assertEqual(row.rec, str(9 - 2 + 12))  # the rest of the last pass and the end state
        four = self.fill(self.lp(count=4))
        self.assertEqual((four.st, four.act, four.rec), ("3", "36(10)", "19"))

    def test_a_loop_of_one_pass_and_no_then(self):
        row = self.fill({k: v for k, v in self.lp(count=1).items() if k != "then"})
        self.assertEqual((row.act, row.rec), ("9(4)", "7"))

    def test_a_state_that_is_not_part_of_the_move_changes_nothing(self):
        self.assertEqual(self.fill(self.lp(state="22:1")).values(), self.fill(None).values())
        self.assertEqual(self.fill(self.lp(state="21:9")).values(), self.fill(None).values())

    def test_a_then_that_is_not_part_of_the_move_adds_nothing(self):
        # 22:1 is an animation of the character, but not one of the move's states: a wrong reference is ignored, like a wrong `state`
        no_then = {k: v for k, v in self.lp().items() if k != "then"}
        self.assertEqual(self.fill(self.lp(then="22:1")).values(), self.fill(no_then).values())
        self.assertEqual(self.fill(self.lp(then="21:9")).values(), self.fill(no_then).values())
        self.assertNotEqual(self.fill(self.lp()).values(), self.fill(no_then).values())  # the right one does count

    def test_a_move_with_no_hitbox_ignores_loops(self):
        row = self.fill(self.lp(), states=[(22, 1)], atck_no=None)
        self.assertTrue(row.non_attack)
        self.assertEqual(row.rec, "10")

    def test_refill_replays_the_loops(self):
        row = self.fill(self.lp())
        row.recipe = {"kind": "spec", "air": False, "extra": [], "loops": self.lp()}
        again = gm.refill(row, self.make_data(), {}, [])
        self.assertEqual(again.values(), row.values())

    def test_a_malformed_loop_names_the_file_and_the_move(self):
        gm.validate_loops(self.lp(), "char_1e.json")
        for name, bad in (
            ("no state", {k: v for k, v in self.lp().items() if k != "state"}),
            ("state without a colon", self.lp(state="21")),
            ("count of zero", self.lp(count=0)),
            ("count as text", self.lp(count="2")),
            ("a negative enter", self.lp(enter=-1)),
            ("then as a list", self.lp(then=["21:3"])),
            ("an unknown field", self.lp(times=2)),
            ("no source", {k: v for k, v in self.lp().items() if k != "source"}),
            ("not an object", [2]),
        ):
            with self.subTest(name):
                over = {"moves": {"sp_tatsumaki": {"measure": {"LK": {"loops": bad}}}}}
                with self.assertRaises(ValueError) as cm:
                    gm.validate_busy_timers(over, 0x1E)
                self.assertIn("char_1e.json", str(cm.exception))
                self.assertIn("sp_tatsumaki", str(cm.exception))

    @need_disc
    def test_akumas_tatsumaki_matches_the_measured_active_and_recovery(self):
        data0 = fd.load_char_binary(REPO, 0, DISC)
        page = gm.build_page(REPO, 0x1E, DISC, bounce_rules=gm.c_data.parse_bounce_rules(REPO), ref_damage=fd.damage_durations(data0))
        rows = {r.move_id: r for r in page.rows}
        measured = {"sp_tatsumaki:LK": ("3", "18(6)", 20), "sp_tatsumaki:HK": ("3", "36(10)", 20)}  # st, act, rec of the in-game runs
        for move_id, (st, act, rec) in measured.items():
            with self.subTest(move_id=move_id):
                row = rows[move_id]
                self.assertEqual((row.st, row.act), (st, act))
                self.assertLessEqual(abs(int(row.rec) - rec), 1)


@need_disc
class HitRowFromTablesOrAnimationTests(unittest.TestCase):
    """These moves hit, but the code that gives them their hit row isn't a constant: Dan's Danku takes it from the animation's
    mark (`s_pl23.c:1528-1534` `atck_no = cg_flag1`), Thanos's Titan Crush (`s_pl36.c:817`) and Mega Man's upper (`s_pl1c.c:2212`,
    `:2325`) from a table indexed by the power level. The generator reads both, so it computes them as attacks without the
    override's `attack` flag, which stays as the fallback (the pages here are built with the flag taken out)."""

    @classmethod
    def setUpClass(cls):
        data0 = fd.load_char_binary(REPO, 0, DISC)
        ref_damage = fd.damage_durations(data0)
        bounce = gm.c_data.parse_bounce_rules(REPO)
        cls.rows = {}
        cls.rows_with_flag = {}
        for cid in (0x23, 0x36, 0x1C):
            ov = mc.load_overrides(cid)
            bare = json.loads(json.dumps(ov))
            for mv in bare.get("moves", {}).values():
                for m in (mv.get("measure") or {}).values():
                    m.pop("attack", None)
            page = gm.build_page(REPO, cid, DISC, bounce_rules=bounce, ref_damage=ref_damage, overrides=bare)
            cls.rows[cid] = {r.move_id: r for r in page.rows}
            page = gm.build_page(REPO, cid, DISC, bounce_rules=bounce, ref_damage=ref_damage)
            cls.rows_with_flag[cid] = {r.move_id: r for r in page.rows}

    MOVES = (
        (0x23, "sp_danku:LK"), (0x23, "sp_danku:HK"), (0x23, "sp_jdanku:LK"), (0x23, "sp_jdanku:HK"),
        (0x36, "sp_titan:LP"), (0x36, "sp_titan:HP"), (0x1C, "sp_upper:LP"), (0x1C, "sp_upper:HP"),
    )

    def test_they_are_computed_as_attacks(self):
        for cid, move_id in self.MOVES:
            with self.subTest(move_id=move_id):
                row = self.rows[cid][move_id]
                self.assertFalse(row.non_attack)
                self.assertEqual(row.src, "C")
                self.assertIsNotNone(row.atck_no)
                self.assertNotEqual(row.st, "-")
                self.assertEqual(row.guard, "auto")
                self.assertNotIn("non_attack", row.setup.split(","))

    def test_the_hit_rows_are_the_tables_and_the_last_mark(self):
        want = {
            (0x36, "sp_titan:LP"): 48, (0x36, "sp_titan:HP"): 49,  # `titan_atck` { 48, 49, ..} by atck_level
            (0x1C, "sp_upper:LP"): 52, (0x1C, "sp_upper:HP"): 56,
            (0x23, "sp_danku:LK"): 57, (0x23, "sp_danku:HK"): 62,  # the last flag1 of the animation
            (0x23, "sp_jdanku:LK"): 57, (0x23, "sp_jdanku:HK"): 86,
        }
        for (cid, move_id), atck in want.items():
            with self.subTest(move_id=move_id):
                self.assertEqual(self.rows[cid][move_id].atck_no, atck)

    def test_the_flag_is_a_no_op_when_the_row_is_computed(self):
        for cid, move_id in self.MOVES:
            with self.subTest(move_id=move_id):
                a, b = self.rows[cid][move_id], self.rows_with_flag[cid][move_id]
                self.assertEqual((a.st, a.act, a.rec, a.hit, a.blk, a.atck_no), (b.st, b.act, b.rec, b.hit, b.blk, b.atck_no))

    def test_the_catalog_flags_the_move_that_takes_its_row_from_the_mark(self):
        danku = {m.key: m for m in mc.build_catalog(REPO, 0x23).moves}
        self.assertTrue(danku["sp_danku"].hit_from_mark)
        self.assertTrue(danku["sp_jdanku"].hit_from_mark)
        self.assertFalse(danku["sp_zenten"].hit_from_mark)
        titan = {m.key: m for m in mc.build_catalog(REPO, 0x36).moves}
        self.assertFalse(titan["sp_titan"].hit_from_mark)
        self.assertEqual(titan["sp_titan"].primary_hit("LP"), 48)

    def test_the_override_files_load_and_save_unchanged(self):
        for cid in (0x23, 0x36, 0x1C):
            with self.subTest(cid=cid):
                path = mc.override_path(cid)
                self.assertEqual(path.read_text(encoding="utf-8"), mc.dump_overrides(mc.load_overrides(cid)))


class MarkHitRowTests(unittest.TestCase):
    """`mark_hit_row`: the last non-zero `flag1` of a move's fighter states."""

    class _Data:
        def __init__(self, frames):
            self._frames = frames

        def frames(self, g, a):
            return self._frames.get((g, a))

    @staticmethod
    def _frame(flag1):
        return mock.Mock(flag1=flag1)

    def test_the_last_mark_wins_and_effects_are_skipped(self):
        data = self._Data({(21, 1): [self._frame(0), self._frame(60), self._frame(0), self._frame(61)],
                           (21, 2): [self._frame(0), self._frame(62)], (22, 1): [self._frame(99)]})
        self.assertEqual(gm.mark_hit_row(data, [(21, 1, False)]), 61)
        self.assertEqual(gm.mark_hit_row(data, [(21, 1, False), (21, 2, False)]), 62)
        self.assertEqual(gm.mark_hit_row(data, [(21, 1, False), (22, 1, True)]), 61)

    def test_no_mark_means_no_row(self):
        data = self._Data({(21, 1): [self._frame(0)]})
        self.assertIsNone(gm.mark_hit_row(data, [(21, 1, False)]))
        self.assertIsNone(gm.mark_hit_row(data, [(21, 9, False)]))  # an animation that is not there
        self.assertIsNone(gm.mark_hit_row(data, []))

    def test_a_move_with_a_constant_row_keeps_it(self):
        m = mock.Mock(hit_from_mark=True)
        m.primary_hit.return_value = 7
        self.assertEqual(gm.move_hit_row(m, "LK", self._Data({}), []), 7)
        m.primary_hit.return_value = None
        data = self._Data({(1, 1): [self._frame(5)]})
        self.assertEqual(gm.move_hit_row(m, "LK", data, [(1, 1, False)]), 5)
        m.hit_from_mark = False
        self.assertIsNone(gm.move_hit_row(m, "LK", data, [(1, 1, False)]))


class GuardedTableReadTests(unittest.TestCase):
    """A hit row read out of a table (`atck_no = slash_atck[atck_level]`) is read only where the code reaches it for the move:
    under the `if( pl_sp_type == ... )` guards that hold for the move's `pl_sp_type`, with the `atck_level` its command check
    enters with (`s_pl28.c:1335-1347` Gambit's Cajun Slash, `s_pl30.c:155-159` Omega Red's coil)."""

    DEFS = {"SLASH": 3, "SLASH2": 8, "OTHER": 5}
    TABLE = {"tbl": ["53", "54", "58"]}  # the tables hold C expressions, as `parse_int_tables` returns them

    def hits(self, body, sp_type=3, level_map=None, tables=None, versions=((0, 0), (1, 0))):
        fns = csrc.parse_functions(csrc.strip_comments("static void f( PLAYER_WORK *pl_w )\n{\n" + body + "\n}\n"))
        walker = csrc.FunctionWalker(self.DEFS, list(versions), atck_tables=self.TABLE if tables is None else tables, sp_type=sp_type, level_map=level_map)
        out = {}
        for ev in walker.walk(fns["f"]):
            if ev.kind == "atck":
                out.setdefault(ev.ver, []).append(ev.value)
        return out

    GAMBIT = (
        "if( pl_w->pl_sp_type == SLASH2 ){\n"
        "\tpl_w->atck_no = tbl[2] ;\n"
        "} else {\n"
        "\tpl_w->atck_no = tbl[pl_w->atck_level] ;\n"
        "}\n"
    )

    def test_the_branch_of_the_moves_type_is_read(self):
        # Cajun Slash and the Beta assist (type SLASH): row 53 for the light version, 54 for the heavy one; never the two-button 58
        self.assertEqual(self.hits(self.GAMBIT, sp_type=3), {(0, 0): [53], (1, 0): [54]})
        self.assertEqual(self.hits(self.GAMBIT, sp_type=8), {(0, 0): [58], (1, 0): [58]})

    def test_a_guard_that_cannot_be_decided_reads_no_table(self):
        self.assertEqual(self.hits(self.GAMBIT, sp_type=None), {})
        self.assertEqual(self.hits(self.GAMBIT.replace("SLASH2", "NOT_DEFINED"), sp_type=3), {})

    def test_else_if_chains_and_one_line_ifs(self):
        chain = (
            "if( pl_w->pl_sp_type == OTHER ){\n\tpl_w->atck_no = tbl[0] ;\n"
            "} else if( pl_w->pl_sp_type == SLASH2 ){\n\tpl_w->atck_no = tbl[2] ;\n"
            "} else {\n\tpl_w->atck_no = tbl[1] ;\n}\n"
        )
        self.assertEqual(self.hits(chain, sp_type=5), {(0, 0): [53], (1, 0): [53]})
        self.assertEqual(self.hits(chain, sp_type=8), {(0, 0): [58], (1, 0): [58]})
        self.assertEqual(self.hits(chain, sp_type=3), {(0, 0): [54], (1, 0): [54]})
        inline = "if( pl_w->pl_sp_type == SLASH2 ) pl_w->atck_no = tbl[2] ; else pl_w->atck_no = tbl[0] ;\n"
        self.assertEqual(self.hits(inline, sp_type=8), {(0, 0): [58], (1, 0): [58]})
        self.assertEqual(self.hits(inline, sp_type=3), {(0, 0): [53], (1, 0): [53]})

    def test_a_statement_after_a_closed_block_is_not_under_its_guard(self):
        body = "if( pl_w->pl_sp_type == SLASH2 ){\n\tpl_w->hit_stop = 1 ;\n}\npl_w->atck_no = tbl[1] ;\n"
        self.assertEqual(self.hits(body, sp_type=3), {(0, 0): [54], (1, 0): [54]})

    def test_a_guard_that_is_not_about_the_type_is_left_to_the_walk(self):
        # `team_type` is unknown here and the walk reads both branches, as it always did
        body = "if( pl_w->team_type == 3 ){\n\tpl_w->atck_no = tbl[2] ;\n} else {\n\tpl_w->atck_no = tbl[0] ;\n}\n"
        self.assertEqual(self.hits(body, sp_type=None), {(0, 0): [58, 53], (1, 0): [58, 53]})

    def test_the_command_checks_level_indexes_the_table(self):
        body = "pl_w->atck_no = tbl[pl_w->atck_level] ;\n"
        self.assertEqual(self.hits(body), {(0, 0): [53], (1, 0): [54]})
        # coil_ck: a light punch enters with 2, a heavy one with 1
        self.assertEqual(self.hits(body, level_map={(0, 0): 2, (1, 0): 1}), {(0, 0): [58], (1, 0): [54]})

    def test_enclosing_guards(self):
        fns = csrc.parse_functions(csrc.strip_comments(
            "static void f( PLAYER_WORK *pl_w )\n{\n"
            "if( a == 1 ){\n"     # line 4
            "\tx = 1 ;\n"         # 5
            "} else if( b ){\n"   # 6
            "\tx = 2 ;\n"         # 7
            "} else {\n"          # 8
            "\tx = 3 ;\n"         # 9
            "}\n"                 # 10
            "x = 4 ;\n"           # 11
            "}\n"
        ))
        fn = fns["f"]
        self.assertEqual([csrc.enclosing_guards(fn, n) for n in (5, 7, 9, 11)], [
            [("a == 1", True)],
            [("a == 1", False), ("b", True)],
            [("a == 1", False), ("b", False)],
            [],
        ])


class CommandCheckLevelTests(unittest.TestCase):
    """`_ck_level_map`: the `atck_level` a command check enters its move with (Omega Red's `coil_ck`, `jcoil_ck`)."""

    DEFS = types.SimpleNamespace(values={})

    def level_map(self, text):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "s_pl99.c"
            path.write_text(text, encoding="utf-8")
            src = mc._load_src(path)
            return mc._ck_level_map(src, self.DEFS, "x_ck")

    def test_omega_reds_coil_checks_turn_the_button_into_the_tables_index(self):
        data = {}
        for cid in (0x30,):
            src = mc._load_src(REPO / "src" / f"s_pl{cid:02x}.c")
            defs = mc._parse_defs(REPO, cid)
            for name in ("coil_ck", "coil2_ck", "jcoil_ck", "jcoil2_ck"):
                data[name] = mc._ck_level_map(src, defs, name)
        self.assertEqual({k: v for k, v in data["coil_ck"].items() if k[1] == 0}, {(0, 0): 2, (1, 0): 1})  # s_pl30.c:155-157
        self.assertEqual({k: v for k, v in data["jcoil_ck"].items() if k[1] == 0}, {(0, 0): 2, (1, 0): 3})  # s_pl30.c:196-198
        self.assertEqual({k: v for k, v in data["coil2_ck"].items() if k[1] == 0}, {(0, 0): 0, (1, 0): 0})  # s_pl30.c:176

    def test_a_check_that_never_sets_the_level_is_the_identity(self):
        self.assertEqual(self.level_map("static int x_ck( PLAYER_WORK *pl_w )\n{\n\tpl_w->pl_sp_type = 3 ;\n\treturn 1 ;\n}\n"), {})

    def test_a_level_that_cannot_be_read_gives_none(self):
        unknown = "static int x_ck( PLAYER_WORK *pl_w )\n{\n\tpl_w->atck_level = pl_w->something ;\n\treturn 1 ;\n}\n"
        self.assertIsNone(self.level_map(unknown))
        two = "static int x_ck( PLAYER_WORK *pl_w )\n{\n\tif( pl_w->flag ) pl_w->atck_level = 1 ;\n\telse pl_w->atck_level = 3 ;\n\treturn 1 ;\n}\n"
        self.assertIsNone(self.level_map(two))
        helper = "static void h( PLAYER_WORK *pl_w )\n{\n\tpl_w->atck_level = 2 ;\n}\nstatic int x_ck( PLAYER_WORK *pl_w )\n{\n\th( pl_w ) ;\n\treturn 1 ;\n}\n"
        self.assertIsNone(self.level_map(helper))

    def test_a_ternary_and_a_local_both_read(self):
        text = "static int x_ck( PLAYER_WORK *pl_w )\n{\n\tpl_w->atck_level = pl_w->atck_level ? 3 : 2 ;\n\treturn 1 ;\n}\n"
        self.assertEqual(self.level_map(text)[(1, 0)], 3)
        self.assertEqual(self.level_map(text)[(0, 0)], 2)


class CatalogHitRowsTests(unittest.TestCase):
    """The hit rows the catalog reads from tables, checked against the code: Gambit's Cajun Slash, Omega Red's coils."""

    def test_cajun_slash_and_its_assist_use_the_one_button_rows(self):
        # s_pl28.c:1323 slash_atck { 53, 54, 58 }: 58 is the two-button form (`pl_sp_type == pl28_sp_slash2`, :1335)
        slash = {m.key: m for m in mc.build_catalog(REPO, 0x28).moves}["sp_slash"]
        self.assertEqual((slash.primary_hit("LP"), slash.primary_hit("HP")), (53, 54))
        self.assertNotIn(58, [h.atck_no for h in slash.hits])

    def test_the_coils_use_the_level_their_command_check_sets(self):
        moves = {m.key: m for m in mc.build_catalog(REPO, 0x30).moves}
        # coil_atck_tbl { 0x33, 0x34, 0x35 }: a light punch enters with 2, a heavy one with 1 (s_pl30.c:155-159)
        self.assertEqual((moves["sp_coil"].primary_hit("LP"), moves["sp_coil"].primary_hit("HP")), (0x35, 0x34))
        # jcoil_atck_tbl { 0x33 .. 0x37 }: LK 2, HK 3 (s_pl30.c:196-198)
        self.assertEqual((moves["sp_jcoil"].primary_hit("LK"), moves["sp_jcoil"].primary_hit("HK")), (0x35, 0x36))

    def test_a_command_check_that_cannot_be_read_leaves_the_table_unread(self):
        with mock.patch.object(mc, "_ck_level_map", return_value=None):
            moves = {m.key: m for m in mc.build_catalog(REPO, 0x30).moves}
        self.assertIsNone(moves["sp_coil"].primary_hit("LP"))
        self.assertIsNone(moves["sp_jcoil"].primary_hit("LK"))

    @need_disc
    def test_the_beta_assist_reads_the_light_slash(self):
        data0 = fd.load_char_binary(REPO, 0, DISC)
        page = gm.build_page(REPO, 0x28, DISC, bounce_rules=gm.c_data.parse_bounce_rules(REPO), ref_damage=fd.damage_durations(data0))
        beta = next(a for a in page.assists if "Cajun Slash" in a.name)
        self.assertIn("Dmg:18", beta.props)  # the light slash's row 53, not the two-button form's 58 (Dmg 4)

    def test_an_assist_that_sets_the_level_itself_picks_the_version_that_runs_with_it(self):
        # `pl30_sp_assist` enters sp_coil with atck_level 2 (s_pl30.c:2455), which is what a light punch enters with
        coil = {m.key: m for m in mc.build_catalog(REPO, 0x30).moves}["sp_coil"]
        self.assertEqual(gm._assist_version(coil, 2), "LP")
        self.assertEqual(gm._assist_version(coil, 1), "HP")
        slash = {m.key: m for m in mc.build_catalog(REPO, 0x28).moves}["sp_slash"]  # no remap: the old rule
        self.assertEqual((gm._assist_version(slash, 0), gm._assist_version(slash, 1)), ("LP", "HP"))


class CommandGrabFreezeTests(unittest.TestCase):
    """A command grab (`pl_catch_ck`, `Char_Catch` states) is timed by its dash and catch animations: no super freeze is added."""

    def test_the_catalog_does_not_mark_the_grabs(self):
        for cid, key in ((0x22, "sp_shungoku"), (0x0A, "sp_shungoku"), (0x1E, "sp_shungoku"), (0x25, "sp_strike")):
            with self.subTest(cid=cid, key=key):
                moves = {m.key: m for m in mc.build_catalog(REPO, cid).moves}
                self.assertFalse(moves[key].super_freeze)
        # a hyper that only flashes still carries it
        self.assertTrue({m.key: m for m in mc.build_catalog(REPO, 0x22).moves}["sp_dark"].super_freeze)

    @need_disc
    def test_sakuras_and_rogues_grabs_keep_the_sum_of_their_animations(self):
        data0 = fd.load_char_binary(REPO, 0, DISC)
        ref_damage, bounce = fd.damage_durations(data0), gm.c_data.parse_bounce_rules(REPO)
        for cid, rec in ((0x22, "104"), (0x0A, "79")):  # 22:18 + 15:6 + 15:7, and 22:5 + 15:9 + 15:10 (Rogue copies Akuma's)
            with self.subTest(cid=cid):
                page = gm.build_page(REPO, cid, DISC, bounce_rules=bounce, ref_damage=ref_damage)
                row = next(r for r in page.rows if r.move_id == "sp_shungoku:*")
                self.assertEqual(row.recipe["freeze"], 0)
                self.assertEqual(row.computed["rec"], rec)


@need_disc
class GroundOrAirRowTests(unittest.TestCase):
    """The row of a move that starts on the ground or in the air is timed with the animation of its command's stance: Spider-Man's
    Web Ball is `236+P` on the ground, so it plays `atck_level + 7` (`src/s_pl0c.c:1499-1506`), not the air's `atck_level + 9`."""

    @classmethod
    def setUpClass(cls):
        data0 = fd.load_char_binary(REPO, 0, DISC)
        page = gm.build_page(REPO, 0x0C, DISC, bounce_rules=gm.c_data.parse_bounce_rules(REPO), ref_damage=fd.damage_durations(data0))
        cls.rows = {r.move_id: r for r in page.rows}

    def test_the_web_ball_uses_the_ground_animation(self):
        for move_id, want in (("sp_webball:LP", ("14", "31", "-14")), ("sp_webball:HP", ("29", "37", "-20"))):
            with self.subTest(move_id=move_id):
                c = self.rows[move_id].computed
                self.assertEqual((c["st"], c["rec"], c["blk"]), want)


class ForcedMultiStateRowTests(unittest.TestCase):
    """`force_non_attack` on a row that took the attack path with several states: its recovery is not the busy time."""

    def data(self):
        return fd.PlDatCharData(
            char_id=0, source="binary", spr_prm=[], char_tbl=[], group_tables={},
            anims={(21, 1): [frame(2), frame(2, box=1), frame(3)], (21, 2): [frame(9)]},
            frame_boxes=boxes([1]), hit_data=[HitData(damage=10)],
        )

    def forced(self, states, **kw):
        row = gm.Row("SPEC", "Test", "214K")
        data = self.data()
        gm.fill_timing(row, data, [(g, a, False) for g, a in states], 0, False, {}, [], **kw)
        was_attack = not row.non_attack
        gm.force_non_attack(row, data, kw.get("busy_timer"), kw.get("freeze", 0))
        return row, was_attack

    def test_several_states_on_the_attack_path_list_nothing(self):
        for kw in ({}, {"freeze": 45}, {"busy_timer": {"ticks": 10, "source": "x"}}):
            with self.subTest(**kw):
                row, was_attack = self.forced([(21, 1), (21, 2)], **kw)
                self.assertTrue(was_attack)
                self.assertEqual((row.rec, row.src, row.non_attack), ("-", "C", True))

    def test_one_animation_lists_its_length(self):
        row, _ = self.forced([(21, 2)], freeze=45)
        self.assertEqual(row.rec, str(9 + 45))


class InputNotationTests(unittest.TestCase):
    def test_special_versions(self):
        self.assertEqual(gm.input_for("236+P", "LP", False), ("236+LP", "236+LP"))
        self.assertEqual(gm.input_for("623+P", "HP", False), ("623+HP", "623+HP"))
        self.assertEqual(gm.input_for("214+HK", "HK", False)[1], "214+HK")

    def test_hyper_and_charge(self):
        self.assertEqual(gm.input_for("236+P", "*", True)[0], "236+PP")
        self.assertEqual(gm.setup_for("[4]6+P", False, False), "close,charge_back:50")
        self.assertEqual(gm.setup_for("[2]8+K", False, True), "close,charge_down:50,gauge:3")
        self.assertEqual(gm.setup_for("", True, False), "close,air:12")

    def test_any_button_rows_name_their_button(self):
        self.assertEqual(gm.input_for("421+any button", "LP", False), ("421+LP", "421+LP"))
        self.assertEqual(gm.input_for("623+any button", "HP", False)[0], "623+HP")
        self.assertEqual(gm.input_for("air 236+any button", "HK", False)[0], "air 236+HK")
        self.assertEqual(gm.input_for("421+any button", "*", False)[0], "421+any")  # the collapsed row keeps `any`


class AutoMergeTests(unittest.TestCase):
    """gen_movelists merges <out_root>/tools/movelist_measured/ on its own."""

    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.out = Path(d.name)
        (self.out / "tools" / "movelist_measured").mkdir(parents=True)
        self.measured = self.out / "tools" / "movelist_measured" / "char_00.txt"

    def rows(self):
        text = (self.out / "ports/port/dist/movelists/char_00.ml").read_text(encoding="utf-8")
        return {l.split("\t")[2]: l.split("\t") for l in text.splitlines() if l.startswith("MOVE")}

    def write(self, *lines):
        self.measured.write_text(gm.RES_MAGIC + "\n" + "\n".join(lines) + "\n", encoding="utf-8")

    def test_file_in_out_root_is_merged(self):
        self.write("RES\t00\tnorm_5mp\tOK\t7\t6\t6\t16\t-3\t-8\t")
        self.assertEqual(gm.main(["--chars", "00", "--out-root", str(self.out)]), 0)
        self.assertEqual(self.rows()["Stand MP"][9], "M")
        self.assertTrue((self.out / "docs/movelists/mismatches/char_00.json").exists())

    def test_no_measured_keeps_computed_values(self):
        self.write("RES\t00\tnorm_5mp\tOK\t7\t6\t6\t16\t-3\t-8\t")
        self.assertEqual(gm.main(["--chars", "00", "--out-root", str(self.out), "--no-measured"]), 0)
        self.assertEqual(self.rows()["Stand MP"][9], "C")
        self.assertFalse((self.out / "docs/movelists/mismatches").exists())

    def test_dash_keeps_the_computed_value(self):
        # hit and blk come back as "-" (no connect, no block): the computed numbers stay, the rest is measured
        self.write("RES\t00\tnorm_5mp\tOK\t7\t6\t6\t16\t-\t-\twhiffed")
        self.assertEqual(gm.main(["--chars", "00", "--out-root", str(self.out), "--no-measured"]), 0)
        computed = self.rows()["Stand MP"]
        self.assertEqual(gm.main(["--chars", "00", "--out-root", str(self.out)]), 0)
        merged = self.rows()["Stand MP"]
        self.assertEqual(merged[9], "M")
        self.assertEqual(merged[4], "7")
        self.assertEqual(merged[7:9], computed[7:9])

    def test_keep_st_keeps_the_computed_startup(self):
        self.write("RES	00	norm_5mp	OK	0	0	0	0	-3	-8	st_from_hit,keep_act,keep_rec,keep_st,chain")
        self.assertEqual(gm.main(["--chars", "00", "--out-root", str(self.out), "--no-measured"]), 0)
        computed = self.rows()["Stand MP"]
        self.assertEqual(gm.main(["--chars", "00", "--out-root", str(self.out)]), 0)
        merged = self.rows()["Stand MP"]
        self.assertEqual(merged[4:7], computed[4:7])  # st, act and rec stay computed


class CommandMoveExtractionTests(unittest.TestCase):
    """The command normals, extra throws and target combos read from `s_plXX.c`."""

    def cmds(self, char_id):
        return [c.command for c in fd.extract_command_normals(REPO, char_id)]

    def test_war_machine_air_normals(self):
        self.assertEqual(sorted(self.cmds(0x2E)), sorted(["j.8HP", "j.2HP", "j.2HK", "j.8HK"]))

    def test_akuma_forward_normals_and_throws(self):
        # j.8MK / j.8HK: Up + MK/HK are other animations (12:1, 12:2) than the plain jump kicks (20:4, 20:5)
        self.assertEqual(self.cmds(0x1E), ["6+HP", "6+HK", "j.8MK", "j.8HK"])
        throws = {t.command: t.kind for t in fd.extract_extra_throws(REPO, 0x1E)}
        self.assertIn("63214+HK", throws)
        self.assertIn("j.4/6+HP", throws)

    def test_hayato_back_normals_and_target_combos(self):
        cmds = self.cmds(0x12)
        self.assertIn("4+LP", cmds)
        self.assertIn("4+HP", cmds)
        combos = [c.notation for c in fd.extract_target_combos(REPO, 0x12)]
        self.assertEqual(len(combos), 5)
        self.assertEqual(
            sorted(combos),
            sorted(
                [
                    "4LP, LP, LP, LP",
                    "4LP, LP, LP, HK, LP, LP",
                    "4LP, LP, HP, HK, LP, LP",
                    "4HP, LP, HP, HP, HP",
                    "4HP, LP, HP, LK, HP",
                ]
            ),
        )

    def test_other_characters_have_no_target_combos(self):
        self.assertEqual(fd.extract_target_combos(REPO, 0x2E), [])
        self.assertEqual(fd.extract_target_combos(REPO, 0x00), [])

    def test_zangief_command_moves(self):
        cmds = self.cmds(0x01)
        self.assertIn("4+LP", cmds)
        self.assertIn("j.2HP", cmds)
        throws = {t.command for t in fd.extract_extra_throws(REPO, 0x01)}
        self.assertIn("3+HK", throws)

    def test_every_character_parses(self):
        for cid in range(0x3B):
            for c in fd.extract_command_normals(REPO, cid):
                self.assertTrue(c.command and c.name, (cid, c))


@need_disc
class CommandRowTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name)
        gm.main(["--out-root", str(cls.out)])
        cls.outs = gm.Outputs.under(cls.out)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def text(self, char_id):
        return next(self.outs.docs_dir.glob(f"char_{char_id:02x}_*.txt")).read_text(encoding="utf-8")

    def jobs(self):
        return gm.read_jobs(self.outs.jobs).splitlines()

    def test_rows_in_pages(self):
        self.assertIn("j.8HP", self.text(0x2E))
        self.assertIn("6+HK", self.text(0x1E))
        self.assertIn("LP, LP, 6, LK, HP", self.text(0x1E))
        hayato = self.text(0x12)
        for s in ("Byakkou Hou", "LP, HP, 4, LK, HK", "4+LP", "4+HP", "4HP, LP, HP, LK, HP"):
            self.assertIn(s, hayato)
        zangief = self.text(0x01)
        for s in ("4+LP", "j.2HP", "3+HK", "360+P"):
            self.assertIn(s, zangief)
        guile = self.text(0x02)
        self.assertIn("[4]6+LP", guile)
        self.assertIn("[2]8+LK", guile)

    def test_no_720_rotation_exists(self):
        for char_id in (0x01,):
            self.assertNotIn("720", self.text(char_id))

    def test_jobs_for_air_and_charge_moves(self):
        jobs = self.jobs()
        self.assertTrue(any(j.startswith("JOB\tcmd_j_8hp\tCMD\tj.8HP\t") and j.endswith("close,air:12") for j in jobs))
        self.assertTrue(any("\t[4]6+LP\t" in j and "charge_back" in j for j in jobs))
        self.assertTrue(any("\t[2]8+LK\t" in j and "charge_down" in j for j in jobs))

    def test_target_combos_and_unmeasurable_throws_are_skipped(self):
        for j in self.jobs():
            f = j.split("\t")
            if len(f) > 1 and (f[1].startswith("combo_") or f[1].startswith("throw_")):
                self.assertEqual(f[-1], "skip", j)

    def test_non_attack_specials_are_measured(self):
        jobs = self.jobs()
        for prefix in ("JOB	sp_warp:", "JOB	sp_ashura:"):
            rows = [j for j in jobs if j.startswith(prefix)]
            self.assertTrue(rows, prefix)
            for j in rows:
                self.assertTrue(j.endswith(",non_attack") and "	none	" in j, j)
        self.assertIn("Warp (Teleport)", self.text(0x05))


@unittest.skipUnless(HAVE_DISC, "needs the disc data")
class StarterPageTests(unittest.TestCase):
    """p5-4a: invulnerability and armour on every row, stance follow-ups, `pre:` jobs and the six curated starter pages."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name)
        gm.main(["--no-measured", "--out-root", str(cls.out)])
        cls.outs = gm.Outputs.under(cls.out)
        cls.jobs = gm.read_jobs(cls.outs.jobs).splitlines()
        cls.bison_jobs = cls.jobs[cls.jobs.index("CHAR	26	M. Bison") :]

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def ml(self, char_id):
        return (self.outs.ml_dir / f"char_{char_id:02x}.ml").read_text(encoding="utf-8").splitlines()

    def move(self, char_id, name):
        for line in self.ml(char_id):
            c = line.split("\t")
            if c[0] == "MOVE" and c[2] == name:
                return c
        self.fail(f"MOVE {name} not in char_{char_id:02x}.ml")

    def assist(self, char_id, slot):
        return next(l for l in self.ml(char_id) if l.startswith("ASSIST\t" + slot + "\t"))

    # --- invulnerability / armour -------------------------------------------------------------------
    def test_assist_invuln(self):
        self.assertIn("Invuln:1-14F", self.assist(0x00, "alpha"))
        self.assertIn("Invuln:1-7F", self.assist(0x06, "beta"))
        self.assertIn("Invuln:1-9F", self.assist(0x38, "beta"))
        self.assertIn("Invuln:1-3F", self.assist(0x08, "alpha"))

    def test_move_row_invuln(self):
        self.assertIn("Invuln:1-13F", self.move(0x00, "Shoryuken (LP)")[-1])
        self.assertIn("Invuln:1-14F", self.move(0x00, "Shoryuken (HP)")[-1])
        self.assertIn("Invuln:1-7F", self.move(0x06, "Gene Splice (LP)")[-1])
        self.assertIn("Invuln:1-7F", self.move(0x06, "Gene Splice (HP)")[-1])
        self.assertIn("Invuln:1-7F", self.move(0x38, "Captain Corridor (LP)")[-1])
        self.assertIn("Invuln:1-9F", self.move(0x38, "Captain Corridor (HP)")[-1])

    def test_non_attack_moves_show_their_invuln(self):
        for v in ("LP", "HP", "LK", "HK"):
            self.assertIn("Invuln:18-32F", self.move(0x05, f"Warp (Teleport) ({v})")[-1])
        self.assertIn("Invuln:1-56F", self.move(0x1E, "Ashura Senkuu F (PP)")[-1])
        self.assertIn("Invuln:", self.move(0x25, "Yoga Teleport (L)")[-1])
        self.assertIn("Invuln:6-34F", self.move(0x26, "Warp (L)")[-1])

    def test_armor(self):
        self.assertIn("Armor", self.move(0x0A, "Power Drain (LK)")[-1])
        self.assertIn("Armor", self.assist(0x0A, "gamma"))
        self.assertIn("Armor", self.move(0x0A, "Goodnight Sugah")[-1])

    def test_plain_normals_never_claim_invuln(self):
        for char_id in range(0x3B):
            for line in self.ml(char_id):
                if line.startswith("MOVE\tNORM"):
                    self.assertNotIn("Invuln", line, (char_id, line))

    def test_invuln_label_format(self):
        self.assertEqual(fd.invuln_label([(1, 13)]), "Invuln:1-13F")
        self.assertEqual(fd.invuln_label([(1, 7), (12, 20)]), "Invuln:1-7F;12-20F")
        self.assertEqual(fd.invuln_label([(5, 5)]), "Invuln:5F")
        self.assertEqual(fd.invuln_label([]), "")

    # --- the six curated pages ----------------------------------------------------------------------
    def test_twelve_full_pages(self):
        for char_id in (0x00, 0x05, 0x06, 0x0A, 0x17, 0x1E, 0x21, 0x26, 0x27, 0x28, 0x2C, 0x38):
            lines = self.ml(char_id)
            self.assertTrue(lines[1].endswith("\tfull"), char_id)
            traits = [l for l in lines if l.startswith("TRAIT\t")]
            self.assertTrue(2 <= len(traits) <= 6, (char_id, len(traits)))
            self.assertTrue(any(l.startswith("ASSIST\t") for l in lines), char_id)

    def test_command_normal_names(self):
        self.assertEqual(self.move(0x00, "Collarbone Breaker")[3], "6+HP")
        self.assertEqual(self.move(0x1E, "Zugai Hasatsu")[3], "6+HP")
        self.assertEqual(self.move(0x1E, "Hop Kick")[3], "6+HK")
        self.assertEqual(self.move(0x1E, "Jigoku Guruma")[3], "63214+HK")
        self.assertEqual(self.move(0x05, "Slide")[3], "3+HK")
        self.assertEqual(self.move(0x21, "Forward HK (slide)")[3], "6+HK")
        self.assertEqual(self.move(0x21, "Back Heavy Kick (hop)")[3], "4+HK")
        self.assertEqual(self.move(0x27, "Inazuma Kick")[3], "6+HK")

    def test_non_attack_stances_are_measured_as_such(self):
        for char_id, name in ((0x25, "Yoga Float"), (0x26, "Flight"), (0x2C, "Flight")):
            row = self.move(char_id, name)
            self.assertEqual(row[4:6], ["-", "-"], (char_id, name))
        for job in ("sp_warp:L", "sp_warp:H", "sp_fly:*"):
            self.assertTrue(any(j.startswith("JOB	" + job + "	") and j.endswith("non_attack") for j in self.bison_jobs), job)

    def test_followup_inputs_of_the_new_starters(self):
        self.assertTrue(any(j.startswith("JOB	sp_skull:*	") and "[2]8+LP,w:12,LP" in j for j in self.jobs))
        self.assertTrue(any(j.startswith("JOB	sp_escape:*	") and "[2]8+LP,w:30,[LP]" in j for j in self.jobs))

    def test_overrides_make_skipped_moves_measurable(self):
        for key in ("sp_fire:LP", "sp_corridor:LP", "sp_strike:*", "sp_sword:*", "sp_disrupt:LP", "sp_explosion:*"):
            rows = [j for j in self.jobs if j.startswith("JOB	" + key + "	")]
            self.assertTrue(rows, key)
            self.assertTrue(any(not j.endswith("skip") for j in rows), key)

    def test_override_keys_of_strider_are_kept(self):
        over = mc.load_overrides(0x05)
        for key in ("sp_murakumo", "sp_warp", "sp_vajra", "sp_formation_a", "sp_formation_b_shot", "sp_kabe"):
            self.assertIn(key, over["moves"])
        self.assertIn("state_labels", over)
        self.assertIn("hit_labels", over)

    # --- stance follow-ups and prelude jobs ---------------------------------------------------------
    def test_kabe_hari_tsuki_is_a_stance(self):
        row = self.move(0x05, "Kabe Hari Tsuki (LP)")
        self.assertEqual(row[4:6], ["-", "-"])  # no start-up or active frames
        self.assertIn("Stance", row[-1])
        self.assertIn("Dur:300F", row[-1])
        self.assertTrue(any(j.startswith("JOB\tsp_kabe:LP\t") and j.endswith("left,non_attack") for j in self.jobs))

    def test_kabe_followups_follow_their_parent(self):
        names = [l.split("\t")[2] for l in self.ml(0x05) if l.startswith("MOVE\t")]
        i = names.index("Kabe Hari Tsuki (HP)")
        self.assertEqual(
            [n.strip() for n in names[i + 1 : i + 8]],
            ["> Wall Punch", "> Wall Kick (LK)", "> Wall Kick (HK)", "> Wall Slide Kick", "> Wall Dash", "> Wall Release", "> Wall Climb Up/Down"],
        )
        self.assertTrue(names[i + 1].startswith("  > "))
        self.assertEqual(self.move(0x05, "  > Wall Punch")[3], "[Wall] P")
        self.assertIn("Dur:240F", self.move(0x05, "  > Wall Dash")[-1])

    def test_kabe_followup_jobs_use_the_prelude(self):
        jobs = [j for j in self.jobs if j.startswith("JOB\tsp_kabe>")]
        self.assertEqual(len(jobs), 7)
        climb = [j for j in jobs if "wall_climb" in j]
        self.assertTrue(climb and climb[0].endswith("skip"))  # climb up/down is not measurable
        for j in jobs:
            if j not in climb:
                self.assertIn("left,pre:214+LP|wait_act", j)
        self.assertTrue(any(j.startswith("JOB\tsp_kabe>wall_dash") and j.endswith("non_attack") for j in jobs))

    def test_rogue_borrowed_moves_are_skipped(self):
        rogue = self.jobs[self.jobs.index("CHAR\t0a\tRogue") :]
        for key in ("sp_leap:LK", "sp_screw:*", "sp_shungoku:*"):
            self.assertTrue(any(j.startswith("JOB\t" + key) and j.endswith("skip") for j in rogue), key)

    def test_attack_override_measures_as_an_attack(self):
        rows = [j for j in self.jobs if j.startswith("JOB\tsp_repeat:")]
        self.assertTrue(rows)
        for j in rows:
            self.assertNotIn("non_attack", j)
            self.assertIn("\tauto\t", j)

    def test_throw_names_override(self):
        self.assertEqual(self.move(0x1E, "Jigoku Guruma")[-1], "Throw")


def _check_special_names(test: unittest.TestCase, char_id: int, names: set) -> None:
    """Every move the character's override names is a row of its page, except a move the catalog gives no command: its only
    command array is read by no check routine, so it has no input and no row, and the override keeps its name for the editor
    (3409ff4, task 4.5b item 3: Psylocke's taunt, Chun-Li's Shichisei Ranka, Juggernaut's unused 214+KK, ...)."""
    cat = {m.key: m for m in mc.build_catalog(REPO, char_id).moves}
    for key, mv in mc.load_overrides(char_id).get("moves", {}).items():
        if not mv.get("name"):
            continue
        has_row = any(n.startswith(mv["name"]) for n in names)
        if key in cat and not cat[key].command:
            test.assertFalse(has_row, (char_id, key, mv["name"], "no command, so no row"))
        else:
            test.assertTrue(has_row, (char_id, key, mv["name"]))


class FullPageBatchCTests(unittest.TestCase):
    """p5-4c: sixteen more curated pages, `command_names`, Start moves, the PP/KK/Start button guard and the harness fixes."""

    PAGES = (0x01, 0x02, 0x03, 0x04, 0x07, 0x08, 0x09, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13)

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name)
        gm.main(["--no-measured", "--out-root", str(cls.out)])
        cls.outs = gm.Outputs.under(cls.out)
        cls.jobs = gm.read_jobs(cls.outs.jobs).splitlines()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def ml(self, char_id):
        return (self.outs.ml_dir / f"char_{char_id:02x}.ml").read_text(encoding="utf-8").splitlines()

    def job(self, key, block):
        start = self.jobs.index(block)
        for line in self.jobs[start + 1 :]:
            if line.startswith("CHAR	"):
                break
            if line.startswith("JOB	" + key + "	"):
                return line
        self.fail(f"{key} not in {block}")

    def test_sixteen_pages_are_full(self):
        for char_id in self.PAGES:
            lines = self.ml(char_id)
            self.assertTrue(lines[1].endswith("	full"), char_id)
            traits = [l for l in lines if l.startswith("TRAIT	")]
            self.assertTrue(4 <= len(traits) <= 5, (char_id, len(traits)))
            self.assertTrue(any(l.startswith("ASSIST	") for l in lines), char_id)

    def test_pages_name_their_specials(self):
        for char_id in self.PAGES:
            names = {l.split("	")[2] for l in self.ml(char_id) if l.startswith("MOVE	")}
            _check_special_names(self, char_id, names)

    def test_start_is_a_button_name(self):
        self.assertEqual(mc._BUTTON_NAMES["KEY_START"][0], "Start")
        self.assertEqual(gm.input_for("236+Start", "*", False)[1], "236+Start")

    def test_button_guard_never_doubles_a_pair(self):
        for cmd in ("236+PP", "214+KK", "236+Start"):
            for vkey in ("*", "LP", "LK"):
                self.assertEqual(gm.input_for(cmd, vkey, True)[1], cmd, (cmd, vkey))
        self.assertEqual(gm.input_for("236+P", "*", True)[1], "236+PP")
        text = "\n".join(self.jobs)
        for bad in ("PLP", "KLK", "KKK", "PPP"):
            self.assertNotIn(bad, text)

    def test_dan_taunt_moves_use_start(self):
        dan = "CHAR	23	Dan"
        self.assertIn("	236+Start	", self.job("sp_zenten:*", dan))
        self.assertIn("	214+Start	", self.job("sp_kouten:*", dan))
        self.assertIn("	236236+Start	", self.job("sp_densetsu:*", dan))

    def test_command_names_and_combo_name(self):
        for char_id in self.PAGES:
            rows = [l.split("	") for l in self.ml(char_id) if l.startswith("MOVE	")]
            for command, name in (mc.load_overrides(char_id).get("command_names") or {}).items():
                self.assertTrue(any(r[3] == command and r[2] == name for r in rows), (char_id, command, name))
        self.assertEqual(mc.load_overrides(0x12).get("combo_name"), "Plasma Combo")
        self.assertTrue(any(l.split("	")[2].startswith("Plasma Combo") for l in self.ml(0x12) if l.startswith("MOVE	")))

    def test_forced_measure_makes_a_static_blank_move_measurable(self):
        morrigan = "CHAR	03	Morrigan"
        self.assertFalse(self.job("cmd_6_hk", morrigan).endswith("skip"))
        self.assertFalse(self.job("sp_silhouette:*", morrigan).endswith("skip"))

    def test_special_cases_of_the_brief(self):
        self.assertTrue(self.job("sp_cobras:*", "CHAR	04	Anakaris").endswith("non_attack"))
        self.assertTrue(self.job("sp_return:*", "CHAR	11	Jill").endswith("non_attack"))
        self.assertTrue(self.job("sp_fantome:LK", "CHAR	13	Ruby Heart").endswith("non_attack"))
        self.assertIn("pre:421+LK|wait_act", self.job("sp_blizzard:*", "CHAR	01	Zangief"))

    def test_harness_source_has_the_fixes(self):
        src = (REPO / "ports" / "port" / "training" / "training_measure.c").read_text(encoding="utf-8")
        self.assertIn("TM_PASS_FRAMES_BUSY 600", src)
        self.assertIn("non_attack ? TM_PASS_FRAMES_BUSY : TM_PASS_FRAMES", src)
        self.assertIn("digits[i] == digits[i + 1]", src)  # a neutral between a repeated direction
        self.assertIn("JVS_START | JVS_B4", src)  # Start goes with LK so the training filter passes it to the game


class MergeResultsTests(unittest.TestCase):
    def test_re_measured_character_loses_stale_rows(self):
        old = {(0, "a"): "x", (0, "gone"): "y", (5, "b"): "z"}
        new = {(0, "a"): "x2"}
        merged = mm.merge_results(old, new)
        self.assertEqual(merged, {(0, "a"): "x2", (5, "b"): "z"})


class MeasureRunnerTests(unittest.TestCase):
    JOBS = (
        gm.JOB_MAGIC + "\n"
        "CHAR\t00\tRyu\n"
        "JOB\tnorm_5lp\tNORM\t5LP\tauto\tclose\n"
        "JOB\tnorm_5mp\tNORM\t5MP\tauto\tclose\n"
        "\n"
        "CHAR\t05\tStrider\n"
        "JOB\tnorm_5lp\tNORM\t5LP\tauto\tclose\n"
    )

    def test_parse_jobs_and_batch_text(self):
        blocks = mm.parse_jobs(self.JOBS)
        self.assertEqual(sorted(blocks), [0, 5])
        self.assertEqual(len(blocks[0]), 3)
        text = mm.batch_text(blocks, [5])
        self.assertTrue(text.startswith(gm.JOB_MAGIC + "\n"))
        self.assertIn("Strider", text)
        self.assertNotIn("Ryu", text)

    def test_parse_jobs_rejects_a_bad_header(self):
        with self.assertRaises(ValueError):
            mm.parse_jobs("nope\nCHAR\t00\tRyu\n")

    def test_make_batches(self):
        self.assertEqual(mm.make_batches([0, 1, 2, 3, 4], 2), [[0, 1], [2, 3], [4]])
        self.assertEqual(mm.make_batches([0, 1], 0), [[0], [1]])
        self.assertEqual(mm.make_batches([], 6), [])

    def test_parse_merge_render_results(self):
        a = gm.RES_MAGIC + "\nRES\t05\tnorm_5lp\tOK\t1\t1\t1\t1\t+0\t+0\t\nRES\t00\tnorm_5lp\tOK\t3\t2\t2\t7\t+4\t+3\t\n"
        b = gm.RES_MAGIC + "\nRES\t00\tnorm_5lp\tNO_ATTACK\t-\t-\t-\t-\t-\t-\tno_hitbox\n"
        old, new = mm.parse_results(a), mm.parse_results(b)
        self.assertEqual(set(old), {(5, "norm_5lp"), (0, "norm_5lp")})
        self.assertEqual(mm.parse_results("junk\nRES\t00\tx\n"), {})
        merged = mm.merge_results(old, new)
        self.assertIn("NO_ATTACK", merged[(0, "norm_5lp")])
        self.assertIn("\t1\t1\t1\t1\t", merged[(5, "norm_5lp")])
        lines = mm.render_results(merged).splitlines()
        self.assertEqual(lines[0], gm.RES_MAGIC)
        self.assertEqual([l.split("\t")[1] for l in lines[1:]], ["00", "05"])  # characters in order

    def test_summarize(self):
        rows = ["RES\t00\ta\tOK\t1", "RES\t00\tb\tOK\t1", "RES\t00\tc\tNO_ATTACK\t-", "bad"]
        self.assertEqual(mm.summarize(rows), {"OK": 2, "NO_ATTACK": 1, "?": 1})

    def test_measure_with_a_fake_runner(self):
        with tempfile.TemporaryDirectory() as d:
            dist = Path(d)
            jobs = dist / "jobs"
            for block in self.JOBS.split("CHAR")[1:]:
                gm.write_text(gm.char_file(jobs, int(block.split("\t")[1], 16)), gm.JOB_MAGIC + "\nCHAR" + block)
            seen = []

            def runner(dist_, jobs_name, out_name, timeout):
                seen.append((dist_ / jobs_name).read_text(encoding="utf-8"))
                chars = [l.split("\t")[1] for l in seen[-1].splitlines() if l.startswith("CHAR")]
                body = "".join(f"RES\t{c}\tnorm_5lp\tOK\t3\t2\t2\t7\t+4\t+3\t\n" for c in chars if c != "05")
                (dist_ / out_name).write_text(gm.RES_MAGIC + "\n" + body, encoding="utf-8")
                return 0, ""

            rows, problems = mm.measure([0, 5, 9], dist, jobs, 1, 10, runner=runner)
            self.assertEqual(list(rows), [(0, "norm_5lp")])
            self.assertEqual(len(seen), 2)  # 09 has no jobs, so only 00 and 05 run
            self.assertTrue(any("09" in p for p in problems))
            self.assertTrue(any("05" in p and "no results" in p for p in problems))
            self.assertEqual(sorted(p.name for p in dist.iterdir()), ["jobs"])  # temp files removed


class FullPageBatchDTests(unittest.TestCase):
    """p5-4d: twelve more curated pages (SonSon to Dhalsim), forced measures and non_attack summon, stance and throw moves."""

    PAGES = (0x14, 0x15, 0x16, 0x1B, 0x1C, 0x1D, 0x1F, 0x20, 0x22, 0x23, 0x24, 0x25)

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name)
        gm.main(["--no-measured", "--out-root", str(cls.out)])
        cls.outs = gm.Outputs.under(cls.out)
        cls.jobs = gm.read_jobs(cls.outs.jobs).splitlines()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def ml(self, char_id):
        return (self.outs.ml_dir / f"char_{char_id:02x}.ml").read_text(encoding="utf-8").splitlines()

    def job(self, key, block):
        start = self.jobs.index(block)
        for line in self.jobs[start + 1 :]:
            if line.startswith("CHAR	"):
                break
            if line.startswith("JOB	" + key + "	"):
                return line
        self.fail(f"{key} not in {block}")

    def test_twelve_pages_are_full(self):
        for char_id in self.PAGES:
            lines = self.ml(char_id)
            self.assertTrue(lines[1].endswith("	full"), char_id)
            traits = [l for l in lines if l.startswith("TRAIT	")]
            self.assertTrue(4 <= len(traits) <= 5, (char_id, len(traits)))
            self.assertTrue(any(l.startswith("ASSIST	") for l in lines), char_id)

    def test_pages_name_their_specials(self):
        for char_id in self.PAGES:
            names = {l.split("	")[2] for l in self.ml(char_id) if l.startswith("MOVE	")}
            _check_special_names(self, char_id, names)

    def test_command_and_throw_names_reach_the_pages(self):
        for char_id in self.PAGES:
            rows = [l.split("	") for l in self.ml(char_id) if l.startswith("MOVE	")]
            over = mc.load_overrides(char_id)
            for command, name in list((over.get("command_names") or {}).items()) + list((over.get("throw_names") or {}).items()):
                self.assertTrue(any(r[3] == command and r[2] == name for r in rows), (char_id, command, name))
        for char_id in self.PAGES:  # no generic auto name is left on a command normal
            for line in self.ml(char_id):
                if line.startswith("MOVE	") and line.split("	")[1] == "CMD":
                    self.assertNotIn(" in the air", line.split("	")[2], (char_id, line))

    def test_summon_stance_and_throw_moves_measure_as_busy_time(self):
        for char_id, name, key in (
            (0x14, "SonSon", "sp_wall:*"),
            (0x14, "SonSon", "sp_hofuku:LK"),
            (0x15, "Amingo", "sp_daichi_catch:LK"),
            (0x1C, "Mega Man", "sp_beat:*"),
            (0x1D, "Roll", "sp_item:LP"),
            (0x1D, "Roll", "sp_beat:*"),
            (0x20, "Felicia", "sp_hellcat:*"),
            (0x22, "Sakura", "sp_shungoku:*"),
            (0x23, "Dan", "sp_otoko:*"),
            (0x24, "Cammy", "sp_revenge:LP"),
        ):
            self.assertTrue(self.job(key, f"CHAR	{char_id:02x}	{name}").split(",").__contains__("non_attack"), (name, key))
        self.assertTrue(self.job("sp_shungoku:*", "CHAR	22	Sakura").endswith("close,gauge:3,non_attack,form:dark"))

    def test_forced_measures_make_blank_moves_measurable(self):
        for char_id, name, key in (
            # Chun-Li's sp_shichisei and B.B. Hood's sp02 have no command a check routine reads, so no job since 3409ff4
            # (FullPageBatchETests.test_dead_commands_have_no_job)
            (0x1B, "Chun-Li", "cmd_6_hp"),
            (0x22, "Sakura", "sp_shinkuu:*"),
            (0x24, "Cammy", "sp_spike:LK"),
            (0x24, "Cammy", "sp_killerbee:*"),
            (0x25, "Dhalsim", "sp_inferno:*"),
            (0x1D, "Roll", "sp_buster:*"),
        ):
            self.assertFalse(self.job(key, f"CHAR	{char_id:02x}	{name}").endswith("skip"), (name, key))

    def test_counter_and_throw_properties(self):
        revenge = [l for l in self.ml(0x24) if l.startswith("MOVE	") and "Cannon Revenge" in l]
        self.assertTrue(revenge and all("Counter" in l for l in revenge))
        hell = [l for l in self.ml(0x20) if l.startswith("MOVE	") and "Hell Cat" in l]
        self.assertTrue(hell and all("Throw" in l for l in hell))


class FullPageBatchETests(unittest.TestCase):
    """p5-4e: the last sixteen curated pages (Juggernaut to Servbot): all 56 playable characters are [FULL]."""

    PAGES = (0x29, 0x2A, 0x2B, 0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x39, 0x3A)
    ABYSS = (0x18, 0x19, 0x1A)

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name)
        gm.main(["--no-measured", "--out-root", str(cls.out)])
        cls.outs = gm.Outputs.under(cls.out)
        cls.jobs = gm.read_jobs(cls.outs.jobs).splitlines()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def ml(self, char_id):
        return (self.outs.ml_dir / f"char_{char_id:02x}.ml").read_text(encoding="utf-8").splitlines()

    def job(self, char_id, key):
        start = next(i for i, l in enumerate(self.jobs) if l.startswith(f"CHAR	{char_id:02x}	"))
        for line in self.jobs[start + 1 :]:
            if line.startswith("CHAR	"):
                break
            if line.startswith("JOB	" + key + "	"):
                return line
        self.fail(f"{key} not in {char_id:02x}")

    def test_sixteen_pages_are_full(self):
        for char_id in self.PAGES:
            lines = self.ml(char_id)
            self.assertTrue(lines[1].endswith("	full"), char_id)
            traits = [l.split("	", 1)[1] for l in lines if l.startswith("TRAIT	")]
            self.assertTrue(4 <= len(traits) <= 5, (char_id, len(traits)))
            self.assertTrue(all(len(t) <= 170 for t in traits), char_id)
            self.assertTrue(any(l.startswith("ASSIST	") for l in lines), char_id)

    def test_all_playable_characters_are_full(self):
        full = []
        for char_id in range(0x3B):
            lines = self.ml(char_id)
            if lines[1].endswith("	full"):
                full.append(char_id)
        self.assertEqual(len(full), 56)
        self.assertFalse(set(full) & set(self.ABYSS))

    def test_command_rows_fit_the_overlay(self):
        """The overlay cuts a move name at 22 characters, so no CMD row (command normal, throw, combo) may be longer."""
        long_rows = []
        for char_id in range(0x3B):
            for line in self.ml(char_id):
                f = line.split("	")
                if f[0] == "MOVE" and f[1] == "CMD" and len(f[2]) > 22:
                    long_rows.append((f"{char_id:02x}", f[2], len(f[2])))
        self.assertEqual(long_rows, [])

    def test_pages_name_their_specials(self):
        for char_id in self.PAGES:
            names = {l.split("	")[2] for l in self.ml(char_id) if l.startswith("MOVE	")}
            over = mc.load_overrides(char_id)
            _check_special_names(self, char_id, names)
            for cn in over.get("command_normals", []):
                self.assertIn(cn["name"], names, (char_id, cn["name"]))

    def test_command_and_throw_names_reach_the_pages(self):
        for char_id in self.PAGES:
            rows = [l.split("	") for l in self.ml(char_id) if l.startswith("MOVE	")]
            over = mc.load_overrides(char_id)
            for command, name in (over.get("command_names") or {}).items():
                self.assertTrue(any(r[3] == command and r[2] == name for r in rows), (char_id, command, name))
            for r in rows:
                if r[1] == "CMD":
                    self.assertNotIn(" in the air", r[2], (char_id, r))
            # the throw rows come from the measured data, so they are read from the installed pages
            dist = Path(__file__).resolve().parents[1] / "ports" / "port" / "dist" / "movelists" / f"char_{char_id:02x}.ml"
            drows = [l.split("	") for l in dist.read_text(encoding="utf-8").splitlines() if l.startswith("MOVE	")]
            for command, name in (over.get("throw_names") or {}).items():
                # a character without that throw (no air throw in its data) has no such row, so only a present row is checked
                for r in drows:
                    if r[3] == command:
                        self.assertEqual(r[2], name, (char_id, command))

    def test_busy_time_rows_end_in_non_attack(self):
        for char_id, key in (
            (0x29, "sp_powerup:*"),
            (0x2B, "sp_birdie:LK"),
            (0x2D, "sp_devital:*"),
            (0x2E, "cmd_hp_lk"),
            (0x31, "sp_tele:*"),
            (0x31, "sp_grapple:*"),
            (0x31, "sp_power:*"),
            (0x33, "cmd_hp_lk"),
            (0x3A, "sp_plane:L"),
        ):
            self.assertTrue(self.job(char_id, key).endswith("non_attack"), (char_id, key))

    def test_dead_commands_have_no_job(self):
        # a command array no check routine reads gives no input, so the move has no row and no job (3409ff4, task 4.5b item 3);
        # before, these rows were listed as "(not used)" with a `skip` job
        for char_id, key in (
            (0x1B, "sp_shichisei:*"), (0x1F, "sp02:*"), (0x29, "pl_stand_ret:*"), (0x2F, "sp_bushin:*"),
            (0x31, "sp_hmetamor:*"), (0x39, "sp_fatal:*"), (0x39, "sp_charge:*"),
        ):
            start = next(i for i, l in enumerate(self.jobs) if l.startswith(f"CHAR	{char_id:02x}	"))
            block = []
            for line in self.jobs[start + 1 :]:
                if line.startswith("CHAR	"):
                    break
                block.append(line)
            self.assertTrue(block, char_id)
            self.assertFalse([l for l in block if l.startswith("JOB	" + key + "	")], (char_id, key))
        names = " ".join(l for l in self.ml(0x39) if l.startswith("MOVE	"))
        self.assertNotIn("Fatal Claw (not used)", names)
        self.assertNotIn("Berserker Charge (not used)", names)

    def test_forced_measures_make_blank_moves_measurable(self):
        for char_id, key in (
            (0x2A, "sp_lstorm:*"),
            (0x2A, "sp_hail:*"),
            (0x2A, "cmd_hp_lk"),
            (0x30, "sp_coil:LP"),
            (0x30, "sp_coil:HP"),
            (0x30, "sp_jcoil:LK"),
            (0x30, "sp_jcoil:HK"),
            (0x30, "sp_strike:LK"),  # the row splits by version since bb178b9
            (0x30, "sp_strike:HK"),
            (0x30, "sp_destroyer:*"),
            (0x31, "sp_tobashi:*"),
            (0x34, "sp_rocket:LP"),
            (0x34, "sp_hforce:*"),
            (0x35, "sp_inferno:*"),
            (0x35, "sp_armageddon:*"),
            (0x39, "sp_berserker:LP"),
            (0x39, "cmd_hp_lk"),
            (0x3A, "sp_fire:LP"),
        ):
            self.assertFalse(self.job(char_id, key).endswith("skip"), (char_id, key))

    def test_throw_properties(self):
        for char_id, name in ((0x2D, "Devitalization"), (0x30, "Carbonadium Coil"), (0x31, "Six-hand Grapple")):
            rows = [l for l in self.ml(char_id) if l.startswith("MOVE	") and l.split("	")[2].startswith(name)]
            self.assertTrue(rows and all("Throw" in l for l in rows), (char_id, name))

    def test_measured_file_has_only_the_abyss_unselectable(self):
        path = Path(__file__).resolve().parent / "movelist_measured"
        bad = []
        seen = set()
        not_started = []
        for line in "".join(p.read_text(encoding="utf-8") for _, p in gm.char_files(path)).splitlines():
            f = line.split("	") + [""] * 11
            if f[0] != "RES":
                continue
            char_id = int(f[1], 16)
            seen.add(char_id)
            if f[3] == "NO_ATTACK" and "hyper_not_started" in f[10].split(","):
                # the harness proves the hyper never started (c0cb3b7, task 5c): it stores no numbers in place of the busy time
                # of the normals that came out. Sakura's `com_shungoku` (src/s_pl22.c:78) has a count of 4 and four presses,
                # so the command check reads a word past the array (a game defect, not the harness's)
                not_started.append((f[1], f[2]))
            elif f[3] in ("NO_ATTACK", "TIMEOUT"):
                bad.append((f[1], f[2], f[3]))
            if f[3] == "UNSELECTABLE" and char_id not in self.ABYSS:
                bad.append((f[1], f[2], f[3]))
        self.assertEqual(seen, set(range(0x3B)))  # every character has rows, the Abyss forms as UNSELECTABLE
        self.assertEqual(bad, [])
        self.assertEqual(not_started, [("22", "sp_shungoku:*")])


class FormMoveRowTests(unittest.TestCase):
    """Moves the harness reaches only through a setup: a form's own moves, point-blank starts and the form-bound recovery."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name)
        gm.main(["--no-measured", "--out-root", str(cls.out)])
        cls.jobs = gm.read_jobs(gm.Outputs.under(cls.out).jobs).splitlines()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def job(self, char_id, key):
        block = None
        for line in self.jobs:
            f = line.split("	")
            if f[0] == "CHAR":
                block = int(f[1], 16)
            elif block == char_id and f[1] == key:
                return line
        self.fail(f"{key} not in {char_id:02x}")

    def test_giant_sonson_normals_are_rows_of_the_giant_form(self):
        cat = mc.build_catalog(REPO, 0x14)
        for key, state in (("giant_lp", (22, 32)), ("giant_hp", (22, 52)), ("giant_rush", (22, 33))):
            move = cat.move_by_key(key)
            self.assertEqual(move.form, "giant", key)
            self.assertIn(state, [(s.group, s.anim) for s in move.states], key)
        lp = self.job(0x14, "giant_lp:*")
        self.assertIn("pre:214+PP|150", lp)  # the giant has grown before the punch is pressed
        self.assertIn("no_idle", lp)
        self.assertTrue(self.job(0x14, "giant_hp:*").endswith("no_idle,form:giant"))
        self.assertTrue(self.job(0x14, "giant_rush:*").endswith("skip"))  # its blows are effects: no box of its own to time

    def test_mecha_zangief_lariats_are_measured_in_the_form(self):
        for key in ("sp_lariat@mecha:*", "sp_qlariat@mecha:*"):
            self.assertIn("pre:421+LK|wait_act,form:mecha", self.job(0x01, key))

    def test_crackdown_is_measured_point_blank(self):
        for key in ("sp_crackdown:LK", "sp_crackdown:HK"):
            self.assertIn("point_blank", self.job(0x17, key))

    @staticmethod
    def measured_rows():
        path = Path(__file__).resolve().parent / "movelist_measured"
        text = "".join(p.read_text(encoding="utf-8") for _, p in gm.char_files(path))
        return [line.split("	") + [""] * 11 for line in text.splitlines() if line.startswith("RES	")]

    def test_no_chained_normal_is_marked_as_lasting_until_the_landing(self):
        # the harness proves `until_land` with a pass pressed early (tm_early_pass) and never for a chain job, whose box the contact's
        # hitstop cuts: a chained air normal the floor cut keeps its own active frames (the 17 rows round 2 got wrong)
        bad = [(f[1], f[2]) for f in self.measured_rows() if "until_land" in f[10].split(",") and "chain" in f[10].split(",")]
        self.assertEqual(bad, [])

    def test_no_measured_chain_row_is_an_unproven_pass(self):
        # a chain job with no startup and neither a hit nor a block number never touched P2 with the chained normal: the harness
        # answers RANGE_UNPROVEN (the row stays computed), never an OK row the page would show as [M]
        bad = [(f[1], f[2]) for f in self.measured_rows() if f[3] == "OK" and "chain" in f[10].split(",") and f[4] in ("0", "-") and f[8] == "-" and f[9] == "-"]
        self.assertEqual(bad, [])

    def test_an_air_chain_row_is_ok_only_with_a_measured_column(self):
        # an air chain job (a jump, then j.MP / j.MK as the second press) proves something only if the second press began in the air and
        # touched P2 (training_measure.c: chain_contact, chain_st). A press that came out on the ground after the light normal whiffed is a
        # standing normal: such a row is RANGE_UNPROVEN, so an OK one has a hit or block number and a startup, or says it keeps the computed one
        air_chain = set()
        cur = None
        for line in gm.read_jobs(Path(__file__).resolve().parent / "movelist_measure_jobs").splitlines():
            f = line.split("	")
            if f[0] == "CHAR":
                cur = f[1]
            elif f[0] == "JOB" and len(f) > 5 and ("MP" in f[3] or "MK" in f[3]) and ("air:" in f[5] or "air_fwd:" in f[5]):
                air_chain.add((cur, f[1]))
        rows = [f for f in self.measured_rows() if (f[1], f[2]) in air_chain]
        self.assertGreater(len(rows), 50)
        bad = [(f[1], f[2]) for f in rows if f[3] == "OK" and f[8] == "-" and f[9] == "-"]
        self.assertEqual(bad, [])
        bad = [(f[1], f[2]) for f in rows if f[3] == "OK" and f[4] in ("0", "-") and "keep_st" not in f[10].split(",")]
        self.assertEqual(bad, [])
        self.assertTrue(any(f[3] == "RANGE_UNPROVEN" and f[10].startswith("chain_not_air") for f in rows))


class ComputedColumnNoteTests(unittest.TestCase):
    """A measured row that shows a generator number in a column the harness did not observe says so in its Properties."""

    @staticmethod
    def merge(row_values, measured, note, adv_dash=()):
        row = gm.Row("Normals", "Jump MK", "j.MK", move_id="norm_jmk", src="C", adv_dash=adv_dash, **row_values)
        row.computed = row.values()
        page = gm.CharPage(0, "Ryu", rows=[row])
        st, act, rec, hit, blk = measured
        gm.merge_measured([page], [gm.Measured(0, "norm_jmk", "OK", st, act, "-", rec, hit, blk, note)])
        return row

    def test_a_kept_recovery_is_named(self):
        row = self.merge(dict(st="6", act="3", rec="9", hit="-", blk="-"), ("6", "3", "0", "+2", "+1"), "keep_rec", adv_dash=("hit", "blk"))
        self.assertEqual((row.src, row.rec, row.props), ("M", "9", ["Calc:Rec"]))

    def test_every_computed_column_is_named_and_a_dash_is_not(self):
        row = self.merge(dict(st="10", act="3", rec="-", hit="KD", blk="-"), ("10", "20", "0", "-", "-"), "keep_act,until_land,keep_rec", adv_dash=("rec", "blk"))
        # act is listed as "-" (until_land), rec has no computed number, blk none: only Hit (the harness left "-") is computed
        self.assertEqual((row.act, row.rec, row.hit, row.props), ("-", "-", "KD", ["Calc:Hit"]))
        row = self.merge(dict(st="5", act="4", rec="8", hit="+1", blk="-2"), ("0", "0", "0", "-", "-"), "keep_st,keep_act,keep_rec")
        self.assertEqual(row.props, ["Calc:St/Act/Rec/Hit/Blk"])

    def test_a_row_without_a_flag_names_a_computed_hit_or_block(self):
        # no keep_* flag, but the harness left Hit and Blk at "-" (a whiff): the page shows the generator's numbers there
        row = self.merge(dict(st="6", act="3", rec="9", hit="+1", blk="-1"), ("6", "3", "9", "-", "-"), "whiffed,unblocked")
        self.assertEqual((row.hit, row.blk, row.props), ("+1", "-1", ["Calc:Hit/Blk"]))
        row = self.merge(dict(st="6", act="3", rec="9", hit="+1", blk="-1"), ("6", "3", "9", "+4", "-"), "unblocked")
        self.assertEqual((row.hit, row.blk, row.props), ("+4", "-1", ["Calc:Blk"]))

    def test_a_row_with_every_column_measured_gets_no_note(self):
        row = self.merge(dict(st="6", act="3", rec="9", hit="+1", blk="-1"), ("6", "3", "9", "+4", "-3"), "")
        self.assertEqual(row.props, [])
        row = self.merge(dict(st="6", act="3", rec="9", hit="-", blk="-"), ("6", "3", "9", "-", "-"), "whiffed")  # nothing to name: both are "-"
        self.assertEqual(row.props, [])

    def test_a_computed_string_cut_to_the_column_width_is_still_named(self):
        long = "Dizzy/KD"  # 8 characters: the page cuts it to MAX_FIELD
        self.assertGreater(len(long), gm.MAX_FIELD)
        row = self.merge(dict(st="6", act="3", rec="9", hit=long, blk="-1"), ("6", "3", "9", "-", "-3"), "whiffed")
        self.assertEqual((row.hit, row.blk, row.props), (long[: gm.MAX_FIELD], "-3", ["Calc:Hit"]))


def _page_rows(char_id: int) -> dict:
    data0 = fd.load_char_binary(REPO, 0, DISC)
    page = gm.build_page(REPO, char_id, DISC, bounce_rules=gm.c_data.parse_bounce_rules(REPO), ref_damage=fd.damage_durations(data0))
    return {r.move_id: r for r in page.rows}


@need_disc
class StartRoutineRowTests(unittest.TestCase):
    """A ground row times the routine its start runs, not the routines of the other stances (finding R3, Cause A).

    Morrigan's Soul Fist runs `sp_soul_jmp[routine_2]` with the 0 of `soul_ck` (`src/s_pl03.c:152,1446`): 21,0 or 21,1, 51 ticks
    with no step, so st 16 and rec 35. Doom's Plasma Beam runs `plasma_gnd` on the ground (`src/s_pl0f.c:1387-1388`): 21,0, 64
    ticks with a step, so 63 busy, st 20 and rec 43. Mega Man's Mega Buster standing plays 21,0 (`src/s_pl1c.c:1969-1990`): 47
    ticks with a step, so 46 busy, st 9 and rec 37."""

    WANT = {
        0x03: {"sp_soul:LP": ("16", "35"), "sp_soul:HP": ("16", "35")},
        0x0F: {"sp_plasma:LP": ("20", "43"), "sp_plasma:HP": ("20", "43")},
        0x1C: {"sp_buster:*": ("9", "37")},
    }
    BASE = {  # what the rows compute at 3f59faf, with every stance's routine summed
        0x03: {"sp_soul:LP": ("16", "90"), "sp_soul:HP": ("16", "90")},
        0x0F: {"sp_plasma:LP": ("20", "93"), "sp_plasma:HP": ("20", "93")},
        0x1C: {"sp_buster:*": ("9", "141")},
    }

    def check(self, want: dict) -> None:
        for cid, rows in want.items():
            got = _page_rows(cid)
            for move_id, (st, rec) in rows.items():
                with self.subTest(char=f"{cid:02x}", move_id=move_id):
                    c = got[move_id].computed
                    self.assertEqual((c["st"], c["rec"]), (st, rec))

    def test_each_row_times_its_start(self):
        self.check(self.WANT)

    def test_without_the_readers_the_rows_are_as_before(self):
        # the routine run (ed6e956) times Morrigan's and Doom's rows from their routines on its own, so it is switched off too:
        # with it on, the rows keep 35 and 43 without these readers
        with mock.patch.object(mc, "_start_routine_2", return_value={}), mock.patch.object(csrc, "_stance_switch_skips", return_value=None), \
                mock.patch.object(gm, "ROUTINE_RUN", False):
            self.check(self.BASE)


@need_disc
class StanceHitRowTests(unittest.TestCase):
    """A page row takes the hit row of its own stance (`webball_init`, `src/s_pl0c.c:1499-1521`) and the last value a routine
    gives `atck_no` before it plays the animation (`jhadou_init`, `src/s_pl22.c:1860,1870-1872`)."""

    def test_each_row_takes_its_hit(self):
        for cid, move_id, want in ((0x0C, "sp_webball:LP", 54), (0x0C, "sp_webball:HP", 55), (0x22, "sp_jhadou:LP", 78), (0x22, "sp_jhadou:HP", 80)):
            with self.subTest(char=f"{cid:02x}", move_id=move_id):
                self.assertEqual(_page_rows(cid)[move_id].atck_no, want)

    def test_the_optic_blast_rows_take_the_fighters_hit(self):
        # `blast_init`: `no = pl_w->atck_level + 0x31 ;` and `if( pl_w->team_type == 3 ) no = 0x41 ;` (`src/s_pl06.c:1142-1144`);
        # only a Variable Counter has team_type 3 (`src/pl_team.c:822`)
        rows = _page_rows(0x06)
        self.assertEqual((rows["sp_blast:LP"].atck_no, rows["sp_blast:HP"].atck_no), (0x31, 0x32))

    def test_without_the_readers_the_rows_are_as_before(self):
        with mock.patch.object(mc, "_overwritten_atck", return_value=set()), mock.patch.object(mc, "_stance_hits", return_value=None):
            for cid, move_id, want in ((0x0C, "sp_webball:LP", 57), (0x0C, "sp_webball:HP", 58), (0x22, "sp_jhadou:LP", 68), (0x22, "sp_jhadou:HP", 69)):
                with self.subTest(char=f"{cid:02x}", move_id=move_id):
                    self.assertEqual(_page_rows(cid)[move_id].atck_no, want)


@need_disc
class ShotAnimationRowTests(unittest.TestCase):
    """Task 4.5b item 2 (finding R3, Cause C): Sakura's shot plays `shl22_00_char_tbl[no]` with `no` from `switch( ew->type )`
    (`src/shl22_00.c:129,139-190`): 23,6 for the Hadouken (type 0) and 23,8 for the air Hadouken (type 1). Their first boxes
    give st 9 and 9, 12 and 16, and the busy times stay (finding R3, part 2)."""

    WANT = {"sp_hadou:LP": ("9", "53"), "sp_hadou:HP": ("9", "69"), "sp_jhadou:LP": ("12", "38"), "sp_jhadou:HP": ("16", "48")}
    BASE = {"sp_hadou:LP": ("2", "60"), "sp_hadou:HP": ("2", "76"), "sp_jhadou:LP": ("5", "45"), "sp_jhadou:HP": ("9", "55")}

    def check(self, want: dict) -> None:
        rows = _page_rows(0x22)
        for move_id, (st, rec) in want.items():
            with self.subTest(move_id=move_id):
                c = rows[move_id].computed
                self.assertEqual((c["st"], c["rec"]), (st, rec))

    def test_the_hadouken_rows_time_the_shots_attacking_animation(self):
        self.check(self.WANT)

    def test_without_the_switch_reader_the_rows_are_as_before(self):
        with mock.patch.object(csrc, "_value_switch_skips", return_value=(set(), None)):
            self.check(self.BASE)


@need_disc
class UnreadCommandRowTests(unittest.TestCase):
    """Task 4.5b item 3 (finding R8, cause 2): a move whose only command array no checker reads has no input, so it gets no
    page row and no measure job. Each stored measurement of these rows equals another move's, column for column (Psylocke's
    taunt is her `norm_2lk`, Dan's air Buraiken his `sp_jdanku:HK`, Bone Wolverine's slash his `norm_5lp` and `norm_5hp`,
    Chun-Li's Shichisei Ranka her `cmd_j_6hk`)."""

    GONE = {0x08: ["sp_chouhatsu:*"], 0x23: ["sp_jburaiken:*"], 0x39: ["sp_slash:LP", "sp_slash:HP"], 0x1B: ["sp_shichisei:*"]}

    def test_the_unread_inputs_have_no_row(self):
        for cid, keys in self.GONE.items():
            rows = _page_rows(cid)
            for key in keys:
                with self.subTest(char=f"{cid:02x}", key=key):
                    self.assertNotIn(key, rows)
            self.assertTrue(rows)


@need_disc
class TwinTypeRowTests(unittest.TestCase):
    """Task 4.5b item 6 (finding R11): Silver Samurai's 214+PP is the Toki hyper with the punch (`src/s_pl2f.c:82,241,884`),
    so it is part of the hyper's row (busy 95, the freeze, `Dur:1152F`), not a command normal of its own."""

    def test_the_punch_toki_is_the_hyper_row(self):
        rows = _page_rows(0x2F)
        self.assertNotIn("cmd_214_pp", rows)
        row = rows["sp_elem_k:*"]
        self.assertEqual(row.input, "214+KK/PP")
        self.assertIn("Dur:1152F", row.props)


@need_disc
class GuardedBlockRowTests(unittest.TestCase):
    """Task 9e: Sabretooth's block column, from the guarded pass (Rule B) and the gain of the stop (Rule A).

    Berserk Barrage: on a guard `berserk_move` sets `timer0 = 1` and leaves on `!-- pl_w->timer0` (`src/s_pl2b.c:1040-1042`), a
    counter, so the stop gains it nothing. The measured rows are `RES 2b sp_berserk:LP ... KD -15` and `RES 2b sp_berserk:HP ...
    KD -15` (`tools/movelist_measured/char_2b.txt:20-21`); no trace covers them. Berserker Claw X leaves `clawx_rush` on `!-- pl_w->timer0`
    (`src/s_pl2b.c:1443`), where the hit only picks the branch (`:1444`); measured `RES 2b sp_clawx:* ... KD -28` (`:25`)."""

    def test_the_rows_agree_with_the_measurement(self):
        rows = _page_rows(0x2B)
        for move_id, blk in (("sp_berserk:LP", "-15"), ("sp_berserk:HP", "-15"), ("sp_clawx:*", "-28")):
            with self.subTest(move_id=move_id):
                self.assertEqual(rows[move_id].computed["blk"], blk)


def _assist_rows(char_id: int) -> Dict[str, "gm.AssistRow"]:
    page = gm.build_page(REPO, char_id, DISC, bounce_rules=gm.c_data.parse_bounce_rules(REPO), ref_damage={})
    return {a.slot: a for a in page.assists}


@need_disc
class AssistStanceRowTests(unittest.TestCase):
    """An assist row takes the stance its move starts in: `act_change_assist_move` stands the partner
    (`src/pl_main.c:1682,1690`) and `pl0c_sp_assist` gives routine_2 `PL_NORM` (`src/s_pl0c.c:3036`), so Web Swing runs its
    ground branch (invulnerable 1-10F, hit 60) and Web Ball takes its ground hit (55, damage 12, `src/s_pl0c.c:1505`)."""

    def test_the_assist_rows_start_on_the_ground(self):
        rows = _assist_rows(0x0C)
        self.assertIn("Invuln:1-10F", rows["beta"].props)
        self.assertIn("Dmg:22", rows["beta"].props)
        self.assertIn("Dmg:12", rows["alpha"].props)

    def test_the_ryu_beta_fireball_takes_the_shots_row(self):
        # Ryu's beta fireball: the strength row 49 has no damage, the shot's own row is `shl00_00_tbl[atck_level + type * 2].atck_no`,
        # 48 (`src/shl00_00.c:21-26,83,213`), whose damage is the assist's. The row is named in the override (`shot_hit`).
        props = _assist_rows(0x00)["beta"].props
        self.assertIn("Dmg:14", props)
        self.assertNotIn("Dmg:0", props)

    def test_a_shot_hit_override_needs_a_source_and_a_row_with_damage(self):
        for bad in ({"no": 48}, {"source": "shl00_00.c:20"}, {"no": 49, "source": "shl00_00.c:20"}):
            with self.subTest(bad=bad):
                over = {"assists": {"beta": {"shot_hit": bad}}}
                with self.assertRaises(ValueError):
                    gm.build_page(REPO, 0x00, DISC, bounce_rules=gm.c_data.parse_bounce_rules(REPO), ref_damage={}, overrides={**self._ryu_over(), **over})

    def _ryu_over(self):
        return {k: v for k, v in (mc.load_overrides(0x00) or {}).items() if k != "assists"}

    def test_the_omega_red_beta_assist_takes_the_strike_row_of_its_level(self):
        # `strike_tbl[1][2]` is 0x3a, the heavy kick's row (`src/s_pl30.c:1581-1585,1607`): damage 16, a launch. Rows 0x39, 0x3a,
        # 0x3b and the Variable Counter's 70 all have damage 16, so the row number is what tells them apart: the assist enters
        # with level 1 (`src/s_pl30.c:2456-2458`), the HK version, and takes that version's row in the stance its row keeps
        row = _assist_rows(0x30)["beta"]
        self.assertIn("Dmg:16", row.props)
        self.assertIn("Launch", row.props)
        info = fd.parse_assist_details(REPO, 0x30)["beta"]
        cat = mc.build_catalog(REPO, 0x30)
        move = cat.move_for_sp(mc._parse_defs(REPO, 0x30).values.get(info.macro))
        vkey = gm._assist_version(move, info.level)
        self.assertEqual(vkey, "HK")
        self.assertEqual(move.primary_hit(vkey, row.air), 0x3A)
        self.assertEqual(move.primary_hit("LK", row.air), 0x39)  # the other level's row, which the assist does not take

    def test_no_assist_row_shows_zero_damage(self):
        for cid in (0x00, 0x30):
            for slot, row in _assist_rows(cid).items():
                with self.subTest(char=cid, slot=slot):
                    self.assertNotIn("Dmg:0", row.props)

    def test_the_optic_blast_assist_takes_the_fighters_hit(self):
        self.assertIn("Dmg:10", _assist_rows(0x06)["alpha"].props)  # row 0x31, not the Variable Counter's 0x41 (`src/s_pl06.c:1142-1143`)
        self.assertNotIn("Dmg:16", _assist_rows(0x06)["alpha"].props)

    def test_without_the_reader_the_rows_are_as_before(self):
        with mock.patch.object(mc, "assist_start", return_value=None):
            rows = _assist_rows(0x0C)
        self.assertIn("Invuln:1-14F", rows["beta"].props)
        self.assertIn("Dmg:14", rows["alpha"].props)

    def test_the_row_keeps_its_stance_for_the_editor(self):
        self.assertIs(_assist_rows(0x0C)["beta"].air, False)
        self.assertIs(_assist_rows(0x17)["alpha"].air, False)  # Viper Beam: `viper_ck` gives 0 and `com_viper_0..2` are not read (`src/s_pl17.c:35-38,185`)
        self.assertIsNone(_assist_rows(0x07)["gamma"].air)  # Drill Claw: no check value to compare (`drill_ck`, `src/s_pl07.c:180`)


@need_disc
class RunningHyakuretsutouJobTests(unittest.TestCase):
    """Silver Samurai's Running Hyakuretsutou starts only out of a running Hyakuretsutou: `dash_ck` wants `N_SPECIAL`, the
    `pl2f_sp_rapid` move and `dash_timer > 0` (`src/s_pl2f.c:265-277`), which `rapid_init` and `rapid_move` set (`:1081`, `:1101`).
    From neutral, `6,6+LP` is a plain 5LP. The job starts the Hyakuretsutou with its command (`com_rapid`, `:84`) and the forward
    tap in the prelude, so the job's own press is the last key of `com_dash` (`:78`) and the meter sees the dash from its first tick."""

    def test_the_job_starts_the_dash_out_of_the_hyakuretsutou(self):
        data0 = fd.load_char_binary(REPO, 0, DISC)
        page = gm.build_page(REPO, 0x2F, DISC, ref_damage=fd.damage_durations(data0), bounce_rules=gm.c_data.parse_bounce_rules(REPO))
        row = {r.move_id: r for r in page.rows}["sp_dash:*"]
        self.assertEqual(row.setup, "close,pre:623+LP;6|0")
        self.assertEqual(row.measure_input, "6+LP")
        self.assertEqual(row.input, "6,6+P")  # the page still shows the move's command


if __name__ == "__main__":
    unittest.main()
