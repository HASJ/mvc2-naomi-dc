"""Tests of `code_timing`: does the routine that sets a move's animation also step it in the same call, which animation
flag sets a shot, and how a state is entered.

The synthetic cases pin each flow the reader follows (and the ones it refuses with "unknown"); the source cases pin the
rows the measured busy times prove (the harness measured one call less for a routine that steps).

Run from tools/:  python -m unittest move_editor.test_code_timing
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import code_timing as ct, move_catalog as mc  # noqa: E402
from move_editor.csrc import parse_functions  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent
SPECIAL = {"Char_Special": 0}
SPECIAL21 = {"Char_Special": 21}


def _funcs(body: str):
    return parse_functions(body)


def _fn(name: str, *lines: str) -> str:
    """A routine `name` with one statement per line."""
    body = "".join(f"\t{line}\n" for line in lines)
    return f"static void {name}( PLAYER_WORK *pl_w )\n{{\n{body}}}\n"


class InitStepSyntheticTests(unittest.TestCase):
    def test_return_after_set_does_not_step(self):
        f = _funcs(_fn("a_init", "pl_char_set( pl_w, Char_Special, 0 ) ;"))
        r = ct.init_step(f, "a_init")
        self.assertFalse(r.steps)

    def test_move_call_after_set_steps(self):
        f = _funcs(
            "static void a_move( PLAYER_WORK *pl_w )\n{\n\tif( pl_char_move( pl_w ) < 0 ){\n\t\tpl_w->r = 1 ;\n\t}\n}\n\n"
            "static void a_init( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n\ta_move( pl_w ) ;\n}\n"
        )
        r = ct.init_step(f, "a_init")
        self.assertTrue(r.steps)
        self.assertIn("a_move", r.why)

    def test_direct_pl_char_move_steps(self):
        f = _funcs(_fn("a_init", "pl_char_set( pl_w, Char_Special, 0 ) ;", "pl_char_move( pl_w ) ;"))
        self.assertTrue(ct.init_step(f, "a_init").steps)

    def test_call_in_a_branch_is_unknown(self):
        # one path steps and the other does not: the reader says so instead of guessing
        f = _funcs(
            "static void a_init( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n"
            "\tif( pl_w->x ){\n\t\tpl_char_move( pl_w ) ;\n\t}\n}\n"
        )
        self.assertIsNone(ct.init_step(f, "a_init"))

    def test_return_stops_the_walk(self):
        f = _funcs(_fn("a_init", "pl_char_set( pl_w, Char_Special, 0 ) ;", "return ;", "pl_char_move( pl_w ) ;"))
        self.assertFalse(ct.init_step(f, "a_init").steps)

    def test_without_a_state_the_last_set_counts(self):
        f = _funcs(
            _fn(
                "a_init",
                "pl_char_set( pl_w, Char_Special, 0 ) ;",
                "pl_char_move( pl_w ) ;",
                "pl_char_set( pl_w, Char_Special, 1 ) ;",
            )
        )
        self.assertFalse(ct.init_step(f, "a_init").steps)

    def test_each_set_has_its_own_answer_for_its_state(self):
        # the first set is stepped by the move after it, the second one is the end of the routine (s_pl3a.c:1495-1522)
        f = _funcs(
            _fn(
                "a_init",
                "pl_char_set( pl_w, Char_Special, 0 ) ;",
                "pl_char_move( pl_w ) ;",
                "pl_char_set( pl_w, Char_Special, 1 ) ;",
            )
        )
        self.assertTrue(ct.init_step(f, "a_init", (0, 0), consts=SPECIAL).steps)
        self.assertFalse(ct.init_step(f, "a_init", (0, 1), consts=SPECIAL).steps)

    def test_a_set_in_each_branch_and_a_move_after_both(self):
        f = _funcs(
            "static void a_init( PLAYER_WORK *pl_w )\n{\n\tif( !pl_w->routine_2 ){\n"
            "\t\tpl_char_set( pl_w, Char_Special, 5 ) ;\n\t}\n\telse if( --pl_w->timer0 == 0 )\n"
            "\t\tpl_char_set( pl_w, Char_Special, 6 ) ;\n\tpl_char_move( pl_w ) ;\n}\n"
        )
        for anim in (5, 6):
            with self.subTest(anim=anim):
                self.assertTrue(ct.init_step(f, "a_init", (0, anim), consts=SPECIAL).steps)

    def test_switch_stops_at_break(self):
        # `case 1`'s pl_char_move is not reached from `case 0` (s_pl15.c:1211-1218)
        f = _funcs(
            "static void a_init( PLAYER_WORK *pl_w )\n{\n\tswitch( pl_w->routine_2 ){\n\tcase 0:\n"
            "\t\tpl_char_set( pl_w, Char_Special, 5 ) ;\n\t\tbreak ;\n\tcase 1:\n\t\tpl_char_move( pl_w ) ;\n"
            "\t\tbreak ;\n\t}\n}\n"
        )
        self.assertFalse(ct.init_step(f, "a_init", (0, 5), consts=SPECIAL).steps)

    def test_switch_falls_through_without_break(self):
        f = _funcs(
            "static void a_init( PLAYER_WORK *pl_w )\n{\n\tswitch( pl_w->routine_2 ){\n\tcase 0:\n"
            "\t\tpl_char_set( pl_w, Char_Special, 5 ) ;\n\tcase 1:\n\t\tpl_char_move( pl_w ) ;\n"
            "\t\tbreak ;\n\t}\n}\n"
        )
        self.assertTrue(ct.init_step(f, "a_init", (0, 5), consts=SPECIAL).steps)

    def test_braceless_if_is_a_condition(self):
        move = _funcs(
            "static void a_init( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 5 ) ;\n"
            "\tif( pl_w->x )\n\t\tpl_char_move( pl_w ) ;\n}\n"
        )
        self.assertIsNone(ct.init_step(move, "a_init", (0, 5), consts=SPECIAL))
        leave = _funcs(
            "static void a_init( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 5 ) ;\n"
            "\tif( pl_w->x )\n\t\treturn ;\n\tpl_char_move( pl_w ) ;\n}\n"
        )
        self.assertIsNone(ct.init_step(leave, "a_init", (0, 5), consts=SPECIAL))

    def test_what_the_reader_cannot_follow_is_unknown(self):
        ct.unknown_log.clear()
        f = _funcs(_fn("a_init", "pl_char_set( pl_w, Char_Special, 5 ) ;", "goto nowhere ;"))
        self.assertIsNone(ct.init_step(f, "a_init", (0, 5), consts=SPECIAL))
        self.assertTrue(ct.unknown_log)

    def test_the_build_picks_the_if_branch(self):
        # the Dreamcast build (BUILD_DATE 20000529) takes the first branch (s_pl17.c:1585)
        f = _funcs(
            "static void a_init( PLAYER_WORK *pl_w )\n{\n#if BUILD_DATE > 20000101\n"
            "\tpl_char_set( pl_w, Char_Special, 5 ) ;\n#else\n\tpl_char_set( pl_w, Char_Special, 5 ) ;\n"
            "\tpl_char_move( pl_w ) ;\n#endif\n}\n"
        )
        self.assertFalse(ct.init_step(f, "a_init", (0, 5), consts=SPECIAL).steps)

    def test_unknown_routine_or_no_set_is_none(self):
        f = _funcs(_fn("a_init", "pl_w->x = 1 ;"))
        self.assertIsNone(ct.init_step(f, "a_init"))
        self.assertIsNone(ct.init_step(f, "missing"))


class SpawnFlagSyntheticTests(unittest.TestCase):
    def test_sibling_blocks_are_not_mixed(self):
        # the first block sets an effect, the sibling block sets the shot (s_pl26.c:1338-1345)
        f = _funcs(
            _fn(
                "a_shot",
                "if( HI_BYTE( pl_w->cg_rival ) & 1 ){",
                "\tpls26_00_set( pl_w ) ;",
                "}",
                "if( pl_w->cg_type ){",
                "\tshl26_00_set( pl_w ) ;",
                "}",
                "pl_char_move( pl_w ) ;",
            )
        )
        r = ct.spawn_flag(f, "a_shot")
        self.assertEqual((r.kind, r.line), ("type", 6))

    def test_the_test_that_leads_to_the_shot_wins(self):
        # a hyper flash on `cg_type == 1`, the shot on `cg_type == 2` (s_pl13.c:2129-2140)
        f = _funcs(
            _fn(
                "a_shot",
                "if( pl_w->cg_type == 1 ){",
                "\tpl_hyper_start( pl_w ) ;",
                "}",
                "if( pl_w->cg_type == 2 ){",
                "\tshl13_00_set( pl_w, 1, 2, 3 ) ;",
                "}",
                "pl_char_move( pl_w ) ;",
            )
        )
        self.assertEqual(ct.spawn_flag(f, "a_shot").line, 6)

    def test_late_when_the_test_comes_before_the_move(self):
        f = _funcs(_fn("a_shot", "if( pl_w->cg_type ){", "\tshl26_00_set( pl_w ) ;", "}", "pl_char_move( pl_w ) ;"))
        self.assertTrue(ct.spawn_flag(f, "a_shot").late)

    def test_not_late_when_the_move_comes_first(self):
        f = _funcs(_fn("a_shot", "pl_char_move( pl_w ) ;", "if( pl_w->cg_type ){", "\tshl26_00_set( pl_w ) ;", "}"))
        self.assertFalse(ct.spawn_flag(f, "a_shot").late)

    def test_a_move_in_another_case_does_not_clear_late(self):
        # s_pl34.c:641-672: `case 0` moves, a later case tests the flag first
        f = _funcs(
            "static void a_shot( PLAYER_WORK *pl_w )\n{\n\tswitch( pl_w->nml_no ){\n\tcase 0:\n"
            "\t\tpl_char_move( pl_w ) ;\n\t\tbreak ;\n\tcase 1:\n\t\tif( pl_w->cg_type ){\n"
            "\t\t\tshl34_03_set( pl_w, 0 ) ;\n\t\t}\n\t\tpl_char_move( pl_w ) ;\n\t\tbreak ;\n\t}\n}\n"
        )
        self.assertTrue(ct.spawn_flag(f, "a_shot").late)

    def test_a_braceless_if_controls_its_statement(self):
        f = _funcs(_fn("a_shot", "if( pl_w->cg_type )", "\tshl34_03_set( pl_w, 0 ) ;"))
        self.assertEqual(ct.spawn_flag(f, "a_shot").line, 3)

    def test_no_shot_no_flag(self):
        f = _funcs(_fn("a_shot", "pl_char_move( pl_w ) ;"))
        self.assertIsNone(ct.spawn_flag(f, "a_shot"))


class HandoverSyntheticTests(unittest.TestCase):
    def test_end_of_the_animation(self):
        f = _funcs(_fn("a_move", "if( pl_char_move( pl_w ) < 0 ){", "\tpl_char_set( pl_w, Char_Special, 6 ) ;", "}"))
        self.assertEqual(ct.handover_by_end(f, "a_move", (0, 6), consts=SPECIAL), "end")

    def test_another_condition(self):
        f = _funcs(
            _fn("a_move", "pl_char_move( pl_w ) ;", "if( pl_w->spd.y < 0.0f ){", "\tpl_char_set( pl_w, Char_Special, 6 ) ;", "}")
        )
        self.assertEqual(ct.handover_by_end(f, "a_move", (0, 6), consts=SPECIAL), "cond")

    def test_set_at_once(self):
        f = _funcs(_fn("a_start", "pl_char_set( pl_w, Char_Special, 6 ) ;"))
        self.assertEqual(ct.handover_by_end(f, "a_start", (0, 6), consts=SPECIAL), "set")

    def test_the_end_does_not_leak_past_its_block(self):
        f = _funcs(
            _fn("a_move", "if( pl_char_move( pl_w ) < 0 ){", "\tpl_w->x = 1 ;", "}", "pl_char_set( pl_w, Char_Special, 6 ) ;")
        )
        self.assertEqual(ct.handover_by_end(f, "a_move", (0, 6), consts=SPECIAL), "set")

    def test_bump_only_when_the_animation_ends(self):
        end = _funcs(_fn("a_move", "if( pl_char_move( pl_w ) < 0 ){", "\tpl_w->routine_2 ++ ;", "}"))
        self.assertTrue(ct.bumps_on_end(end, "a_move"))
        timer = _funcs(_fn("a_move", "if( pl_w->timer0 ) pl_w->routine_2 ++ ;"))
        self.assertFalse(ct.bumps_on_end(timer, "a_move"))
        # an end bump and another one: which of them is the next routine's, the reader does not tell
        both = _funcs(
            _fn("a_move", "if( pl_char_move( pl_w ) < 0 ){", "\tpl_w->routine_2 ++ ;", "}", "if( pl_w->timer0 ) pl_w->routine_2 ++ ;")
        )
        self.assertIsNone(ct.bumps_on_end(both, "a_move"))

    def test_a_braceless_end_branch_counts(self):
        # s_pl19.c:659 bubble_move
        f = _funcs(_fn("a_move", "if( pl_char_move( pl_w ) < 0 ) pl_w->routine_2 ++ ;", "if( pl_w->cg_type ) pl_w->push_ng_timer = 1 ;"))
        self.assertTrue(ct.bumps_on_end(f, "a_move"))

    def test_the_standard_pattern_is_not_answered_false(self):
        # an init that moves on to a wait routine (routine_2 0 -> 1), which moves on at the end (1 -> 2): s_pl17.c hviper_init
        f = _funcs(
            _fn("a_wait", "if( pl_char_move( pl_w ) < 0 ){", "\tpl_w->routine_2 ++ ;", "}")
            + _fn("a_init", "pl_w->routine_2 ++ ;", "a_wait( pl_w ) ;")
        )
        self.assertIsNone(ct.bumps_on_end(f, "a_init"))

    def test_a_bump_in_a_callee_inside_the_end_branch_counts(self):
        f = _funcs(
            _fn("a_next", "pl_w->routine_2 ++ ;")
            + _fn("a_move", "if( pl_char_move( pl_w ) < 0 )", "\ta_next( pl_w ) ;")
        )
        self.assertTrue(ct.bumps_on_end(f, "a_move"))

    def test_a_call_through_a_table_is_unknown(self):
        f = _funcs(_fn("a_move", "tbl[pl_w->routine_3]( pl_w ) ;"))
        self.assertIsNone(ct.bumps_on_end(f, "a_move"))

    def test_a_test_inside_the_end_branch_makes_it_a_condition(self):
        f = _funcs(
            _fn(
                "a_move",
                "if( pl_char_move( pl_w ) < 0 ){",
                "\tif( pl_w->timer0 == 0 ){",
                "\t\tpl_char_set( pl_w, Char_Special, 6 ) ;",
                "\t}",
                "}",
            )
        )
        self.assertEqual(ct.handover_by_end(f, "a_move", (21, 6), consts=SPECIAL21), "cond")

    def test_a_braceless_end_branch_is_the_end(self):
        f = _funcs(_fn("a_move", "if( pl_char_move( pl_w ) < 0 )", "\tpl_char_set( pl_w, Char_Special, 6 ) ;"))
        self.assertEqual(ct.handover_by_end(f, "a_move", (21, 6), consts=SPECIAL21), "end")

    def test_the_end_is_the_whole_condition(self):
        # `|| x` and `&& x` are not the end of the animation alone
        for cond in ("pl_char_move( pl_w ) < 0 || pl_w->timer0", "pl_char_move( pl_w ) < 0 && pl_w->timer0"):
            with self.subTest(cond=cond):
                f = _funcs(_fn("a_move", f"if( {cond} )", "\tpl_char_set( pl_w, Char_Special, 6 ) ;"))
                self.assertEqual(ct.handover_by_end(f, "a_move", (21, 6), consts=SPECIAL21), "cond")

    def test_a_bump_under_a_further_condition_in_the_end_branch_is_unknown(self):
        # `if( pl_char_move( pl_w ) < 0 ){ if( --pl_w->timer0 <= 0 ) routine_2++ }`: bumps at the end only if the timer ran out
        cases = {
            "if": ("if( pl_char_move( pl_w ) < 0 ){", "\tif( pl_w->timer0 ) pl_w->routine_2 ++ ;", "}"),
            "else": ("if( pl_char_move( pl_w ) < 0 ){", "\tif( pl_w->timer0 ) pl_w->x = 1 ;", "\telse pl_w->routine_2 = 3 ;", "}"),
            "loop": ("if( pl_char_move( pl_w ) < 0 ){", "\twhile( pl_w->timer0 ) pl_w->routine_2 ++ ;", "}"),
            "ternary": ("if( pl_char_move( pl_w ) < 0 ){", "\tpl_w->timer0 ? pl_w->routine_2 ++ : 0 ;", "}"),
            "and": ("if( pl_char_move( pl_w ) < 0 ){", "\tpl_w->timer0 && pl_w->routine_2 ++ ;", "}"),
        }
        for label, lines in cases.items():
            with self.subTest(case=label):
                self.assertIsNone(ct.bumps_on_end(_funcs(_fn("a_move", *lines)), "a_move"))
        # a callee's own test is a further condition too; a second end test is not
        f = _funcs(_fn("a_next", "if( pl_w->timer0 ) pl_w->routine_2 ++ ;") + _fn("a_move", "if( pl_char_move( pl_w ) < 0 )", "\ta_next( pl_w ) ;"))
        self.assertIsNone(ct.bumps_on_end(f, "a_move"))
        again = _funcs(_fn("a_move", "if( pl_char_move( pl_w ) < 0 ){", "\tif( pl_char_move( pl_w ) < 0 ) pl_w->routine_2 ++ ;", "}"))
        self.assertTrue(ct.bumps_on_end(again, "a_move"))

    def test_a_bump_after_a_test_that_can_leave_is_unknown(self):
        # s_pl1a.c throw_init: `if( target is not caught ){ throw_ret( pl_w ) ; return ; } pl_w->routine_2 ++ ;` in the end branch
        f = _funcs(_fn("a_move", "if( pl_char_move( pl_w ) < 0 ){", "	if( pl_w->timer0 ) return ;", "	pl_w->routine_2 ++ ;", "}"))
        self.assertIsNone(ct.bumps_on_end(f, "a_move"))
        # a test that cannot leave does not make what follows conditional
        f = _funcs(_fn("a_move", "if( pl_char_move( pl_w ) < 0 ){", "	if( pl_w->timer0 ) pl_w->x = 1 ;", "	pl_w->routine_2 ++ ;", "}"))
        self.assertTrue(ct.bumps_on_end(f, "a_move"))

    def test_a_nested_bump_next_to_one_the_end_decides_is_unknown(self):
        # s_pl0b.c hcharge_wait: `routine_2 ++ ; ... if( shield_req( .. ) == 0 ) routine_2 ++ ;` in the end branch
        f = _funcs(_fn("a_move", "if( pl_char_move( pl_w ) < 0 ){", "	pl_w->routine_2 ++ ;", "	if( pl_w->timer0 ) pl_w->routine_2 ++ ;", "}"))
        self.assertIsNone(ct.bumps_on_end(f, "a_move"))
        # s_pl28.c strike_wall: the nested write rewinds the stage (`routine_2 = 2`) while the timer runs
        f = _funcs(_fn("a_move", "if( pl_char_move( pl_w ) < 0 ){", "	pl_w->routine_2 ++ ;", "	if( pl_w->timer0 ) pl_w->routine_2 = 2 ;", "}"))
        self.assertIsNone(ct.bumps_on_end(f, "a_move"))
        # and with a write outside the end branch
        f = _funcs(_fn("a_move", "if( pl_char_move( pl_w ) < 0 ){", "	pl_w->routine_2 ++ ;", "	if( pl_w->timer0 ) pl_w->routine_2 ++ ;", "}", "pl_w->routine_2 = 0 ;"))
        self.assertIsNone(ct.bumps_on_end(f, "a_move"))

    def test_real_routines_with_a_nested_write_beside_a_plain_one_are_unknown(self):
        # the nested write rewinds the stage (strike_wall, escape_wall), skips one (grenade_move) or picks between two
        # stages that start alike (hcharge_wait)
        for cid, name in ((0x28, "strike_wall"), (0x28, "escape_wall"), (0x11, "grenade_move"), (0x0B, "hcharge_wait")):
            with self.subTest(func=name):
                src = mc._load_src(REPO / "src" / f"s_pl{cid:02x}.c")
                if src is None:
                    self.skipTest("source not present")
                self.assertIsNone(ct.bumps_on_end(src.funcs, name))

    def test_the_real_routines_with_a_nested_bump_are_unknown(self):
        # s_pl00.c shinkuu_tatsu_spin (`if( --pl_w->timer0 <= 0 ){ pl_w->routine_2 ++ ; }`) and s_pl0a.c rising_move
        for cid, name in ((0x00, "shinkuu_tatsu_spin"), (0x0A, "rising_move"), (0x0A, "screw_catch"), (0x38, "storm_land"), (0x1A, "throw_init")):
            with self.subTest(func=name):
                src = mc._load_src(REPO / "src" / f"s_pl{cid:02x}.c")
                if src is None:
                    self.skipTest("source not present")
                self.assertIsNone(ct.bumps_on_end(src.funcs, name))

    def test_a_ternary_before_the_set_is_not_a_condition_of_it(self):
        f = _funcs(_fn("a_init", "pl_w->atck_no = pl_w->atck_level ? 0x32 : 0x30 ;", "pl_char_set( pl_w, Char_Special, 6 ) ;"))
        self.assertEqual(ct.handover_by_end(f, "a_init", (21, 6), consts=SPECIAL21), "set")
        f = _funcs(_fn("a_init", "pl_w->x = pl_w->y && pl_w->z || pl_w->v ;", "pl_char_set( pl_w, Char_Special, 6 ) ;"))
        self.assertEqual(ct.handover_by_end(f, "a_init", (21, 6), consts=SPECIAL21), "set")

    def test_a_loop_before_the_set_is_not_a_condition_of_it(self):
        f = _funcs(_fn("a_init", "while( pl_w->timer0 ) pl_w->x = 1 ;", "pl_char_set( pl_w, Char_Special, 6 ) ;"))
        self.assertEqual(ct.handover_by_end(f, "a_init", (21, 6), consts=SPECIAL21), "set")

    def test_a_set_inside_a_conditional_part_is_a_condition_of_it_and_only_there(self):
        inside = _funcs(_fn("a_init", "pl_w->x ? pl_char_set( pl_w, Char_Special, 6 ) : 0 ;"))
        self.assertEqual(ct.handover_by_end(inside, "a_init", (21, 6), consts=SPECIAL21), "cond")
        both = _funcs(_fn("a_init", "pl_w->x && pl_char_move( pl_w ) ;", "pl_char_set( pl_w, Char_Special, 6 ) ;"))
        self.assertEqual(ct.handover_by_end(both, "a_init", (21, 6), consts=SPECIAL21), "set")

    def test_an_expression_without_a_call_does_not_fork(self):
        f = _funcs(_fn("a_init", *[f"pl_w->v{i} = pl_w->a{i} ? 1 : 2 ;" for i in range(14)], "pl_char_set( pl_w, Char_Special, 6 ) ;"))
        it = ct._Interp(f, None, SPECIAL21, (21, 6))
        out = it.run_entry("a_init")
        self.assertEqual(len(out), 1)  # 2**14 paths if each ternary forked
        self.assertLess(it.steps, 100)

    def test_the_eight_inits_the_leak_made_a_condition_are_set(self):
        # s_pl00.c shouryu_init, s_pl02.c jsmr_init, s_pl03.c blade_init, s_pl05.c murakumo_init, s_pl0b.c chouhatsu_init,
        # s_pl0e.c webthrow_init, s_pl20.c delta_init, s_pl24.c spike_init: a ternary on the fighter before an unconditional set
        for cid, name in ((0x00, "shouryu_init"), (0x02, "jsmr_init"), (0x03, "blade_init"), (0x05, "murakumo_init"), (0x0B, "chouhatsu_init"), (0x0E, "webthrow_init"), (0x20, "delta_init"), (0x24, "spike_init")):
            with self.subTest(func=name):
                src = mc._load_src(REPO / "src" / f"s_pl{cid:02x}.c")
                if src is None:
                    self.skipTest("source not present")
                self.assertEqual(ct.handover_by_end(src.funcs, name, (21, 0), src.tables, {}), "set")

    def test_the_real_routines_the_old_gate_got_wrong(self):
        # `routine_2++` outside the end branch next to the one inside it: s_pl17.c hviper_init, s_pl1d.c hyper_roll_init,
        # s_pl2c.c shock_init, s_pl03.c shower_init; and the braceless end branch of s_pl11.c tyrant_hold, s_pl19.c bubble_move
        for cid, name, want in (
            (0x0B, "hcharge_init", None),  # hcharge_wait: `routine_2++` at the end, and once more if the shield is off
            (0x17, "hviper_init", None),
            (0x1D, "hyper_roll_init", None),
            (0x2C, "shock_init", None),
            (0x03, "shower_init", None),
            (0x11, "tyrant_hold", True),
            (0x19, "bubble_move", True),
        ):
            with self.subTest(func=name):
                src = mc._load_src(REPO / "src" / f"s_pl{cid:02x}.c")
                if src is None:
                    self.skipTest("source not present")
                self.assertIs(ct.bumps_on_end(src.funcs, name), want)


class InitStepSourceTests(unittest.TestCase):
    """Rows whose measured busy time is one call less than the animation's length (a stepping init), and rows that
    measured the full length (an init that returns)."""

    def _src(self, cid: int):
        src = mc._load_src(REPO / "src" / f"s_pl{cid:02x}.c")
        if src is None:
            self.skipTest("source not present")
        return src

    def _init(self, cid: int, name: str, anim):
        src = self._src(cid)
        consts = dict(mc._parse_defs(REPO, cid).values)
        consts.update(ct.parse_defines(src.stripped))
        return ct.init_step(src.funcs, name, (21, anim) if anim is not None else None, src.tables, consts)

    def test_stepping_inits(self):
        # (character, routine, the Char_Special animation it sets)
        for cid, name, anim in ((0x1D, "item_sel_init", 12), (0x1C, "item_sel_init", 12), (0x1D, "item_ball_init", 9), (0x33, "bomb_init", 10), (0x2E, "bomb_init", 16)):
            with self.subTest(char=cid, func=name):
                r = self._init(cid, name, anim)
                self.assertIsNotNone(r)
                self.assertTrue(r.steps, r)

    def test_returning_inits(self):
        for cid, name, anim in ((0x03, "vector_init", 15), (0x05, "formation_b_init", 50)):
            with self.subTest(char=cid, func=name):
                r = self._init(cid, name, anim)
                self.assertIsNotNone(r)
                self.assertFalse(r.steps, r)

    def test_spawn_flag_of_a_shot_routine(self):
        # s_pl26.c:1338-1345: the effect's `rival` test is not the shot's flag, the sibling `cg_type` test is
        src = self._src(0x26)
        flag = ct.spawn_flag(src.funcs, "shot_init", src.tables)
        self.assertEqual((flag.kind, flag.func), ("type", "shot_move"))
        # s_pl13.c:2129-2140: the hyper flash is on `cg_type == 1`, the shot on `cg_type == 2`
        src = self._src(0x13)
        flag = ct.spawn_flag(src.funcs, "mille_init", src.tables)
        self.assertEqual((flag.func, flag.line), ("mille_shot", 2136))


def _steps(*lines, state=(21, 5), extra=()):
    """`init_step` of a routine that sets Char_Special 5 and then runs `lines`: its answer (True / False / None)."""
    f = _funcs("".join(extra) + _fn("a_init", "pl_char_set( pl_w, Char_Special, 5 ) ;", *lines))
    r = ct.init_step(f, "a_init", state, consts=SPECIAL21)
    return None if r is None else r.steps


class NumberTests(unittest.TestCase):
    """C integer literals: a `U` / `L` suffix and an octal number are numbers, and nothing malformed raises."""

    def test_suffixes_and_bases(self):
        for text, want in (("1U", 1), ("0U", 0), ("0x10UL", 16), ("12l", 12), ("010", 8), ("0x1F", 31), ("2 + 3U", 5)):
            with self.subTest(text=text):
                self.assertEqual(ct.evaluate(text, lambda n: None), want)

    def test_malformed_gives_none(self):
        for text in ("08", "1 +", "(", ")", "1 ? 2", "", "1 << 99", "1 / 0", "f(", "0x", "1.5f", "'a'", "(1", "(int"):
            with self.subTest(text=text):
                self.assertIsNone(ct.evaluate(text, lambda n: None))

    def test_a_suffix_in_a_routine_does_not_raise(self):
        # s_pl20.c delta_init: `pl_w->atck_level ? 1U : 0U`, s_pl24.c spike_init: `pl_w->atck_level ? 2 : 0U`
        for cid, name in ((0x20, "delta_init"), (0x24, "spike_init")):
            with self.subTest(func=name):
                src = mc._load_src(REPO / "src" / f"s_pl{cid:02x}.c")
                if src is None:
                    self.skipTest("source not present")
                # an answer or None, never an exception: and here the answers are known (the routine sets its animation and
                # returns, at once, whatever the ternaries on the fighter before it say)
                r = ct.init_step(src.funcs, name, None, src.tables, {})
                self.assertIsNotNone(r)
                self.assertFalse(r.steps)
                self.assertEqual(ct.handover_by_end(src.funcs, name, (21, 0), src.tables, {}), "set")
                self.assertIs(ct.bumps_on_end(src.funcs, name), False)
                self.assertIsNone(ct.spawn_flag(src.funcs, name, src.tables, {}))

    def test_a_malformed_routine_gives_none(self):
        # a condition no number can be made of is unknown, so the move on one of its sides is not answered
        f = _funcs(_fn("a_init", "pl_char_set( pl_w, Char_Special, 5 ) ;", "if( 08 > 1 || 99999999999999999999 << 70 ) pl_char_move( pl_w ) ;"))
        self.assertIsNone(ct.init_step(f, "a_init", (21, 5), consts=SPECIAL21))


class LoopTests(unittest.TestCase):
    def test_a_call_in_a_do_while_condition_runs(self):
        self.assertTrue(_steps("do {", "\tpl_w->x = 1 ;", "} while( pl_char_move( pl_w ) >= 0 ) ;"))

    def test_a_call_in_the_step_of_a_for_runs(self):
        self.assertTrue(_steps("for( i = 0 ; i < 2 ; i ++, pl_char_move( pl_w ) )", "\tpl_w->x = 1 ;"))

    def test_a_call_in_the_condition_of_a_while_runs(self):
        self.assertTrue(_steps("while( pl_char_move( pl_w ) >= 0 )", "\tpl_w->x = 1 ;"))

    def test_the_body_of_a_for_runs_for_each_pass(self):
        # the move is on the second pass only
        self.assertTrue(_steps("for( i = 0 ; i < 2 ; i ++ ){", "\tif( i == 1 ) pl_char_move( pl_w ) ;", "}"))
        self.assertFalse(_steps("for( i = 0 ; i < 1 ; i ++ ){", "\tif( i == 1 ) pl_char_move( pl_w ) ;", "}"))

    def test_a_loop_that_is_not_entered_runs_nothing(self):
        self.assertFalse(_steps("while( 0 ){", "\tpl_char_move( pl_w ) ;", "}"))

    def test_a_loop_whose_count_is_not_known_gives_none(self):
        self.assertIsNone(_steps("while( pl_w->x ){", "\tpl_char_move( pl_w ) ;", "}"))

    def test_a_loop_that_never_settles_gives_none(self):
        self.assertIsNone(_steps("for( i = 0 ; i < 1000 ; i ++ ){", "\tpl_w->x = i ;", "}"))

    def test_a_comma_statement_runs_both(self):
        self.assertTrue(_steps("pl_w->x = 1, pl_char_move( pl_w ) ;"))


class BuildTests(unittest.TestCase):
    def test_ifdef_of_a_name_the_build_does_not_define(self):
        # `ROM_BOARD` is the arcade board's: the Dreamcast program has none (ports/CMakeLists.txt)
        self.assertFalse(_steps("#ifdef ROM_BOARD", "pl_char_move( pl_w ) ;", "#endif"))
        self.assertTrue(_steps("#ifndef ROM_BOARD", "pl_char_move( pl_w ) ;", "#endif"))
        self.assertFalse(_steps("#if defined( ROM_BOARD )", "pl_char_move( pl_w ) ;", "#endif"))

    def test_an_undefined_name_counts_as_zero_in_an_if(self):
        self.assertTrue(_steps("#if ROM_BOARD == 0", "pl_char_move( pl_w ) ;", "#endif"))
        self.assertFalse(_steps("#if ROM_BOARD == 2", "pl_char_move( pl_w ) ;", "#endif"))

    def test_the_defined_names(self):
        self.assertTrue(_steps("#ifdef TARGET_DC", "pl_char_move( pl_w ) ;", "#endif"))
        self.assertTrue(_steps("#if BUILD_DATE >= 20000412", "pl_char_move( pl_w ) ;", "#endif"))

    def test_a_name_nobody_knows_in_an_if_is_unknown(self):
        self.assertIsNone(_steps("#if MYSTERY > 1", "pl_char_move( pl_w ) ;", "#endif"))


class ShortCircuitTests(unittest.TestCase):
    def test_a_false_left_side_skips_the_right(self):
        self.assertFalse(_steps("pl_w->x = 0 ;", "if( pl_w->x && pl_char_move( pl_w ) < 0 ) pl_w->y = 1 ;"))
        self.assertFalse(_steps("pl_w->x = 0 ;", "pl_w->x && pl_char_move( pl_w ) ;"))

    def test_a_true_left_side_skips_the_right_of_an_or(self):
        self.assertFalse(_steps("pl_w->x = 1 ;", "pl_w->x || pl_char_move( pl_w ) ;"))
        self.assertTrue(_steps("pl_w->x = 0 ;", "pl_w->x || pl_char_move( pl_w ) ;"))

    def test_a_true_left_side_runs_the_right_of_an_and(self):
        self.assertTrue(_steps("pl_w->x = 1 ;", "pl_w->x && pl_char_move( pl_w ) ;"))

    def test_the_branches_of_a_ternary(self):
        self.assertFalse(_steps("pl_w->x = 0 ;", "pl_w->x ? pl_char_move( pl_w ) : 0 ;"))
        self.assertTrue(_steps("pl_w->x = 1 ;", "pl_w->x ? pl_char_move( pl_w ) : 0 ;"))
        self.assertTrue(_steps("pl_w->x = 0 ;", "pl_w->x ? 0 : pl_char_move( pl_w ) ;"))

    def test_an_unknown_left_side_forks(self):
        self.assertIsNone(_steps("pl_w->x && pl_char_move( pl_w ) ;"))
        self.assertIsNone(_steps("pl_w->x ? pl_char_move( pl_w ) : 0 ;"))


class OpaqueCallTests(unittest.TestCase):
    """A call to a routine that is not in the file is left out only when it cannot act on the fighter."""

    def test_a_routine_that_does_not_touch_the_fighter_is_ignored(self):
        self.assertFalse(_steps("HIT_RESET( pl_w ) ;", "land_ck( pl_w ) ;"))

    def test_a_routine_that_sets_an_animation_on_the_fighter_before_the_step_is_unknown(self):
        # src/pl_stand.c-style: pl_stand_ret sets the stand animation with pl_char_set
        self.assertIsNone(_steps("pl_stand_ret( pl_w ) ;", "pl_char_move( pl_w ) ;"))

    def test_the_same_call_after_the_step_changes_nothing(self):
        self.assertTrue(_steps("pl_char_move( pl_w ) ;", "pl_stand_ret( pl_w ) ;"))

    def test_the_same_call_on_a_path_that_returns_before_the_set_costs_nothing(self):
        f = _funcs(_fn("a_init", "if( pl_w->x ){", "\tpl_stand_ret( pl_w ) ;", "\treturn ;", "}", "pl_char_set( pl_w, Char_Special, 5 ) ;", "pl_char_move( pl_w ) ;"))
        self.assertTrue(ct.init_step(f, "a_init", (21, 5), consts=SPECIAL21).steps)

    def test_a_name_defined_nowhere_that_is_given_the_fighter_is_unknown(self):
        self.assertIsNone(_steps("pl_mystery_call( pl_w ) ;", "pl_char_move( pl_w ) ;"))

    def test_a_name_defined_nowhere_that_is_not_given_the_fighter_is_ignored(self):
        self.assertTrue(_steps("pl_mystery_call( 3 ) ;", "pl_char_move( pl_w ) ;"))

    def test_a_call_to_itself_is_unknown(self):
        self.assertIsNone(_steps("a_init( pl_w ) ;"))

    def test_the_fighter_through_an_unknown_function_pointer_is_unknown(self):
        self.assertIsNone(_steps("pl_w->work_func( pl_w ) ;", "pl_char_move( pl_w ) ;"))

    def test_a_macro_with_a_return_is_unknown(self):
        macros = ct._repo_touches("RETURN_IF_OTHER_MACRO_THAT_DOES_NOT_EXIST")
        self.assertIsNone(macros)
        idx = ct._RepoIndex.__new__(ct._RepoIndex)
        idx.defs, idx.memo = {}, None
        idx.macros("#define LEAVE_IF(x) if( x ) return\n#define PLAIN(x) ( x + 1 )\n")
        self.assertIn(-1, idx.touches("LEAVE_IF"))
        self.assertNotIn(-1, idx.touches("PLAIN"))

    def test_a_routine_that_passes_the_fighter_on_to_pl_char_set_is_found(self):
        idx = ct._RepoIndex.__new__(ct._RepoIndex)
        idx.defs, idx.memo = {}, None
        idx.macros("#define SET_IT(w, n) pl_char_set( w, Char_Special, n )\n")
        self.assertEqual(idx.touches("SET_IT"), frozenset({0}))


class RepoIndexAliasTests(unittest.TestCase):
    """A routine that sets an animation on an object the reader cannot tell from its parameters counts as touching."""

    @staticmethod
    def _index(defs):
        idx = ct._RepoIndex.__new__(ct._RepoIndex)
        idx.defs, idx.memo = defs, None
        return idx

    def test_an_alias_or_a_cast_of_the_parameter_counts(self):
        idx = self._index({
            "by_alias": [(["pl_w", "n"], "{ PLAYER_WORK *p = pl_w ;\n pl_char_set( p, Char_Special, n ) ; }", False)],
            "by_cast": [(["pl_w"], "{ pl_char_move( ( PLAYER_WORK * )pl_w ) ; }", False)],
            "by_field": [(["pl_w"], "{ pl_char_set( pl_w->target_w, Char_Stand, 0 ) ; }", False)],
            "direct": [(["a", "pl_w"], "{ pl_char_set( pl_w, Char_Stand, 0 ) ; }", False)],
            "none": [(["pl_w"], "{ pl_w->x = 1 ; }", False)],
        })
        self.assertEqual(idx.touches("by_alias"), frozenset({0, 1}))
        self.assertEqual(idx.touches("by_cast"), frozenset({0}))
        self.assertEqual(idx.touches("by_field"), frozenset({0}))
        self.assertEqual(idx.touches("direct"), frozenset({1}))  # an exact parameter is still told apart
        self.assertEqual(idx.touches("none"), frozenset())

    def test_the_real_routines_that_alias_the_fighter_touch(self):
        # `pl_char_set( em, Char_Damage, .. )` on a local; s_pl11.c calls sp_catch_hit_set( pl_w )
        for name in ("sp_catch_hit_set", "change_counter_tag", "shl0e_01_catch", "shl34_00_trail_move"):
            with self.subTest(func=name):
                got = ct._repo_touches(name)
                if got is None:
                    self.skipTest("source not present")
                self.assertTrue(got, name)

    def test_a_call_to_such_a_routine_is_not_ignored(self):
        f = _funcs(_fn("a_init", "pl_char_set( pl_w, Char_Special, 5 ) ;", "sp_catch_hit_set( pl_w ) ;"))
        if ct._repo_touches("sp_catch_hit_set") is None:
            self.skipTest("source not present")
        self.assertIsNone(ct.init_step(f, "a_init", (21, 5), consts=SPECIAL21))


class EffectEntryTests(unittest.TestCase):
    """`effect_init_step`: the work's own routine, found through a `work_func` assignment with or without a cast."""

    MAIN_A = (
        "static void a_main( PLAYER_WORK *ew )\n{\n\tif( ew->timer0 ){\n\t\tpl_char_set( ew, Char_Special, 5 ) ;\n\t\treturn ;\n\t}\n"
        "\tpl_char_set( ew, Char_Special, 5 ) ;\n\tpl_char_move( ew ) ;\n}\n\n"
    )
    MAIN_B = "static void b_main( PLAYER_WORK *ew )\n{\n\tpl_char_set( ew, Char_Special, 7 ) ;\n}\n\n"

    def _set(self, name, entry, cast="", *more):
        body = [f"ew = work_get( 0, W_SHL_ST, LIST_TOP ) ;", f"ew->work_func = {cast}{entry} ;", *more]
        return _fn(name, *body)

    def step(self, text):
        return ct.effect_init_step(_funcs(text), (21, 5), consts=SPECIAL21)

    def test_a_cast_work_func_is_found(self):
        # src/shl38_01.c:53 `ew->work_func = ( void * )shl38_01_main ;`
        src = mc._load_src(REPO / "src" / "shl38_01.c")
        if src is None:
            self.skipTest("source not present")
        self.assertEqual(ct._work_entries(src.funcs), {"shl38_01_main": ["Shl38_01_set"]})
        plain = _funcs(self.MAIN_A + self._set("a_set", "a_main"))
        cast = _funcs(self.MAIN_A + self._set("a_set", "a_main", "( void * )"))
        self.assertEqual(ct._work_entries(plain), ct._work_entries(cast))
        self.assertTrue(self.step(self.MAIN_A + self._set("a_set", "a_main", "( void * )")).steps)

    def test_the_fields_of_each_entry_are_its_own(self):
        # b_set writes timer0, a_set does not: a_main starts with timer0 = 0
        text = self.MAIN_A + self.MAIN_B + self._set("a_set", "a_main") + self._set("b_set", "b_main", "", "ew->timer0 = 3 ;")
        self.assertTrue(self.step(text).steps)

    def test_a_field_written_in_a_helper_is_written(self):
        helper = _fn("a_fill", "pl_w->timer0 = 3 ;")
        text = self.MAIN_A + helper + self._set("a_set", "a_main", "", "a_fill( ew ) ;")
        self.assertIsNone(self.step(text))

    def test_a_field_the_set_writes_is_unknown(self):
        self.assertIsNone(self.step(self.MAIN_A + self._set("a_set", "a_main", "", "ew->timer0 = 3 ;")))

    def test_a_work_func_the_reader_cannot_place_is_unknown(self):
        self.assertIsNone(self.step(self.MAIN_A + self._set("a_set", "a_main", "", "ew->work_func = tbl[ew->type] ;")))
        self.assertIsNone(self.step(self.MAIN_A + self._set("a_set", "elsewhere_main")))

    def test_the_effects_of_a_pls_file_are_read(self):
        # src/pls*.c holds effects too (the generator reads them next to shl*.c): the reader answers or refuses, never raises
        paths = sorted((REPO / "src").glob("pls*.c"))
        if not paths:
            self.skipTest("source not present")
        placed = 0
        for path in paths:
            src = mc._load_src(path)
            if src is None:
                continue
            with self.subTest(file=path.name):
                try:
                    placed += bool(ct._work_entries(src.funcs))
                except ct.Unsupported:
                    pass  # a work_func the reader cannot place: effect_init_step turns this into None
                ct.effect_init_step(src.funcs, (21, 5), src.tables, {})
        self.assertGreater(placed, 0)


