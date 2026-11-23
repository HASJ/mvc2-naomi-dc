"""Tests for `char_props`: reading every character's movement and body properties, patching them, and checking the
derived jump height against a headless HOP_TRACE run of the PC port."""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import char_props as cp
from move_editor import src_stage
from move_editor.src_patch import SrcPatchError
from move_editor.src_stage import SrcOp

REPO = Path(__file__).resolve().parents[2]
CHARS = range(0x3B)


def temp_repo(char_id: int) -> Path:
    """A scratch copy of the source files the properties of one character use (plus those the stage copies)."""
    tmp = Path(tempfile.mkdtemp(prefix="mvc2_char_props_"))
    for rel in src_stage.stage_files(char_id):
        src = REPO / rel
        if src.exists():
            (tmp / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src, tmp / rel)
    return tmp


class ReadTests(unittest.TestCase):
    def test_01_every_character_reads(self) -> None:
        """All 59 characters read; every one has the same property ids, each inside its C type, with a read site."""
        ids = None
        for c in CHARS:
            r = cp.read_character(REPO, c)
            this = [p.id for p in r.props]
            self.assertEqual(len(this), len(set(this)), f"{c:#04x}: duplicate property ids")
            if ids is None:
                ids = this
            self.assertEqual(this, ids, f"{c:#04x}: a different set of properties")
            for p in r.props:
                self.assertTrue(p.lo <= p.value <= p.hi, f"{c:#04x} {p.id} = {p.value} is outside {p.ctype}")
                self.assertTrue(p.read_at, f"{c:#04x} {p.id} has no read site")
                self.assertTrue(p.description and p.name and p.unit, f"{c:#04x} {p.id} lacks words")
                for site in p.read_at:
                    f, _, line = site.rpartition(":")
                    self.assertTrue((REPO / f).exists() and int(line) > 0, f"{c:#04x} {p.id}: bad site {site}")
            self.assertEqual(len(r.jumps), 9)
            self.assertTrue(all(j.peak >= 0 for j in r.jumps))
        self.assertIn("weight", ids)
        self.assertIn("airjump_n", ids)

    def test_02_known_values(self) -> None:
        """Spot checks against the source: Ryu's jump row, Strider's air jump count, Storm's air dash height."""
        ryu = cp.read_character(REPO, 0x00)
        self.assertEqual(
            [ryu.get(f"jump_neutral_{k}").value for k in ("rise", "grav", "dx", "ddx")], [2432, -108, 0, 0]
        )
        self.assertEqual(ryu.get("jump_fwd_dx").value, -960)
        self.assertEqual(ryu.get("airjump_n").value, 0)
        self.assertEqual(cp.read_character(REPO, 0x05).get("airjump_n").value, 1)
        self.assertEqual(cp.read_character(REPO, 0x1B).get("airjump_n").value, 2)
        self.assertEqual(ryu.get("dash_y").value, 0x3000)
        self.assertEqual(cp.read_character(REPO, 0x2A).get("dash_y").value, 0x3800)
        self.assertEqual(ryu.get("weight").value, 3)
        self.assertEqual(ryu.get("gauge").value, 32)
        self.assertEqual([ryu.get(f"airdash_{k}").value for k in range(3)], [2432, 48, 16])

    def test_03_air_dash_rows_and_families(self) -> None:
        """Each character has its own air dash row in the shape of its family; the unread columns say so."""
        fams = {c: cp.read_character(REPO, c).air_dash_family for c in CHARS}
        self.assertEqual(fams[0x00], "default")
        self.assertEqual(fams[0x0A], "rogue")
        self.assertEqual({c for c, f in fams.items() if f == "doom"}, {0x0F, 0x2E, 0x33})
        self.assertEqual({c for c, f in fams.items() if f == "storm"}, {0x25, 0x2A, 0x2C})
        self.assertEqual({c for c, f in fams.items() if f == "blackheart"}, {0x35})
        self.assertEqual({c for c, f in fams.items() if f == "own"}, set(cp.AIR_DASH_OWN))
        doom = cp.read_character(REPO, 0x0F)
        self.assertEqual([doom.get(f"airdash_{k}").value for k in range(3)], [1000, 10, 24])
        self.assertTrue(doom.get("airdash_0").used and not doom.get("airdash_3").used)
        bh = cp.read_character(REPO, 0x35)
        self.assertEqual([bh.get(f"airdash_{k}").value for k in (0, 1, 3, 4)], [2048, 48, 768, -32])
        self.assertTrue(bh.get("airdash_3").used and not bh.get("airdash_2").used)
        self.assertFalse(any(cp.read_character(REPO, 0x03).get(f"airdash_{k}").used for k in range(5)))

    def test_04_constants_and_read_only_have_places(self) -> None:
        """Every constant and read-only speed names a file and line that exist, and a constant's line holds its code."""
        for c in CHARS:
            r = cp.read_character(REPO, c)
            for k in r.constants:
                lines = (REPO / k.file).read_text(encoding="latin-1").splitlines()
                self.assertLessEqual(k.line, len(lines))
                if k.kind in ("dots", "raw", "frames"):
                    self.assertIn(k.id.rsplit(":", 1)[1], lines[k.line - 1], f"{c:#04x} {k.id}")
                self.assertTrue(k.description)
            for k in r.readonly:
                self.assertTrue((REPO / k.file).exists() and k.why, f"{c:#04x} {k.name}")
        sent = cp.read_character(REPO, 0x34)
        self.assertEqual([k.value for k in sent.constants if k.group == "Flight"], [8.0])
        self.assertEqual(len(cp.read_character(REPO, 0x0F).readonly) > 0, True)
        flight = [k for k in cp.read_character(REPO, 0x0F).readonly if k.group == "Flight"]
        self.assertEqual(len(flight), 1)
        self.assertIn("600", flight[0].expr)

    def test_05_jump_simulation(self) -> None:
        """A jump is stepped as pl_jump_move does: Ryu's neutral jump peaks at 239.5 units on frame 23 and lands on 47."""
        peak, frame, air = cp.simulate_jump(2432, -108)
        self.assertAlmostEqual(peak, 239.50, places=1)
        self.assertEqual((frame, air), (23, 47))
        # a super jump falls at its own rate after the top
        p2, _f, a2 = cp.simulate_jump(4096, -100, -80)
        self.assertGreater(p2, 600)
        self.assertGreater(a2, 60)


