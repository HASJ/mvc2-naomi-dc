"""Tests for `nml_cancels`: the per-move normal-into-normal cancel rules (`NML_CANCEL_RULES_BEGIN/END` in
src/pl_com.c), their SrcStage op, and that the Python encoding matches the C macros."""

from __future__ import annotations

import re
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import nml_cancels as nc
from move_editor import src_stage
from move_editor.nml_cancels import NmlRule
from move_editor.src_patch import SrcPatchError
from move_editor.src_stage import SrcOp

REPO = Path(__file__).resolve().parents[2]
RYU, KEN = 0x00, 0x01

_REGION = re.compile(r"(/\*\s*NML_CANCEL_RULES_BEGIN\s*\*/).*?(/\*\s*NML_CANCEL_RULES_END\s*\*/)", re.S)


def temp_repo(char_id: int = RYU, empty: bool = True, crlf: bool = False) -> Path:
    """A scratch copy of the files a character's rules read, with the rule region emptied (the shipped table is
    empty; a scratch rule in the working tree must not change these tests)."""
    tmp = Path(tempfile.mkdtemp(prefix="mvc2_nml_"))
    for rel in src_stage.stage_files(char_id):
        src = REPO / rel
        if src.exists():
            (tmp / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src, tmp / rel)
    p = tmp / "src" / "pl_com.c"
    text = p.read_bytes().decode("utf-8", errors="replace").replace("\r\n", "\n")
    if empty:
        text = _REGION.sub(lambda m: m.group(1) + "\n\t" + m.group(2), text, count=1)
    if crlf:
        text = text.replace("\n", "\r\n")
    p.write_bytes(text.encode("utf-8"))
    return tmp


class EncodingTests(unittest.TestCase):
    def test_01_macros_match_the_c_source(self) -> None:
        """The stance, button, strength and direction values the editor writes are the ones pl_com.c defines."""
        text = (REPO / "src" / "pl_com.c").read_text(encoding="utf-8", errors="replace")
        defs = {m.group(1): int(m.group(2), 0) for m in re.finditer(r"#define\s+(NML_\w+)\s+(0x[0-9a-fA-F]+|\d+)\b", text)}
        hdr = (REPO / "include" / "pl_def.h").read_text(encoding="utf-8", errors="replace")
        stance = {m.group(1): int(m.group(2)) for m in re.finditer(r"#define\s+(STANCE_\w+)\s+(\d+)", hdr)}
        for i, sym in enumerate(nc.STANCE_SYMS):  # NML_STAND is STANCE_STAND, and so on
            self.assertRegex(text, rf"#define\s+{sym}\s+STANCE_")
            self.assertEqual(stance["STANCE_" + sym[4:]], i, sym)
        for i, sym in enumerate(nc.PK_SYMS):
            self.assertEqual(defs[sym], i, sym)
        for i, sym in enumerate(nc.LEVEL_SYMS):
            self.assertEqual(defs[sym], i, sym)
        for sym, bit in nc.DIR_SYMS:
            self.assertEqual(defs[sym], bit, sym)
        self.assertEqual(defs["NML_DIR_ANY"], nc.DIR_ANY)

    def test_02_tgt_is_the_shared_atck_no(self) -> None:
        """NML_TGT( stance, pk, level ) is the atck_no of the plain normal (0x00..0x11 in the game's order)."""
        order = [(s, p, l) for s in range(3) for p in range(2) for l in range(3)]
        for want, parts in enumerate(order):
            self.assertEqual(nc.tgt_value(*parts), want)
            self.assertEqual(nc.tgt_parts(want), parts)

    def test_03_shipped_table_is_empty(self) -> None:
        """No rule ships, so the build plays the same as before."""
        self.assertEqual(nc.read_rules(REPO), {})


