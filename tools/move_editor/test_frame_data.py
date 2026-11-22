"""Tests of the public accessors of `frame_data` (`move_names`, `unison_entries`, `assist_type_names`).

Each one must equal the private helper it wraps, for all 59 characters, and the lists and dicts it returns must be
copies (changing one must not change what the next call sees).

Run from tools/:  python -m unittest move_editor.test_frame_data
"""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import frame_data as fd  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent
CHARS = range(0x3B)


def _private_unison(root: Path, char_id: int):
    """What `SrcStage.unison_entries` did before: `_c_function_body` + `_personal_moves`."""
    path = root / "src" / f"s_pl{char_id:02x}.c"
    if not path.exists():
        return {}
    body = fd._c_function_body(path.read_text(encoding="latin-1"), f"pl{char_id:02x}_sp_unison") or ""
    return fd._personal_moves(body, char_id)


class MoveNamesTests(unittest.TestCase):
    def test_equals_private_for_all_59(self) -> None:
        for cid in CHARS:
            with self.subTest(char=cid):
                self.assertEqual(fd.move_names(REPO, cid), fd._move_names(REPO, cid))

    def test_some_characters_have_names(self) -> None:
        self.assertGreater(sum(1 for c in CHARS if fd.move_names(REPO, c)), 50)

    def test_unknown_character_is_empty(self) -> None:
        self.assertEqual(fd.move_names(REPO, 0x7F), {})

    def test_returns_a_copy(self) -> None:
        cid = next(c for c in CHARS if fd.move_names(REPO, c))
        got = fd.move_names(REPO, cid)
        want = dict(got)
        got["zz_test_macro"] = "x"
        got.clear()
        self.assertEqual(fd.move_names(REPO, cid), want)


class UnisonEntriesTests(unittest.TestCase):
    def test_equals_private_for_all_59(self) -> None:
        for cid in CHARS:
            with self.subTest(char=cid):
                self.assertEqual(fd.unison_entries(REPO, cid), _private_unison(REPO, cid))

    def test_equals_the_stage_for_all_59(self) -> None:
        from move_editor import src_stage

        for cid in CHARS:
            stage = src_stage.SrcStage(REPO, cid)
            try:
                with self.subTest(char=cid):
                    self.assertEqual(fd.unison_entries(REPO, cid), stage.unison_entries())
            finally:
                stage.close()

    def test_entries_have_macro_and_level(self) -> None:
        found = 0
        for cid in CHARS:
            for entry, (macro, level) in fd.unison_entries(REPO, cid).items():
                found += 1
                self.assertIsInstance(entry, int)
                self.assertTrue(macro.startswith("pl"), macro)
                self.assertTrue(level is None or isinstance(level, int))
        self.assertGreater(found, 0)

    def test_silver_samurai_has_element_entries(self) -> None:
        entries = fd.unison_entries(REPO, 0x2F)  # Silver Samurai: slot 2 picks one of entries 2..5 by element
        self.assertEqual(sorted(entries), [0, 1, 2, 3, 4, 5], entries)
        self.assertEqual(sorted(fd.unison_entries(REPO, 0x31)), [0, 1, 2])  # Spiral: one entry per slot

    def test_missing_file_is_empty(self) -> None:
        with tempfile.TemporaryDirectory(prefix="fd_unison_") as tmp:
            self.assertEqual(fd.unison_entries(Path(tmp), 0), {})


class AssistTypeNamesTests(unittest.TestCase):
    def test_equals_private(self) -> None:
        self.assertEqual(fd.assist_type_names(REPO), fd._assist_types(REPO)[1])

    def test_names_have_no_type_suffix(self) -> None:
        names = fd.assist_type_names(REPO)
        self.assertGreater(len(names), 3)
        self.assertFalse(any(n.endswith(" Type") for n in names), names)

    def test_returns_a_copy(self) -> None:
        got = fd.assist_type_names(REPO)
        want = list(got)
        got.append("zz")
        got.clear()
        self.assertEqual(fd.assist_type_names(REPO), want)


def _cmd(char_id: int, command: str):
    """The command normal `command` of a character, or None."""
    return next((c for c in fd.extract_command_normals(REPO, char_id) if c.command == command), None)