def _handover(*lines, state=(21, 6)):
    return ct.handover_by_end(_funcs(_fn("a_move", *lines)), "a_move", state, consts=SPECIAL21)


class OuterConditionTests(unittest.TestCase):
    """An `if` / `switch` around `if( pl_char_move( pl_w ) < 0 )` is a condition of what the end's branch does."""

    def test_the_handover_under_an_outer_if_is_a_condition(self):
        # s_pl07.c drill_init, s_pl0e.c jump_p_move, s_pl15.c taiyou_init: `if( timer0 == 0 ){ if( pl_char_move < 0 ){ .. } }`
        self.assertEqual(
            _handover(
                "if( pl_w->timer0 == 0 ){",
                "\tif( pl_char_move( pl_w ) < 0 ){",
                "\t\tpl_w->routine_2 ++ ;",
                "\t\tpl_char_set( pl_w, Char_Special, 6 ) ;",
                "\t}",
                "}",
            ),
            "cond",
        )

    def test_the_handover_under_an_outer_switch_is_a_condition(self):
        self.assertEqual(
            _handover(
                "switch( pl_w->routine_3 ){",
                "case 0:",
                "\tif( pl_char_move( pl_w ) < 0 ){",
                "\t\tpl_char_set( pl_w, Char_Special, 6 ) ;",
                "\t}",
                "\tbreak ;",
                "}",
            ),
            "cond",
        )

    def test_the_handover_after_a_test_that_leaves_is_a_condition(self):
        # `if( x ) return ;` above: what follows runs only when x is false
        self.assertEqual(
            _handover(
                "if( pl_w->timer0 ) return ;",
                "if( pl_char_move( pl_w ) < 0 ){",
                "\tpl_char_set( pl_w, Char_Special, 6 ) ;",
                "}",
            ),
            "cond",
        )

    def test_an_outer_test_that_is_decided_is_no_condition(self):
        self.assertEqual(
            _handover(
                "pl_w->timer0 = 0 ;",
                "if( pl_w->timer0 == 0 ){",
                "\tif( pl_char_move( pl_w ) < 0 ){",
                "\t\tpl_char_set( pl_w, Char_Special, 6 ) ;",
                "\t}",
                "}",
            ),
            "end",
        )

    def test_a_bump_in_an_end_branch_under_an_outer_test_is_unknown(self):
        cases = {
            "if": ("if( pl_w->timer0 == 0 ){", "\tif( pl_char_move( pl_w ) < 0 ){", "\t\tpl_w->routine_2 ++ ;", "\t}", "}"),
            "else": (
                "if( pl_w->timer0 == 0 ) pl_w->x = 1 ;",
                "else{",
                "\tif( pl_char_move( pl_w ) < 0 ) pl_w->routine_2 ++ ;",
                "}",
            ),
            "switch": (
                "switch( pl_w->routine_3 ){",
                "case 0:",
                "\tif( pl_char_move( pl_w ) < 0 ){",
                "\t\tpl_w->routine_2 ++ ;",
                "\t}",
                "\tbreak ;",
                "}",
            ),
            "loop": ("while( pl_w->timer0 ){", "\tif( pl_char_move( pl_w ) < 0 ) pl_w->routine_2 ++ ;", "}"),
        }
        for label, lines in cases.items():
            with self.subTest(outer=label):
                self.assertIsNone(ct.bumps_on_end(_funcs(_fn("a_move", *lines)), "a_move"))

    def test_an_outer_test_in_the_caller_of_the_end_branch_is_unknown(self):
        f = _funcs(
            _fn("a_next", "if( pl_char_move( pl_w ) < 0 ) pl_w->routine_2 ++ ;")
            + _fn("a_move", "if( pl_w->timer0 ){", "\ta_next( pl_w ) ;", "}")
        )
        self.assertIsNone(ct.bumps_on_end(f, "a_move"))

    def test_an_end_bump_after_an_if_that_writes_nothing_stays_true(self):
        f = _funcs(_fn("a_move", "if( pl_w->timer0 ) pl_w->x = 1 ;", "if( pl_char_move( pl_w ) < 0 ) pl_w->routine_2 ++ ;"))
        self.assertTrue(ct.bumps_on_end(f, "a_move"))

    def test_the_real_routines_under_an_outer_test_are_not_the_end(self):
        # s_pl06.c neckbreaker_catch_throw, s_pl07.c drill_init, s_pl0e.c jump_p_move, s_pl15.c taiyou_init, s_pl39.c drill_init
        for cid, name in ((0x06, "neckbreaker_catch_throw"), (0x07, "drill_init"), (0x0E, "jump_p_move"), (0x15, "taiyou_init"), (0x39, "drill_init")):
            with self.subTest(func=name):
                src = mc._load_src(REPO / "src" / f"s_pl{cid:02x}.c")
                if src is None:
                    self.skipTest("source not present")
                self.assertIsNone(ct.bumps_on_end(src.funcs, name))