class ReadWriteTests(unittest.TestCase):
    def setUp(self) -> None:
        self.root = temp_repo()
        self.addCleanup(shutil.rmtree, self.root, True)

    def test_01_empty_region_reads_nothing(self) -> None:
        self.assertEqual(nc.read_rules(self.root), {})

    def test_02_round_trip(self) -> None:
        rules = [
            NmlRule(0x12, nc.tgt_value(1, 0, 2), nc.DIR_ANY),
            NmlRule(0x12, nc.tgt_value(1, 1, 2), nc.DIR_N | nc.DIR_B),
            NmlRule(0x13, nc.tgt_value(1, 0, 2), nc.DIR_ANY),
        ]
        written = nc.set_rules(self.root, RYU, rules)
        self.assertEqual([p.name for p in written], ["pl_com.c"])
        got = nc.read_rules(self.root)[RYU]
        self.assertEqual([(r.src, r.tgt, r.dirs) for r in got], [(r.src, r.tgt, r.dirs) for r in rules])
        text = (self.root / "src" / "pl_com.c").read_text(encoding="utf-8")
        self.assertIn("{ PL_RYU, 0x12, NML_TGT( NML_CROUCH, NML_P, NML_H ), NML_DIR_ANY },", text)
        self.assertIn("NML_DIR_N | NML_DIR_B", text)

    def test_03_other_characters_rows_are_kept(self) -> None:
        nc.set_rules(self.root, RYU, [NmlRule(0x00, 8)])
        nc.set_rules(self.root, KEN, [NmlRule(0x02, 11, nc.DIR_F)])
        nc.set_rules(self.root, RYU, [NmlRule(0x01, 9)])  # replaces Ryu's, keeps Ken's
        got = nc.read_rules(self.root)
        self.assertEqual([(r.src, r.tgt) for r in got[RYU]], [(0x01, 9)])
        self.assertEqual([(r.src, r.tgt, r.dirs) for r in got[KEN]], [(0x02, 11, nc.DIR_F)])

    def test_04_clearing_a_character_removes_only_their_rows(self) -> None:
        nc.set_rules(self.root, RYU, [NmlRule(0x00, 8)])
        nc.set_rules(self.root, KEN, [NmlRule(0x02, 11)])
        nc.set_rules(self.root, RYU, [])
        self.assertEqual(set(nc.read_rules(self.root)), {KEN})
        nc.set_rules(self.root, KEN, [])
        self.assertEqual(nc.read_rules(self.root), {})

    def test_05_no_change_writes_nothing(self) -> None:
        self.assertEqual(nc.set_rules(self.root, RYU, []), [])
        nc.set_rules(self.root, RYU, [NmlRule(0x00, 8)])
        self.assertEqual(nc.set_rules(self.root, RYU, [NmlRule(0x00, 8)]), [])

    def test_06_a_rule_with_no_direction_is_dropped(self) -> None:
        nc.set_rules(self.root, RYU, [NmlRule(0x00, 8, 0)])
        self.assertEqual(nc.read_rules(self.root), {})

    def test_07_only_the_region_changes_and_the_terminator_stays(self) -> None:
        p = self.root / "src" / "pl_com.c"
        before = p.read_text(encoding="utf-8")
        nc.set_rules(self.root, RYU, [NmlRule(0x00, 8)])
        after = p.read_text(encoding="utf-8")
        cut = lambda t: _REGION.sub("", t)
        self.assertEqual(cut(before), cut(after))
        self.assertIn("{ 0xff", after)

    def test_08_missing_markers_is_a_clear_error(self) -> None:
        p = self.root / "src" / "pl_com.c"
        p.write_text(p.read_text(encoding="utf-8").replace("NML_CANCEL_RULES_BEGIN", "X"), encoding="utf-8")
        with self.assertRaises(SrcPatchError):
            nc.set_rules(self.root, RYU, [NmlRule(0, 8)])

    def test_09_crlf_files_keep_crlf(self) -> None:
        root = temp_repo(crlf=True)
        self.addCleanup(shutil.rmtree, root, True)
        nc.set_rules(root, RYU, [NmlRule(0x00, 8)])
        raw = (root / "src" / "pl_com.c").read_bytes()
        self.assertNotIn(b"\n", raw.replace(b"\r\n", b""))
        self.assertEqual(len(nc.read_rules(root)[RYU]), 1)


class NormalsTests(unittest.TestCase):
    def setUp(self) -> None:
        self.root = temp_repo()
        self.addCleanup(shutil.rmtree, self.root, True)
        self.normals = {n.name: n for n in nc.normals(self.root, RYU)}

    def test_01_the_eighteen_plain_normals_are_listed(self) -> None:
        plain = [n for n in nc.normals(self.root, RYU) if not n.command]
        self.assertEqual(len(plain), 18)
        self.assertEqual([n.atck_nos for n in plain], [(i,) for i in range(18)])
        self.assertEqual([n.tgt for n in plain], list(range(18)))

    def test_02_ryu_command_normals(self) -> None:
        self.assertEqual(self.normals["6+HP"].atck_nos, (0x12, 0x13))  # two hits, two records
        self.assertTrue(self.normals["6+HP"].command)
        self.assertEqual(self.normals["6+HP"].tgt, nc.tgt_value(0, 0, 2))
        self.assertEqual(self.normals["6+HK"].atck_nos, (0x14,))

    def test_03_a_command_normal_takes_its_direction_from_the_plain_one(self) -> None:
        """6+HP takes forward, so 5HP is reached by neutral and back only."""
        self.assertEqual(self.normals["6+HP"].dirs, nc.DIR_F)
        self.assertEqual(self.normals["5HP"].dirs, nc.DIR_N | nc.DIR_B)
        self.assertEqual(self.normals["5LP"].dirs, nc.GROUND_DIRS)

    def test_04_jump_normals_tell_up_and_down_apart(self) -> None:
        self.assertEqual(self.normals["j.LP"].dirs, nc.DIR_ANY)
        self.assertEqual(self.normals["j.8MK"].dirs, nc.DIR_U)
        self.assertEqual(self.normals["j.MK"].dirs, nc.DIR_ANY & ~nc.DIR_U)

    def test_05_every_character_lists_without_error(self) -> None:
        for cid in range(0x3B):
            root = temp_repo(cid)
            try:
                ns = nc.normals(root, cid)
            finally:
                shutil.rmtree(root, True)
            self.assertGreaterEqual(len(ns), 18, cid)
            self.assertEqual(len({n.name for n in ns}), len(ns), f"{cid:02x}: duplicate names")


