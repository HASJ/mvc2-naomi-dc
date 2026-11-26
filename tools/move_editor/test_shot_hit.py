"""Tests of `shot_hit`: a shot's hit stop does not reach its owner unless the code says so, and a shot whose first call
shows a box it does not register hits one tick later. Both change the advantage of the shot's hit.

The synthetic cases pin each code shape the readers read and the ones they refuse with None; the source cases pin the
page rows whose measured advantage (`tools/movelist_measured.txt`) the rules give, and that a row keeps the numbers it had
when a reader cannot tell.

Run from tools/:  python -m unittest move_editor.test_shot_hit
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import gen_movelists as gm  # noqa: E402
from move_editor import c_data, code_timing as ct, frame_data as fd, shot_hit  # noqa: E402
from move_editor.csrc import parse_functions, parse_tables  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent
DISC = fd.default_disc_dir(REPO)
need_disc = unittest.skipUnless((DISC / "PL00_DAT.BIN").exists(), "ports/build-dist/disc is not available")

SET = (
    "void *s_set( PLAYER_WORK *pl_w )\n{\n\tPLAYER_WORK *ew ;\n"
    "\tew = work_get( 0, W_SHL, LIST_TOP ) ;\n\tew->work_func = s_main ;\n\tew->master_w = pl_w ;\n\treturn ew ;\n}\n\n"
)
MAIN = (
    "static void s_main( PLAYER_WORK *ew )\n{\n"
    "\tstatic void ( *s_jmp[] )( PLAYER_WORK *ew ) = {\n\t\ts_init, s_move, s_hit,\n\t} ;\n\n"
    "\ts_jmp[ew->routine_0]( ew ) ;\n}\n\n"
)


def _src(init: str = "", move: str = "", hit: str = "") -> str:
    return (
        SET + MAIN
        + f"static void s_init( PLAYER_WORK *ew )\n{{\n\tew->routine_0 ++ ;\n{init}}}\n\n"
        + f"static void s_move( PLAYER_WORK *ew )\n{{\n{move}}}\n\n"
        + f"static void s_hit( PLAYER_WORK *ew )\n{{\n\tpl_char_set( ew, 21, 13 ) ;\n{hit}}}\n"
    )


def _funcs(src: str):
    return parse_functions(src)


def _owner(src: str):
    return shot_hit.shot_owner_stop(_funcs(src), ["s_hit"], parse_tables(src))


def _lag(src: str, boxed=lambda g, a: True, consts=None):
    ct.unknown_log.clear()
    return shot_hit.shot_register_lag(_funcs(src), ["s_hit"], boxed, parse_tables(src), consts or {}, src)


ATCK = "\tew->atck_flag = HIT_ON | HIT_SHOT ;\n"
ATCK_OWNER = "\tew->atck_flag = HIT_ON | HIT_SHOT | HIT_OWNER ;\n"
SETANIM = "\tpl_char_set( ew, 21, 11 ) ;\n"
MOVE_REG = "\tpl_char_move( ew ) ;\n\thit_work_set( ew ) ;\n"  # the later call steps the shot and registers it


class OwnerStopSyntheticTests(unittest.TestCase):
    def test_no_owner_flag_is_false(self):
        self.assertIs(_owner(_src(init=ATCK + SETANIM)), False)

    def test_owner_flag_is_true(self):
        self.assertIs(_owner(_src(init=ATCK_OWNER + SETANIM)), True)

    def test_copy_to_the_master_is_true(self):
        # `src/shl23_00.c:150-152`: the routine gives its owner the hit stop by hand
        move = "\tif( ew->hit_flag ){\n\t\tew->master_w->hit_stop = ew->hit_stop ;\n\t}\n"
        self.assertIs(_owner(_src(init=ATCK + SETANIM, move=move)), True)

    def test_a_copy_through_another_name_is_true(self):
        move = "\tPLAYER_WORK *pl_w = ew->master_w ;\n\tif( ew->hit_flag ){\n\t\tpl_w->hit_stop = ew->hit_stop ;\n\t}\n"
        self.assertIs(_owner(_src(init=ATCK + SETANIM, move=move)), True)

    def test_stores_that_disagree_are_none(self):
        # `src/shl26_00.c:119,546`: one store carries the flag and one does not
        self.assertIsNone(_owner(_src(init=ATCK + SETANIM, move=ATCK_OWNER)))

    def test_no_store_is_none(self):
        self.assertIsNone(_owner(_src(init=SETANIM)))

    def test_a_clear_is_not_a_store(self):
        self.assertIs(_owner(_src(init=ATCK + SETANIM, move="\tew->atck_flag = 0 ;\n")), False)

    def test_a_flag_cleared_by_a_mask_is_none(self):
        self.assertIsNone(_owner(_src(init=ATCK + SETANIM, move="\tew->atck_flag &= ~HIT_OWNER ;\n")))

    def test_a_fixed_hit_stop_given_to_another_work_is_none(self):
        self.assertIsNone(_owner(_src(init=ATCK + SETANIM, move="\tew->master_w->hit_stop = 10 ;\n")))

    def test_the_works_own_hit_stop_is_not_a_copy(self):
        self.assertIs(_owner(_src(init=ATCK + SETANIM, move="\tew->hit_stop = 4 ;\n")), False)

    def test_missing_routine_is_none(self):
        src = _src(init=ATCK + SETANIM)
        self.assertIsNone(shot_hit.shot_owner_stop(_funcs(src), ["not_there"], parse_tables(src)))

    def test_another_shot_of_the_file_does_not_count(self):
        # the second kind of shot (`ew->type` picks it) carries the flag; the first one's routines do not reach it
        src = SET + (
            "static void s_main( PLAYER_WORK *ew )\n{\n"
            "\tstatic void ( *s_kind[] )( PLAYER_WORK *ew ) = {\n\t\ts_a, s_b,\n\t} ;\n\n"
            "\ts_kind[ew->type]( ew ) ;\n}\n\n"
            "static void s_a( PLAYER_WORK *ew )\n{\n" + ATCK + "\tpl_char_set( ew, 21, 13 ) ;\n}\n\n"
            "static void s_b( PLAYER_WORK *ew )\n{\n" + ATCK_OWNER + "\tpl_char_set( ew, 21, 14 ) ;\n}\n"
        )
        self.assertIs(shot_hit.shot_owner_stop(_funcs(src), ["s_a"], parse_tables(src)), False)
        self.assertIs(shot_hit.shot_owner_stop(_funcs(src), ["s_b"], parse_tables(src)), True)


class RegisterLagSyntheticTests(unittest.TestCase):
    def test_init_sets_a_boxed_frame_and_does_not_register(self):
        self.assertEqual(_lag(_src(init=ATCK + SETANIM, move="\tpl_char_move( ew ) ;\n\thit_work_set( ew ) ;\n")), 1)

    def test_init_that_registers_is_zero(self):
        self.assertEqual(_lag(_src(init=ATCK + SETANIM + "\thit_work_set( ew ) ;\n")), 0)

    def test_registration_before_the_set_still_registers(self):
        # `src/shl0c_00.c:93-94`: the hit check reads the frame at check time, so the order inside the call does not matter
        self.assertEqual(_lag(_src(init=ATCK + "\thit_work_set( ew ) ;\n" + SETANIM)), 0)

    def test_init_that_runs_the_move_routine_registers(self):
        # `src/shl22_00.c:123`: the init calls the routine that ends with `hit_work_set`
        move_call = "\ts_move( ew ) ;\n"
        self.assertEqual(
            _lag(_src(init=ATCK + SETANIM + move_call, move="\tpl_char_move( ew ) ;\n\thit_work_set( ew ) ;\n")), 0
        )

    def test_frame_without_a_box_is_none(self):
        # the box comes in a later call (`src/shl01_00.c:82-88`): whether that call registers is not read
        self.assertIsNone(_lag(_src(init=ATCK + SETANIM), boxed=lambda g, a: False))

    def test_unknown_box_is_none(self):
        self.assertIsNone(_lag(_src(init=ATCK + SETANIM), boxed=lambda g, a: None))

    def test_paths_that_disagree_are_none(self):
        init = ATCK + SETANIM + "\tif( ew->master_w ){\n\t\thit_work_set( ew ) ;\n\t}\n"
        self.assertIsNone(_lag(_src(init=init)))

    def test_paths_that_agree_on_a_fork_keep_the_answer(self):
        init = ATCK + "\tif( ew->master_w ){\n\t\tpl_char_set( ew, 21, 11 ) ;\n\t} else {\n\t\tpl_char_set( ew, 21, 12 ) ;\n\t}\n"
        self.assertEqual(_lag(_src(init=init, move=MOVE_REG)), 1)

    def test_a_path_that_sets_no_animation_is_left_out(self):
        # `src/shl00_00_init`: the shot of another character returns before it sets anything
        init = "\tif( ew->master_w ){\n\t\tew->routine_0 = 2 ;\n\t\treturn ;\n\t}\n" + ATCK + SETANIM
        self.assertEqual(_lag(_src(init=init, move=MOVE_REG)), 1)

    def test_no_animation_at_all_is_none(self):
        self.assertIsNone(_lag(_src(init=ATCK)))

    def test_a_call_that_may_register_is_none(self):
        # a routine of the repository handed the shot that reaches `hit_work_set`: the reader cannot say it does not run
        with mock.patch.object(shot_hit._RegInterp, "runs_hit_work_set", return_value=True):
            self.assertIsNone(_lag(_src(init=ATCK + SETANIM + "\tsome_helper( ew ) ;\n")))

    def test_animation_from_a_table_row(self):
        # `src/shl00_00.c:17-26,83`: the animation is a column of the row the init hands to the routine that sets it
        src = (
            "typedef struct S_DATA {\n\tSint16\tspd_x, spd_y;\n\tUint8\tchar_no;\n\tUint8\tatck_no;\n} S_DATA;\n\n"
            "const S_DATA s_tbl[2] = {\n\t{ -6, 0, 11, 48 },\n\t{ -9, 0, 12, 48 }\n} ;\n\n"
            + SET + MAIN
            + "static void s_init( PLAYER_WORK *ew )\n{\n\tew->routine_0 ++ ;\n"
            "\ts_shot_set( ew, &s_tbl[ew->atck_level] ) ;\n}\n\n"
            "static void s_shot_set( PLAYER_WORK *ew, const S_DATA *dt )\n{\n" + ATCK + "\tpl_char_set( ew, 21, dt->char_no ) ;\n}\n\n"
            "static void s_move( PLAYER_WORK *ew )\n{\n" + MOVE_REG + "}\n\n"
            "static void s_hit( PLAYER_WORK *ew )\n{\n\tpl_char_set( ew, 21, 13 ) ;\n}\n"
        )
        seen = []

        def boxed(g, a):
            seen.append((g, a))
            return True

        self.assertEqual(_lag(src, boxed=boxed), 1)
        self.assertEqual(sorted(set(seen)), [(21, 11), (21, 12)])
        self.assertIsNone(_lag(src, boxed=lambda g, a: (g, a) != (21, 12)))

    def test_animation_from_an_unreadable_table_is_none(self):
        src = _src(init=ATCK + "\tpl_char_set( ew, 21, ew->char_no.b.no ) ;\n")
        self.assertIsNone(_lag(src))

    def test_animation_from_stored_char_no_bytes(self):
        # `src/shl03_00.c:72-74`: the init stores `ew->char_no.b.grp` and `ew->char_no.b.no` before `pl_char_set`
        init = ATCK + "\tew->char_no.b.grp = 21 ;\n\tew->char_no.b.no = 11 ;\n\tpl_char_set( ew, ew->char_no.b.grp, ew->char_no.b.no ) ;\n"
        seen = []

        def boxed(g, a):
            seen.append((g, a))
            return True

        self.assertEqual(_lag(_src(init=init, move=MOVE_REG), boxed=boxed), 1)
        self.assertEqual(seen, [(21, 11)])

    def test_a_routine_the_reader_cannot_follow_is_none(self):
        self.assertIsNone(_lag(_src(init=ATCK + SETANIM + "\tgoto nowhere ;\n")))

    def test_missing_routine_is_none(self):
        src = _src(init=ATCK + SETANIM)
        self.assertIsNone(shot_hit.shot_register_lag(_funcs(src), ["not_there"], lambda g, a: True, parse_tables(src), {}, src))

    def test_a_helper_the_index_cannot_read_is_none(self):
        # without the repository index the reader cannot say whether `some_helper` registers the shot
        src = _src(init="\tsome_helper( ew ) ;\n" + ATCK + SETANIM, move=MOVE_REG)
        with mock.patch.object(ct, "_repo_cache", {}), mock.patch.object(ct, "_repo_touches", return_value=frozenset()):
            self.assertIsNone(_lag(src))


class RegisterLagFlagTests(unittest.TestCase):
    """H1: the hit check skips a work whose `atck_flag` is 0 (`src/hit.c:60`) and the frame meter shows only a work whose
    `atck_flag` is not 0 (`src/dc/training_api.c:526,535,541`). The box counts from the tick the flag is set."""

    def test_a_flag_cleared_in_the_first_call_is_none(self):
        # `src/shl17_00.c:198`: the init clears the flag; a later call sets it on the tick it registers
        init = "\tew->dm_flag = ew->atck_flag = 0 ;\n" + SETANIM
        self.assertIsNone(_lag(_src(init=init, move=ATCK + MOVE_REG)))

    def test_no_flag_store_is_none(self):
        # `work_get` clears the work: a first call that stores no flag leaves it at 0
        self.assertIsNone(_lag(_src(init=SETANIM, move=MOVE_REG)))

    def test_a_registered_work_with_a_cleared_flag_is_none(self):
        self.assertIsNone(_lag(_src(init="\tew->atck_flag = 0 ;\n" + SETANIM + "\thit_work_set( ew ) ;\n")))

    def test_a_flag_the_reader_cannot_follow_is_none(self):
        init = "\tew->atck_flag = ew->master_w->atck_flag ;\n" + SETANIM
        self.assertIsNone(_lag(_src(init=init, move=MOVE_REG)))

    def test_a_flag_on_one_path_only_is_none(self):
        init = "\tif( ew->master_w ){\n" + "\t" + ATCK + "\t}\n" + SETANIM
        self.assertIsNone(_lag(_src(init=init, move=MOVE_REG)))


class RegisterLagLaterCallTests(unittest.TestCase):
    """H2: lag 1 needs the call after the first to register the shot (`src/shl00_00.c:125`), on every path that keeps the
    work in its stage. A work that never registers (`src/shl17_04.c:148-166`) gives None."""

    def test_a_later_call_that_never_registers_is_none(self):
        self.assertIsNone(_lag(_src(init=ATCK + SETANIM, move="\tpl_char_move( ew ) ;\n")))

    def test_a_later_call_that_registers_on_some_paths_is_none(self):
        move = "\tpl_char_move( ew ) ;\n\tif( ew->master_w->timer0 ){\n\t\thit_work_set( ew ) ;\n\t}\n"
        self.assertIsNone(_lag(_src(init=ATCK + SETANIM, move=move)))

    def test_a_path_that_leaves_the_stage_is_left_out(self):
        # `src/shl00_00.c:110-113,144`: off the screen the shot moves to its end stage and does not register
        move = "\tif( !scr_in_x_ck( ew ) ){\n\t\tew->routine_0 = 2 ;\n\t\treturn ;\n\t}\n" + MOVE_REG
        self.assertEqual(_lag(_src(init=ATCK + SETANIM, move=move)), 1)

    def test_a_path_that_frees_the_work_is_left_out(self):
        # `src/shl36_03.c:127-135,209`: off the screen or when its master acts the shot frees its work and is gone
        move = "\tif( !scr_in_x_ck( ew ) ){\n\t\twork_free( ew ) ;\n\t\treturn ;\n\t}\n" + MOVE_REG
        self.assertEqual(_lag(_src(init=ATCK + SETANIM, move=move)), 1)

    def test_every_path_leaving_the_stage_is_none(self):
        self.assertIsNone(_lag(_src(init=ATCK + SETANIM, move="\tew->routine_0 = 2 ;\n")))

    def test_a_later_call_that_clears_the_flag_is_none(self):
        self.assertIsNone(_lag(_src(init=ATCK + SETANIM, move="\tew->atck_flag = 0 ;\n" + MOVE_REG)))

    def test_a_display_work_next_to_the_shot_is_none(self):
        # `src/shl17_04.c:15-20`: the setter makes either the shot or a work that only shows; the reader cannot tell which
        src = (
            "void *s_set( PLAYER_WORK *pl_w )\n{\n\tPLAYER_WORK *ew ;\n\tew = work_get( 0, W_SHL, LIST_TOP ) ;\n"
            "\tif( pl_w->hit_flag ) ew->work_func = s_show ;\n\telse ew->work_func = s_main ;\n\treturn ew ;\n}\n\n"
            + MAIN
            + "static void s_init( PLAYER_WORK *ew )\n{\n\tew->routine_0 ++ ;\n" + ATCK + SETANIM + "}\n\n"
            "static void s_move( PLAYER_WORK *ew )\n{\n" + MOVE_REG + "}\n\n"
            "static void s_hit( PLAYER_WORK *ew )\n{\n}\n\n"
            "static void s_show( PLAYER_WORK *ew )\n{\n"
            "\tstatic void ( *s_show_jmp[] )( PLAYER_WORK *ew ) = {\n\t\ts_show_init, s_show_move,\n\t} ;\n\n"
            "\ts_show_jmp[ew->routine_0]( ew ) ;\n}\n\n"
            "static void s_show_init( PLAYER_WORK *ew )\n{\n\tew->routine_0 ++ ;\n" + SETANIM + "}\n\n"
            "static void s_show_move( PLAYER_WORK *ew )\n{\n\tpl_char_move( ew ) ;\n}\n"
        )
        ct.unknown_log.clear()
        funcs, tables = _funcs(src), parse_tables(src)
        self.assertEqual(shot_hit.shot_register_lag(funcs, ["s_init"], lambda g, a: True, tables, {}, src), 1)
        self.assertIsNone(shot_hit.shot_register_lag(funcs, ["s_show_init"], lambda g, a: True, tables, {}, src))
        self.assertIsNone(shot_hit.shot_register_lag(funcs, ["s_init", "s_show_init"], lambda g, a: True, tables, {}, src))


class OwnerStoreTargetTests(unittest.TestCase):
    """L4: only a store to the shot's own work counts (`src/pl_dmg.c:185` reads the hitting work's flag)."""

    def test_a_store_to_the_master_does_not_count(self):
        move = "\tew->master_w->atck_flag = HIT_PL | HIT_OWNER ;\n"
        self.assertIs(_owner(_src(init=ATCK + SETANIM, move=move)), False)

    def test_a_store_through_a_local_for_another_work_does_not_count(self):
        # `src/shl30_01.c:1515`: `pl_w->atck_flag = -128 ;` is the fighter's flag, not the shot's
        move = "\tPLAYER_WORK *pl_w = ew->master_w ;\n\tpl_w->atck_flag = HIT_PL | HIT_OWNER ;\n"
        self.assertIs(_owner(_src(init=ATCK + SETANIM, move=move)), False)

    def test_a_helper_handed_the_shot_counts_its_store(self):
        init = SETANIM + "\ts_flag( ew->master_w, ew ) ;\n"
        src = _src(init=init) + (
            "\nstatic void s_flag( PLAYER_WORK *pl_w, PLAYER_WORK *w )\n{\n"
            "\tw->atck_flag = HIT_ON | HIT_SHOT | HIT_OWNER ;\n\tpl_w->atck_flag = HIT_PL ;\n}\n"
        )
        self.assertIs(_owner(src), True)


class ComputeAdvantageTests(unittest.TestCase):
    """`compute_advantage` with a `ShotHit`: the hit stop and the lag come off the owner's ticks left."""

    HIT = c_data.HitData()
    REF = {2: 24}

    def setUp(self):
        self.hit = c_data.HitData()
        self.hit.hit_stop = 6
        self.timing = fd.TimingResult(startup=7, total=48, hit_tick=7, last_active_end=7, run_count=1, projectile=True)

    def test_no_shot_is_todays_answer(self):
        a = fd.compute_advantage(self.timing, self.hit, self.REF)
        self.assertEqual(a.on_block, fd.format_signed(a.blockstun - 42))

    def test_the_owner_is_not_in_the_hit_stop(self):
        base = fd.compute_advantage(self.timing, self.hit, self.REF)
        a = fd.compute_advantage(self.timing, self.hit, self.REF, shot=shot_hit.ShotHit(False, None))
        self.assertEqual(int(a.on_block) - int(base.on_block), 6)

    def test_the_lag_is_one_tick(self):
        base = fd.compute_advantage(self.timing, self.hit, self.REF)
        a = fd.compute_advantage(self.timing, self.hit, self.REF, shot=shot_hit.ShotHit(None, 1))
        self.assertEqual(int(a.on_block) - int(base.on_block), 1)

    def test_both_add(self):
        base = fd.compute_advantage(self.timing, self.hit, self.REF)
        a = fd.compute_advantage(self.timing, self.hit, self.REF, shot=shot_hit.ShotHit(False, 1))
        self.assertEqual(int(a.on_block) - int(base.on_block), 7)

    def test_a_frozen_owner_and_no_lag_change_nothing(self):
        base = fd.compute_advantage(self.timing, self.hit, self.REF)
        for shot in (shot_hit.ShotHit(True, 0), shot_hit.ShotHit(None, None), shot_hit.NO_SHOT):
            self.assertEqual(fd.compute_advantage(self.timing, self.hit, self.REF, shot=shot), base)

    def test_a_fighters_own_hit_ignores_the_shot(self):
        own = fd.TimingResult(startup=7, total=48, hit_tick=7, last_active_end=9, run_count=1)
        base = fd.compute_advantage(own, self.hit, self.REF)
        self.assertEqual(fd.compute_advantage(own, self.hit, self.REF, shot=shot_hit.ShotHit(False, 1)), base)

    def test_rearm_subtracts_extra_hit_cadence(self):
        base = fd.compute_advantage(self.timing, self.hit, self.REF)
        post = fd.compute_advantage(self.timing, self.hit, self.REF, shot=shot_hit.ShotHit(None, None, 8, 0, False))
        self.assertEqual(int(post.on_block) - int(base.on_block), 7 * 7)
        pre = fd.compute_advantage(self.timing, self.hit, self.REF, shot=shot_hit.ShotHit(None, None, 6, 8, True))
        self.assertEqual(int(pre.on_block) - int(base.on_block), 5 * 8)


