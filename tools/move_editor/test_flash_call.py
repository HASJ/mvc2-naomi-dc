"""Tests of `flash_call` (the routine call that starts a hyper's super freeze) and of the tick the timing model takes off
for it.

The frame meter does not count the frame on which the attacker's routine starts the freeze (`src/pl_sub.c:1553-1556`,
`src/dc/training_api.c:515`, `ports/port/training/frame_meter.c:103-108`), so a model that counts every routine call up
to the first hitbox counts one call too many when that call comes first. The synthetic cases pin each shape the reader
reads and the ones it refuses; the source cases pin real rows.

Run from tools/:  python -m unittest move_editor.test_flash_call
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path
from unittest import mock

TOOLS = Path(__file__).resolve().parent.parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

import gen_movelists as gm  # noqa: E402
from move_editor import flash_call as fc, frame_data as fd, move_catalog as mc  # noqa: E402
from move_editor.c_data import CGFrame, FrameBox  # noqa: E402
from move_editor.csrc import parse_functions, parse_tables  # noqa: E402

REPO = TOOLS.parent
DISC = fd.default_disc_dir(REPO)
need_disc = unittest.skipUnless((DISC / "PL00_DAT.BIN").exists(), "ports/build-dist/disc is not available")
CONSTS = {"Char_Super": 22}


def _fn(name: str, *lines: str) -> str:
    body = "".join(f"\t{line}\n" for line in lines)
    return f"static void {name}( PLAYER_WORK *pl_w )\n{{\n{body}}}\n"


def _move(wait: str, after: str = "pl_char_move( pl_w ) ;") -> str:
    """A move of three stages called through `a_jmp[pl_w->routine_3]`: `a_init` sets 22:0, `a_wait` is `wait`, `a_next`
    runs `after`."""
    return (
        _fn("a_init", "pl_w->routine_3 ++ ;", "pl_char_set( pl_w, Char_Super, 0 ) ;")
        + _fn("a_wait", *wait.split("\n"))
        + _fn("a_next", *after.split("\n"))
        + "static void ( *a_jmp[] )( PLAYER_WORK *pl_w ) = { a_init, a_wait, a_next } ;\n"
        + _fn("a_main", "a_jmp[pl_w->routine_3]( pl_w ) ;")
    )


def _nested(after: str) -> str:
    """A move of two tables: `a_jmp[pl_w->routine_2]` = { `a_ready`, `a_next` }, and `a_ready` runs
    `a_ready_jmp[pl_w->routine_3]` = { `a_init`, `a_wait` }. `a_wait` flashes on a frame code and hands over with
    `routine_2 ++ ; routine_3 = 0 ;`; `a_next` runs `after`."""
    wait = TYPE_WAIT.replace("pl_w->routine_3 ++ ;", "pl_w->routine_2 ++ ;\npl_w->routine_3 = 0 ;")
    return (
        _fn("a_init", "pl_w->routine_3 ++ ;", "pl_char_set( pl_w, Char_Super, 0 ) ;")
        + _fn("a_wait", *wait.split("\n"))
        + "static void ( *a_ready_jmp[] )( PLAYER_WORK *pl_w ) = { a_init, a_wait } ;\n"
        + _fn("a_ready", "a_ready_jmp[pl_w->routine_3]( pl_w ) ;")
        + _fn("a_next", *after.split("\n"))
        + "static void ( *a_jmp[] )( PLAYER_WORK *pl_w ) = { a_ready, a_next } ;\n"
        + _fn("a_main", "a_jmp[pl_w->routine_2]( pl_w ) ;")
    )


def _read(src: str):
    return fc.flash_call(parse_functions(src), {(22, 0): ("a_init",), (22, 1): ("a_wait",)}, parse_tables(src), CONSTS)


TYPE_WAIT = "pl_char_move( pl_w ) ;\nif( pl_w->cg_type )\n{\npl_hyper_start( pl_w ) ;\npl_w->routine_3 ++ ;\n}"


class FlashReaderTests(unittest.TestCase):
    """(b) The three trigger shapes, and the shapes the reader gives None for."""

    def test_a_frame_code_test_after_the_step_is_type(self):
        f = _read(_move(TYPE_WAIT))
        self.assertIsNotNone(f, fc.why_none)
        self.assertEqual((f.func, f.trigger, f.state, f.flag, f.mask, f.value), ("a_wait", "type", (22, 0), "type", 0, None))

    def test_a_masked_frame_code_keeps_its_bits(self):
        f = _read(_move(TYPE_WAIT.replace("pl_w->cg_type )", "pl_w->cg_type & 2 )")))
        self.assertEqual((f.trigger, f.mask), ("type", 2))

    def test_the_end_of_the_animation_with_a_set_in_the_same_branch_is_end_same(self):
        wait = "if( pl_char_move( pl_w ) < 0 )\n{\npl_hyper_start( pl_w ) ;\npl_char_set( pl_w, Char_Super, 1 ) ;\npl_w->routine_3 ++ ;\n}"
        f = _read(_move(wait))
        self.assertIsNotNone(f, fc.why_none)
        self.assertEqual((f.trigger, f.state), ("end_same", (22, 0)))

    END_WAIT = "if( pl_char_move( pl_w ) < 0 )\n{\npl_hyper_start( pl_w ) ;\npl_w->routine_3 ++ ;\n}"

    def _end_next(self, after: str):
        src = _move(self.END_WAIT, after)
        return fc.flash_call(parse_functions(src), {(22, 0): ("a_init",), (22, 1): ("a_next",)}, parse_tables(src), CONSTS)

    def test_the_end_of_the_animation_with_no_set_is_end_next(self):
        # the next stage sets the next animation and returns without a step (`src/s_pl0b.c:1956-1968`, Captain America's
        # `hstars_start`): the handover call the model does not lay is the flash call the meter does not count
        f = self._end_next("pl_w->routine_3 ++ ;\npl_char_set( pl_w, Char_Super, 1 ) ;")
        self.assertIsNotNone(f, fc.why_none)
        self.assertEqual((f.trigger, f.state), ("end_next", (22, 0)))

    def test_end_next_whose_next_stage_steps_in_its_setting_call_gives_none(self):
        self.assertIsNone(self._end_next("pl_char_set( pl_w, Char_Super, 1 ) ;\npl_char_move( pl_w ) ;"))
        self.assertIn("runs pl_char_move in the call that sets", fc.why_none[0])

    def test_end_next_whose_next_stage_sets_nothing_or_later_gives_none(self):
        self.assertIsNone(self._end_next("pl_char_move( pl_w ) ;"))
        self.assertIn("does not set 22:1 at once", fc.why_none[0])
        self.assertIsNone(self._end_next("if( !--pl_w->timer0 )\n{\npl_char_set( pl_w, Char_Super, 1 ) ;\n}"))
        self.assertIn("does not set 22:1 at once", fc.why_none[0])

    def test_a_branch_that_sets_stop_move_flag_gives_none(self):
        wait = TYPE_WAIT.replace("pl_w->routine_3 ++ ;", "pl_w->stop_move_flag = 0xff ;\npl_w->routine_3 ++ ;")
        self.assertIsNone(_read(_move(wait)))
        self.assertIn("stop_move_flag", fc.why_none[0])

    def test_a_branch_that_clears_stop_move_flag_is_read(self):
        wait = TYPE_WAIT.replace("pl_w->routine_3 ++ ;", "pl_w->stop_move_flag = 0 ;\npl_w->routine_3 ++ ;")
        self.assertEqual(_read(_move(wait)).trigger, "type")

    def test_pl_hyper_scr_flash_is_a_flash(self):
        # it reaches `hyper_stop_set` (`src/pl_sub.c:1444-1453`, line 1448)
        f = _read(_move(TYPE_WAIT.replace("pl_hyper_start( pl_w )", "pl_hyper_scr_flash( pl_w )")))
        self.assertIsNotNone(f, fc.why_none)
        self.assertEqual(f.trigger, "type")

    def test_a_further_term_in_the_frame_code_test_gives_none(self):
        # `pl_w->timer0 == 0` can hold back the flash past the first frame with the code
        self.assertIsNone(_read(_move(TYPE_WAIT.replace("pl_w->cg_type )", "pl_w->cg_type && pl_w->timer0 == 0 )"))))
        self.assertIn("a term of the test the reader does not read", fc.why_none[0])

    def test_a_step_term_in_the_frame_code_test_is_read(self):
        # `if( pl_char_move( pl_w ) >= 0 && pl_w->cg_type == 1 )` (`src/s_pl13.c:1878`, Ruby Heart's `flammeile_start`)
        wait = "if( pl_char_move( pl_w ) >= 0 && pl_w->cg_type == 1 )\n{\npl_hyper_start( pl_w ) ;\npl_w->routine_3 ++ ;\n}"
        f = _read(_move(wait))
        self.assertIsNotNone(f, fc.why_none)
        self.assertEqual((f.trigger, f.value), ("type", 1))

    def test_a_test_that_is_not_a_frame_code_gives_none(self):
        self.assertIsNone(_read(_move(TYPE_WAIT.replace("pl_w->cg_type", "pl_w->timer0 == 0"))))

    def test_a_flash_in_an_else_branch_gives_none(self):
        wait = "pl_char_move( pl_w ) ;\nif( pl_w->cg_type )\n{\npl_w->routine_3 ++ ;\n}\nelse\n{\npl_hyper_start( pl_w ) ;\n}"
        self.assertIsNone(_read(_move(wait)))

    def test_a_next_stage_that_does_not_step_gives_none(self):
        self.assertIsNone(_read(_move(TYPE_WAIT, "pl_w->timer0 = 10 ;")))
        self.assertIn("does not run pl_char_move", fc.why_none[0])

    def test_a_next_stage_that_writes_cg_ctr_gives_none(self):
        self.assertIsNone(_read(_move(TYPE_WAIT, "pl_char_move( pl_w ) ;\npl_w->cg_ctr = 2 ;")))
        self.assertIn("cg_ctr", fc.why_none[0])

    def test_a_handover_through_the_outer_counter_reads_the_outer_tables_next_stage(self):
        # `routine_2 ++ ; routine_3 = 0 ;` in a stage of `a_ready_jmp[routine_3]` runs `a_jmp[1]` next, not `a_init`
        # (`src/s_pl0c.c:2668-2669`, Spider-Man's `hwebthrow_jump`, hands over to `hwebthrow_shot` at 2699-2708)
        steps = _nested("pl_char_move( pl_w ) ;")
        f = fc.flash_call(parse_functions(steps), {(22, 0): ("a_init",)}, parse_tables(steps), CONSTS)
        self.assertIsNotNone(f, fc.why_none)
        self.assertEqual((f.func, f.trigger, f.state), ("a_wait", "type", (22, 0)))
        still = _nested("pl_w->timer0 = 10 ;")
        self.assertIsNone(fc.flash_call(parse_functions(still), {(22, 0): ("a_init",)}, parse_tables(still), CONSTS))
        self.assertIn("(a_next) does not run pl_char_move", fc.why_none[0])

    def _two_sets(self, init: str):
        """`a_init` runs `init`; its table `a_jmp[pl_w->routine_3]` is the first entry of `a_top_jmp[pl_w->routine_2]` =
        { `a_ready`, `a_end` }."""
        src = (
            _fn("a_init", *init.split("\n"))
            + _fn("a_wait", *TYPE_WAIT.split("\n"))
            + _fn("a_next", "pl_char_move( pl_w ) ;")
            + "static void ( *a_jmp[] )( PLAYER_WORK *pl_w ) = { a_init, a_wait, a_next } ;\n"
            + _fn("a_ready", "a_jmp[pl_w->routine_3]( pl_w ) ;")
            + _fn("a_end", "pl_char_move( pl_w ) ;")
            + "static void ( *a_top_jmp[] )( PLAYER_WORK *pl_w ) = { a_ready, a_end } ;\n"
            + _fn("a_main", "a_top_jmp[pl_w->routine_2]( pl_w ) ;")
        )
        states = {(22, 8): ("a_init",), (22, 0): ("a_init",)}  # the abort state first: an answer by order is wrong
        return fc.flash_call(parse_functions(src), states, parse_tables(src), CONSTS)

    def test_a_set_on_a_path_that_leaves_the_table_is_not_the_flash_stages_state(self):
        # the abort path writes the outer counter and returns (`src/s_pl0e.c:1662-1667`, Venom's `bite_init`); the
        # state set below it is the one the flash stage plays
        f = self._two_sets(
            "pl_w->routine_3 ++ ;\nif( pl_w->timer1 )\n{\npl_w->routine_2 = 1 ;\npl_w->routine_3 = 0 ;\n"
            "pl_char_set( pl_w, Char_Super, 8 ) ;\nreturn ;\n}\npl_char_set( pl_w, Char_Super, 0 ) ;"
        )
        self.assertIsNotNone(f, fc.why_none)
        self.assertEqual(f.state, (22, 0))

    def test_two_sets_that_both_reach_the_flash_stage_give_none(self):
        # a set by stance (`src/s_pl08.c:1729-1733`, Psylocke's `thrust_init`) when the row holds both states
        f = self._two_sets(
            "pl_w->routine_3 ++ ;\nif( pl_w->pos.y > pl_w->ground_y ) pl_char_set( pl_w, Char_Super, 8 ) ;\n"
            "else pl_char_set( pl_w, Char_Super, 0 ) ;"
        )
        self.assertIsNone(f)
        self.assertIn("sets more than one of the move's states", fc.why_none[0])

    def test_a_set_before_an_early_return_in_a_branch_that_hands_over_reaches_the_flash_stage(self):
        # 22:8 is set in the branch that writes the outer counter, but `if( pl_w->timer2 ) return ;` returns before the
        # writes: a_init then hands over to a_wait with 22:8 playing, and 22:0 reaches a_wait too
        f = self._two_sets(
            "pl_w->routine_3 ++ ;\nif( pl_w->timer1 )\n{\npl_char_set( pl_w, Char_Super, 8 ) ;\nif( pl_w->timer2 ) return ;\n"
            "pl_w->routine_2 = 1 ;\npl_w->routine_3 = 0 ;\nreturn ;\n}\npl_char_set( pl_w, Char_Super, 0 ) ;"
        )
        self.assertIsNone(f)
        self.assertIn("sets more than one of the move's states", fc.why_none[0])
        # the same with 22:8 in a nested branch that returns above the writes
        f = self._two_sets(
            "pl_w->routine_3 ++ ;\nif( pl_w->timer1 )\n{\nif( pl_w->timer2 )\n{\npl_char_set( pl_w, Char_Super, 8 ) ;\n"
            "return ;\n}\npl_w->routine_2 = 1 ;\npl_w->routine_3 = 0 ;\nreturn ;\n}\npl_char_set( pl_w, Char_Super, 0 ) ;"
        )
        self.assertIsNone(f)
        self.assertIn("sets more than one of the move's states", fc.why_none[0])

    def test_a_set_that_hands_over_to_an_intermediate_stage_reaches_the_flash_stage(self):
        # `routine_3 = 1` runs a_mid, which steps and hands over to a_wait with 22:8 still playing
        src = (
            _fn(
                "a_init",
                "if( pl_w->timer1 )", "{", "pl_w->routine_3 = 1 ;", "pl_char_set( pl_w, Char_Super, 8 ) ;", "return ;", "}",
                "pl_w->routine_3 = 2 ;", "pl_char_set( pl_w, Char_Super, 0 ) ;",
            )
            + _fn("a_mid", "pl_w->routine_3 ++ ;", "pl_char_move( pl_w ) ;")
            + _fn("a_wait", *TYPE_WAIT.split("\n"))
            + _fn("a_next", "pl_char_move( pl_w ) ;")
            + "static void ( *a_jmp[] )( PLAYER_WORK *pl_w ) = { a_init, a_mid, a_wait, a_next } ;\n"
            + _fn("a_main", "a_jmp[pl_w->routine_3]( pl_w ) ;")
        )
        states = {(22, 8): ("a_init",), (22, 0): ("a_init",)}
        self.assertIsNone(fc.flash_call(parse_functions(src), states, parse_tables(src), CONSTS))
        self.assertIn("sets more than one of the move's states", fc.why_none[0])

    def _top_handover(self, after: str, sub: str = "", pre: str = ""):
        """`a_jmp[pl_w->routine_2]` = { `a_init`, `a_wait`, `a_next` }; `a_wait` flashes and hands over with
        `routine_2 ++ ; routine_3 = 0 ;` (`src/s_pl23.c:2568-2569`, Dan's `otoko_wait`). With `sub`, `a_next` runs
        `a_next_jmp[pl_w->routine_3]` = { `a_reach`, `a_hold` } and `a_reach` runs `sub`, as `otoko_move` runs
        `otoko_reach` (2584-2591), which steps at 2600. `pre` is run by `a_next` before the dispatch."""
        wait = TYPE_WAIT.replace("pl_w->routine_3 ++ ;", "pl_w->routine_2 ++ ;\npl_w->routine_3 = 0 ;")
        src = _fn("a_init", "pl_w->routine_2 ++ ;", "pl_char_set( pl_w, Char_Super, 0 ) ;") + _fn("a_wait", *wait.split("\n"))
        if sub:
            src += (
                _fn("a_reach", *sub.split("\n"))
                + _fn("a_hold", "pl_w->timer0 = 10 ;")
                + "static void ( *a_next_jmp[] )( PLAYER_WORK *pl_w ) = { a_reach, a_hold } ;\n"
                + _fn("a_next", *pre.split("\n"), "a_next_jmp[pl_w->routine_3]( pl_w ) ;")
            )
        else:
            src += _fn("a_next", *after.split("\n"))
        src += "static void ( *a_jmp[] )( PLAYER_WORK *pl_w ) = { a_init, a_wait, a_next } ;\n" + _fn(
            "a_main", "a_jmp[pl_w->routine_2]( pl_w ) ;"
        )
        return fc.flash_call(parse_functions(src), {(22, 0): ("a_init",)}, parse_tables(src), CONSTS)

    def test_a_top_level_handover_that_resets_the_inner_counter_reads_the_next_stage(self):
        f = self._top_handover("pl_char_move( pl_w ) ;")
        self.assertIsNotNone(f, fc.why_none)
        self.assertEqual((f.func, f.trigger, f.state), ("a_wait", "type", (22, 0)))
        self.assertIsNone(self._top_handover("pl_w->timer0 = 10 ;"))
        self.assertIn("(a_next) does not run pl_char_move", fc.why_none[0])

    def test_a_top_level_handover_into_a_next_stage_with_its_own_table_reads_its_first_entry(self):
        f = self._top_handover("", sub="pl_char_move( pl_w ) ;")
        self.assertIsNotNone(f, fc.why_none)
        self.assertEqual((f.func, f.trigger, f.state), ("a_wait", "type", (22, 0)))
        self.assertIsNone(self._top_handover("", sub="pl_w->timer0 = 10 ;"))
        self.assertIn("(a_reach) does not run pl_char_move", fc.why_none[0])

    def test_a_set_that_hands_over_to_an_intermediate_stage_that_dispatches_a_subtable_reaches_the_flash_stage(self):
        # `routine_2 = 1` runs a_mid, which dispatches `a_mid_jmp[routine_3]` = { a_step }; a_step steps the outer counter
        # on to a_wait with 22:8 still playing, and the other path of a_init goes to a_wait directly with 22:0
        src = (
            _fn(
                "a_init",
                "if( pl_w->timer1 )", "{", "pl_w->routine_2 = 1 ;", "pl_w->routine_3 = 0 ;", "pl_char_set( pl_w, Char_Super, 8 ) ;",
                "return ;", "}", "pl_w->routine_2 = 2 ;", "pl_char_set( pl_w, Char_Super, 0 ) ;",
            )
            + _fn("a_step", "pl_w->routine_2 ++ ;")
            + "static void ( *a_mid_jmp[] )( PLAYER_WORK *pl_w ) = { a_step } ;\n"
            + _fn("a_mid", "a_mid_jmp[pl_w->routine_3]( pl_w ) ;")
            + _fn("a_wait", *TYPE_WAIT.replace("pl_w->routine_3 ++ ;", "pl_w->routine_2 ++ ;").split("\n"))
            + _fn("a_next", "pl_char_move( pl_w ) ;")
            + "static void ( *a_jmp[] )( PLAYER_WORK *pl_w ) = { a_init, a_mid, a_wait, a_next } ;\n"
            + _fn("a_main", "a_jmp[pl_w->routine_2]( pl_w ) ;")
        )
        states = {(22, 8): ("a_init",), (22, 0): ("a_init",)}
        self.assertIsNone(fc.flash_call(parse_functions(src), states, parse_tables(src), CONSTS))
        self.assertIn("sets more than one of the move's states", fc.why_none[0])

    def test_a_dispatch_that_not_every_path_of_the_next_stage_reaches_gives_none(self):
        # `if( !pl_w->timer0 ++ ) return ;` before the dispatch: with timer0 = 0 the call after the flash takes no step
        # (the unedited dispatch is unconditional, `src/s_pl23.c:2590`)
        self.assertIsNone(self._top_handover("", sub="pl_char_move( pl_w ) ;", pre="if( !pl_w->timer0 ++ ) return ;"))
        self.assertIn("does not reach", fc.why_none[0])
        # a statement before the dispatch that writes the counter that picks the entry
        self.assertIsNone(self._top_handover("", sub="pl_char_move( pl_w ) ;", pre="pl_w->routine_3 = 1 ;"))
        self.assertIn("does not reach", fc.why_none[0])
        # a harmless statement before it is read
        f = self._top_handover("", sub="pl_char_move( pl_w ) ;", pre="pl_w->delay_timer = 2 ;")
        self.assertIsNotNone(f, fc.why_none)

    def _same_counter_parent(self, hold: str):
        """`a_in_jmp[pl_w->routine_2]` = { a_init, a_wait, a_next } is dispatched by `a_ready`, entry 1 of
        `a_out_jmp[pl_w->routine_2]` = { a_start, a_ready, a_hold }: one counter indexes both tables."""
        wait = TYPE_WAIT.replace("pl_w->routine_3 ++ ;", "pl_w->routine_2 ++ ;\npl_w->routine_3 = 0 ;")
        src = (
            _fn("a_init", "pl_char_set( pl_w, Char_Super, 0 ) ;")
            + _fn("a_wait", *wait.split("\n"))
            + _fn("a_next", "pl_char_move( pl_w ) ;")
            + "static void ( *a_in_jmp[] )( PLAYER_WORK *pl_w ) = { a_init, a_wait, a_next } ;\n"
            + _fn("a_start", "pl_w->routine_2 ++ ;")
            + _fn("a_ready", "a_in_jmp[pl_w->routine_2]( pl_w ) ;")
            + _fn("a_hold", *hold.split("\n"))
            + "static void ( *a_out_jmp[] )( PLAYER_WORK *pl_w ) = { a_start, a_ready, a_hold } ;\n"
            + _fn("a_main", "a_out_jmp[pl_w->routine_2]( pl_w ) ;")
        )
        return fc.flash_call(parse_functions(src), {(22, 0): ("a_init",)}, parse_tables(src), CONSTS)

    def test_a_parent_table_indexed_by_the_same_counter_picks_the_stage_after_the_flash(self):
        # the flash steps `routine_2` to 2: the next call enters entry 2 of the outer table, a_hold, not entry 2 of the
        # inner one
        self.assertIsNone(self._same_counter_parent("pl_w->timer0 = 10 ;"))
        self.assertIn("(a_hold) does not run pl_char_move", fc.why_none[0])
        f = self._same_counter_parent("pl_char_move( pl_w ) ;")
        self.assertIsNotNone(f, fc.why_none)
        self.assertEqual((f.func, f.trigger, f.state), ("a_wait", "type", (22, 0)))

    def test_a_set_in_a_plain_block_keeps_its_enclosing_branch(self):
        # the abort path of `src/s_pl0e.c:1662-1667` with only the set wrapped in `{ }`
        f = self._two_sets(
            "pl_w->routine_3 ++ ;\nif( pl_w->timer1 )\n{\npl_w->routine_2 = 1 ;\npl_w->routine_3 = 0 ;\n"
            "{\npl_char_set( pl_w, Char_Super, 8 ) ;\n}\nreturn ;\n}\npl_char_set( pl_w, Char_Super, 0 ) ;"
        )
        self.assertIsNotNone(f, fc.why_none)
        self.assertEqual(f.state, (22, 0))
        # a return inside the block can leave above the end of the branch: the branch is not read
        f = self._two_sets(
            "pl_w->routine_3 ++ ;\nif( pl_w->timer1 )\n{\npl_w->routine_2 = 1 ;\npl_w->routine_3 = 0 ;\n"
            "{\npl_char_set( pl_w, Char_Super, 8 ) ;\nif( pl_w->timer2 ) return ;\n}\nreturn ;\n}\npl_char_set( pl_w, Char_Super, 0 ) ;"
        )
        self.assertIsNone(f)

    def test_end_next_whose_flash_branch_calls_a_routine_of_the_file_gives_none(self):
        # the called routine can set the next animation in the flash call itself (`src/s_pl34.c:1563`, Sentinel's
        # `hforce_wait` runs `hforce_fire`): what it does in that call is not read
        src = (
            _fn("a_init", "pl_w->routine_3 ++ ;", "pl_char_set( pl_w, Char_Super, 0 ) ;")
            + _fn("a_wait", "if( pl_char_move( pl_w ) < 0 )", "{", "pl_w->routine_3 ++ ;", "pl_hyper_start( pl_w ) ;", "a_next( pl_w ) ;", "}")
            + _fn("a_next", "pl_w->routine_3 ++ ;", "pl_char_set( pl_w, Char_Super, 1 ) ;")
            + _fn("a_after", "pl_char_move( pl_w ) ;")
            + "static void ( *a_jmp[] )( PLAYER_WORK *pl_w ) = { a_init, a_wait, a_next, a_after } ;\n"
            + _fn("a_main", "a_jmp[pl_w->routine_3]( pl_w ) ;")
        )
        states = {(22, 0): ("a_init",), (22, 1): ("a_next",)}
        self.assertIsNone(fc.flash_call(parse_functions(src), states, parse_tables(src), CONSTS))
        self.assertIn("calls a_next", fc.why_none[0])

    def test_a_table_of_another_move_that_shares_a_tail_routine_is_not_read(self):
        # `a_tail` runs `shared_fall`, which is also an entry of `b_jmp`, the table of another move that flashes
        # (`src/s_pl11.c:2542-2545`: Jill's `tyrant_fall` runs `rocket_fall`, an entry of `rocket_jmp`)
        src = (
            _fn("shared_fall", "pl_char_set( pl_w, Char_Super, 5 ) ;")
            + _fn("a_init", "pl_w->routine_3 ++ ;", "pl_char_set( pl_w, Char_Super, 0 ) ;")
            + _fn("a_wait", "if( pl_char_move( pl_w ) < 0 ) pl_w->routine_3 ++ ;")
            + _fn("a_tail", "shared_fall( pl_w ) ;")
            + "static void ( *a_jmp[] )( PLAYER_WORK *pl_w ) = { a_init, a_wait, a_tail } ;\n"
            + _fn("a_main", "a_jmp[pl_w->routine_3]( pl_w ) ;")
            + _fn("b_init", "pl_w->routine_2 ++ ;")
            + _fn("b_wait", *TYPE_WAIT.replace("pl_w->routine_3 ++ ;", "pl_w->timer0 = 1 ;").split("\n"))
            + "static void ( *b_jmp[] )( PLAYER_WORK *pl_w ) = { b_init, shared_fall, b_wait } ;\n"
            + _fn("b_main", "b_jmp[pl_w->routine_2]( pl_w ) ;")
        )
        states = {(22, 0): ("a_init",), (22, 5): ("shared_fall",)}
        self.assertIsNone(fc.flash_call(parse_functions(src), states, parse_tables(src), CONSTS))
        self.assertIn("no stage of the move calls a flash routine", fc.why_none[0])

    def test_two_frame_code_flashes_on_one_state_with_different_codes_give_none(self):
        wait = (
            "pl_char_move( pl_w ) ;\nif( pl_w->cg_type & 2 )\n{\npl_hyper_start( pl_w ) ;\npl_w->routine_3 ++ ;\n}\n"
            "if( pl_w->cg_type & 1 )\n{\npl_hyper_start( pl_w ) ;\npl_w->routine_3 ++ ;\n}"
        )
        self.assertIsNone(_read(_move(wait)))
        self.assertIn("different frame codes", fc.why_none[0])

    def test_no_flash_gives_none(self):
        self.assertIsNone(_read(_move(TYPE_WAIT.replace("pl_hyper_start( pl_w ) ;", ""))))

    def test_a_missing_routine_gives_none(self):
        src = _move(TYPE_WAIT)
        self.assertIsNone(fc.flash_call(parse_functions(src), {(22, 0): ("no_such_init",)}, parse_tables(src), CONSTS))
        self.assertIsNone(fc.flash_call({}, {(22, 0): ("a_init",)}))


def _frame(ftype: int, ctr: int, box: int = 0) -> CGFrame:
    return CGFrame(0, ftype, ctr, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, box)


class FlashTickTests(unittest.TestCase):
    """The model loses one tick when the flash call comes strictly before the first active tick (or the spawn tick)."""

    BOXES = [FrameBox(), FrameBox(atck_box=1)]

    def _attack(self, flash):
        anims = {(22, 0): [_frame(0, 3), _frame(1, 4), _frame(0, 2), _frame(0, 5, box=1), _frame(0, 6)]}
        data = fd.PlDatCharData(0, "source", [], [], {}, anims, self.BOXES, [])
        return fd.compute_move_timing(data, [(22, 0, False)], flash=flash)

    def test_a_type_flash_before_the_hitbox_takes_one_tick_off_the_startup_and_total(self):
        base = self._attack(None)
        t = self._attack(fc.FlashCall("a_wait", 10, "type", (22, 0), "type"))
        self.assertEqual((base.startup, base.total), (10, 20))
        self.assertEqual((t.startup, t.active, t.recovery, t.total), (9, 5, 6, 19))
        self.assertEqual(t.flash_cite, "a_wait:10")

    def test_end_next_changes_nothing(self):
        t = self._attack(fc.FlashCall("a_wait", 10, "end_next", (22, 0)))
        self.assertEqual((t.startup, t.total), (10, 20))

    def test_a_code_on_frame_zero_or_after_the_hitbox_changes_nothing(self):
        self.assertEqual(self._attack(fc.FlashCall("a_wait", 10, "type", (22, 0), "type", value=7)).startup, 10)
        anims = {(22, 0): [_frame(1, 3), _frame(0, 4, box=1), _frame(0, 2)]}
        data = fd.PlDatCharData(0, "source", [], [], {}, anims, self.BOXES, [])
        t = fd.compute_move_timing(data, [(22, 0, False)], flash=fc.FlashCall("a_wait", 10, "type", (22, 0), "type"))
        self.assertEqual(t.startup, 4)

    def test_an_end_same_flash_is_the_first_call_of_the_next_state(self):
        anims = {(22, 0): [_frame(0, 6)], (22, 1): [_frame(0, 3), _frame(0, 2, box=1), _frame(0, 4)]}
        data = fd.PlDatCharData(0, "source", [], [], {}, anims, self.BOXES, [])
        states = [(22, 0, False), (22, 1, False)]
        self.assertEqual(fd.compute_move_timing(data, states).startup, 10)
        t = fd.compute_move_timing(data, states, flash=fc.FlashCall("a_wait", 10, "end_same", (22, 0)))
        self.assertEqual((t.startup, t.recovery, t.total), (9, 4, 14))

    def test_a_projectile_loses_the_tick_only_when_the_flash_comes_before_the_spawn(self):
        anims = {(22, 0): [_frame(0, 3), _frame(1, 4), _frame(0x80, 2), _frame(0, 5)], (23, 1): [_frame(0, 4)]}
        data = fd.PlDatCharData(0, "source", [], [], {}, anims, [FrameBox()], [])
        states = [(22, 0, False), (23, 1, True)]
        base = fd.compute_move_timing(data, states, has_hit=True)
        self.assertEqual((base.startup, base.recovery, base.total), (8, 6, 14))
        before = fd.compute_move_timing(data, states, has_hit=True, flash=fc.FlashCall("w", 1, "type", (22, 0), "type", mask=1))
        self.assertEqual((before.startup, before.recovery, before.total), (7, 6, 13))
        same = fd.compute_move_timing(data, states, has_hit=True, flash=fc.FlashCall("w", 1, "type", (22, 0), "type", mask=0x80))
        self.assertEqual((same.startup, same.total), (8, 14))


def _rows(cid: int):
    bounce = gm.c_data.parse_bounce_rules(REPO)
    ref = fd.damage_durations(fd.load_char_binary(REPO, 0, DISC))
    return {r.move_id: r.values() for r in gm.build_page(REPO, cid, DISC, bounce_rules=bounce, ref_damage=ref).rows}


# what each row computes without the flash rule: the numbers at 3f59faf, before the rule, except where a later rule
# moved a column the flash rule does not touch (each such row says which rule and what proves the new number)
BEFORE = {
    (0x00, "sp_shinkuu:*"): {"st": "28", "act": "-", "rec": "57", "hit": "KD", "blk": "-40"},
    (0x03, "sp_illusion:*"): {"st": "31", "act": "8", "rec": "-", "hit": "-", "blk": "-"},
    # round 9 (task 9a): pl11_main now runs through routine_run, which handles pl_hyper_start directly; st/act/rec/hit
    # are the measured 17/33/32/Launch (tools/movelist_measured/char_11.txt:30); blk -47 is the calculator's current value
    # (measured -17), pinned only to show the flash rule does not move it
    (0x11, "sp_hstars:*"): {"st": "17", "act": "33", "rec": "32", "hit": "Launch", "blk": "-47"},
    # round 9 (task 9a): pl11_main now runs through routine_run across all five rocket states; st/act/rec are the
    # measured 9/4/261 (tools/movelist_measured/char_11.txt:32); hit Launch and blk -247 are the calculator's current values
    # (measured KD and -64; the blk gap is open for lane 9c), pinned only to show the flash rule does not move them
    (0x11, "sp_rocket:*"): {"st": "9", "act": "4", "rec": "261", "hit": "Launch", "blk": "-247"},
    # blk -126 to -118 at 6ad5fd9; round 9 (task 9a) pl_frame_jump during freeze moves rec 143 to 128,
    # matching the measured rec 128 (tools/movelist_measured/char_03.txt:30); act "-" and blk -118 are the calculator's
    # current values (measured 1 and -40)
    (0x03, "sp_shower:*"): {"st": "33", "act": "-", "rec": "128", "hit": "KD", "blk": "-118"},
    # rec 14 to 56 at c2c9e26 (the float32 routine run), which is the measured rec 56
    # (tools/movelist_measured/char_0b.txt:29); blk follows the longer rec
    # (-18 to -60, measured -54, a situational cause); hit -53 to Launch at b21f0fa (each re-arm's reaction), which
    # is the measured Launch
    (0x0B, "sp_hstars:*"): {"st": "12", "act": "64(38)", "rec": "56", "hit": "Launch", "blk": "-60"},
    # round 9 (task 9a): COL_WORK in pl08_main now runs sp_maelstrom through routine_run; st/act/rec/hit are the
    # measured 12/53(38)/58/KD (tools/movelist_measured/char_08.txt:33); blk -48 is the calculator's current value
    # (measured -93), pinned only to show the flash rule does not move it
    (0x08, "sp_maelstrom:*"): {"st": "12", "act": "53(38)", "rec": "58", "hit": "KD", "blk": "-48"},
}
# the rows the rule moves: the startup loses the flash call, every other column stays
MOVED = {(0x00, "sp_shinkuu:*"): "27", (0x03, "sp_illusion:*"): "30"}

# the reader's answer for each exemplar: (trigger, cite, state) of the `FlashCall`, or (None, a part of `why_none`, None)
READER = {
    (0x00, "sp_shinkuu"): ("type", "shinkuu_wait:1533", (22, 4)),
    (0x03, "sp_illusion"): ("end_same", "illusion_wait:2212", (22, 5)),
    (0x11, "sp_hstars"): ("type", "hstars_wait:1882", (22, 0)),
    # kept by timing: the flash tick (37) comes after the first hitbox (9)
    (0x11, "sp_rocket"): ("type", "rocket_wait:2162", (22, 4)),
    # kept: `end_next`, `hstars_start` sets 22:0 and returns (`src/s_pl0b.c:1956-1968`)
    (0x0B, "sp_hstars"): ("end_next", "hstars_wait:1923", (22, 13)),
    # kept: `stop_move_flag = 0xff` in the flash branch (`src/s_pl03.c:1880`)
    (0x03, "sp_shower"): (None, "non-zero stop_move_flag", None),
    # kept: `maelstrom_voice` does not step (`src/s_pl08.c:2322-2328`)
    (0x08, "sp_maelstrom"): (None, "(maelstrom_voice) does not run pl_char_move", None),
    # 22:8 is the abort path's state, which leaves the table (`src/s_pl0e.c:1662-1667`); 22:7 plays in `bite_flash`
    (0x0E, "sp_bite"): ("type", "bite_flash:1699", (22, 7)),
    # `rocket_jmp` is another hyper's table (`src/s_pl11.c:2542-2545`); the move's own next stage steps under a test
    (0x11, "sp_tyrant"): (None, "(tyrant_catch_ck) does not run pl_char_move", None),
}


def _reader(cid: int, key: str):
    """`flash_call` on the row's fighter states, as `build_moves` gives them to `fill_timing` (its first version)."""
    m = next(m for m in mc.build_catalog(REPO, cid).moves if m.key == key)
    vkey = ([v.key for v in m.versions] or ["*"])[0]
    sts = m.states_for(vkey, air=m.command.startswith("air "))
    routines = {(s.group, s.anim): tuple(s.funcs) for s in sts if s.funcs}
    return gm.flash_call_of(fd.load_char_binary(REPO, cid, DISC), [(s.group, s.anim, s.effect) for s in sts], routines)


@need_disc
class FlashRowTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rows = {cid: _rows(cid) for cid in sorted({c for c, _ in BEFORE})}

    def test_a_the_flash_call_comes_off_the_startup(self):
        for (cid, key), st in MOVED.items():
            with self.subTest(row=f"{cid:02x}:{key}"):
                self.assertEqual(self.rows[cid][key], dict(BEFORE[(cid, key)], st=st))

    def test_a_rows_of_each_kept_kind_compute_what_they_did(self):
        # 11:sp_rocket (the flash is not before the hitbox), 03:sp_shower (`stop_move_flag`), 0b:sp_hstars (`end_next`),
        # 08:sp_maelstrom (the stage after the flash does not step)
        for cid, key in ((0x11, "sp_rocket:*"), (0x03, "sp_shower:*"), (0x0B, "sp_hstars:*"), (0x08, "sp_maelstrom:*")):
            with self.subTest(row=f"{cid:02x}:{key}"):
                self.assertEqual(self.rows[cid][key], BEFORE[(cid, key)])

    def test_b_the_reader_gives_each_exemplar_its_answer(self):
        # each kept row stays for its own reason, and each moved row moves for its flash
        for (cid, key), (trigger, cite_or_why, state) in READER.items():
            with self.subTest(row=f"{cid:02x}:{key}"):
                f = _reader(cid, key)
                if trigger is None:
                    self.assertIsNone(f)
                    self.assertIn(cite_or_why, fc.why_none[0])
                else:
                    self.assertIsNotNone(f, fc.why_none)
                    self.assertEqual((f.trigger, f.cite, f.state), (trigger, cite_or_why, state))

    def test_c_with_no_flash_read_every_row_computes_what_it_did(self):
        with mock.patch.object(fc, "flash_call", return_value=None):
            rows = {cid: _rows(cid) for cid in sorted({c for c, _ in BEFORE})}
        for (cid, key), before in BEFORE.items():
            with self.subTest(row=f"{cid:02x}:{key}"):
                self.assertEqual(rows[cid][key], before)


if __name__ == "__main__":
    unittest.main()