class UnknownDirectiveTests(unittest.TestCase):
    """`#ifdef` / `#ifndef` of a name the build neither defines nor leaves undefined is unknown."""

    def test_an_unknown_ifndef_is_unknown(self):
        self.assertIsNone(_steps("#ifndef UNKNOWN_FLAG", "pl_char_move( pl_w ) ;", "#endif"))

    def test_an_unknown_ifdef_is_unknown(self):
        self.assertIsNone(_steps("#ifdef UNKNOWN_FLAG", "pl_char_move( pl_w ) ;", "#endif"))

    def test_defined_of_an_unknown_name_is_unknown(self):
        self.assertIsNone(_steps("#if defined( UNKNOWN_FLAG )", "pl_char_move( pl_w ) ;", "#endif"))
        self.assertIsNone(_steps("#if !defined UNKNOWN_FLAG", "pl_char_move( pl_w ) ;", "#endif"))
        self.assertFalse(_steps("#if defined( ROM_BOARD )", "pl_char_move( pl_w ) ;", "#endif"))

    def test_an_unknown_name_in_a_skipped_outer_branch_costs_nothing(self):
        self.assertFalse(_steps("#ifdef ROM_BOARD", "#ifdef UNKNOWN_FLAG", "pl_char_move( pl_w ) ;", "#endif", "#endif"))

    def test_the_names_the_build_knows_still_decide(self):
        self.assertTrue(_steps("#ifndef ROM_BOARD", "pl_char_move( pl_w ) ;", "#endif"))
        self.assertTrue(_steps("#ifdef HOST_PORT", "pl_char_move( pl_w ) ;", "#endif"))
        self.assertFalse(_steps("#ifndef HOST_PORT", "pl_char_move( pl_w ) ;", "#endif"))