class ShotAtckNoSyntheticTests(unittest.TestCase):
    def _atck(self, src: str, target_anim=None, level=None):
        return shot_hit.shot_atck_no(_funcs(src), ["s_hit"], target_anim, level, parse_tables(src), {}, src)

    def test_constant_and_level_indexed_atck_no(self):
        self.assertEqual(self._atck(_src(init="\tew->atck_no = 51 ;\n" + ATCK + SETANIM)), 51)
        lvl = _src(init="\tew->atck_no = ew->atck_level + 48 ;\n" + ATCK + SETANIM)
        self.assertEqual(self._atck(lvl, level=0), 48)
        self.assertEqual(self._atck(lvl, level=1), 49)

    def test_team_type_counter_branch_and_target_anim_filter(self):
        init = (
            "\tPLAYER_WORK *pl_w = ew->master_w ;\n"
            "\tif( pl_w->team_type == 3 ){\n\t\tew->atck_no = 90 ;\n\t} else {\n\t\tew->atck_no = pl_w->atck_level * 2 + 52 ;\n\t}\n"
            "\tif( !ew->type ){\n\t\tpl_char_set( ew, 21, 11 ) ;\n\t} else {\n\t\tew->atck_no = 77 ;\n\t\tpl_char_set( ew, 21, 12 ) ;\n\t}\n"
        )
        src = _src(init=init).replace("ew->master_w = pl_w ;", "ew->master_w = pl_w ;\n\tew->type = no ;")
        self.assertIsNone(self._atck(src, level=0))
        self.assertEqual(self._atck(src, target_anim=(21, 11), level=0), 52)
        self.assertEqual(self._atck(src, target_anim=(21, 11), level=1), 54)
        self.assertEqual(self._atck(src, target_anim=(21, 12), level=0), 77)

    def test_missing_or_disagreeing_atck_no_is_none(self):
        self.assertIsNone(self._atck(_src(init=ATCK + SETANIM)))
        disagree = _src(init="\tif( ew->master_w->timer0 ) ew->atck_no = 48 ; else ew->atck_no = 49 ;\n" + ATCK + SETANIM)
        self.assertIsNone(self._atck(disagree))
        # `src/shl34_04.c:92`: later move routine overwrites `ew->atck_no = ew->cg_type`
        later = _src(init="\tew->atck_no = 55 ;\n" + ATCK + SETANIM, move="\tew->atck_no = ew->cg_type ;\n")
        self.assertIsNone(self._atck(later))