class NamesTests(unittest.TestCase):
    def setUp(self) -> None:
        self.root = temp_repo()
        self.addCleanup(shutil.rmtree, self.root, True)

    def test_01_rules_from_names(self) -> None:
        rules = nc.rules_from_names(self.root, RYU, {0x00: ["2HP", "2HK"]})
        self.assertEqual([(r.src, r.tgt, r.dirs) for r in rules], [(0, 8, nc.GROUND_DIRS), (0, 11, nc.GROUND_DIRS)])

    def test_02_a_multi_hit_source_gets_a_rule_per_hit(self) -> None:
        rules = nc.rules_from_names(self.root, RYU, {0x12: ["2HP"]})
        self.assertEqual(sorted(r.src for r in rules), [0x12, 0x13])

    def test_03_plain_and_command_names_of_one_target_merge(self) -> None:
        rules = nc.rules_from_names(self.root, RYU, {0x00: ["5HP", "6+HP"]})
        self.assertEqual(len(rules), 1)
        self.assertEqual(rules[0].tgt, nc.tgt_value(0, 0, 2))
        self.assertEqual(rules[0].dirs, nc.GROUND_DIRS)

    def test_04_names_for_is_the_inverse(self) -> None:
        rules = nc.rules_from_names(self.root, RYU, {0x00: ["5HP", "6+HP", "2HK"]})
        names = sorted(name for r in rules for name in nc.names_for(self.root, RYU, r))
        self.assertEqual(names, sorted(["5HP", "6+HP", "2HK"]))

    def test_05_unknown_name_raises(self) -> None:
        with self.assertRaises(SrcPatchError):
            nc.rules_from_names(self.root, RYU, {0x00: ["9ZZ"]})

    def test_06_light_and_medium_together_warn(self) -> None:
        rules = [NmlRule(0, nc.tgt_value(1, 0, 0)), NmlRule(0, nc.tgt_value(1, 0, 1))]
        self.assertEqual(len(nc.warnings(self.root, RYU, rules)), 1)
        self.assertEqual(nc.warnings(self.root, RYU, [NmlRule(0, nc.tgt_value(1, 0, 0))]), [])


class StageTests(unittest.TestCase):
    def setUp(self) -> None:
        self.root = temp_repo()
        self.addCleanup(shutil.rmtree, self.root, True)
        self.stage = src_stage.SrcStage(self.root, RYU)
        self.addCleanup(self.stage.close)
        self.op = SrcOp("nml", "rules", rules=(NmlRule(0x00, 8), NmlRule(0x00, 11)))

    def test_01_pl_com_is_in_the_staged_files(self) -> None:
        self.assertIn("src/pl_com.c", src_stage.stage_files(RYU))

    def test_02_staging_changes_the_mirror_only(self) -> None:
        self.stage.apply(self.op)
        self.assertEqual(len(nc.read_rules(self.stage.mirror)[RYU]), 2)
        self.assertEqual(nc.read_rules(self.root), {})
        self.assertEqual(self.stage.backup_files(), [self.root / "src" / "pl_com.c"])

    def test_03_commit_writes_the_real_file(self) -> None:
        self.stage.apply(self.op)
        self.stage.preflight()
        self.stage.commit()
        self.assertEqual(len(nc.read_rules(self.root)[RYU]), 2)

    def test_04_reset_replays_and_drops(self) -> None:
        self.stage.apply(self.op)
        self.stage.reset()
        self.assertEqual(nc.read_rules(self.stage.mirror), {})
        self.stage.reset((self.op,))
        self.assertEqual(len(nc.read_rules(self.stage.mirror)[RYU]), 2)

    def test_05_commit_keeps_rows_another_character_saved_meanwhile(self) -> None:
        self.stage.apply(self.op)
        nc.set_rules(self.root, KEN, [NmlRule(0x02, 11)])  # saved by another stage after this one was staged
        self.stage.commit()
        got = nc.read_rules(self.root)
        self.assertEqual(set(got), {RYU, KEN})

    def test_06_an_unchanged_op_is_not_kept(self) -> None:
        self.stage.apply(self.op)
        self.assertEqual(self.stage.apply(self.op), [])
        self.assertEqual(len(self.stage.ops), 1)


if __name__ == "__main__":
    unittest.main()
