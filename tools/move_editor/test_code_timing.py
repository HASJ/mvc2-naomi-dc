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
