"""Tests for the binary frame-data engine (move_editor/frame_data.py) and the movelist generator (gen_movelists.py).

Run from the repository root or from tools/:

    python -m unittest tools/test_movelists.py -v
    python -m unittest test_movelists -v

Tests that need the disc's PLXX_DAT.BIN files (ports/build-dist/disc) skip themselves when the folder is missing.
"""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

TOOLS = Path(__file__).resolve().parent
REPO = TOOLS.parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

import gen_movelists as gm  # noqa: E402
import measure_movelists as mm  # noqa: E402
from move_editor import frame_data as fd, move_catalog as mc  # noqa: E402
from move_editor.c_data import CGFrame, FrameBox  # noqa: E402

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
        text = self.outs.jobs.read_text(encoding="utf-8").splitlines()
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
        for l in self.outs.jobs.read_text(encoding="utf-8").splitlines():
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
                jobs = (Path(d) / "tools/movelist_measure_jobs.txt").read_text(encoding="utf-8")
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


class HitStopProgressTests(unittest.TestCase):
    """During hit stop `pl_frame_jump` (`pl_sub.c:1591-1612`) keeps stepping the attacker's animation through frames
    whose prm is 0x80; the ticks it steps are ticks the attacker no longer has to recover."""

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

    def test_a_prm_with_a_low_nibble_does_not_step(self):
        # measured: a frame 0x81 or 0x82 (a jump back in `pl_frame_jump`) leaves the attacker where it is, in all 40
        # such normals that do not also carry a startup or hit-tick mismatch
        rows = self.rows((2, 0x80), (5, 0x81), (4, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 0, 10), 2)
        rows = self.rows((2, 0x82), (4, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 0, 10), 0)

    def test_a_forward_jump_frame_does_not_step(self):
        rows = self.rows((2, 0x80), (3, 0xD0), (4, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 0, 10), 2)

    def test_the_next_frame_with_the_same_prm_goes_on(self):
        rows = self.rows((2, 0x80), (3, 0x80), (4, 0x81), (4, 0x00))
        self.assertEqual(fd.hit_stop_gain(rows, 0, 10), 5)

    def test_an_unmodelled_jump_changes_nothing(self):
        rows = ((2, 0x80, 0x80), (4, 0x00, 0))  # the end flag goes to loop_ofs, which the table does not hold
        self.assertEqual(fd.hit_stop_gain(rows, 0, 5), 0)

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
        data = json.loads((out / "docs/movelists/mismatches.json").read_text(encoding="utf-8"))
        ids = {e["move_id"]: e for e in data}
        self.assertNotIn("norm_5lp", ids)
        self.assertIn("norm_5mp", ids)
        self.assertEqual(ids["norm_5mp"]["deltas"]["st"], 1)
        self.assertEqual(ids["norm_5hp"]["status"], "NO_HIT")
        md = (out / "docs/movelists/mismatches.md").read_text(encoding="utf-8")
        self.assertIn("Stand MP", md)
        self.assertEqual(gm.main(["--chars", "00", "--out-root", str(out), "--check"]), 0)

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
    def merge(row_values, measured_values, adv_dash=("hit", "blk")):
        row = gm.Row("Normals", "Jump LK", "j.LK", move_id="norm_jlk", src="C", adv_dash=adv_dash, **row_values)
        page = gm.CharPage(0, "Ryu", rows=[row])
        st, act, rec, hit, blk = measured_values
        res = gm.Measured(0, "norm_jlk", "OK", st, act, "-", rec, hit, blk, "")
        return row, gm.merge_measured([page], [res])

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


@need_disc
class HitRowFromTablesOrAnimationTests(unittest.TestCase):
    """These moves hit, but the code that gives them their hit row can't be read as one number: Dan's Danku takes it from
    the animation's mark (`s_pl23.c:1530,1533` `atck_no = cg_flag1 (+ 28)`), Thanos's Titan Crush (`s_pl36.c:817`) and Mega Man's upper
    (`s_pl1c.c:2212`, `:2325`) from a table indexed by the power level. The override says "attack", so the page measures
    them in game instead of listing them as the time P1 is busy."""

    @classmethod
    def setUpClass(cls):
        data0 = fd.load_char_binary(REPO, 0, DISC)
        ref_damage = fd.damage_durations(data0)
        bounce = gm.c_data.parse_bounce_rules(REPO)
        cls.rows = {}
        for cid in (0x23, 0x36, 0x1C):
            page = gm.build_page(REPO, cid, DISC, bounce_rules=bounce, ref_damage=ref_damage)
            cls.rows[cid] = {r.move_id: r for r in page.rows}

    MOVES = (
        (0x23, "sp_danku:LK"), (0x23, "sp_danku:HK"), (0x23, "sp_jdanku:LK"), (0x23, "sp_jdanku:HK"),
        (0x36, "sp_titan:LP"), (0x36, "sp_titan:HP"), (0x1C, "sp_upper:LP"), (0x1C, "sp_upper:HP"),
    )

    def test_they_are_measured_as_attacks(self):
        for cid, move_id in self.MOVES:
            with self.subTest(move_id=move_id):
                row = self.rows[cid][move_id]
                self.assertFalse(row.non_attack)
                self.assertEqual(row.guard, "auto")
                self.assertNotIn("non_attack", row.setup.split(","))

    def test_the_override_files_load_and_save_unchanged(self):
        for cid in (0x23, 0x36, 0x1C):
            with self.subTest(cid=cid):
                path = mc.override_path(cid)
                self.assertEqual(path.read_text(encoding="utf-8"), mc.dump_overrides(mc.load_overrides(cid)))