class ShotRearmSyntheticTests(unittest.TestCase):
    def _rearm(self, src: str, aux=()):
        return shot_hit.shot_rearm(_funcs(src), ["s_hit"], parse_tables(src), aux)

    def test_post_dec_gate_rearm(self):
        move = (
            "\tif( ew->hit_stop ){\n\t\tew->hit_stop -- ;\n\t\treturn ;\n\t}\n"
            "\tif( ew->hit_flag ){\n\t\tif( --ew->timer1 ){\n\t\t\tHIT_RESET( ew ) ;\n\t\t}\n\t}\n"
        )
        self.assertEqual(self._rearm(_src(init="\tew->timer1 = 8 ;\n" + ATCK + SETANIM, move=move)), (8, 0, False))

    def test_pre_dec_divider_rearm(self):
        move = (
            "\tif( ew->hit_flag ){\n\t\tif( !( ew->work2 += 0x20000000 ) ){\n\t\t\tif( --ew->timer1 > 0 ){\n"
            "\t\t\t\tew->hit_flag = ew->atck_attr = 0 ;\n\t\t\t}\n\t\t}\n\t}\n"
            "\tif( ew->hit_stop ){\n\t\ts_hit( ew ) ;\n\t\tif( --ew->hit_stop ) return ;\n\t}\n"
        )
        self.assertEqual(self._rearm(_src(init="\tew->timer1 = 6 ;\n" + ATCK + SETANIM, move=move)), (6, 8, True))

    def test_charge_helper_initial_value_and_unknown_cases(self):
        move = (
            "\tif( ew->hit_stop ){\n\t\tew->hit_stop -- ;\n\t\treturn ;\n\t}\n"
            "\tif( ew->hit_flag ){\n\t\tif( --ew->obj_flag ){\n\t\t\tew->hit_flag = ew->atck_attr = 0 ;\n\t\t}\n\t}\n"
        )
        setter_src = _src(init=ATCK + SETANIM, move=move).replace(
            "ew->master_w = pl_w ;", "ew->master_w = pl_w ;\n\tew->obj_flag = lw->charge_lv ;"
        )
        self.assertIsNone(self._rearm(setter_src))
        self.assertEqual(self._rearm(setter_src, aux=["\tlw->charge_lv = 2 ;\n"]), (2, 0, False))