class SwitchSubjectTests(unittest.TestCase):
    """A `switch` the reader cannot decide is a condition of what is set in it; a `case` label it cannot evaluate is
    not skipped."""

    def test_an_unknown_subject_is_a_condition_inside_the_end_branch(self):
        self.assertEqual(
            _handover(
                "if( pl_char_move( pl_w ) < 0 ){",
                "\tswitch( pl_w->timer0 ){",
                "\tcase 0:",
                "\t\tpl_char_set( pl_w, Char_Special, 6 ) ;",
                "\t\tbreak ;",
                "\t}",
                "}",
            ),
            "cond",
        )

    def test_an_unknown_subject_is_a_condition_of_a_set(self):
        self.assertEqual(
            _handover(
                "pl_char_move( pl_w ) ;",
                "switch( pl_w->timer0 ){",
                "case 0:",
                "\tpl_char_set( pl_w, Char_Special, 6 ) ;",
                "\tbreak ;",
                "}",
            ),
            "cond",
        )

    def test_the_switch_is_no_condition_of_what_follows_it(self):
        self.assertEqual(
            _handover(
                "switch( pl_w->timer0 ){",
                "case 0:",
                "\tpl_w->x = 1 ;",
                "\tbreak ;",
                "}",
                "pl_char_set( pl_w, Char_Special, 6 ) ;",
            ),
            "set",
        )

    def test_a_known_subject_is_no_condition(self):
        self.assertEqual(
            _handover(
                "pl_w->routine_3 = 1 ;",
                "switch( pl_w->routine_3 ){",
                "case 0:",
                "\tbreak ;",
                "case 1:",
                "\tpl_char_set( pl_w, Char_Special, 6 ) ;",
                "\tbreak ;",
                "}",
            ),
            "set",
        )

    def test_a_case_label_that_cannot_be_evaluated_is_unknown(self):
        # `MYSTERY` may be 1: the subject may enter at the first case, which steps
        self.assertIsNone(
            _steps("pl_w->x = 1 ;", "switch( pl_w->x ){", "case MYSTERY:", "\tpl_char_move( pl_w ) ;", "\tbreak ;", "}")
        )

    def test_a_case_that_matches_wins_over_a_label_that_cannot_be_evaluated(self):
        # two cases of one switch never have the same value, so the one that equals the subject is the entry
        self.assertTrue(
            _steps(
                "pl_w->x = 1 ;",
                "switch( pl_w->x ){",
                "case MYSTERY:",
                "\tbreak ;",
                "case 1:",
                "\tpl_char_move( pl_w ) ;",
                "\tbreak ;",
                "}",
            )
        )

    def test_a_label_that_cannot_be_evaluated_next_to_a_default(self):
        self.assertIsNone(
            _steps(
                "pl_w->x = 1 ;",
                "switch( pl_w->x ){",
                "case MYSTERY:",
                "\tpl_char_move( pl_w ) ;",
                "\tbreak ;",
                "default:",
                "\tbreak ;",
                "}",
            )
        )