@need_disc
class HitRowFromTablesOrAnimationTests(unittest.TestCase):
    """These moves hit, but the code that gives them their hit row can't be read as one number: Dan's Danku takes it from
    the animation's mark (`s_pl23.c:1530,1533` `atck_no = cg_flag1 (+ 28)`), Thanos's Titan Crush (`s_pl36.c:817`) and Mega Man's upper
    (`s_pl1c.c:2212`, `:2325`) from a table indexed by the power level. The override says "attack", so the page measures
    them in game instead of listing them as the time P1 is busy."""

    @classmethod
    def setUpClass(cls):
        data0 = fd.load_char_binary(REPO, 0, DISC)
        ref_damage = fd.damage_durations(data0)
        bounce = gm.c_data.parse_bounce_rules(REPO)
        cls.rows = {}
        for cid in (0x23, 0x36, 0x1C):
            page = gm.build_page(REPO, cid, DISC, bounce_rules=bounce, ref_damage=ref_damage)
            cls.rows[cid] = {r.move_id: r for r in page.rows}

    MOVES = (
        (0x23, "sp_danku:LK"), (0x23, "sp_danku:HK"), (0x23, "sp_jdanku:LK"), (0x23, "sp_jdanku:HK"),
        (0x36, "sp_titan:LP"), (0x36, "sp_titan:HP"), (0x1C, "sp_upper:LP"), (0x1C, "sp_upper:HP"),
    )

    def test_they_are_measured_as_attacks(self):
        for cid, move_id in self.MOVES:
            with self.subTest(move_id=move_id):
                row = self.rows[cid][move_id]
                self.assertFalse(row.non_attack)
                self.assertEqual(row.guard, "auto")
                self.assertNotIn("non_attack", row.setup.split(","))

    def test_the_override_files_load_and_save_unchanged(self):
        for cid in (0x23, 0x36, 0x1C):
            with self.subTest(cid=cid):
                path = mc.override_path(cid)
                self.assertEqual(path.read_text(encoding="utf-8"), mc.dump_overrides(mc.load_overrides(cid)))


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
    """gen_movelists merges <out_root>/tools/movelist_measured.txt on its own."""

    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.out = Path(d.name)
        (self.out / "tools").mkdir()
        self.measured = self.out / "tools" / "movelist_measured.txt"

    def rows(self):
        text = (self.out / "ports/port/dist/movelists/char_00.ml").read_text(encoding="utf-8")
        return {l.split("\t")[2]: l.split("\t") for l in text.splitlines() if l.startswith("MOVE")}

    def write(self, *lines):
        self.measured.write_text(gm.RES_MAGIC + "\n" + "\n".join(lines) + "\n", encoding="utf-8")

    def test_file_in_out_root_is_merged(self):
        self.write("RES\t00\tnorm_5mp\tOK\t7\t6\t6\t16\t-3\t-8\t")
        self.assertEqual(gm.main(["--chars", "00", "--out-root", str(self.out)]), 0)
        self.assertEqual(self.rows()["Stand MP"][9], "M")
        self.assertTrue((self.out / "docs/movelists/mismatches.json").exists())

    def test_no_measured_keeps_computed_values(self):
        self.write("RES\t00\tnorm_5mp\tOK\t7\t6\t6\t16\t-3\t-8\t")
        self.assertEqual(gm.main(["--chars", "00", "--out-root", str(self.out), "--no-measured"]), 0)
        self.assertEqual(self.rows()["Stand MP"][9], "C")
        self.assertFalse((self.out / "docs/movelists/mismatches.json").exists())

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
        return self.outs.jobs.read_text(encoding="utf-8").splitlines()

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
        cls.jobs = cls.outs.jobs.read_text(encoding="utf-8").splitlines()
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
        self.assertIn("Invuln:1-7F", self.move(0x06, "Gene Splice")[-1])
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