# measured hit and block advantage (`tools/movelist_measured.txt`) of the rows each cause explains
MEASURED = {
    # A: the owner is not frozen (Zangief's banish, Sakura's dark fireball, Akuma's fireball)
    "A": {
        "01": {"sp_banish:LP": ("-5", "-6"), "sp_banish:HP": ("-5", "-6")},
        "22": {"sp_hadou@dark:LP": ("-19", "-26"), "sp_hadou@dark:HP": ("-29", "-36")},
        "1e": {"sp_hadou:LP": ("-14", "-21"), "sp_hadou:HP": ("-11", "-18")},
    },
    # B: the first box shows before the hit check sees it (Akuma, Ken, Chun-Li; Dan's shot has the lag alone)
    "B": {
        "27": {"sp_hadou:LP": ("-11", "-18"), "sp_hadou:HP": ("-14", "-21")},
        "23": {"sp_gadou:LP": ("Launch", "-15"), "sp_gadou:HP": ("Launch", "-15")},
        "1b": {"sp_kikou:*": ("-6", "-13")},
    },
    # C: Ryu's Hadouken takes hit row 48 from its table, and has the other two causes
    "C": {"00": {"sp_hadou:LP": ("-10", "-17"), "sp_hadou:HP": ("-12", "-19")}},
}
# what the same rows compute at b3d6d1e, before the rules
BEFORE = {
    "01": {"sp_banish:LP": ("-17", "-18"), "sp_banish:HP": ("-17", "-18")},
    "22": {"sp_hadou@dark:LP": ("-29", "-36"), "sp_hadou@dark:HP": ("-39", "-46")},
    "1e": {"sp_hadou:LP": ("-19", "-26"), "sp_hadou:HP": ("-16", "-23")},
    "27": {"sp_hadou:LP": ("-16", "-23"), "sp_hadou:HP": ("-19", "-26")},
    "23": {"sp_gadou:LP": ("Launch", "-16"), "sp_gadou:HP": ("Launch", "-16")},
    "1b": {"sp_kikou:*": ("-13", "-20")},
}