class AliasAndCastTests(unittest.TestCase):
    """The fighter handed on under another name, or through a pointer cast."""

    def test_a_pointer_cast_is_the_same_fighter(self):
        self.assertTrue(_steps("pl_char_move( ( PLAYER_WORK * )pl_w ) ;"))
        self.assertTrue(_steps("pl_char_move( (PLAYER_WORK *)pl_w ) ;"))

    def test_a_cast_fighter_given_to_a_routine_of_the_file_is_followed(self):
        extra = _fn("a_step", "pl_char_move( pl_w ) ;")
        self.assertTrue(_steps("a_step( (PLAYER_WORK *)pl_w ) ;", extra=(extra,)))

    def test_a_local_alias_of_the_fighter_is_unknown(self):
        self.assertIsNone(_steps("PLAYER_WORK *p = pl_w ;", "pl_char_move( p ) ;"))
        self.assertIsNone(_steps("PLAYER_WORK *p ;", "p = pl_w ;", "pl_char_move( p ) ;"))
        self.assertIsNone(_steps("PLAYER_WORK *p = (PLAYER_WORK *)pl_w ;", "pl_char_move( p ) ;"))

    def test_an_alias_set_in_a_for_header_is_unknown(self):
        self.assertIsNone(_steps("for( p = pl_w ; p ; p = 0 )", "\tpl_char_move( p ) ;"))

    def test_the_handover_reader_refuses_an_alias_too(self):
        f = _funcs(
            _fn("a_move", "PLAYER_WORK *p = pl_w ;", "if( pl_char_move( p ) < 0 ){", "\tpl_char_set( pl_w, Char_Special, 6 ) ;", "}")
        )
        self.assertIsNone(ct.handover_by_end(f, "a_move", (21, 6), consts=SPECIAL21))

    def test_a_copy_of_a_field_is_no_alias(self):
        self.assertFalse(_steps("n = pl_w->routine_2 ;"))

    def test_another_object_is_still_not_the_fighter(self):
        self.assertFalse(_steps("pl_char_move( other ) ;"))