class FullPageBatchCTests(unittest.TestCase):
    """p5-4c: sixteen more curated pages, `command_names`, Start moves, the PP/KK/Start button guard and the harness fixes."""

    PAGES = (0x01, 0x02, 0x03, 0x04, 0x07, 0x08, 0x09, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13)

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name)
        gm.main(["--no-measured", "--out-root", str(cls.out)])
        cls.outs = gm.Outputs.under(cls.out)
        cls.jobs = cls.outs.jobs.read_text(encoding="utf-8").splitlines()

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
            for key, mv in mc.load_overrides(char_id).get("moves", {}).items():
                if mv.get("name"):
                    self.assertTrue(any(n.startswith(mv["name"]) for n in names), (char_id, key, mv["name"]))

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
            jobs = dist / "jobs.txt"
            jobs.write_text(self.JOBS, encoding="utf-8")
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
            self.assertEqual(sorted(p.name for p in dist.iterdir()), ["jobs.txt"])  # temp files removed


class FullPageBatchDTests(unittest.TestCase):
    """p5-4d: twelve more curated pages (SonSon to Dhalsim), forced measures and non_attack summon, stance and throw moves."""

    PAGES = (0x14, 0x15, 0x16, 0x1B, 0x1C, 0x1D, 0x1F, 0x20, 0x22, 0x23, 0x24, 0x25)

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name)
        gm.main(["--no-measured", "--out-root", str(cls.out)])
        cls.outs = gm.Outputs.under(cls.out)
        cls.jobs = cls.outs.jobs.read_text(encoding="utf-8").splitlines()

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
            for key, mv in mc.load_overrides(char_id).get("moves", {}).items():
                if mv.get("name"):
                    self.assertTrue(any(n.startswith(mv["name"]) for n in names), (char_id, key, mv["name"]))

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
            (0x1B, "Chun-Li", "cmd_6_hp"),
            (0x1B, "Chun-Li", "sp_shichisei:*"),
            (0x22, "Sakura", "sp_shinkuu:*"),
            (0x24, "Cammy", "sp_spike:LK"),
            (0x24, "Cammy", "sp_killerbee:*"),
            (0x25, "Dhalsim", "sp_inferno:*"),
            (0x1D, "Roll", "sp_buster:*"),
            (0x1F, "B.B. Hood", "sp02:*"),
        ):
            self.assertFalse(self.job(key, f"CHAR	{char_id:02x}	{name}").endswith("skip"), (name, key))

    def test_counter_and_throw_properties(self):
        revenge = [l for l in self.ml(0x24) if l.startswith("MOVE	") and "Cannon Revenge" in l]
        self.assertTrue(revenge and all("Counter" in l for l in revenge))
        hell = [l for l in self.ml(0x20) if l.startswith("MOVE	") and "Hell Cat" in l]
        self.assertTrue(hell and all("Throw" in l for l in hell))

    def test_measured_file_has_no_failed_row_for_the_twelve(self):
        path = Path(__file__).resolve().parent / "movelist_measured.txt"
        bad = []
        seen = set()
        for line in path.read_text(encoding="utf-8").splitlines():
            f = line.split("	")
            if f[0] == "RES" and int(f[1], 16) in self.PAGES:
                seen.add(f[1])
                if f[3] in ("NO_ATTACK", "TIMEOUT", "UNSELECTABLE"):
                    bad.append((f[1], f[2], f[3]))
        self.assertEqual(len(seen), 12)
        self.assertEqual(bad, [])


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
        cls.jobs = cls.outs.jobs.read_text(encoding="utf-8").splitlines()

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
            for key, mv in over.get("moves", {}).items():
                if mv.get("name"):
                    self.assertTrue(any(n.startswith(mv["name"]) for n in names), (char_id, key, mv["name"]))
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

    def test_dead_commands_are_listed_but_skipped(self):
        for char_id, key in ((0x2F, "sp_bushin:*"), (0x31, "sp_hmetamor:*"), (0x39, "sp_fatal:*"), (0x39, "sp_charge:*")):
            self.assertTrue(self.job(char_id, key).endswith("skip"), (char_id, key))
        names = " ".join(l for l in self.ml(0x39) if l.startswith("MOVE	"))
        self.assertIn("Fatal Claw (not used)", names)
        self.assertIn("Berserker Charge (not used)", names)

    def test_forced_measures_make_blank_moves_measurable(self):
        for char_id, key in (
            (0x2A, "sp_lstorm:*"),
            (0x2A, "sp_hail:*"),
            (0x2A, "cmd_hp_lk"),
            (0x30, "sp_coil:*"),
            (0x30, "sp_jcoil:*"),
            (0x30, "sp_strike:*"),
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
        path = Path(__file__).resolve().parent / "movelist_measured.txt"
        bad = []
        seen = set()
        for line in path.read_text(encoding="utf-8").splitlines():
            f = line.split("	")
            if f[0] != "RES":
                continue
            char_id = int(f[1], 16)
            if char_id in self.PAGES:
                seen.add(char_id)
            if f[3] in ("NO_ATTACK", "TIMEOUT"):
                bad.append((f[1], f[2], f[3]))
            if f[3] == "UNSELECTABLE" and char_id not in self.ABYSS:
                bad.append((f[1], f[2], f[3]))
        self.assertEqual(seen, set(self.PAGES))
        self.assertEqual(bad, [])


if __name__ == "__main__":
    unittest.main()
