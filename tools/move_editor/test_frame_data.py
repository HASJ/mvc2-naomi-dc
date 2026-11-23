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
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import frame_data as fd  # noqa: E402
from move_editor.app import MoveEditorApp  # noqa: E402
from move_editor.c_data import CGFrame  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent
CHARS = range(0x3B)


class EditorFrameDurationTests(unittest.TestCase):
    def test_preview_uses_runtime_zero_and_hold_durations(self):
        app = MoveEditorApp.__new__(MoveEditorApp)
        for ctr, expected in ((0, 0), (2, 2), (255, 30), (254, 254)):
            with self.subTest(ctr=ctr):
                self.assertEqual(app._frame_dur(CGFrame(0, 0, ctr, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)), expected)

    def test_playback_skips_zero_duration_rows(self):
        app = MoveEditorApp.__new__(MoveEditorApp)
        frames = [CGFrame(0, 0, n, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0) for n in (2, 0, 2)]
        app._current_frames = lambda: frames
        app.current_frame_idx = app.current_tick_in_frame = 0
        app.var_loop = SimpleNamespace(get=lambda: False)
        app.is_playing = True
        app._sync_frame_to_ui = app._refresh_timeline = app._redraw_canvas = lambda: None
        app._advance_ticks(2)
        self.assertEqual((app.current_frame_idx, app.current_tick_in_frame), (2, 0))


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

    # -- normals that pick their state in `nml_atck` / `jump_atck` (V9b) ----------------------------------------

    def test_dispatcher_sakura_forward_hk(self) -> None:
        # s_pl22.c nml_atck: Forward + HK sets `pl_char_set( Char_Stand_K, 4 )` with pl22_at_fwd_hk.
        cn = _cmd(0x22, "6+HK")
        self.assertIsNotNone(cn, "Sakura's 6+HK is missing")
        self.assertEqual((cn.state, cn.atck_sym), ("8:4", "pl22_at_fwd_hk"))

    def test_dispatcher_character_extra_state(self) -> None:
        # s_pl29.c nml_atck: Forward + HP is Char_Extra animation 3.
        cn = _cmd(0x29, "6+HP")
        self.assertIsNotNone(cn, "6+HP is missing")
        self.assertEqual((cn.state, cn.atck_sym), ("20:3", "pl29_at_fwd_hp"))

    def test_dispatcher_jump_down_lk(self) -> None:
        cn = _cmd(0x2C, "j.2LK")  # s_pl2c.c jump_atck
        self.assertIsNotNone(cn, "j.2LK is missing")
        self.assertEqual((cn.state, cn.atck_sym), ("12:3", "pl2c_at_jdown_lk"))

    def test_dispatcher_back_hk_and_high_dive(self) -> None:
        back = _cmd(0x36, "4+HK")
        self.assertIsNotNone(back)
        self.assertEqual((back.state, back.atck_sym), ("8:3", "pl36_at_back_hk"))
        dive = _cmd(0x36, "j.2HK")  # needs `pos.y > ground_y + DOT_Y( 80 )`
        self.assertIsNotNone(dive)
        self.assertEqual((dive.state, dive.atck_sym, dive.condition), ("12:5", "pl36_at_jdown_hk", "high"))

    def test_dispatcher_table_lookup_of_the_attack_number(self) -> None:
        # s_pl0a.c jump_atck: `atck_no = atck_no_tbl[no]`; index 5 is 17.
        cn = _cmd(0x0A, "j.2HK")
        self.assertIsNotNone(cn, "j.2HK is missing")
        self.assertEqual((cn.state, cn.atck_no), ("12:5", 17))

    def test_dispatcher_table_declared_at_file_level(self) -> None:
        # s_pl2a.c jump_atck: `atck_no = jump_atck_no[no]` with `static Uint8 jump_atck_no[6]` above the function;
        # Up / Down + MP is Char_Jump_P 7 / 6 (the override rows say the same, attack 13).
        for command, state in (("j.8MP", "11:7"), ("j.2MP", "11:6")):
            cn = _cmd(0x2A, command)
            self.assertIsNotNone(cn, command)
            self.assertEqual((cn.state, cn.atck_no), (state, 13), command)

    def test_a_copied_power_is_not_a_command_normal(self) -> None:
        # s_pl0a.c nml_atck: the held-forward heavy punch needs `power_type == 0x29` (Rogue with Juggernaut's power).
        self.assertIsNone(_cmd(0x0A, "6+HP"))

    def test_dispatcher_plain_normals_are_not_rows(self) -> None:
        # No dispatcher row may be the plain normal of its button (group = stance and button, anim = strength).
        for cid in (0x22, 0x29, 0x2C, 0x36, 0x0A):
            for cn in fd.extract_command_normals(REPO, cid):
                grp, _, anim = cn.state.partition(":")
                natural = {"stand": 7, "crouch": 9, "jump": 11}[cn.stance] + cn.pk
                self.assertNotEqual((int(grp), int(anim)), (natural, cn.case), (cid, cn.command))

    def test_aliased_function_names_cable_forward_hk(self) -> None:
        # s_pl17.c names its functions kick_s / punch_s / ...; the forward HK is already the 6+HK override row.
        rows = [c for c in fd.extract_command_normals(REPO, 0x17) if c.command == "6+HK"]
        self.assertEqual(len(rows), 1, rows)
        self.assertEqual((rows[0].state, rows[0].atck_sym), ("8:3", "pl17_at_fwd_hk"))

    def test_branches_before_the_switch_anakaris_jump_kicks(self) -> None:
        # s_pl04.c jump_kick: lever tests before the switch pick Char_Extra for every strength.
        cmds = {c.command: c for c in fd.extract_command_normals(REPO, 0x04)}
        self.assertTrue({"j.2LK", "j.6LK"} <= set(cmds), sorted(cmds))
        self.assertEqual(cmds["j.2LK"].atck_sym, "pl04_at_jdown_k")
        self.assertEqual(cmds["j.6LK"].atck_sym, "pl04_at_jfwd_k")


if __name__ == "__main__":
    unittest.main()