class AliasFormsTests(unittest.TestCase):
    """The fighter handed on under another name or through a cast in the forms the first alias tests did not cover: the
    answer is None (or right), never a wrong one."""

    def _all_three(self, *lines):
        """`init_step`, `handover_by_end` and `bumps_on_end` of a routine whose end test is `pl_char_move( .. ) < 0`."""
        f = _funcs(_fn("a_move", "pl_char_set( pl_w, Char_Special, 5 ) ;", *lines))
        step = ct.init_step(f, "a_move", (21, 5), consts=SPECIAL21)
        return (
            None if step is None else step.steps,
            ct.handover_by_end(f, "a_move", (21, 6), consts=SPECIAL21),
            ct.bumps_on_end(f, "a_move"),
        )

    def test_a_const_alias_is_unknown(self):
        self.assertIsNone(_steps("const PLAYER_WORK *p = pl_w ;", "pl_char_move( p ) ;"))
        self.assertIsNone(_steps("const PLAYER_WORK *const p = pl_w ;", "pl_char_move( p ) ;"))
        self.assertIsNone(_steps("const PLAYER_WORK *p = (PLAYER_WORK *)pl_w ;", "pl_char_move( p ) ;"))

    def test_a_const_declaration_that_is_no_alias_is_still_skipped(self):
        # a jump table (`static` / `const`) is a declaration, not a call
        self.assertFalse(_steps("static void ( *const tbl[] )( PLAYER_WORK * ) = { a_init } ;"))
        self.assertFalse(_steps("const Sint16 n = pl_w->x ;"))
        self.assertTrue(_steps("const Sint16 n = pl_w->x ;", "pl_char_move( pl_w ) ;"))

    def test_a_parenthesised_cast_is_the_same_fighter(self):
        self.assertEqual(ct._strip_ptr_cast("((PLAYER_WORK *)pl_w)"), "pl_w")
        self.assertEqual(ct._strip_ptr_cast("( ( PLAYER_WORK * )pl_w )"), "pl_w")
        self.assertEqual(ct._strip_ptr_cast("(((PLAYER_WORK *)pl_w))"), "pl_w")
        self.assertEqual(ct._strip_ptr_cast("(PLAYER_WORK *)pl_w"), "pl_w")
        self.assertEqual(ct._strip_ptr_cast("(pl_w)"), "pl_w")
        self.assertEqual(ct._strip_ptr_cast("( (Uint8)x )"), "(Uint8)x")  # an integer cast changes the value
        self.assertTrue(_steps("pl_char_move( ((PLAYER_WORK *)pl_w) ) ;"))
        self.assertIsNone(_steps("PLAYER_WORK *p = ((PLAYER_WORK *)pl_w) ;", "pl_char_move( p ) ;"))

    def test_an_alias_made_inside_a_condition_is_unknown(self):
        self.assertIsNone(_steps("if( (p = pl_w) ) pl_char_move( p ) ;"))
        self.assertIsNone(_steps("if( ( p = (PLAYER_WORK *)pl_w ) ) pl_char_move( p ) ;"))
        self.assertIsNone(_steps("while( ( p = pl_w ) )", "\tpl_char_move( p ) ;"))
        self.assertIsNone(_steps("if( pl_w->x && ( p = pl_w ) ) pl_char_move( p ) ;"))

    def test_a_condition_that_only_compares_is_no_alias(self):
        self.assertTrue(_steps("pl_w->x = 1 ;", "if( (pl_w->x == 1) ) pl_char_move( pl_w ) ;"))
        # a copy of a field is not a copy of the fighter
        self.assertTrue(_steps("if( (n = pl_w->x) == 1 ) pl_char_move( pl_w ) ;", "else pl_char_move( pl_w ) ;"))

    def test_the_end_test_reads_a_cast_fighter(self):
        _, handover, bumps = self._all_three(
            "if( pl_char_move( (PLAYER_WORK *)pl_w ) < 0 ){", "\tpl_w->routine_2 ++ ;", "\tpl_char_set( pl_w, Char_Special, 6 ) ;", "}"
        )
        self.assertEqual((handover, bumps), ("end", True))

    def test_bumps_on_end_refuses_an_alias(self):
        for lines in (
            ("PLAYER_WORK *p = pl_w ;", "if( pl_char_move( p ) < 0 ){", "\tpl_w->routine_2 ++ ;", "}"),
            ("const PLAYER_WORK *p = pl_w ;", "if( pl_char_move( p ) < 0 ){", "\tpl_w->routine_2 ++ ;", "}"),
            ("PLAYER_WORK *p ;", "p = (PLAYER_WORK *)pl_w ;", "if( pl_char_move( p ) < 0 ){", "\tpl_w->routine_2 ++ ;", "}"),
            ("PLAYER_WORK *p ;", "if( (p = pl_w) ) pl_char_move( p ) ;", "pl_w->routine_2 ++ ;"),
        ):
            with self.subTest(lines=lines[0]):
                f = _funcs(_fn("a_move", *lines))
                self.assertIsNone(ct.bumps_on_end(f, "a_move"))

    def test_the_three_readers_agree_on_an_alias(self):
        steps, handover, bumps = self._all_three(
            "PLAYER_WORK *p = pl_w ;", "if( pl_char_move( p ) < 0 ){", "\tpl_w->routine_2 ++ ;", "\tpl_char_set( pl_w, Char_Special, 6 ) ;", "}"
        )
        self.assertEqual((steps, handover, bumps), (None, None, None))

    def test_a_cast_fighter_given_to_a_routine_is_followed_by_bumps_on_end(self):
        extra = _fn("a_wait", "if( pl_char_move( pl_w ) < 0 ){", "\tpl_w->routine_2 ++ ;", "}")
        f = _funcs(extra + _fn("a_move", "a_wait( (PLAYER_WORK *)pl_w ) ;"))
        self.assertTrue(ct.bumps_on_end(f, "a_move"))


