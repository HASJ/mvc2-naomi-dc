"""Tests of `rearm`: a normal's routine re-arms its attack (`HIT_RESET`) on an animation mark, and the advantage comes
from the last hit that re-arm makes.

The synthetic cases pin each code shape the reader reads, and the ones it refuses with None; the source cases pin the
page rows whose measured advantage the rule gives, and that a row keeps today's numbers when the reader cannot tell.

Run from tools/:  python -m unittest move_editor.test_rearm
"""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import gen_movelists as gm  # noqa: E402
from move_editor import c_data, frame_data as fd, rearm  # noqa: E402
from move_editor.c_data import CGFrame  # noqa: E402
from move_editor.csrc import parse_functions  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent
DISC = fd.default_disc_dir(REPO)
need_disc = unittest.skipUnless((DISC / "PL00_DAT.BIN").exists(), "ports/build-dist/disc is not available")

STAND_HP = (7, 2, 0)  # nml_group 7 (stand punch), nml_no 2 (H), no stick

SET = "static void a_set( PLAYER_WORK *pl_w )\n{\n\tpl_w->atck_no = 1 ;\n}\n\n"


def _atck(*lines: str) -> str:
    body = "".join(f"\t{line}\n" for line in lines)
    return SET + f"static void a_atck( PLAYER_WORK *pl_w )\n{{\n{body}}}\n"


MOVE = ("if( pl_char_move( pl_w ) < 0 ){", "\tpl_stand_ret( pl_w ) ;", "\treturn ;", "}")


def _read(src: str, consts=None):
    rearm.unknown_log.clear()
    return rearm.rearms_in(parse_functions(src), None, consts or {}, "a_set", "a_atck", *STAND_HP)


def frame(ctr: int = 1, ftype: int = 0, flag1: int = 0) -> CGFrame:
    return CGFrame(0, ftype, ctr, 0, 0, 0, 0, 0, flag1, 0, 0, 0, 0, 0, 0)