@need_disc
class ShotRowTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.ref = fd.damage_durations(fd.load_char_binary(REPO, 0, DISC))
        cls.bounce = c_data.parse_bounce_rules(REPO)
        cls.pages = {}

    def rows(self, cid: str):
        if cid not in self.pages:
            page = gm.build_page(REPO, int(cid, 16), DISC, ref_damage=self.ref, bounce_rules=self.bounce)
            self.pages[cid] = {r.move_id: r for r in page.rows}
        return self.pages[cid]

    def check(self, want):
        for cid, moves in want.items():
            rows = self.rows(cid)
            for mid, (hit, blk) in moves.items():
                self.assertIn(mid, rows, f"{cid}:{mid} is not a row")
                with self.subTest(row=f"{cid}:{mid}"):
                    c = rows[mid].computed
                    self.assertEqual((c["hit"], c["blk"]), (hit, blk))

    def test_owner_not_in_the_hit_stop(self):
        self.check(MEASURED["A"])

    def test_first_box_before_the_hit_check(self):
        self.check(MEASURED["B"])

    def test_hit_row_from_the_shots_table(self):
        self.check(MEASURED["C"])
        row = self.rows("00")["sp_hadou:HP"]
        self.assertEqual(row.atck_no, 48)

    def test_a_flag_set_on_the_tick_the_shot_registers_has_no_lag(self):
        # H1, `src/shl17_00.c:198,101,244`: the init clears the flag, so the lag reader gives None and only the owner's
        # hit stop (4) comes off: -8/-15 at b3d6d1e becomes -4/-11
        self.check({"17": {"sp_viper:LP": ("-4", "-11"), "sp_viper:HP": ("-4", "-11")}})

    def test_a_display_work_gives_no_lag(self):
        # H2, `src/shl17_04.c:121-166`: the work the row names never registers, so the block column keeps b3d6d1e's +6
        self.check({"17": {"sp_crackdown:LK": ("KD", "+6"), "sp_crackdown:HK": ("KD", "+6")}})

    def test_air_hadouken_takes_row_63_from_the_shots_table(self):
        # `src/shl00_00.c:24-25,83,213`, `src/s_pl00.c:1456`: the air shot is type 1, rows 2 and 3 of the table carry 63
        rows = self.rows("00")
        self.assertEqual((rows["sp_jhadou:LP"].atck_no, rows["sp_jhadou:HP"].atck_no), (63, 63))

    def test_readers_none_keep_todays_numbers(self):
        with mock.patch.object(shot_hit, "shot_owner_stop", return_value=None), mock.patch.object(
            shot_hit, "shot_register_lag", return_value=None
        ):
            self.pages.clear()
            try:
                self.check(BEFORE)
            finally:
                self.pages.clear()

    def test_reader_error_keeps_todays_numbers(self):
        with mock.patch.object(ct, "_work_entries", side_effect=ct.Unsupported("edited data")):
            self.pages.clear()
            try:
                self.check({"01": BEFORE["01"], "27": BEFORE["27"]})
            finally:
                self.pages.clear()

    def test_ryu_with_the_readers_none_takes_row_48_alone(self):
        # the override of the hit row is the third cause: with the other two read as None, the HP row computes what it
        # does with row 48 and no shot rule
        with mock.patch.object(shot_hit, "shot_owner_stop", return_value=None), mock.patch.object(
            shot_hit, "shot_register_lag", return_value=None
        ):
            self.pages.clear()
            try:
                rows = self.rows("00")
                self.assertEqual((rows["sp_hadou:LP"].computed["hit"], rows["sp_hadou:LP"].computed["blk"]), ("-17", "-24"))
                self.assertEqual((rows["sp_hadou:HP"].computed["hit"], rows["sp_hadou:HP"].computed["blk"]), ("-19", "-26"))
            finally:
                self.pages.clear()

    def test_morrigan_soul_fist_reads_char_no_bytes_for_lag(self):
        # `src/shl03_00.c:72-74`: stores `ew->char_no.b.grp/no` before `pl_char_set`, lag 1 moves both LP and HP to +0/-7
        self.check({"03": {"sp_soul:LP": ("+0", "-7"), "sp_soul:HP": ("+0", "-7")}})

    def test_dm15_spark_is_kd(self):
        # `src/pl_dmg.c:1521-1536`, `src/pl_dm.c:248,866-880`, `src/pl_dmg.c:1972-1987`: `dm_spark` calls `dm_ko_set`
        self.assertEqual(fd.REACTION_TAGS.get(15), "KD")
        rows = self.rows("28")
        self.assertEqual(rows["sp_card:LP"].computed["hit"], "KD")
        self.assertEqual(rows["sp_card:HP"].computed["hit"], "KD")
        self.assertEqual(rows["sp_royal:*"].computed["hit"], "KD")

    def test_shot_own_atck_no_from_code(self):
        # Item 3: `src/shl1f_01.c:90` (`ew->atck_no = ew->atck_level + 48`), `src/shl35_00.c:91` (`pl35_at_heart`),
        # `src/shl35_01.c:93` (`pl_w->atck_level * 2 + 52`)
        r1f = self.rows("1f")
        self.assertEqual((r1f["sp_missile_j:LP"].atck_no, r1f["sp_missile_j:HP"].atck_no), (48, 49))
        self.assertEqual((r1f["sp_missile_j:LP"].computed["hit"], r1f["sp_missile_j:LP"].computed["blk"]), ("+1", "+0"))
        self.assertEqual((r1f["sp_missile_j:HP"].computed["hit"], r1f["sp_missile_j:HP"].computed["blk"]), ("KD", "+0"))
        self.assertEqual((r1f["sp_missile:LP"].atck_no, r1f["sp_missile:HP"].atck_no), (48, 49))
        self.assertEqual(r1f["sp_missile:HP"].computed["hit"], "KD")
        r35 = self.rows("35")
        self.assertEqual(r35["sp_heart:*"].atck_no, 51)
        self.assertEqual(r35["sp_heart:*"].computed["hit"], "Launch")
        self.assertEqual(r35["sp_thunder:LP"].atck_no, 52)
        self.assertEqual(r35["sp_thunder:LP"].computed["hit"], "KD")

    def test_rearming_shots_match_measured_advantage(self):
        # Item 7: `src/shl23_00.c:215,240-254` (8 hits, cadence hs+1=5 -> +35),
        # `src/shl1c_01.c:19,109-139` + `src/pls1c_02.c:203` (2 hits, cadence hs+1=7 -> +7),
        # `src/shl36_00.c:121,160-194` (6 hits, divider 8 / pre-dec hs=10 -> +50)
        self.check({
            "23": {"sp_shinkuu:*": ("Launch", "+2")},
            "1c": {"sp_buster:*": ("+0", "-7")},
        })
        r36 = self.rows("36")
        self.assertEqual(r36["sp_power:*"].computed["hit"], "Launch")
        self.assertEqual(r36["sp_power:*"].computed["blk"], "+12")  # calculator output (+50 rearm ticks; trace checks remaining +1)


if __name__ == "__main__":
    unittest.main()