class UnknownCastShortCircuitTests(unittest.TestCase):
    """A cast to a type the reader does not know has no known value, but `0 &&` and `1 ||` still decide."""

    def _e(self, text, lookup=lambda n: None):
        return ct.evaluate(text, lookup)

    def test_a_short_circuit_decides_around_an_unknown_cast(self):
        for text, want in (
            ("0 && (Float)5", 0), ("1 || (Float)5", 1), ("0 && (void *)x", 0), ("1 || (void *)x", 1),
            ("0 && (PLAYER_WORK *)pl_w", 0), ("0 && (const Foo)5", 0), ("0 && (struct foo *)p", 0),
            ("0 && ( Float )( 1 + 2 )", 0), ("0 && (Float)5 && 1", 0), ("1 || (Float)5 || 0", 1),
            ("(Float)5 && 0", 0), ("(Float)5 || 1", 1),
        ):
            with self.subTest(text=text):
                self.assertEqual(self._e(text), want)

    def test_the_value_of_an_unknown_cast_stays_unknown(self):
        for text in ("(Float)5", "(void *)x", "(PLAYER_WORK *)pl_w", "1 && (Float)5", "0 || (Float)5", "(Float)5 + 1", "(const Foo)5"):
            with self.subTest(text=text):
                self.assertIsNone(self._e(text))

    def test_a_parenthesised_variable_is_no_cast(self):
        look = lambda n: {"x": 7, "a": 6, "b": 3}.get(n)  # noqa: E731
        for text, want in (
            ("( x ) + 5", 12), ("( x ) - 5", 2), ("( x ) * 2", 14), ("( a ) & b", 2), ("( x )", 7), ("(x)", 7), ("(x) / 2", 3),
            ("(x) == 7", 1), ("(x) ? 1 : 2", 1), ("(x) && 1", 1), ("(x) || 0", 1), ("(x) < 9", 1), ("(x) % 4", 3),
            ("( x ) << 1", 14), ("((x)) + 1", 8), ("!(x)", 0), ("-(x)", -7),
        ):
            with self.subTest(text=text):
                self.assertEqual(self._e(text, look), want)

    def test_an_unknown_variable_in_parentheses_stays_unknown(self):
        self.assertIsNone(self._e("( y ) + 5"))
        self.assertIsNone(self._e("( y )"))
        self.assertIsNone(self._e("( y ) - 5"))

    def test_the_cast_decides_a_condition_of_a_run(self):
        self.assertFalse(_steps("if( 0 && (Float)pl_w->x ) pl_char_move( pl_w ) ;"))
        self.assertTrue(_steps("if( 1 || (void *)pl_w ) pl_char_move( pl_w ) ;"))
        self.assertIsNone(_steps("if( (Float)pl_w->x ) pl_char_move( pl_w ) ;"))


class SpawnTestShapeTests(unittest.TestCase):
    """The flag test must be the flag itself: a negation or a comparison is a different test."""

    SHOT = "\tshl01_00_set( pl_w ) ;"

    def _flag(self, cond):
        return ct.spawn_flag(_funcs(_fn("a_shot", f"if( {cond} )", self.SHOT)), "a_shot")

    def test_the_plain_flag_is_found(self):
        self.assertEqual(self._flag("pl_w->cg_type").kind, "type")
        self.assertEqual(self._flag("HI_BYTE( pl_w->cg_rival ) & 0x10").mask, 0x1000)
        self.assertEqual(self._flag("HI_BYTE( pl_w->cg_rival )").kind, "rival")
        self.assertEqual(self._flag("( pl_w->cg_type )").kind, "type")
        self.assertEqual(self._flag("pl_w->cg_type && pl_w->timer0 == 0").kind, "type")
        self.assertEqual(self._flag("pl_w->timer0 == 0 && pl_w->cg_type").kind, "type")

    def test_a_negated_flag_is_unknown(self):
        for cond in ("!pl_w->cg_type", "! pl_w->cg_type", "!( pl_w->cg_type )", "!HI_BYTE( pl_w->cg_rival )", "!( HI_BYTE( pl_w->cg_rival ) & 0x10 )"):
            with self.subTest(cond=cond):
                self.assertIsNone(self._flag(cond))

    def test_a_flag_compared_with_a_value_carries_the_value(self):
        # `== n` is the one comparison the answer can say: the shot leaves on that value, not on any non-zero one
        for cond, kind, value in (
            ("pl_w->cg_type == 2", "type", 2),
            ("pl_w->cg_type == 0x80", "type", 0x80),
            ("pl_w->cg_type == 3 && pl_w->timer0", "type", 3),
            ("pl_w->timer0 && pl_w->cg_type == 3", "type", 3),
            ("HI_BYTE( pl_w->cg_rival ) == 2", "rival", 2),
        ):
            with self.subTest(cond=cond):
                flag = self._flag(cond)
                self.assertEqual((flag.kind, flag.value), (kind, value))
        self.assertIsNone(self._flag("pl_w->cg_type").value)
        self.assertIsNone(self._flag("HI_BYTE( pl_w->cg_rival ) & 0x10").value)

    def test_any_other_comparison_of_the_flag_is_unknown(self):
        for cond in (
            "pl_w->cg_type != 2",
            "pl_w->cg_type < 0",
            "pl_w->cg_type >= 3",
            "2 == pl_w->cg_type",
            "pl_w->cg_type == MYSTERY",
            "pl_w->cg_type == 2 || pl_w->timer0",
            "pl_w->timer0 || pl_w->cg_type",
            "( HI_BYTE( pl_w->cg_rival ) & 0x10 ) == 0",
            "HI_BYTE( pl_w->cg_rival ) & 0x10 == 0",
            "HI_BYTE( pl_w->cg_rival ) > 1",
            "pl_w->cg_type + 1",
        ):
            with self.subTest(cond=cond):
                self.assertIsNone(self._flag(cond))

    def test_a_shot_under_a_further_test_of_the_same_flag_is_unknown(self):
        # s_pl01.c banish_move: `if( HI_BYTE( cg_rival ) ){ .. if( HI_BYTE( cg_rival ) == 2 ) shl01_00_set( pl_w ) ; }`
        f = _funcs(
            _fn(
                "a_shot",
                "if( HI_BYTE( pl_w->cg_rival ) ){",
                "\tif( HI_BYTE( pl_w->cg_rival ) == 2 ) shl01_00_set( pl_w ) ;",
                "}",
            )
        )
        self.assertIsNone(ct.spawn_flag(f, "a_shot"))

    def test_the_real_routines_that_compare_the_flag(self):
        # s_pl01.c:1658 banish_move (`if( HI_BYTE( cg_rival ) ){ .. if( HI_BYTE( cg_rival ) == 2 ) shl01_00_set }`),
        # s_pl06.c:1646 kick_rise (`cg_type == 3`), s_pl2f.c:1112 rapid_move (`cg_type < 0`)
        for cid, name, want in ((0x01, "banish_move", None), (0x06, "kick_rise", 3), (0x2F, "rapid_move", None)):
            with self.subTest(func=name):
                src = mc._load_src(REPO / "src" / f"s_pl{cid:02x}.c")
                if src is None:
                    self.skipTest("source not present")
                flag = ct.spawn_flag(src.funcs, name, src.tables, {})
                self.assertEqual(None if flag is None else flag.value, want)
                self.assertEqual(flag is None, want is None)