class ReaderSyntheticTests(unittest.TestCase):
    def test_mark_after_the_step(self):
        r = _read(_atck(*MOVE, "if( pl_w->cg_type ){", "\tpl_w->cg_type = 0 ;", "\tpl_w->atck_no = 2 ;",
                        "\tHIT_RESET( pl_w ) ;", "}"))
        self.assertEqual(len(r), 1, rearm.unknown_log)
        self.assertEqual((r[0].signal, r[0].mask, r[0].atck, r[0].late, r[0].values), ("type", 0xFF, 2, 0, None))

    def test_mark_before_the_step_is_late(self):
        # the routine reads the row it is on before `pl_char_move` moves to the next: one call late
        r = _read(_atck("if( pl_w->cg_type ){", "\tpl_w->cg_type = 0 ;", "\tHIT_RESET( pl_w ) ;", "}", *MOVE))
        self.assertEqual(len(r), 1, rearm.unknown_log)
        self.assertEqual((r[0].late, r[0].atck), (1, None))

    def test_atck_from_the_mark(self):
        r = _read(_atck(*MOVE, "if( pl_w->cg_type ){", "\tpl_w->atck_no = pl_w->cg_type ;", "\tpl_w->cg_type = 0 ;",
                        "\tHIT_RESET( pl_w ) ;", "}"))
        self.assertEqual(r[0].atck, "signal", rearm.unknown_log)

    def test_mask_and_a_clear_of_its_bits(self):
        r = _read(_atck(*MOVE, "if( pl_w->cg_flag1 & 0x08 ){", "\tpl_w->cg_flag1 &= 0xf7 ;",
                        "\tpl_w->hit_flag = 0 ;", "}"))
        self.assertEqual((r[0].signal, r[0].mask), ("flag1", 0x08), rearm.unknown_log)
        self.assertTrue(r[0].fires(frame(flag1=0x0C)))
        self.assertFalse(r[0].fires(frame(flag1=0x04)))

    def test_switch_case(self):
        r = _read(_atck(*MOVE, "switch( pl_w->cg_type ){", "case 1:", "\tpl_w->cg_type = 0 ;", "\tpl_w->atck_no = 3 ;",
                        "\tHIT_RESET( pl_w ) ;", "\tbreak ;", "}"))
        self.assertEqual((r[0].values, r[0].atck), ((1,), 3), rearm.unknown_log)
        self.assertTrue(r[0].fires(frame(ftype=1)))
        self.assertFalse(r[0].fires(frame(ftype=2)))

    def test_no_mark_returns_first(self):
        r = _read(_atck(*MOVE, "if( !pl_w->cg_type ) return ;", "pl_w->cg_type = 0 ;", "HIT_RESET( pl_w ) ;"))
        self.assertEqual((r[0].signal, r[0].late), ("type", 0), rearm.unknown_log)

    def test_reset_under_a_test_it_does_not_read_is_none(self):
        self.assertIsNone(_read(_atck(*MOVE, "if( pl_w->kind_of_waza ){", "\tHIT_RESET( pl_w ) ;", "}")))
        self.assertTrue(rearm.unknown_log)

    def test_mark_with_an_undecided_term_is_none(self):
        self.assertIsNone(_read(_atck(*MOVE, "if( pl_w->cg_type && pl_w->kind_of_waza ){", "\tpl_w->cg_type = 0 ;",
                                      "\tHIT_RESET( pl_w ) ;", "}")))

    def test_rearm_reached_after_a_mark_changed_the_state_is_none(self):
        # `src/s_pl1f.c:683-714`: the re-arms run only once a mark row reset `routine_2`, so the rows they fire on are not
        # the ones the marks name
        src = SET.replace("pl_w->atck_no = 1 ;", "pl_w->atck_no = 1 ;\n\tpl_w->routine_2 = 1 ;") + (
            "static void a_atck( PLAYER_WORK *pl_w )\n{\n"
            "\tif( !pl_w->routine_2 ){\n"
            "\t\tif( pl_w->cg_type ){\n\t\t\tpl_w->cg_type = 0 ;\n\t\t\tHIT_RESET( pl_w ) ;\n\t\t}\n"
            "\t\tif( pl_char_move( pl_w ) < 0 ) pl_stand_ret( pl_w ) ;\n"
            "\t} else {\n"
            "\t\tpl_char_move( pl_w ) ;\n"
            "\t\tif( !pl_w->cg_type ) pl_w->routine_2 = 0 ;\n"
            "\t}\n}\n"
        )
        self.assertIsNone(_read(src))

    def test_mark_not_cleared_is_none(self):
        self.assertIsNone(_read(_atck(*MOVE, "if( pl_w->cg_type ){", "\tHIT_RESET( pl_w ) ;", "}")))

    def test_no_reset_is_empty(self):
        self.assertEqual(_read(_atck(*MOVE, "pl_w->atck_no = 2 ;")), [])

    def test_missing_routine_is_none(self):
        rearm.unknown_log.clear()
        self.assertIsNone(rearm.rearms_in(parse_functions(SET), None, {}, "a_set", "a_atck", *STAND_HP))

    def test_missing_source_is_none(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertIsNone(rearm.normal_rearm(0, *STAND_HP, root=Path(tmp)))

    # The set routine forks on a test the reader cannot decide, and the attack routine re-arms on one side only.
    FORK_SET = (
        "static void a_set( PLAYER_WORK *pl_w )\n{{\n\tpl_w->atck_no = 1 ;\n"
        "\tif( pl_w->kind_of_waza ) pl_w->routine_3 = {r3} ;\n}}\n\n"
    )
    FORK_ATCK = "static void a_atck( PLAYER_WORK *pl_w )\n{\n" + "".join(f"\t{x}\n" for x in MOVE) + (
        "\tif( pl_w->routine_3 == 0 && pl_w->cg_type ){\n\t\tpl_w->cg_type = 0 ;\n\t\tHIT_RESET( pl_w ) ;\n\t}\n}\n"
    )

    def test_set_paths_that_disagree_are_none(self):
        self.assertIsNone(_read(self.FORK_SET.format(r3=1) + self.FORK_ATCK))
        self.assertTrue(any("disagree" in why for _f, why in rearm.unknown_log), rearm.unknown_log)

    def test_set_paths_that_agree_keep_the_rearm(self):
        # both sides leave `routine_3` at 0: the fork does not touch the re-arm
        r = _read(self.FORK_SET.format(r3=0) + self.FORK_ATCK)
        self.assertEqual([x.signal for x in r], ["type"], rearm.unknown_log)


class PrmClearTests(unittest.TestCase):
    """`normal_prm_clear`: a routine that clears `cg_prm` after its step leaves the hit stop nothing to step."""

    def test_captain_commandos_5hp_clears_the_prm(self):
        # `punch_move` clears it on every row with a prm, after `pl_char_move` (`src/s_pl38.c:367-377`)
        self.assertTrue(rearm.normal_prm_clear(0x38, 7, 2, 0), rearm.unknown_log)

    def test_a_routine_that_keeps_the_prm(self):
        self.assertFalse(rearm.normal_prm_clear(0x00, 8, 1, 0))  # Ryu's 5MK tests cg_type only (`src/s_pl00.c:645-653`)
        self.assertFalse(rearm.normal_prm_clear(0x0A, 7, 2, 0))  # Rogue's 5HP leaves its 0x80 rows to the hit stop

    def test_a_clear_before_the_step_keeps_the_gain(self):
        # The routine clears the prm before its `pl_char_move`, so the row's prm is still there when the stop starts: the
        # reader marks the clear late, and `normal_prm_clear` must say False. The same clear after the step says True.
        def clear_of(src):
            rearm.unknown_log.clear()
            got = rearm.rearms_in(parse_functions(src), None, {}, "a_set", "a_atck", *STAND_HP, prm_clears=True)
            with mock.patch.object(rearm, "normal_rearm", return_value=got):
                return [r.late for r in got], rearm.normal_prm_clear(0x38, *STAND_HP)

        clear = ("if( pl_w->cg_prm ){", "\tpl_w->cg_prm = 0 ;", "}")
        self.assertEqual(clear_of(_atck(*clear, *MOVE)), ([1], False), rearm.unknown_log)
        self.assertEqual(clear_of(_atck(*MOVE, *clear)), ([0], True), rearm.unknown_log)


class SourceReaderTests(unittest.TestCase):
    """`normal_rearm` on the game's own routines."""

    def test_sibling_version_without_a_rearm_is_empty(self):
        # Ryu's 5LK: `stand_kick_move` case 0 makes no re-arm, case 1 (5MK) does (`src/s_pl00.c:639-653`)
        self.assertEqual(rearm.normal_rearm(0x00, 8, 0, 0), [], rearm.unknown_log)
        self.assertEqual([r.line for r in rearm.normal_rearm(0x00, 8, 1, 0)], [647], rearm.unknown_log)
        # Sentinel's 2LK: `crouch_kick_move` case 0 makes none, cases 1 and 2 do (`src/s_pl34.c:767-779`)
        self.assertEqual(rearm.normal_rearm(0x34, 10, 0, 0x1000), [], rearm.unknown_log)

    def test_jumping_kick_runs_the_kick_routine(self):
        # A jump sets `jump_atk_cnt = JATK_ONE` (`src/pl_act.c:363`), so the set routine starts the kick
        # (`src/s_pl00.c:552-553`) and the attack routine runs `jump_kick_move` (`src/s_pl00.c:746-749`), which makes no
        # re-arm. `jump_punch_move`'s re-arm (`src/s_pl00.c:736`) is not the kick's.
        self.assertEqual(rearm.normal_rearm(0x00, 12, 1, 0), [], rearm.unknown_log)
        # Venom's j.HK re-arms in `jump_kick_move` alone (`src/s_pl0e.c:680`)
        self.assertEqual([r.func for r in rearm.normal_rearm(0x0e, 12, 2, 0) or []], ["jump_kick_move"], rearm.unknown_log)

    def test_air_normals_without_a_rearm_are_empty(self):
        # each runs a routine with no re-arm on its own path: B.B. Hood j.HK (`src/s_pl1f.c:839-842`), Felicia j.MK
        # (`src/s_pl20.c:733-736`), Omega Red j.HK (`src/s_pl30.c:684-687`), Wolverine j.MK (`src/s_pl07.c:896`, case
        # 1), SonSon j.HK (`src/s_pl14.c:843`), Bone Claw Wolverine j.MP (`src/s_pl39.c:823`: its reset is under
        # `if( !pl_w->hit_flag ) break ;`, and no hit is made in the reader) and j.MK (`src/s_pl39.c:861`, case 1)
        for cid, group, no in ((0x1F, 12, 2), (0x20, 12, 1), (0x30, 12, 2), (0x07, 12, 1), (0x14, 12, 2),
                               (0x39, 11, 1), (0x39, 12, 1)):
            with self.subTest(char=f"{cid:02x}", group=group, no=no):
                rearm.unknown_log.clear()
                self.assertEqual(rearm.normal_rearm(cid, group, no, 0), [], rearm.unknown_log)

    def test_known_false_operand_stops_the_dive_of_jins_jumping_hk(self):
        # Jin's j.HK dives only with `KEY_DOWN` held and height (`src/s_pl37.c:535`). Without a down input the first
        # operand of the `&&` is zero, so the game never dives, and the set routine starts `jump_hk_move`, which re-arms
        # once, at `src/s_pl37.c:997-1000`. The height keeps down held undecided: the paths then disagree.
        for keys in ((), ("KEY_BACK",), ("KEY_FORWARD",)):
            with self.subTest(keys=keys):
                rearm.unknown_log.clear()
                got = rearm.normal_rearm(0x37, 12, 2, rearm.lever_of(12, keys))
                self.assertIsNotNone(got, rearm.unknown_log)
                self.assertEqual([(r.func, r.line, r.signal, r.mask) for r in got], [("jump_hk_move", 997, "type", 8)])
        rearm.unknown_log.clear()
        self.assertIsNone(rearm.normal_rearm(0x37, 12, 2, rearm.lever_of(12, ("KEY_DOWN",))))

    def test_missing_jump_header_gives_none_for_a_jump_normal(self):
        # Without `JATK_P_MASK`, `JATK_K_MASK` and `JATK_ONE` the reader cannot start the jump attack the way the set
        # routine tests it (`src/s_pl00.c:552-553`), so Ryu's j.MP gives None, not the re-arm of `jump_punch_move`
        # (`src/s_pl00.c:736`) that two roots happen to agree on.
        rearm._SRC_CACHE.clear()
        try:
            with mock.patch.object(rearm, "_jatk_defines", return_value={}):
                rearm.unknown_log.clear()
                self.assertIsNone(rearm.normal_rearm(0x00, 11, 1, 0))
                self.assertTrue(rearm.unknown_log)
        finally:
            rearm._SRC_CACHE.clear()
        self.assertEqual([r.line for r in rearm.normal_rearm(0x00, 11, 1, 0) or []], [736], rearm.unknown_log)


class LastHitTests(unittest.TestCase):
    MARK = rearm.Rearm("type", 0xFF, None, 0, 1, "a_atck")

    def test_last_rearm_an_attack_box_follows(self):
        # rows: 2 start-up, 2 active, mark + 2 active, mark + 3 without a box: the second mark makes no hit
        frs = [frame(2), frame(2), frame(2, ftype=1), frame(3, ftype=1)]
        last = rearm.last_hit(frs, [False, True, True, False], [1, 3, 5, 7], [2, 2, 2, 3], [self.MARK], 5)
        self.assertEqual((last.tick, last.row, last.atck, last.atcks), (5, 2, 5, (5, 5)))

    def test_no_rearm_hit_is_none(self):
        frs = [frame(2), frame(2), frame(3, ftype=1)]
        self.assertIsNone(rearm.last_hit(frs, [False, True, False], [1, 3, 5], [2, 2, 3], [self.MARK], 5))

    def test_late_rearm_hits_a_tick_later(self):
        late = self.MARK._replace(late=1)
        frs = [frame(2), frame(2), frame(3, ftype=1)]
        last = rearm.last_hit(frs, [False, True, True], [1, 3, 5], [2, 2, 3], [late], 5)
        self.assertEqual((last.tick, last.row), (6, 2))


@need_disc
class OtherHitsTests(unittest.TestCase):
    """The harness reports the reaction of any hit of the pass (`tm_reaction`,
    `ports/port/training/training_measure.c:1159-1170`), so an earlier hit's reaction is the hit column."""

    def test_reaction_of_an_earlier_hit(self):
        # Zangief's 5HK: hit 1 (`pl01_at_stand_hk`, 0x05) launches, the re-armed hit 2 (0x19, `src/s_pl01.c:876-882`)
        # is a plain hit
        data = fd.load_char_binary(REPO, 1, DISC)
        first, last = data.hit(0x05), data.hit(0x19)
        self.assertEqual((fd.reaction_tag(first), fd.reaction_tag(last)), ("Launch", None))
        ref = fd.damage_durations(fd.load_char_binary(REPO, 0, DISC))
        timing = fd.TimingResult(startup=5, total=48, hit_tick=13, rows=((48, 0, 0),), hit_row=0)
        alone = fd.compute_advantage(timing, last, ref, hit_tick=13, hit_row=0)
        both = fd.compute_advantage(timing, last, ref, hit_tick=13, hit_row=0, other_hits=(first,))
        self.assertNotEqual(alone.on_hit, "Launch")
        self.assertEqual((both.on_hit, both.on_block), ("Launch", alone.on_block))


@need_disc
class RearmRowTests(unittest.TestCase):
    """Page rows whose measured advantage (`tools/movelist_measured.txt`) the rule gives, hit and block."""

    MEASURED = {
        "00": {"norm_5mk": ("-5", "-10"), "cmd_6_hp": ("+1", "-6")},  # Ryu 5MK, forward HP
        "0e": {"norm_5hk": ("-8", "-15")},  # Venom 5HK
        "34": {"norm_2mk": ("-10", "-11"), "norm_2hk": ("KD", "-19")},  # Sentinel 2MK, 2HK (a late, signal re-arm)
        "10": {"norm_5mp": ("+2", "-3")},  # Tron 5MP: R1's exemplar, plus on hit and minus on block
        "01": {"norm_5hk": ("Launch", "-18")},  # Zangief 5HK: the last hit's block, the first hit's reaction
    }
    # what the same rows compute at 3f59faf, before the rule
    BEFORE = {
        "00": {"norm_5mk": ("-15", "-20"), "cmd_6_hp": ("-9", "-14")},
        "0e": {"norm_5hk": ("-30", "-31")},
        "34": {"norm_2mk": ("-11", "-12"), "norm_2hk": ("-13", "-20")},
        "10": {"norm_5mp": ("-10", "-15")},
        "01": {"norm_5hk": ("Launch", "-22")},
    }

    @classmethod
    def setUpClass(cls):
        cls.ref = fd.damage_durations(fd.load_char_binary(REPO, 0, DISC))
        cls.bounce = c_data.parse_bounce_rules(REPO)

    def rows(self, cid: str):
        page = gm.build_page(REPO, int(cid, 16), DISC, ref_damage=self.ref, bounce_rules=self.bounce)
        return {r.move_id: r for r in page.rows}

    def check(self, want):
        for cid, moves in want.items():
            rows = self.rows(cid)
            for mid, (hit, blk) in moves.items():
                with self.subTest(row=f"{cid}:{mid}"):
                    c = rows[mid].computed
                    self.assertEqual((c["hit"], c["blk"]), (hit, blk))

    def test_rows_compute_the_measured_advantage(self):
        self.check(self.MEASURED)

    def test_reader_none_keeps_todays_numbers(self):
        with mock.patch.object(rearm, "normal_rearm", return_value=None):
            self.check(self.BEFORE)

    def test_reader_error_keeps_todays_numbers(self):
        with mock.patch.object(rearm, "normal_rearm", side_effect=ValueError("edited data")):
            self.check({"34": self.BEFORE["34"]})


class RunHitsTests(unittest.TestCase):
    """`rearm.run_fighter_hits`: the hits of a move the routine run follows, from the ticks its row has an attack box and
    the ticks its routine calls `HIT_RESET` (task 4.6, item 2)."""

    def test_each_reset_hits_on_the_first_box_at_or_after_it(self):
        # boxes on 5-9 and 12-14; resets at 1 (init), 7 and 12: hits at 5, 7 and 12
        hits = rearm.run_fighter_hits([5, 6, 7, 8, 9, 12, 13, 14], [(1, 3), (7, 4), (12, 5)], 3)
        self.assertEqual(hits, [(5, 3), (7, 4), (12, 5)])

    def test_a_reset_no_box_follows_before_the_next_makes_no_hit(self):
        # the reset at 10 has no box until the reset at 12 takes over
        hits = rearm.run_fighter_hits([5, 6, 12], [(1, 3), (10, 4), (12, 5)], 3)
        self.assertEqual(hits, [(5, 3), (12, 5)])

    def test_the_first_box_before_any_reset_hits_with_the_row_s_atck(self):
        self.assertEqual(rearm.run_fighter_hits([2, 3, 9], [(8, 6)], 3), [(2, 3), (9, 6)])

    def test_no_box_is_none(self):
        self.assertIsNone(rearm.run_fighter_hits([], [(1, 3)], 3))


class RunMotionTests(unittest.TestCase):
    """`rearm.run_moves`: the fighter moves by a speed, or to a position the run does not hold, after the first hit."""

    def test_a_speed_after_the_first_hit_moves(self):
        self.assertTrue(rearm.run_moves([(12, "speed")], 10, 20))

    def test_a_speed_on_the_first_hit_s_tick_does_not(self):
        # the routine moves the fighter before the hit check of that tick (`src/s_play.c:347-348`)
        self.assertFalse(rearm.run_moves([(10, "speed")], 10, 20))

    def test_a_zero_speed_and_a_literal_drift_do_not(self):
        self.assertFalse(rearm.run_moves([(12, "speed0"), (13, "const")], 10, 20))

    def test_a_write_after_the_last_hit_does_not(self):
        self.assertFalse(rearm.run_moves([(21, "set")], 10, 20))

    def test_the_main_routine_writing_the_position_moves(self):
        self.assertTrue(rearm.run_moves([(0, "main")], 10, 20))


@need_disc
class RunPushTests(unittest.TestCase):
    """`rearm.run_pushes_by_place`: the last hit's advantage is taken only where every earlier hit slides the defender by
    the attacker's place (`ATR_BACK_POS`, `src/pl_dmg.c:924-927`)."""

    def test_back_pos_after_each_reset(self):
        # Shinkuu Tatsumaki: each reset of shinkuu_tatsu_hit is followed by `atck_attr = ATR_BACK_POS` (`src/s_pl00.c:1632`)
        self.assertTrue(rearm.run_pushes_by_place([(29, 1), (40, 2)], [(1, 1), (40, 2), (127, 0x83)], [0x10, 0x10, 0]))

    def test_cleared_attr_declines(self):
        # Towering Spine: spine_end resets with no attribute after it (`src/s_pl16.c:1119-1121`)
        self.assertFalse(rearm.run_pushes_by_place([(16, 0x31), (20, 0x32)], [(1, 0x31), (20, 0x32), (28, 0x33)], [0, 0, 0]))

    def test_unknown_or_missing_declines(self):
        self.assertFalse(rearm.run_pushes_by_place([(16, 1)], [(1, 1)], [None]))
        self.assertFalse(rearm.run_pushes_by_place([(16, 1)], [(1, 1)], []))
        self.assertFalse(rearm.run_pushes_by_place([(0, 1)], [(1, 1)], [0x10]))


class RunAdvantageRowTests(unittest.TestCase):
    """Page rows the routine run times: the advantage takes the run's total and the tick of the last hit the run lists
    (task 4.6, items 1 to 3). Measured: `tools/movelist_measured.txt`."""

    MEASURED = {
        # Yoga Flame: LP's flame counts timer0 20, which runs out before its cg_type row, so it hits once; HP's counts 60 and
        # re-arms twice (`src/shl25_01.c:74-83,112-136`). Dhalsim is not in the flame's hit stop (no HIT_OWNER, `:64`).
        "25": {"sp_frei:LP": ("KD", "-40"), "sp_frei:HP": ("KD", "-35")},
        # Shinkuu Tatsumaki: the last re-arm is the finishing kick 0x83 (`src/s_pl00.c:1637-1647,1761`), a KD
        "00": {"sp_shinkuu_tatsu:*": ("KD", "-4")},
        # Spin Drive Smasher: the re-arms of smasher_air set pl24_at_smasher_2, a KD (`src/s_pl24.c:1855-1858`); the block
        # column keeps its number, since Cammy moves by her speed between the hits (`:1817-1820,1859-1862`)
        "24": {"sp_smasher:*": ("KD", "-69")},
        # Towering Spine: its re-arms leave atck_attr 0 (`src/s_pl16.c:1119-1121`), so the block keeps the first hit's number
        "16": {"sp_spine:*": ("Launch", "-36")},
    }
    BEFORE = {
        # sp_frei_start consumes the first cg_type row and sp_frei_shot sets the flame on the second
        # (src/s_pl25.c:1545-1564), so the calculator's spawn is tick 25 (LP) and 31 (HP), the measured startups.
        # These block values come from the calculator alone, with the routine run off: it does not hold Dhalsim in
        # sp_frei_wait until the flame ends (src/s_pl25.c:1569-1572), so they are not the measured -40 and -35.
        "25": {"sp_frei:LP": ("KD", "+11"), "sp_frei:HP": ("KD", "+7")},
        "00": {"sp_shinkuu_tatsu:*": ("-100", "-101")},
        "24": {"sp_smasher:*": ("-62", "-69")},
    }

    @classmethod
    def setUpClass(cls):
        cls.ref = fd.damage_durations(fd.load_char_binary(REPO, 0, DISC))
        cls.bounce = c_data.parse_bounce_rules(REPO)

    def check(self, want):
        for cid, moves in want.items():
            page = gm.build_page(REPO, int(cid, 16), DISC, ref_damage=self.ref, bounce_rules=self.bounce)
            rows = {r.move_id: r for r in page.rows}
            for mid, (hit, blk) in moves.items():
                with self.subTest(row=f"{cid}:{mid}"):
                    c = rows[mid].computed
                    self.assertEqual((c["hit"], c["blk"]), (hit, blk))

    def test_rows_compute_the_measured_advantage(self):
        self.check(self.MEASURED)

    def test_reader_none_keeps_todays_numbers(self):
        with mock.patch.object(rearm, "run_advantage", return_value=None), mock.patch.object(rearm, "run_other_hits", return_value=()):
            self.check(self.BEFORE)

    def test_reader_error_keeps_todays_numbers(self):
        with mock.patch.object(rearm, "run_fighter_hits", side_effect=ValueError("edited data")):
            self.check({"00": self.BEFORE["00"]})


if __name__ == "__main__":
    unittest.main()