class CommandNormalTests(unittest.TestCase):
    """`extract_command_normals` against the source of characters whose normals the plain reading missed."""

    def test_local_variables_wolverine_jump_down_hk(self) -> None:
        # s_pl07.c jump_kick: the branch only sets the locals `atck = 19; no = 5;`; the code after the switch
        # does `atck_no = atck` and `pl_char_set( pl_w, Char_Jump_K, no )`.
        cn = _cmd(0x07, "j.2HK")
        self.assertIsNotNone(cn, "Wolverine's j.2HK (the dive) is missing")
        self.assertEqual((cn.state, cn.atck_no), ("12:5", 19))

    def test_local_variables_wolverine_crouch_forward_hp(self) -> None:
        cn = _cmd(0x07, "3+HP")  # crouch_punch: `atck = 18; no = 5;` under KEY_FORWARD
        self.assertIsNotNone(cn)
        self.assertEqual((cn.state, cn.atck_no), ("9:5", 18))

    def test_plain_normal_is_the_cases_own_not_group_and_case_number(self) -> None:
        # s_pl00.c jump_kick case 1: the plain MK is 20:4; Up + MK is 12:1, which is also (group, case) of the
        # function. It was dropped as "the plain normal".
        cn = _cmd(0x00, "j.8MK")
        self.assertIsNotNone(cn)
        self.assertEqual(cn.state, "12:1")
        hk = _cmd(0x00, "j.8HK")  # case 2: the plain HK is 20:5 (pl00_at_jump_hk_b); Up + HK is 12:2
        self.assertIsNotNone(hk)
        self.assertEqual(hk.state, "12:2")

    def test_height_test_is_a_condition_note(self) -> None:
        # Wolverine's dive needs `pos.y - ground_y > 240`; the name says so.
        cn = _cmd(0x07, "j.2HK")
        self.assertEqual(cn.condition, "high")
        self.assertTrue(cn.name.endswith("(high)"), cn.name)
        # Doom's j.2HK needs `pos.y > ground_y + DOT_Y( 64.0f )`.
        self.assertEqual(_cmd(0x0F, "j.2HK").condition, "high")

    def test_clamp_to_the_ground_is_not_a_condition(self) -> None:
        # Zangief's jump normals clamp `pos.y < ground_y`; that does not make a move need height.
        cn = _cmd(0x01, "j.2HP")
        self.assertIsNotNone(cn)
        self.assertEqual(cn.condition, "")
        self.assertEqual(cn.state, "11:7")

    def test_compound_condition_that_starts_with_not(self) -> None:
        # s_pl1b.c crouch_kick: `!pl_w->cpu_flag && ( pl_w->atck_lever & KEY_BACK )` is Down-back + HK, not a negation.
        cn = _cmd(0x1B, "1+HK")
        self.assertIsNotNone(cn)
        self.assertEqual((cn.state, cn.atck_no), ("10:3", 18))

    def test_negated_lever_test_is_not_a_command_normal(self) -> None:
        self.assertEqual(fd._lever_keys("!( pl_w->atck_lever & KEY_FORWARD )"), ())
        self.assertEqual(fd._lever_keys("!pl_w->cpu_flag && ( pl_w->atck_lever & KEY_BACK )"), ("KEY_BACK",))

    def test_initialised_locals_and_a_branch_that_sets_one(self) -> None:
        # s_pl1f.c stand_kick: `Sint16 no = nml_no ; Sint16 atck = nml_no + 3 ;`, the KEY_FORWARD branch sets
        # `no = 6 ; atck = 19 ;`, the code after the switch reads them.
        cn = _cmd(0x1F, "6+HK")
        self.assertIsNotNone(cn)
        self.assertEqual((cn.state, cn.atck_no), ("8:6", 19))

    def test_else_of_a_command_branch_is_not_part_of_it(self) -> None:
        # s_pl21.c jump_kick case 0: Down + LK is 12:0 / pl21_at_jdown_lk, the `else` is the plain 12:3 j.LK.
        cn = _cmd(0x21, "j.2LK")
        self.assertIsNotNone(cn)
        self.assertEqual(cn.state, "12:0")
        # s_pl00.c jump_kick case 2: the `else` sets grp 20, which Up + HK must not inherit.
        self.assertEqual(_cmd(0x00, "j.8HK").state, "12:2")

    def test_a_branch_that_changes_nothing_is_not_a_command_normal(self) -> None:
        # Wolverine's plain cases set the same locals again; no row for a lever test that selects the same move.
        commands = {c.command for c in fd.extract_command_normals(REPO, 0x07)}
        self.assertNotIn("j.4HK", commands)
        self.assertNotIn("j.6HK", commands)


if __name__ == "__main__":
    unittest.main()