class SpawnFlagMaskTests(unittest.TestCase):
    """`SpawnFlag.mask` of a `type` flag is the bit mask the routine tests (`cg_type & N`), 0 for the flag alone."""

    SHOT = "	shl01_00_set( pl_w ) ;"

    def _flag(self, cond):
        return ct.spawn_flag(_funcs(_fn("a_shot", f"if( {cond} )", self.SHOT)), "a_shot")

    def test_the_tested_bits_are_the_mask(self):
        for cond, mask in (
            ("pl_w->cg_type & 0x10", 0x10),
            ("pl_w->cg_type & 0x80", 0x80),
            ("pl_w->cg_type&4", 4),
            ("( pl_w->cg_type & 0x10 )", 0x10),
            ("pl_w->cg_type & 0x10U", 0x10),
            ("pl_w->timer0 == 0 && pl_w->cg_type & 0x20", 0x20),
            ("pl_w->cg_type & 0x10 && pl_w->timer0", 0x10),
        ):
            with self.subTest(cond=cond):
                flag = self._flag(cond)
                self.assertEqual((flag.kind, flag.mask, flag.value), ("type", mask, None))

    def test_the_flag_alone_has_no_mask(self):
        for cond in ("pl_w->cg_type", "( pl_w->cg_type )", "pl_w->cg_type && pl_w->timer0"):
            with self.subTest(cond=cond):
                self.assertEqual(self._flag(cond).mask, 0)
        self.assertEqual(self._flag("pl_w->cg_type == 2").mask, 0)  # a value, not a mask

    def test_a_mask_of_no_bits_is_never_true(self):
        for cond in ("pl_w->cg_type & 0", "pl_w->cg_type & 0x00", "( pl_w->cg_type & 0 )"):
            with self.subTest(cond=cond):
                self.assertIsNone(self._flag(cond))

    def test_the_rival_mask_is_what_it_was(self):
        self.assertEqual(self._flag("HI_BYTE( pl_w->cg_rival ) & 0x10").mask, 0x1000)
        self.assertEqual(self._flag("HI_BYTE( pl_w->cg_rival )").mask, 0xFF00)

    def test_real_routines_that_test_a_bit(self):
        # the routine that sets the shot and the bits its `cg_type` test reads; Ryu's Hadouken tests the flag alone
        for cid, name, func, mask in (
            (0x0C, "webball_init", "webball_shot", 1),  # s_pl0c.c:1546
            (0x0D, "slam_init", "slam_move", 2),  # s_pl0d.c:1682
            (0x37, "dynamite_init", "dynamite_move", 0x10),  # s_pl37.c:1799
            (0x1F, "sp_missile", "sp_missile", 0x80),  # s_pl1f.c:2190
            (0x00, "hadou_init", "hadou_move", 0),  # s_pl00.c:1052
        ):
            with self.subTest(func=name):
                src = mc._load_src(REPO / "src" / f"s_pl{cid:02x}.c")
                flag = ct.spawn_flag(src.funcs, name, src.tables, {})
                self.assertIsNotNone(flag)
                self.assertEqual((flag.kind, flag.func, flag.mask, flag.value), ("type", func, mask, None))


class CastTests(unittest.TestCase):
    """A narrowing cast truncates (the widths are `include/types.h`'s typedefs), any other cast is unknown."""

    def _e(self, text):
        return ct.evaluate(text, lambda n: None)

    def test_the_fixed_width_types_truncate(self):
        for text, want in (
            ("(Uint8)256", 0), ("(Uint8)300", 44), ("(Uint8)-1", 255), ("(Sint8)255", -1), ("(Sint8)128", -128), ("(Sint8)127", 127),
            ("(Uint16)65537", 1), ("(Uint16)-1", 65535), ("(Sint16)40000", -25536), ("(Sint16)32768", -32768), ("(Sint16)5", 5),
            ("(Uint32)-1", 4294967295), ("(Sint32)4294967295", -1), ("(Sint32)2147483648", -2147483648), ("( Uint8 )( 1 + 255 )", 0),
            ("(Uint8)0x1FF", 255), ("(Sint16)-1", -1), ("(Uint8)1 + 2", 3), ("-(Sint8)200", 56),
        ):
            with self.subTest(text=text):
                self.assertEqual(self._e(text), want)

    def test_any_other_cast_is_unknown(self):
        for text in (
            "(int)5", "(short)5", "(char)300", "(long)5", "(unsigned)5", "(signed)5", "(unsigned char)257", "(unsigned short)3",
            "(Foo)3", "(Float)3", "(Uint8 *)3",
        ):
            with self.subTest(text=text):
                self.assertIsNone(self._e(text))

    def test_a_cast_value_decides_a_condition(self):
        # `(Uint8)256` is 0: the branch is not taken
        self.assertFalse(_steps("if( (Uint8)256 ) pl_char_move( pl_w ) ;"))
        self.assertTrue(_steps("if( (Uint8)257 ) pl_char_move( pl_w ) ;"))
        self.assertIsNone(_steps("if( (int)pl_w->x ) pl_char_move( pl_w ) ;"))


class LeavingTestTests(unittest.TestCase):
    """A test that can leave the routine is a condition of what follows it, inside the end's branch and above the end
    test."""

    def test_a_return_inside_the_end_branch_is_a_condition_of_the_set_after_it(self):
        # s_pl05.c warp_in, s_pl07.c tornado_up, s_pl27.c shippu_kick: `if( end ){ if( !timer0 ) return ; pl_char_set }`
        shapes = (
            ("if( !pl_w->timer0 ) return ;",),
            ("switch( pl_w->timer0 ){", "case 0:", "\treturn ;", "}"),
            ("while( pl_w->timer0 ) return ;",),
        )
        for inner in shapes:
            with self.subTest(inner=inner[0]):
                lines = ["if( pl_char_move( pl_w ) < 0 ){"]
                lines += ["\t" + x for x in inner]
                lines += ["\tpl_char_set( pl_w, Char_Special, 6 ) ;", "}"]
                self.assertEqual(_handover(*lines), "cond")

    def test_an_end_test_below_a_test_that_leaves_does_not_decide_the_write_alone(self):
        # s_pl07.c, s_pl39.c drill_move: `if( pos.y < ground_y ){ .. return ; } if( pl_char_move < 0 ) routine_2 ++ ;`
        f = _funcs(
            _fn(
                "a_move",
                "if( pl_w->pos.y < pl_w->ground_y ){",
                "\tpl_w->timer0 = 0 ;",
                "\treturn ;",
                "}",
                "if( pl_char_move( pl_w ) < 0 ){",
                "\tpl_w->routine_2 ++ ;",
                "}",
            )
        )
        self.assertIsNone(ct.bumps_on_end(f, "a_move"))

    def test_an_end_test_that_returns_is_no_condition_of_the_next_statement(self):
        f = _funcs(_fn("a_move", "if( pl_char_move( pl_w ) < 0 ){", "\tpl_w->routine_2 ++ ;", "\treturn ;", "}", "pl_w->timer0 ++ ;"))
        self.assertTrue(ct.bumps_on_end(f, "a_move"))


class FlagTermTests(unittest.TestCase):
    """`spawn_flag` takes the flag only when its own term of the condition is the flag (or `cg_type & n`, or `== n`)."""

    SHOT = "\tshl01_00_set( pl_w ) ;"

    def _flag(self, cond):
        return ct.spawn_flag(_funcs(_fn("a_shot", f"if( {cond} )", self.SHOT)), "a_shot")

    def test_a_compared_or_wrapped_flag_is_unknown(self):
        for cond in (
            "( pl_w->cg_type & 1 ) == 0",
            "~pl_w->cg_type",
            "pl_w->timer0 ? 1 : pl_w->cg_type",
            "foo( pl_w->cg_type )",
            "tbl[pl_w->cg_type]",
            "( HI_BYTE( pl_w->cg_rival ) & 0x10 ) == 0",
            "pl_w->timer0 == 0 && !( pl_w->cg_type )",
        ):
            with self.subTest(cond=cond):
                self.assertIsNone(self._flag(cond))

    def test_the_flag_as_a_term_is_found(self):
        self.assertIsNone(self._flag("pl_w->cg_type & 0x80").value)
        self.assertEqual(self._flag("pl_w->cg_type & 0x80").kind, "type")
        self.assertEqual(self._flag("( pl_w->cg_type ) && ( pl_w->timer0 == 0 || pl_w->timer1 )").kind, "type")
        self.assertEqual(self._flag("pl_w->timer0 == 0 && pl_w->cg_type == 2").value, 2)


class RefineTests(unittest.TestCase):
    """`_Interp.refine` records a value only where the condition's outcome fixes it (spec 4.3 part 6.4)."""

    def _refine(self, text, truth, env=None):
        it = ct._Interp({})
        st = ct._State(dict(env or {}))
        fr = ct._Frame("f", None, {"pl_w": ct._OBJ}, 0, (), {})
        it.refine(text, st, fr, truth)
        return st.env

    def test_a_true_or_records_nothing(self):
        self.assertEqual(self._refine("pl_w->routine_2 == 1 || pl_w->timer0 == 2", True), {})

    def test_a_false_and_records_only_what_it_does_not_overwrite(self):
        self.assertEqual(self._refine("pl_w->routine_2 != 1 && pl_w->timer0 == 2", False, {"O.timer0": 2}), {"O.timer0": 2})

    def test_a_true_and_records_both_terms(self):
        self.assertEqual(self._refine("pl_w->routine_2 == 1 && pl_w->timer0 == 2", True), {"O.routine_2": 1, "O.timer0": 2})


class EveryInitTests(unittest.TestCase):
    """The reader over every `*_init` routine of `src/s_pl*.c`: no exception, and no internal error."""

    def test_no_routine_raises(self):
        ct.unknown_log.clear()
        counts = {"init_step": {}, "spawn_flag": {}, "bumps_on_end": {}, "handover_by_end": {}}
        total = 0
        for path in sorted((REPO / "src").glob("s_pl*.c")):
            src = mc._load_src(path)
            if src is None:
                continue
            for name in src.funcs:
                if not name.endswith("_init"):
                    continue
                total += 1
                answers = {
                    "init_step": ct.init_step(src.funcs, name, None, src.tables, {}),
                    "spawn_flag": ct.spawn_flag(src.funcs, name, src.tables, {}),
                    "bumps_on_end": ct.bumps_on_end(src.funcs, name),
                    "handover_by_end": ct.handover_by_end(src.funcs, name, (21, 0), src.tables, {}),
                }
                for k, v in answers.items():
                    v = v.steps if isinstance(v, ct.InitStep) else (v is not None) if k == "spawn_flag" else v
                    counts[k][v] = counts[k].get(v, 0) + 1
        if total == 0:
            self.skipTest("source not present")
        internal = [e for e in ct.unknown_log if e[1].startswith("internal")]
        self.assertEqual(internal, [])
        self.assertEqual(sum(counts["init_step"].values()), total)


if __name__ == "__main__":
    unittest.main()