class TodaysBehaviourTests(unittest.TestCase):
    """The new per-character tables hold what the code did before them (AIR_JUMP_CK / AIR_JUMP2_CK and the jump table)."""

    def test_06_air_jump_tables_keep_the_old_behaviour(self) -> None:
        once = {0x05, 0x06, 0x0B, 0x16, 0x1F, 0x24, 0x1D}  # Strider, Cyclops, Cap, Marrow, BB Hood, Cammy, Roll
        twice = {0x08, 0x1B}  # Psylocke, Chun-Li
        for c in CHARS:
            r = cp.read_character(REPO, c)
            want = 2 if c in twice else 1 if c in once else 0
            self.assertEqual(r.get("airjump_n").value, want, f"{c:#04x}")
            for d in ("neutral", "fwd", "back"):
                for f in ("rise", "grav", "dx", "ddx"):
                    self.assertEqual(r.get(f"airjump_{d}_{f}").value, r.get(f"jump_{d}_{f}").value, f"{c:#04x} {d} {f}")


    def test_07_super_hop_tables_keep_the_old_constants(self) -> None:
        """hop_min_rise_tbl and hop_stop_tbl start as the two constants pl_hop_ck used (HOP_MIN_RISE 60.0 units = 28 dots,
        HOP_STOP_FRAMES 5), one number each for all 59 characters; the game reads them by pl_type and the stop is clamped
        to the range the editor allows."""
        for c in CHARS:
            r = cp.read_character(REPO, c)
            self.assertEqual(r.get("hop_min").value, 7168, f"{c:#04x}")
            self.assertEqual(r.get("hop_stop").value, 5, f"{c:#04x}")
        p = cp.read_character(REPO, 0x13)
        self.assertEqual(p.get("hop_min").dots, 28.0)
        self.assertAlmostEqual(p.get("hop_min").dots * cp.DOT_Y, 60.0, places=4)
        self.assertEqual(p.get("hop_min").read_at[0].split(":")[0], "src/pl_sub.c")
        self.assertEqual(p.get("hop_stop").read_at[0].split(":")[0], "src/pl_sub.c")
        sub = (REPO / "src" / "pl_sub.c").read_text(encoding="latin-1")
        self.assertRegex(sub, r"#define\s+HOP_STOP_MAX\s+0x3F")
        self.assertEqual((p.get("hop_stop").lo, p.get("hop_stop").hi), (1, 63))
        self.assertNotRegex(sub, r"HOP_STOP_FRAMES\s+\d|HOP_MIN_RISE\s+\d")  # the constants are gone

    def test_08_super_hop_steering_tables_copy_the_super_jump_ones(self) -> None:
        """hop_ctrl_tbl, hop_limit_tbl and hop_limit_up_tbl start as copies of sjump_ctrl_tbl, sjump_limit_tbl and
        sjump_limit_up_tbl, for all 59 characters, so a hop steers as it did before it had tables of its own. The game
        reads them in pl_sub.c, through the one gate pl_hop_steer_ck."""
        twins = (("hopctrl", "sjctrl", ("neutral_fwd", "neutral_back", "fwd_fwd", "fwd_back", "back_fwd", "back_back")),
                 ("hoplim", "sjlim", ("min", "max")), ("hoplim_up", "sjlim_up", ("min", "max")))
        for c in CHARS:
            r = cp.read_character(REPO, c)
            for hop, sj, fields in twins:
                for f in fields:
                    self.assertEqual(r.get(f"{hop}_{f}").value, r.get(f"{sj}_{f}").value, f"{c:#04x} {hop}_{f}")
        p = cp.read_character(REPO, 0x13)
        for pid in ("hopctrl_fwd_back", "hoplim_min", "hoplim_max", "hoplim_up_min", "hoplim_up_max"):
            self.assertEqual(p.get(pid).group, "Super Hop", pid)
            self.assertEqual(p.get(pid).read_at[0].split(":")[0], "src/pl_sub.c", pid)
            self.assertEqual((p.get(pid).lo, p.get(pid).hi), (-32768, 32767), pid)
        self.assertEqual(p.get("hoplim_min").dots, p.get("sjlim_min").dots)
        sub = (REPO / "src" / "pl_sub.c").read_text(encoding="latin-1")
        self.assertRegex(sub, r"static int pl_hop_steer_ck\(\s*PLAYER_WORK \*pl_w\s*\)\s*\{\s*return pl_w->sjump_flag && "
                              r"pl_w->hop_cool_cnt == HOP_COOL_WAIT && pl_w->hop_active")
        self.assertEqual(len(re.findall(r"pl_hop_steer_ck\( pl_w \)", sub)), 2)  # pl_jump_move and pl_sjump_ctrl
        # hop_active is set once, where the stop arms hop_cool_cnt, and cleared at each new rise
        self.assertEqual(len(re.findall(r"hop_active = 1", sub)), 1)
        act = (REPO / "src" / "pl_act.c").read_text(encoding="latin-1")
        main = (REPO / "src" / "pl_main.c").read_text(encoding="latin-1")
        damage = (REPO / "src" / "pl_dmg.c").read_text(encoding="latin-1")
        for source, names in ((act, ("pl_air_jump_ck", "pl_wall_jump_ck", "act_sjump", "act_air_recover")),
                              (main, ("act_change_out_recover", "pl_caught"))):
            for name in names:
                with self.subTest(reset=name):
                    body = re.search(rf"(?ms)^\w[^\n]*\b{name}\([^\n]+\)\n\{{(.*?)^\}}", source)
                    self.assertIsNotNone(body)
                    self.assertIn("pl_w->hop_active = 0", body.group(1))
        self.assertRegex(damage, r"dm_w->guard_cnt = 0\s*;\s*dm_w->hop_active = 0")


class PatchTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = temp_repo(0x00)
        self.addCleanup(shutil.rmtree, self.tmp, True)

    def snapshot(self) -> dict:
        return {rel: (self.tmp / rel).read_bytes() for rel in cp.files_for(0) if (self.tmp / rel).exists()}

    def test_10_table_round_trip(self) -> None:
        """Changing one property changes only that number (bytes outside it untouched); changing it back restores the
        files byte for byte."""
        before = self.snapshot()
        written = cp.set_property(self.tmp, 0x00, "walk_fwd", 1200)
        self.assertEqual(written, [self.tmp / "src" / "chrmove.c"])
        after = self.snapshot()
        self.assertEqual([k for k in before if before[k] != after[k]], ["src/chrmove.c"])
        a, b = before["src/chrmove.c"], after["src/chrmove.c"]
        self.assertEqual(len(b) - len(a), len(b"1200") - len(b"1024"))
        self.assertEqual(cp.read_character(self.tmp, 0x00).get("walk_fwd").value, 1200)
        # every other property of every character is unchanged
        for c in (0x00, 0x01, 0x3A):
            old, new = cp.read_character(REPO, c), cp.read_character(self.tmp, c)
            for p in old.props:
                if (c, p.id) != (0x00, "walk_fwd"):
                    self.assertEqual(new.get(p.id).value, p.value, f"{c:#04x} {p.id}")
        self.assertEqual(cp.set_property(self.tmp, 0x00, "walk_fwd", 1200), [])  # already that: no write
        cp.set_property(self.tmp, 0x00, "walk_fwd", 1024)
        self.assertEqual(self.snapshot(), before)

    def test_11_every_property_patches_and_restores(self) -> None:
        """Every property of Ryu and of the last character (the table ends) patches to a new value and back."""
        for c in (0x00, 0x3A, 0x0F, 0x35):
            tmp = temp_repo(c)
            self.addCleanup(shutil.rmtree, tmp, True)
            base = {rel: (tmp / rel).read_bytes() for rel in cp.files_for(c) if (tmp / rel).exists()}
            r = cp.read_character(tmp, c)
            for p in r.props:
                if not p.used:
                    continue
                new = min(p.hi, p.value + 1) if p.value < p.hi else p.value - 1
                cp.set_property(tmp, c, p.id, new)
                got = cp.read_character(tmp, c)
                self.assertEqual(got.get(p.id).value, new, f"{c:#04x} {p.id}")
                others = [(q.id, q.value) for q in got.props if q.id != p.id]
                self.assertEqual(others, [(q.id, q.value) for q in r.props if q.id != p.id], f"{c:#04x} {p.id}")
                cp.set_property(tmp, c, p.id, p.value)
                self.assertEqual(
                    {rel: (tmp / rel).read_bytes() for rel in base}, base, f"{c:#04x} {p.id} did not restore"
                )

    def test_12_refusals_write_nothing(self) -> None:
        before = self.snapshot()
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x00, "no_such_property", 1)
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x00, "walk_fwd", 40000)  # does not fit a Sint16
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x00, "walk_fwd", 1.5)
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x00, "weight", -1)  # Uint8
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x00, "airjump_n", 3)
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x00, "hop_stop", 0)  # 0 would divide by zero in pl_hop_ck
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x00, "hop_stop", 64)  # 0x40 is the hit lock in hop_stop_cnt
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x00, "hop_min", -1)
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x00, "hopctrl_fwd_back", 40000)  # does not fit a Sint16
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x00, "hoplim_up_max", 1.5)
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x3B, "hoplim_min", -1)  # no 60th character
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x00, "airdash_3", 5)  # the default hop does not read this number
        with self.assertRaises(SrcPatchError):
            cp.set_property(self.tmp, 0x3B, "walk_fwd", 1)
        self.assertEqual(self.snapshot(), before)

    def test_13_hex_and_crlf_are_kept(self) -> None:
        """air_dash_y_tbl is written in hex: a patched value keeps the form. A CRLF file keeps its line endings."""
        cp.set_property(self.tmp, 0x00, "dash_y", 0x3400)
        text = (self.tmp / "src" / "chrmove.c").read_text(encoding="latin-1")
        self.assertRegex(text, r"air_dash_y_tbl\[[^\]]*\]\s*=\s*\{\s*0x3400,")
        path = self.tmp / "src" / "chrmove.c"
        path.write_bytes(path.read_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n"))
        n = path.read_bytes().count(b"\r\n")
        cp.set_property(self.tmp, 0x00, "walk_back", -700)
        self.assertEqual(path.read_bytes().count(b"\r\n"), n)
        self.assertEqual(path.read_bytes().count(b"\n"), n)
        self.assertEqual(cp.read_character(self.tmp, 0x00).get("walk_back").value, -700)

    def test_14_constant_round_trip(self) -> None:
        """A dash speed written as DOT_X( 8.0f ) in Ryu's code patches to the new size and back, keeping its sign flip."""
        r = cp.read_character(self.tmp, 0x00)
        k = next(x for x in r.constants if x.group == "Dash" and x.unit == "dots/frame" and x.axis == "x" and x.value == 8.0)
        path = self.tmp / k.file
        before = path.read_bytes()
        cp.set_constant(self.tmp, 0x00, k.id, 9.5)
        line = path.read_text(encoding="latin-1").splitlines()[k.line - 1]
        self.assertEqual(line.count("DOT_X( 9.5f )"), 2, line)
        self.assertEqual(cp.read_character(self.tmp, 0x00).constant(k.id).value, 9.5)
        cp.set_constant(self.tmp, 0x00, k.id, 8)
        self.assertEqual(path.read_bytes(), before)
        # a raw float constant (an acceleration written as a number) converts through the dot size
        acc = next(x for x in r.constants if x.kind == "raw" and x.axis == "x")
        cp.set_constant(self.tmp, 0x00, acc.id, acc.value * 2)
        got = cp.read_character(self.tmp, 0x00).constant(acc.id).value
        self.assertAlmostEqual(got, acc.value * 2, places=5)
        with self.assertRaises(SrcPatchError):
            cp.set_constant(self.tmp, 0x00, k.id, -3)
        with self.assertRaises(SrcPatchError):
            cp.set_constant(self.tmp, 0x00, "nope:src/s_pl00.c:1:spd.x", 3)

    def test_15_own_air_dash_tables_and_flight(self) -> None:
        """Morrigan's and Ken's own air dash tables and Sentinel's flight speed patch and restore."""
        for c, expect in ((0x03, "Air dash"), (0x27, "Air dash"), (0x34, "Flight")):
            tmp = temp_repo(c)
            self.addCleanup(shutil.rmtree, tmp, True)
            base = {rel: (tmp / rel).read_bytes() for rel in cp.files_for(c) if (tmp / rel).exists()}
            r = cp.read_character(tmp, c)
            ks = [k for k in r.constants if k.group == expect and k.kind in ("table", "flight")]
            self.assertTrue(ks, f"{c:#04x} has no {expect} table constants")
            k = ks[0]
            new = k.value + 1
            cp.set_constant(tmp, c, k.id, new)
            self.assertAlmostEqual(cp.read_character(tmp, c).constant(k.id).value, new, places=4)
            cp.set_constant(tmp, c, k.id, k.value)
            self.assertEqual({rel: (tmp / rel).read_bytes() for rel in base}, base)


class StageTests(unittest.TestCase):
    def test_20_stage_op_preflight_commit(self) -> None:
        """A property is staged as a SrcOp: the mirror shows it, the real files stay until commit, an op that no longer
        applies is refused by preflight."""
        tmp = temp_repo(0x05)
        self.addCleanup(shutil.rmtree, tmp, True)
        stage = src_stage.SrcStage(tmp, 0x05)
        self.addCleanup(stage.close)
        orig = (tmp / "src" / "chrmove.c").read_bytes()
        self.assertIn("prop", src_stage.KINDS)
        written = stage.apply(SrcOp("prop", "airjump_n", value=2))
        self.assertEqual(len(written), 1)
        self.assertEqual(stage.properties().get("airjump_n").value, 2)
        self.assertEqual(cp.read_character(tmp, 0x05).get("airjump_n").value, 1)
        self.assertEqual((tmp / "src" / "chrmove.c").read_bytes(), orig)
        self.assertEqual(stage.backup_files(), [tmp / "src" / "chrmove.c"])
        with self.assertRaises(SrcPatchError):
            stage.apply(SrcOp("prop", "airjump_n", value=9))
        self.assertEqual(len(stage.ops), 1)
        stage.preflight()
        self.assertEqual(stage.commit(), [tmp / "src" / "chrmove.c"])
        self.assertEqual(cp.read_character(tmp, 0x05).get("airjump_n").value, 2)
        # staged on a changed file: preflight still passes (the property is found by name), a missing table is refused
        stage.reset(())
        stage.apply(SrcOp("prop", "walk_fwd", value=900))
        (tmp / "src" / "chrmove.c").write_bytes(b"/* emptied */\n")
        with self.assertRaises(SrcPatchError):
            stage.preflight()


@unittest.skipUnless(
    shutil.which("pwsh") and (REPO / "ports" / "build-dist" / "mvc2dc.exe").exists() and not os.environ.get("MVC2_SKIP_HOP_TRACE"),
    "needs pwsh and the installed PC port (ports/build-dist/mvc2dc.exe); set MVC2_SKIP_HOP_TRACE to skip",
)
class HopTraceTests(unittest.TestCase):
    def test_30_ryu_neutral_jump_peak_matches_hop_trace(self) -> None:
        """A headless run (minimized, unfocused, ports/tools/hop_trace.ps1) of Ryu's neutral jump: the highest HOPTRACE
        height equals the peak `read_character` derives from the table."""
        log = Path(tempfile.mkdtemp(prefix="mvc2_hop_")) / "hop.log"
        self.addCleanup(shutil.rmtree, log.parent, True)
        script = REPO / "ports" / "tools" / "hop_trace.ps1"
        subprocess.run(
            [
                "pwsh", "-NoProfile", "-NonInteractive", "-WindowStyle", "Hidden", "-File", str(script),
                "-Press", "4900+5:up,4920+3:up", "-Frames", "5200", "-Menu", "-Point", "00", "-LogOut", str(log),
            ],
            check=True, capture_output=True, timeout=600,
        )
        rows = re.findall(r"HOPTRACE n=\d+ f=\d+ pl=00 act=\d+ sj=0 y=(-?[\d.]+) sx=(-?[\d.]+) sy=(-?[\d.]+)", log.read_text(errors="replace"))
        self.assertGreater(len(rows), 30)
        peak = max(float(y) for y, _sx, _sy in rows)
        want = cp.read_character(REPO, 0x00).jumps[0]  # neutral
        self.assertEqual((want.kind, want.direction), ("jump", "neutral"))
        self.assertAlmostEqual(peak, want.peak, delta=0.01)
        # the rise speed of the first frame after the step: rise - gravity
        first_sy = float(rows[0][2])
        self.assertAlmostEqual(first_sy, want.rise_speed + want.gravity, delta=0.002)


if __name__ == "__main__":
    unittest.main()
